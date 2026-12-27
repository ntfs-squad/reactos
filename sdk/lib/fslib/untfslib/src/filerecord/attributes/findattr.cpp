/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

#define IsDeltaNegative(Bytes, Size) ((Size) != 0 && ((Bytes)[(Size) - 1] & 0x80))
static
NTSTATUS
ReadMappingPair(
    _In_ const NTFS_MAPPING_PAIR* Pair,
    _Out_ PLONGLONG ClusterCount,
    _Out_ PLONGLONG LcnDelta)
{
    const UCHAR VcnDeltaSize = Pair->VcnDeltaSize;
    const UCHAR LcnDeltaSize = Pair->LcnDeltaSize;
    const UCHAR* VcnBytes = Pair->Deltas;
    const UCHAR* LcnBytes = Pair->Deltas + VcnDeltaSize;

    if (!VcnDeltaSize)
        return STATUS_NO_MORE_ENTRIES;
    if (IsDeltaNegative(VcnBytes, VcnDeltaSize))
        return STATUS_FILE_CORRUPT_ERROR;
    *ClusterCount = 0;
    RtlCopyMemory(ClusterCount, VcnBytes, VcnDeltaSize);

    *LcnDelta = IsDeltaNegative(LcnBytes, LcnDeltaSize) ? -1 : 0;
    RtlCopyMemory(LcnDelta, LcnBytes, LcnDeltaSize);

    return STATUS_SUCCESS;
}
#undef IsDeltaNegative

