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
