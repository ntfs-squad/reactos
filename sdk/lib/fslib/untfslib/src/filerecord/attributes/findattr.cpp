/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"


/* Find Attribute Functions */
NTSTATUS
FileRecord::GetAttribute(_In_     ATTRIBUTE_TYPE_CODE Type,
                         _In_opt_z_ PCWSTR Name,
                         _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute)
{
#define NTFS_ATTRIBUTE_ALIGNMENT 8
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
#undef NTFS_ATTRIBUTE_ALIGNMENT
}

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
FileRecord::GetNonresidentExtents(
    _In_ PATTRIBUTE_RECORD_HEADER DataAttr,
    _Outptr_result_maybenull_ PNTFS_EXTENT* ExtentList)
{
    // TODO: ADD VALIDATION
    /* Algorithm:
     * 1. Read Data run. (Stored in $DATA attribute)
     * 2. Parse it.
     *   - First byte describes the length of the offset and length`.
     *   - Next section is the length (in clusters).
     *   - Next section is the offset^ (in clusters).
     *   - Next byte is the next data run (if it's fragmented).
     *   - List of data runs is terminated with 0x00.
     * 3. Return head of linked list.
     *
     * `: First nibble is the length. Second nibble is the offset.
     *
     * ^: From 0 for the first, from the previous offset for the rest.
     *    Can be negative.
     */

    PUCHAR MappingPairs;
    PNTFS_EXTENT Head, CurrentExtent;
    UCHAR LengthSize, OffsetSize;
    ULONGLONG CurrentLcn = 0;
    ULONGLONG AllocatedSize = DataAttr->Form.Nonresident.AllocatedLength;
    ULONGLONG ReadSize = 0;

    if (!DataAttr || !DataAttr->FormCode)
        return STATUS_INVALID_PARAMETER;

    // Get pointer to mapping pairs.
    MappingPairs = reinterpret_cast<PUCHAR>(DataAttr) + DataAttr->Form.Nonresident.MappingPairsOffset;

    // Populate Head.
    Head = new(NtfsPagedPool, TAG_DATA_RUN) NTFS_EXTENT();
    Head->NextExtent = NULL;

    // Length size is LSB, Offset size is MSB.
    LengthSize = *MappingPairs & 0xF;
    OffsetSize = *MappingPairs >> 4;

    // Copy length and LCN into linked list head.
    RtlCopyMemory(&Head->ClusterCount,
                  MappingPairs + 1,
                  LengthSize);

    RtlCopyMemory(&Head->LogicalClusterNumber,
                  MappingPairs + 1 + LengthSize,
                  OffsetSize);

    // Populate children data runs for head, if available.
    CurrentExtent = Head;
    CurrentLcn = CurrentExtent->LogicalClusterNumber;
    ReadSize += (Head->ClusterCount) * DiskVolume->SectorsPerCluster * DiskVolume->BytesPerSector;
    MappingPairs += 1 + LengthSize + OffsetSize;

    while (*MappingPairs != '\0')
    {
        // Initialize next item in linked list.
        CurrentExtent->NextExtent = new(NtfsPagedPool, TAG_DATA_RUN) NTFS_EXTENT();
        CurrentExtent = CurrentExtent->NextExtent;

        // Get length and offset sizes for current data run.
        LengthSize = *MappingPairs & 0xF;
        OffsetSize = *MappingPairs >> 4;

        // We don't yet handle offset sizes larger than 8 bytes.
        ASSERT(OffsetSize <= sizeof(LONGLONG));
        ASSERT(OffsetSize != 0);

        // Copy length and LCN into child data run.
        RtlCopyMemory(&CurrentExtent->ClusterCount,
                      MappingPairs + 1,
                      LengthSize);

        ReadSize += (CurrentExtent->ClusterCount) * DiskVolume->SectorsPerCluster * DiskVolume->BytesPerSector;

        // The signed LCN delta is relative to the current LCN.
        LONGLONG LcnDelta = 0;
        RtlCopyMemory(&LcnDelta,
                      MappingPairs + 1 + LengthSize,
                      OffsetSize);

        // Sign extend the LCN offset if needed.
        LcnDelta = LONGLONG_SIGN_EXTEND(LcnDelta, OffsetSize);

        // Assign LCN for this data run
        CurrentExtent->LogicalClusterNumber = CurrentLcn + LcnDelta;

        // Move data run pointer to next item.
        MappingPairs += OffsetSize + LengthSize + 1;

        // Advance the accumulated LCN.
        CurrentLcn = CurrentExtent->LogicalClusterNumber;
    }

    ASSERT(ReadSize == AllocatedSize);

    // The caller is responsible for freeing the linked list.
    *ExtentList = Head;
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::GetNonresidentExtents(
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_result_maybenull_ PNTFS_EXTENT* ExtentList)
{
    PATTRIBUTE_RECORD_HEADER Attr;
    NTSTATUS Status = GetAttribute(Type, Name, &Attr);
    if (!NT_SUCCESS(Status))
        return Status;
    return GetNonresidentExtents(Attr, ExtentList);
}
