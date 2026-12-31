/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

NTSTATUS
Volume::GetAttributeTypeFromName(
    _Inout_z_ PWSTR AttributeTypeName,
    _Out_ ATTRIBUTE_TYPE_CODE* Type)
{
    NTSTATUS Status;
    PFileRecord AttrDefFile;
    PATTRIBUTE_RECORD_HEADER DataAttr;
    PAttrDefEntry TableEntry;
    LONGLONG AttrDefDataSize;
    ULONG MaxIndex, NameCompareLength;
    PUCHAR Buffer = nullptr;

    // NOTE: Lookup is case-insensitive.

    // Get file record for $AttrDef and $DATA attribute.
    Status = GetAttributeFromFileRecordNumber($DATA,
                                              NULL,
                                              $AttrDef,
                                              &AttrDefFile,
                                              &DataAttr);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = UpcaseWideString(AttributeTypeName, wcslen(AttributeTypeName));
    if (!NT_SUCCESS(Status))
        goto Done;

    AttrDefDataSize = DataAttr->Form.Nonresident.FileSize;
    Buffer = new(NtfsNonPagedPool) UCHAR[DataAttr->Form.Nonresident.FileSize];
    if (!Buffer)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    AttrDefFile->ReadAttributeData(DataAttr,
                                   Buffer,
                                   &AttrDefDataSize,
                                   0);
    AttrDefDataSize = DataAttr->Form.Nonresident.FileSize - AttrDefDataSize;
    MaxIndex = AttrDefDataSize / sizeof(AttrDefEntry);
    TableEntry = reinterpret_cast<PAttrDefEntry>(Buffer);
    NameCompareLength = wcslen(AttributeTypeName) * sizeof(WCHAR);

    for (ULONG i = 0; i < MaxIndex; i++)
    {
        if ((wcslen(TableEntry->Label) * sizeof(WCHAR)) == NameCompareLength &&
            RtlCompareMemory(TableEntry->Label,
                             AttributeTypeName,
                             NameCompareLength) == NameCompareLength)
        {
            // We found the attribute name!
            *Type = ATTRIBUTE_TYPE_CODE(TableEntry->AttributeType);
            Status = STATUS_SUCCESS;
            goto Done;
        }

        // Move onto the next element
        TableEntry++;
    }

    Status = STATUS_NOT_FOUND;

Done:
    delete AttrDefFile;
    delete[] Buffer;
    return Status;
}

NTSTATUS
Volume::GetFreeClusters(
    _Out_ PULONGLONG FreeClusters)
{
    LONGLONG BytesToRead;
    PFileRecord BitmapFile = nullptr;
    PATTRIBUTE_RECORD_HEADER BitmapData = nullptr;
    PUCHAR BitmapBuffer = nullptr;
    const UCHAR Zeros[16] = { 4, 3, 3, 2, 3, 2, 2, 1, 3, 2, 2, 1, 2, 1, 1, 0 };
#define GetZerosFromNibble(x) Zeros[static_cast<UCHAR>(x)]
#define GetZerosFromByte(x) GetZerosFromNibble(x & 0xF) + GetZerosFromNibble(x >> 4)
#define IsBitSet(Byte, Bit) !!((Byte >> Bit) & 1)

    // Note: $Bitmap is *always* non-resident on Windows.

    // Get file record for $Bitmap and $DATA attribute.
    NTSTATUS Status = GetAttributeFromFileRecordNumber($DATA,
                                                       NULL,
                                                       $Bitmap,
                                                       &BitmapFile,
                                                       &BitmapData);
    if (!NT_SUCCESS(Status))
        return Status;

    // Get the size of $Bitmap
    const LONGLONG BitmapSize = GetAttributeDataSize(BitmapData);
    if (!BitmapSize)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    // Initialize bitmap buffer
    BitmapBuffer = new(NtfsNonPagedPool) UCHAR[BitmapSize];
    if (!BitmapBuffer)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    // Copy attribute data into this buffer.
    BytesToRead = BitmapSize;
    Status = BitmapFile->ReadAttributeData(BitmapData, BitmapBuffer, &BytesToRead);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (BytesToRead)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    *FreeClusters = 0;
    for (LONGLONG i = 0; i < BitmapSize; i++)
        *FreeClusters += GetZerosFromByte(BitmapBuffer[i]);

Done:
    delete[] BitmapBuffer;
    delete BitmapFile;
    return Status;

#undef IsBitSet
#undef GetZerosFromByte
#undef GetZerosFromNibble
}

#define NUMBER_OF_UPCASE_ENTRIES 0x10000
NTSTATUS
Volume::LoadUpcaseTable()
{
    NTSTATUS Status;
    PFileRecord UpCaseFile;
    PATTRIBUTE_RECORD_HEADER DataAttribute;
    PWCHAR Table = NULL;
    LONGLONG BytesToCopy = NUMBER_OF_UPCASE_ENTRIES * sizeof(WCHAR);

    Status = GetAttributeFromFileRecordNumber($DATA,
                                              NULL,
                                              $UpCase,
                                              &UpCaseFile,
                                              &DataAttribute);
    if (!NT_SUCCESS(Status))
        return Status;

    // Verify $UpCase size.
    if (GetAttributeDataSize(DataAttribute) != BytesToCopy)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    // Allocate buffer for a copy of $UpCase in memory.
    Table = new(NtfsPagedPool) WCHAR[NUMBER_OF_UPCASE_ENTRIES];
    if (!Table)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    // Copy data from $UpCase into upcase table buffer.
    Status = UpCaseFile->ReadAttributeData(DataAttribute, Table, &BytesToCopy);
    if (BytesToCopy != 0 && NT_SUCCESS(Status))
        Status = STATUS_FILE_CORRUPT_ERROR;

Done:
    delete UpCaseFile;
    if (NT_SUCCESS(Status))
        UpcaseTable = Table;
    else
        delete[] Table;
    return Status;
}
#undef NUMBER_OF_UPCASE_ENTRIES