/* Find Attribute Functions */
#define NTFS_ATTRIBUTE_ALIGNMENT 8
#define GetNamePointer(x) (reinterpret_cast<char*>(x) + (x)->NameOffset)
NTSTATUS
FileRecord::GetAttribute(_In_     ATTRIBUTE_TYPE_CODE Type,
                         _In_opt_z_ PCWSTR Name,
                         _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute)
{
    *TargetAttribute = nullptr;

    if (!Header || !Data)
        return STATUS_FILE_CORRUPT_ERROR;

    ULONG DataPtr = Header->FirstAttributeOffset;
    if (DataPtr < FIELD_OFFSET(FILE_RECORD_SEGMENT_HEADER, UpdateSequenceArray.UpdateSequenceNumber) || (DataPtr & 7) != 0 ||
        DataPtr > Header->ActualSize || Header->ActualSize > Header->AllocatedSize ||
        Header->AllocatedSize != DiskVolume->GetFileRecordSize())
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    const SIZE_T NameLength = Name ? wcslen(Name) * sizeof(WCHAR) : 0;
    PATTRIBUTE_RECORD_HEADER TestAttr;
    ULONG MinDataOffset;
    for (;;)
    {
        ULONG Remaining = Header->ActualSize - DataPtr;
        if (Remaining < sizeof(TestAttr->TypeCode))
            return STATUS_FILE_CORRUPT_ERROR;

        TestAttr = reinterpret_cast<PATTRIBUTE_RECORD_HEADER>(&Data[DataPtr]);
        if (static_cast<ULONG>(reinterpret_cast<ULONG_PTR>(TestAttr)) == ATTRIBUTE_END_MARKER)
            return STATUS_NOT_FOUND;

        if (Remaining < FIELD_OFFSET(ATTRIBUTE_RECORD_HEADER, Form.Resident) || TestAttr->FormCode > 1)
            return STATUS_FILE_CORRUPT_ERROR;

        MinDataOffset = TestAttr->FormCode
            ? FIELD_OFFSET(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.TotalAllocated)
            : ATTR_RESIDENT_HEADER_SIZE;
        if (TestAttr->RecordLength < MinDataOffset
            || (TestAttr->RecordLength % NTFS_ATTRIBUTE_ALIGNMENT) != 0
            || TestAttr->RecordLength > Remaining)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        /* Attributes are sorted by type. Search $ATTRIBUTE_LIST here when supported. */
        if (TestAttr->TypeCode > static_cast<ULONG>(Type))
            return STATUS_NOT_FOUND;

        DataPtr += TestAttr->RecordLength;
        if (TestAttr->TypeCode != Type)
            continue;

        ULONG AttrNameLength = TestAttr->NameLength * sizeof(WCHAR);
        if (AttrNameLength)
        {
            ULONG NameOffset = TestAttr->NameOffset;
            if (NameOffset < MinDataOffset
                || NameOffset > TestAttr->RecordLength
                || AttrNameLength > TestAttr->RecordLength - NameOffset)
            {
                return STATUS_FILE_CORRUPT_ERROR;
            }
            MinDataOffset = NameOffset + AttrNameLength;
        }

        if (!Name
            || (AttrNameLength && AttrNameLength == NameLength
                && RtlCompareMemory(GetNamePointer(TestAttr), Name, NameLength) == NameLength))
        {
            break;
        }
    }

    /* *** Validation *** */
    if (TestAttr->FormCode)
    {
        const ULONG MappingPairsOffset = TestAttr->Form.Nonresident.MappingPairsOffset;
        if (MappingPairsOffset < MinDataOffset
            || MappingPairsOffset >= TestAttr->RecordLength
            || (TestAttr->Form.Nonresident.LowestVcn == 0
                && TestAttr->Form.Nonresident.ValidDataLength > TestAttr->Form.Nonresident.FileSize))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        /* Extent validation */
        const VCN LowestVcn = TestAttr->Form.Nonresident.LowestVcn;
        const VCN HighestVcn = TestAttr->Form.Nonresident.HighestVcn;
        const BOOLEAN EmptyExtentList = LowestVcn == 0 && HighestVcn == -1;
        if (LowestVcn < 0 || (HighestVcn < LowestVcn && !EmptyExtentList))
            return STATUS_FILE_CORRUPT_ERROR;

        ULONGLONG RemainingClusters = static_cast<ULONGLONG>(HighestVcn - LowestVcn) + 1;
        const UCHAR* Attribute = reinterpret_cast<const UCHAR*>(TestAttr);
        const UCHAR* MappingPairs = reinterpret_cast<const UCHAR*>(GetMappingPairs(TestAttr));
        const UCHAR* End = Attribute + TestAttr->RecordLength;
        const ULONGLONG VolumeClusters = DiskVolume->ClustersInVolume;
        LCN CurrentLcn = 0;
        while (MappingPairs < End)
        {
            const NTFS_MAPPING_PAIR* Pair = reinterpret_cast<const NTFS_MAPPING_PAIR*>(MappingPairs);
            const UCHAR LengthSize = Pair->VcnDeltaSize;
            const UCHAR OffsetSize = Pair->LcnDeltaSize;
            if (LengthSize == 0 && OffsetSize == 0)
                break;

            const UCHAR* Deltas = Pair->Deltas;
            if (LengthSize == 0 || LengthSize > sizeof(LONGLONG) || OffsetSize > sizeof(LCN) || End - Deltas < LengthSize + OffsetSize)
                return STATUS_FILE_CORRUPT_ERROR;

            LONGLONG ClusterCount;
            LCN LcnDelta;
            NTSTATUS Status = ReadMappingPair(Pair, &ClusterCount, &LcnDelta);
            if (!NT_SUCCESS(Status))
                return Status;
            if (ClusterCount <= 0 || static_cast<ULONGLONG>(ClusterCount) > RemainingClusters)
                return STATUS_FILE_CORRUPT_ERROR;
            MappingPairs = Deltas + LengthSize + OffsetSize;
            RemainingClusters -= static_cast<ULONGLONG>(ClusterCount);

            // A sparse run consumes VCNs and leaves the current LCN unchanged.
            if (OffsetSize == 0)
                continue;

            if (LcnDelta < -CurrentLcn || LcnDelta > MAXLONGLONG - CurrentLcn)
                return STATUS_FILE_CORRUPT_ERROR;

            CurrentLcn += LcnDelta;
            const ULONGLONG Lcn = static_cast<ULONGLONG>(CurrentLcn);
            if (Lcn >= VolumeClusters || static_cast<ULONGLONG>(ClusterCount) > VolumeClusters - Lcn)
                return STATUS_FILE_CORRUPT_ERROR;
        }

        if (MappingPairs == End || RemainingClusters != 0)
            return STATUS_FILE_CORRUPT_ERROR;
    }
    else
    {
        const ULONG DataOffset = TestAttr->Form.Resident.ValueOffset;
        if (DataOffset < MinDataOffset
            || DataOffset > TestAttr->RecordLength
            || TestAttr->Form.Resident.ValueLength > TestAttr->RecordLength - DataOffset)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
    }

    switch (Type)
    {
    case $STANDARD_INFORMATION:
    {
        /* The fields starting at OwnerId were added in NTFS 3.0. */
        if (TestAttr->FormCode
            || TestAttr->Form.Resident.ValueLength < FIELD_OFFSET(STANDARD_INFORMATION, OwnerId))
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case $FILE_NAME:
    {
        const ULONG FileNameOffset = FIELD_OFFSET(FILE_NAME, FileName);
        if (TestAttr->FormCode
            || TestAttr->Form.Resident.ValueLength < FileNameOffset)
            return STATUS_FILE_CORRUPT_ERROR;

        const FILE_NAME* FileName = reinterpret_cast<const FILE_NAME*>(GetResidentDataPointer(TestAttr));
        if (FileName->FileNameLength * sizeof(WCHAR) > TestAttr->Form.Resident.ValueLength - FileNameOffset)
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case $VOLUME_NAME:
    {
        if (TestAttr->FormCode
            || TestAttr->Form.Resident.ValueLength % sizeof(WCHAR) != 0)
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case $VOLUME_INFORMATION:
    {
        /* The trailing reserved field is optional. */
        if (TestAttr->FormCode
            || TestAttr->Form.Resident.ValueLength < FIELD_OFFSET(VOLUME_INFORMATION, Reserved2))
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case $INDEX_ROOT:
    {
        if (TestAttr->FormCode
            || TestAttr->Form.Resident.ValueLength < sizeof(INDEX_ROOT))
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case $INDEX_ALLOCATION:
    {
        if (!TestAttr->FormCode)
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    default:
        break;
    }

    *TargetAttribute = TestAttr;
    return STATUS_SUCCESS;
}
#undef NTFS_ATTRIBUTE_ALIGNMENT
#undef GetNamePointer

NTSTATUS
FileRecord::GetResidentAttributeData(_In_     ATTRIBUTE_TYPE_CODE Type,
                                     _In_opt_z_ PWSTR Name,
                                     _Outptr_ PUCHAR *Data)
{
    PATTRIBUTE_RECORD_HEADER Attr;
    *Data = nullptr;
    NTSTATUS Status = GetAttribute(Type, Name, &Attr);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Attr->FormCode)
        return STATUS_INVALID_PARAMETER;

    *Data = reinterpret_cast<PUCHAR>(GetResidentDataPointer(Attr));
    return STATUS_SUCCESS;
}


NTSTATUS
FileRecord::ReadNextMappingPair(
    _Inout_ PNTFS_MAPPING_PAIR* MappingPair,
    _Inout_ PLONGLONG CurrentLcn,
    _Out_ PLONGLONG ClusterCount)
{
    PNTFS_MAPPING_PAIR Pair = *MappingPair;
    const UCHAR LengthSize = Pair->VcnDeltaSize;
    const UCHAR OffsetSize = Pair->LcnDeltaSize;
    LONGLONG Cluster;
    LCN LcnDelta;
    NTSTATUS Status = ReadMappingPair(Pair, &Cluster, &LcnDelta);
    if (!NT_SUCCESS(Status))
        return Status;

    *ClusterCount = Cluster;
    *CurrentLcn += LcnDelta;
    *MappingPair = reinterpret_cast<PNTFS_MAPPING_PAIR>(Pair->Deltas + LengthSize + OffsetSize);
    return STATUS_SUCCESS;
}
