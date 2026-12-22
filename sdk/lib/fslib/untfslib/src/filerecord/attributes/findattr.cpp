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
FileRecord::GetAttribute(_In_     AttributeType Type,
                         _In_opt_z_ PCWSTR Name,
                         _Outptr_ PAttribute* TargetAttribute)
{
#define NTFS_ATTRIBUTE_ALIGNMENT 8
    *TargetAttribute = nullptr;

    if (!Header || !Data)
        return STATUS_FILE_CORRUPT_ERROR;

    ULONG DataPtr = Header->AttributeOffset;
    if (DataPtr < sizeof(FileRecordHeader) || (DataPtr & 7) != 0 ||
        DataPtr > Header->ActualSize || Header->ActualSize > Header->AllocatedSize ||
        Header->AllocatedSize != DiskVolume->GetFileRecordSize())
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    const SIZE_T NameLength = Name ? wcslen(Name) * sizeof(WCHAR) : 0;
    PAttribute TestAttr;
    ULONG MinDataOffset;
    for (;;)
    {
        ULONG Remaining = Header->ActualSize - DataPtr;
        if (Remaining < sizeof(TestAttr->AttributeType))
            return STATUS_FILE_CORRUPT_ERROR;

        TestAttr = reinterpret_cast<PAttribute>(&Data[DataPtr]);
        if (TestAttr->AttributeType == TypeAttributeEndMarker)
            return STATUS_NOT_FOUND;

        if (Remaining < FIELD_OFFSET(Attribute, Resident) || TestAttr->IsNonResident > 1)
            return STATUS_FILE_CORRUPT_ERROR;

        MinDataOffset = TestAttr->IsNonResident ? ATTR_NONRESIDENT_HEADER_SIZE : ATTR_RESIDENT_HEADER_SIZE;
        if (TestAttr->Length < MinDataOffset
            || (TestAttr->Length % NTFS_ATTRIBUTE_ALIGNMENT) != 0
            || TestAttr->Length > Remaining)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        /* Attributes are sorted by type. Search $ATTRIBUTE_LIST here when supported. */
        if (TestAttr->AttributeType > (ULONG)Type)
            return STATUS_NOT_FOUND;

        DataPtr += TestAttr->Length;
        if (TestAttr->AttributeType != Type)
            continue;

        ULONG AttrNameLength = TestAttr->NameLength * sizeof(WCHAR);
        if (AttrNameLength)
        {
            ULONG NameOffset = TestAttr->NameOffset;
            if (NameOffset < MinDataOffset
                || NameOffset > TestAttr->Length
                || AttrNameLength > TestAttr->Length - NameOffset)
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
    if (TestAttr->IsNonResident)
    {
        const ULONG RunsOffset = TestAttr->NonResident.DataRunsOffset;
        if (RunsOffset < MinDataOffset
            || RunsOffset >= TestAttr->Length
            || (TestAttr->NonResident.FirstVCN == 0
                && TestAttr->NonResident.InitalizedDataSize > TestAttr->NonResident.DataSize))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
    }
    else
    {
        const ULONG DataOffset = TestAttr->Resident.DataOffset;
        if (DataOffset < MinDataOffset
            || DataOffset > TestAttr->Length
            || TestAttr->Resident.DataLength > TestAttr->Length - DataOffset)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
    }

    switch (Type)
    {
    case TypeStandardInformation:
    {
        /* The fields starting at OwnerId were added in NTFS 3.0. */
        if (TestAttr->IsNonResident
            || TestAttr->Resident.DataLength < FIELD_OFFSET(StandardInformationEx, OwnerId))
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case TypeFileName:
    {
        const ULONG FileNameOffset = FIELD_OFFSET(FileNameEx, Name);
        if (TestAttr->IsNonResident
            || TestAttr->Resident.DataLength < FileNameOffset)
            return STATUS_FILE_CORRUPT_ERROR;

        const FileNameEx* FileName = reinterpret_cast<const FileNameEx*>(GetResidentDataPointer(TestAttr));
        if (FileName->NameLength * sizeof(WCHAR) > TestAttr->Resident.DataLength - FileNameOffset)
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case TypeVolumeName:
    {
        if (TestAttr->IsNonResident
            || TestAttr->Resident.DataLength % sizeof(WCHAR) != 0)
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case TypeVolumeInformation:
    {
        /* The trailing reserved field is optional. */
        if (TestAttr->IsNonResident
            || TestAttr->Resident.DataLength < FIELD_OFFSET(VolumeInformationEx, Reserved2))
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case TypeIndexRoot:
    {
        if (TestAttr->IsNonResident
            || TestAttr->Resident.DataLength < sizeof(IndexRootEx))
            return STATUS_FILE_CORRUPT_ERROR;
        break;
    }
    case TypeIndexAllocation:
    {
        if (!TestAttr->IsNonResident)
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
FileRecord::GetResidentAttributeData(_In_     AttributeType Type,
                                     _In_opt_z_ PWSTR Name,
                                     _Outptr_ PUCHAR *Data)
{
    PAttribute Attr;
    *Data = nullptr;
    NTSTATUS Status = GetAttribute(Type, Name, &Attr);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Attr->IsNonResident)
        return STATUS_INVALID_PARAMETER;

    *Data = reinterpret_cast<PUCHAR>(GetResidentDataPointer(Attr));
    return STATUS_SUCCESS;
}


NTSTATUS
FileRecord::FindNonResidentData(
    _In_ PAttribute DataAttr,
    _Outptr_result_maybenull_ PDataRun* DataRuns)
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

    PUCHAR DataRunPtr;
    PDataRun Head, Temp;
    UINT8 LengthSize, OffsetSize;
    ULONGLONG PreviousLCN = 0;
    LONGLONG TestOffset = 0;
    ULONGLONG AllocatedSize = DataAttr->NonResident.AllocatedSize;
    ULONGLONG ReadSize = 0;

    if (!DataAttr || !DataAttr->IsNonResident)
        return STATUS_INVALID_PARAMETER;

    // Get pointer to data run.
    DataRunPtr = (PUCHAR)DataAttr + DataAttr->NonResident.DataRunsOffset;

    // Populate Head.
    Head = new(NtfsPagedPool, TAG_DATA_RUN) DataRun();
    Head->NextRun = NULL;

    // Length size is LSB, Offset size is MSB.
    LengthSize = *DataRunPtr & 0xF;
    OffsetSize = *DataRunPtr >> 4;

    // Copy length and LCN into linked list head.
    RtlCopyMemory(&Head->Length,
                  DataRunPtr + 1,
                  LengthSize);

    RtlCopyMemory(&Head->LCN,
                  DataRunPtr + 1 + LengthSize,
                  OffsetSize);

    // Populate children data runs for head, if available.
    Temp = Head;
    PreviousLCN = Temp->LCN;
    ReadSize += (Head->Length) * DiskVolume->SectorsPerCluster * DiskVolume->BytesPerSector;
    DataRunPtr += 1 + LengthSize + OffsetSize;

    while (*DataRunPtr != '\0')
    {
        // Initialize next item in linked list.
        Temp->NextRun = new(NtfsPagedPool, TAG_DATA_RUN) DataRun();
        Temp = Temp->NextRun;

        // Get length and offset sizes for current data run.
        LengthSize = *DataRunPtr & 0xF;
        OffsetSize = *DataRunPtr >> 4;

        // We don't yet handle offset sizes larger than 8 bytes.
        ASSERT(OffsetSize <= sizeof(LONGLONG));
        ASSERT(OffsetSize != 0);

        // Copy length and LCN into child data run.
        RtlCopyMemory(&Temp->Length,
                      DataRunPtr + 1,
                      LengthSize);

        ReadSize += (Temp->Length) * DiskVolume->SectorsPerCluster * DiskVolume->BytesPerSector;

        /* Note: Child LCN's are relative to previous offset. They can be negative.
         * So the real LCN = Previous LCN + Current LCN.
         */
        TestOffset = 0;
        RtlCopyMemory(&TestOffset,
                      DataRunPtr + 1 + LengthSize,
                      OffsetSize);

        // Sign extend the LCN offset if needed.
        TestOffset = LONGLONG_SIGN_EXTEND(TestOffset, OffsetSize);

        // Assign LCN for this data run
        Temp->LCN = PreviousLCN + TestOffset;

        // Move data run pointer to next item.
        DataRunPtr += OffsetSize + LengthSize + 1;

        // Update Previous Offset
        PreviousLCN = Temp->LCN;
    }

    ASSERT(ReadSize == AllocatedSize);

    // The caller is responsible for freeing the linked list.
    *DataRuns = Head;
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::FindNonResidentData(
    _In_ AttributeType Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_result_maybenull_ PDataRun* DataRuns)
{
    PAttribute Attr;
    NTSTATUS Status = GetAttribute(Type, Name, &Attr);
    if (!NT_SUCCESS(Status))
        return Status;
    return FindNonResidentData(Attr, DataRuns);
}