NTSTATUS
Volume::UpcaseWideString(
    _Inout_updates_(CharacterCount) PWSTR WideString,
    _In_ ULONG CharacterCount)
{
    if (!NT_SUCCESS(UpcaseStatus))
        return UpcaseStatus;

    for (ULONG Index = 0; Index < CharacterCount; ++Index)
        WideString[Index] = UpcaseTable[WideString[Index]];

    return STATUS_SUCCESS;
}

NTSTATUS
Volume::UpcaseUnicodeString(
    _Inout_ PUNICODE_STRING String)
{
    return UpcaseWideString(String->Buffer, String->Length / sizeof(WCHAR));
}

NTSTATUS
Volume::GetVolumeLabel(
    _Out_writes_bytes_(*Length) PWSTR VolumeLabel,
    _Inout_ PUSHORT Length)
{
    NTSTATUS Status;
    PFileRecord VolumeFile;
    PATTRIBUTE_RECORD_HEADER VolumeNameAttr;

    // Retrieve the $Volume file record and $VOLUME_NAME attribute
    Status = GetAttributeFromFileRecordNumber($VOLUME_NAME,
                                              NULL,
                                              $Volume,
                                              &VolumeFile,
                                              &VolumeNameAttr);
    if (!NT_SUCCESS(Status))
        return Status;

    const LONGLONG LabelLength = GetAttributeDataSize(VolumeNameAttr);
    LONGLONG BytesToRead = LabelLength;
    if (LabelLength > *Length)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
        goto Done;
    }

    // Get the data from the attribute
    Status = VolumeFile->ReadAttributeData(VolumeNameAttr,
                                           VolumeLabel,
                                           &BytesToRead);
    if (!NT_SUCCESS(Status) || BytesToRead != 0)
        goto Done;

    *Length = LabelLength;

Done:
    delete VolumeFile;
    return Status;
}

NTSTATUS
Volume::SetVolumeLabel(
    _In_reads_bytes_(Length) PWSTR VolumeLabel,
    _In_ ULONG Length)
{
    if (Length && !VolumeLabel)
        return STATUS_INVALID_PARAMETER;
    if (Length % sizeof(WCHAR))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Length > 32 * sizeof(WCHAR))
        return STATUS_NAME_TOO_LONG;

    NTSTATUS Status;
    PFileRecord VolumeFile;
    PATTRIBUTE_RECORD_HEADER VolumeNameAttr;
    Status = GetAttributeFromFileRecordNumber($VOLUME_NAME,
                                              NULL,
                                              $Volume,
                                              &VolumeFile,
                                              &VolumeNameAttr);
    if (!NT_SUCCESS(Status))
        return Status;

    LONGLONG BytesToWrite = Length;
    LONGLONG Offset = 0;
    Status = VolumeFile->SetAttributeDataSize(VolumeNameAttr, Length);
    if (!NT_SUCCESS(Status))
        goto Done;

    Status = VolumeFile->WriteAttributeData(VolumeNameAttr, VolumeLabel, &BytesToWrite, &Offset);
    if (!NT_SUCCESS(Status))
        goto Done;

    if (BytesToWrite == 0)
        Status = WriteFileRecord(VolumeFile);
    else
        Status = STATUS_DEVICE_DATA_ERROR;

Done:
    delete VolumeFile;
    return Status;
}

NTSTATUS
Volume::IsDirty(
    _Out_ PBOOLEAN Dirty)
{
    NTSTATUS Status;
    PFileRecord VolumeFile;
    PATTRIBUTE_RECORD_HEADER VolumeInformationAttribute;

    Status = GetAttributeFromFileRecordNumber($VOLUME_INFORMATION,
                                              NULL,
                                              $Volume,
                                              &VolumeFile,
                                              &VolumeInformationAttribute);
    if (!NT_SUCCESS(Status))
        return Status;

    PVOLUME_INFORMATION VolumeInformation = reinterpret_cast<PVOLUME_INFORMATION>(GetResidentDataPointer(VolumeInformationAttribute));
    *Dirty = (VolumeInformation->Flags & VOLUME_INFORMATION_DIRTY) != 0;
    delete VolumeFile;
    return Status;
}

NTSTATUS
Volume::SetDirty(
    _In_ BOOLEAN Dirty)
{
    PFileRecord VolumeFile;
    PATTRIBUTE_RECORD_HEADER Attribute;
    NTSTATUS Status = GetAttributeFromFileRecordNumber($VOLUME_INFORMATION,
                                                       NULL,
                                                       $Volume,
                                                       &VolumeFile,
                                                       &Attribute);
    if (!NT_SUCCESS(Status))
        return Status;

    PVOLUME_INFORMATION Information = reinterpret_cast<PVOLUME_INFORMATION>(GetResidentDataPointer(Attribute));
    if ((Information->Flags & VOLUME_INFORMATION_DIRTY) != (Dirty ? VOLUME_INFORMATION_DIRTY : 0))
    {
        Information->Flags ^= VOLUME_INFORMATION_DIRTY;
        Status = WriteFileRecord(VolumeFile);
    }

    delete VolumeFile;
    return Status;
}
