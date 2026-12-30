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
FileRecord::ReadAttributeData(
    _In_     ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_  PLONGLONG Length,
    _In_     LONGLONG Offset)
{
    PATTRIBUTE_RECORD_HEADER Attr;
    NTSTATUS Status = GetAttribute(Type, Name, &Attr);
    if (!NT_SUCCESS(Status))
        return Status;
    return ReadAttributeData(Attr, Buffer, Length, Offset);
}

NTSTATUS
FileRecord::ReadAttributeData(
    _In_    PATTRIBUTE_RECORD_HEADER Attr,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PLONGLONG Length,
    _In_    LONGLONG Offset)
{
    const LONGLONG DataLength = GetAttributeDataSize(Attr);
    ASSERT(Buffer);
    ASSERT(Attr);

    if (*Length < 0 || Offset < 0)
        return STATUS_INVALID_PARAMETER;
    if (DataLength < 0)
        return STATUS_FILE_CORRUPT_ERROR;
    if (Offset >= DataLength)
        return STATUS_END_OF_FILE;
    if (*Length == 0)
        return STATUS_SUCCESS;
    if (Attr->Flags & ATTRIBUTE_FLAG_COMPRESSION_MASK)
        return STATUS_NOT_IMPLEMENTED;

    if (!(Attr->FormCode))
    {
        const LONGLONG Chunk = min(*Length, DataLength - Offset);
        RtlCopyMemory(Buffer,
                      GetResidentDataPointer(Attr) + Offset,
                      static_cast<SIZE_T>(Chunk));
        *Length -= Chunk;
        return STATUS_SUCCESS;
    }

    PNTFS_MAPPING_PAIR MappingPair = GetMappingPairs(Attr);
    const LONGLONG ClusterSize = BytesPerCluster(DiskVolume);
    LONGLONG BytesToRead = min(*Length, DataLength - Offset);
    LONGLONG ExtentOffset = Offset;
    LCN CurrentLcn = 0;
    PUCHAR Destination = static_cast<PUCHAR>(Buffer);
    while (BytesToRead != 0)
    {
        LONGLONG ClusterCount;
        const BOOLEAN IsSparseExtent = MappingPair->LcnDeltaSize == 0;
        NTSTATUS Status = ReadNextMappingPair(&MappingPair, &CurrentLcn, &ClusterCount);
        if (Status == STATUS_NO_MORE_ENTRIES)
            return STATUS_FILE_CORRUPT_ERROR;
        if (!NT_SUCCESS(Status))
            return Status;

        const LONGLONG ExtentSize = ClusterCount * ClusterSize;
        if (ExtentOffset >= ExtentSize)
        {
            ExtentOffset -= ExtentSize;
            continue;
        }

        const LONGLONG ChunkSize = min(BytesToRead, ExtentSize - ExtentOffset);
        if (IsSparseExtent)
        {
            RtlZeroMemory(Destination, static_cast<SIZE_T>(ChunkSize));
        }
        else
        {
            const LONGLONG DiskOffset = CurrentLcn * ClusterSize + ExtentOffset;
            Status = DiskVolume->ReadVolume(DiskOffset, ChunkSize, Destination);
            if (!NT_SUCCESS(Status))
                return Status;
        }

        Destination += ChunkSize;
        *Length -= ChunkSize;
        BytesToRead -= ChunkSize;
        ExtentOffset = 0;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::SetAttributeDataSize(
    _Inout_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
    _In_ LONGLONG NewDataSize)
{
    /* TODO: Determine if the attribute needs to be made non-resident.
     *
     * Note: MS NTFS doesn't bother shrinking back down to resident once an
     * attribute is made non-resident. I want to try it though.
     */
    if (NewDataSize < 0)
        return STATUS_INVALID_PARAMETER;
    if (TargetAttribute->FormCode || NewDataSize > MAXULONG)
        return STATUS_NOT_IMPLEMENTED;

    const ULONG DataOffset = TargetAttribute->Form.Resident.ValueOffset;
    const ULONG OldAttributeSize = TargetAttribute->RecordLength;
    const ULONG OldDataSize = TargetAttribute->Form.Resident.ValueLength;
    const LONGLONG NewAttributeSize = ROUND_UP(DataOffset + NewDataSize, 8);
    const ULONG RemainingAttributeSize = Header->ActualSize - OldAttributeSize;
    const ULONG AvailableSize = Header->AllocatedSize - RemainingAttributeSize;
    if (NewDataSize == OldDataSize)
        return STATUS_SUCCESS;
    if (NewAttributeSize > AvailableSize)
        return STATUS_NOT_IMPLEMENTED;
        // TODO: Promote to nonresident or move to $ATTRIBUTE_LIST.

    PUCHAR AttributeStart = reinterpret_cast<PUCHAR>(TargetAttribute);
    if (NewAttributeSize != OldAttributeSize)
    {
        // Move the memory from after the old attribute to after the new attribute.
        PUCHAR OldAttributeEnd = AttributeStart + OldAttributeSize;
        RtlMoveMemory(AttributeStart + NewAttributeSize,
                      OldAttributeEnd,
                      Data + Header->ActualSize - OldAttributeEnd);
    }

    /* Zero out new bytes on an attribute grow. Windows doesn't zero out old
     * bytes on an attribute shrink, and neither do we.
     */
    if (NewDataSize > OldDataSize)
        RtlZeroMemory(AttributeStart + DataOffset + OldDataSize,
                      static_cast<SIZE_T>(NewDataSize - OldDataSize));

    TargetAttribute->RecordLength = NewAttributeSize;
    TargetAttribute->Form.Resident.ValueLength = static_cast<ULONG>(NewDataSize);
    Header->ActualSize = TargetAttribute->RecordLength + RemainingAttributeSize;
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::WriteAttributeData(
    _In_ ATTRIBUTE_TYPE_CODE AttrType,
    _In_opt_z_ PWSTR StreamName,
    _In_reads_bytes_(*Length) const VOID* Buffer,
    _Inout_ PLONGLONG Length,
    _Inout_ PLONGLONG Offset)
{
    if (*Length == 0)
        return STATUS_SUCCESS;

    PATTRIBUTE_RECORD_HEADER TargetAttribute;
    NTSTATUS Status = GetAttribute(AttrType, StreamName, &TargetAttribute);
    if (!NT_SUCCESS(Status))
        return Status;
    return WriteAttributeData(TargetAttribute, Buffer, Length, Offset);
}

NTSTATUS
FileRecord::WriteAttributeData(
    _Inout_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
    _In_reads_bytes_(*Length) const VOID* Buffer,
    _Inout_ PLONGLONG Length,
    _Inout_ PLONGLONG Offset)
{
    if (*Length == 0)
        return STATUS_SUCCESS;

    // An offset of -1 appends to the end of the stream.
    if (*Offset == -1)
        *Offset = GetAttributeDataSize(TargetAttribute);

    NTSTATUS Status;
    if (TargetAttribute->FormCode)
        Status = UpdateNonResidentData(TargetAttribute, Buffer, Length, *Offset);
    else
        Status = UpdateResidentData(TargetAttribute, Buffer, Length, *Offset);
    return Status;
}

NTSTATUS
FileRecord::UpdateResidentData(
    _Inout_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
    _In_reads_bytes_(*Length) const VOID* Buffer,
    _Inout_ PLONGLONG Length,
    _In_ LONGLONG Offset)
{
    if (TargetAttribute->FormCode || *Length < 0 || Offset < 0)
        return STATUS_INVALID_PARAMETER;

    if (*Length > MAXLONGLONG - Offset)
        return STATUS_BUFFER_TOO_SMALL;
    const LONGLONG WriteEnd = Offset + *Length;
    if (WriteEnd > TargetAttribute->Form.Resident.ValueLength)
    {
        NTSTATUS Status = SetAttributeDataSize(TargetAttribute, WriteEnd);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    RtlCopyMemory(GetResidentDataPointer(TargetAttribute) + static_cast<ULONG>(Offset),
                  Buffer,
                  static_cast<SIZE_T>(*Length));
    *Length = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::UpdateNonResidentData(
    _In_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
    _In_reads_bytes_(*Length) const VOID* Buffer,
    _Inout_ PLONGLONG Length,
    _In_ LONGLONG Offset)
{
    if (!TargetAttribute->FormCode || *Length < 0 || Offset < 0)
        return STATUS_INVALID_PARAMETER;
    if (*Length == 0)
        return STATUS_SUCCESS;

    if ((TargetAttribute->Flags & (ATTRIBUTE_FLAG_COMPRESSION_MASK | ATTRIBUTE_FLAG_ENCRYPTED | ATTRIBUTE_FLAG_SPARSE)) ||
        TargetAttribute->Form.Nonresident.LowestVcn != 0)
        return STATUS_NOT_IMPLEMENTED;

    // Overwrite initialized data without changing the stream's size or allocation.
    const LONGLONG AllocatedSize = TargetAttribute->Form.Nonresident.AllocatedLength;
    const LONGLONG DataSize = TargetAttribute->Form.Nonresident.FileSize;
    const LONGLONG WritableSize = min(min(AllocatedSize, DataSize), TargetAttribute->Form.Nonresident.ValidDataLength);
    if (Offset > WritableSize
        || *Length > WritableSize - Offset)
        return STATUS_NOT_IMPLEMENTED;

    PNTFS_MAPPING_PAIR MappingPair = GetMappingPairs(TargetAttribute);
    const LONGLONG ClusterSize = BytesPerCluster(DiskVolume);
    if (TargetAttribute->Form.Nonresident.HighestVcn != AllocatedSize / ClusterSize - 1)
    {
        // TODO: Look into other attributes for more of the stream's entire allocation.
        return STATUS_NOT_IMPLEMENTED;
    }

    LCN CurrentLcn = 0;
    const UCHAR* Source = static_cast<const UCHAR*>(Buffer);
    while (*Length != 0)
    {
        LONGLONG ClusterCount;
        const BOOLEAN IsSparseExtent = MappingPair->LcnDeltaSize == 0;
        NTSTATUS Status = ReadNextMappingPair(&MappingPair, &CurrentLcn, &ClusterCount);
        if (Status == STATUS_NO_MORE_ENTRIES)
            return STATUS_FILE_CORRUPT_ERROR;
        if (!NT_SUCCESS(Status))
            return Status;

        const LONGLONG ExtentSize = ClusterCount * ClusterSize;
        if (Offset >= ExtentSize)
        {
            Offset -= ExtentSize;
            continue;
        }

        if (IsSparseExtent)
            return STATUS_NOT_IMPLEMENTED;
        const LONGLONG BytesToWrite = min(*Length, ExtentSize - Offset);
        const LONGLONG DiskOffset = CurrentLcn * ClusterSize + Offset;
        Status = DiskVolume->WriteVolume(DiskOffset, BytesToWrite, Source);
        if (!NT_SUCCESS(Status))
            return Status;

        Source += BytesToWrite;
        *Length -= BytesToWrite;
        Offset = 0;
    }
    return STATUS_SUCCESS;
}
