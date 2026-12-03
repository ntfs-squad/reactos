/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfslib_new_internal.h"

NTSTATUS
Volume::GetAttributeTypeFromName(_In_  PWSTR AttributeTypeName,
                                 _Out_ AttributeType* Type)
{
    NTSTATUS Status;
    PFileRecord AttrDefFile;
    PAttribute DataAttr;
    PAttrDefEntry TableEntry;
    ULONGLONG AttrDefDataSize;
    ULONG MaxIndex, NameCompareLength;
    PUCHAR Buffer = nullptr;

    // NOTE: Lookup is case-insensitive.

    // Get file record for $AttrDef and $DATA attribute.
    Status = MFT->GetFileAttributeFromFileRecordNumber(TypeData,
                                                       NULL,
                                                       _AttrDef,
                                                       &AttrDefFile,
                                                       &DataAttr);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = UpcaseWideString(AttributeTypeName, wcslen(AttributeTypeName));
    if (!NT_SUCCESS(Status))
        goto Done;

    AttrDefDataSize = DataAttr->NonResident.DataSize;
    Buffer = new(NtfsNonPagedPool) UCHAR[DataAttr->NonResident.DataSize];
    if (!Buffer)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    AttrDefFile->CopyData(DataAttr,
                          Buffer,
                          &AttrDefDataSize,
                          0);
    AttrDefDataSize = DataAttr->NonResident.DataSize - AttrDefDataSize;
    MaxIndex = AttrDefDataSize / sizeof(AttrDefEntry);
    TableEntry = (PAttrDefEntry)Buffer;
    NameCompareLength = wcslen(AttributeTypeName) * sizeof(WCHAR);

    for (ULONG i = 0; i < MaxIndex; i++)
    {
        if ((wcslen(TableEntry->Label) * sizeof(WCHAR)) == NameCompareLength &&
            RtlCompareMemory(TableEntry->Label,
                             AttributeTypeName,
                             NameCompareLength) == NameCompareLength)
        {
            // We found the attribute name!
            *Type = AttributeType(TableEntry->AttributeType);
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
Volume::GetADSPreference(_In_ PWSTR FileNameQuery,
                         _Out_ AttributeType* RequestedType,
                         _Out_ PWSTR* RequestedStream)
{
    if (!FileNameQuery)
        return STATUS_INVALID_PARAMETER;

    *RequestedType = TypeData;
    *RequestedStream = NULL;

    // Check for alternate data stream
    PWSTR ADSPtr = wcschr(FileNameQuery, L':');
    if (!ADSPtr)
        return STATUS_SUCCESS;

    // A stream has the form filename:stream[:$TYPE].
    ADSPtr++;
    PWSTR ADSTypePtr = wcschr(ADSPtr, L':');
    if (ADSTypePtr)
    {
        NTSTATUS Status = GetAttributeTypeFromName(ADSTypePtr + 1, RequestedType);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Failed to find ADS attribute type!\n");
            return STATUS_OBJECT_NAME_INVALID;
        }

        // filename::$TYPE selects the unnamed attribute.
        if (ADSTypePtr == ADSPtr)
            return STATUS_SUCCESS;
    }

    SIZE_T StreamNameLength = ADSTypePtr ? ADSTypePtr - ADSPtr : wcslen(ADSPtr);
    *RequestedStream = new(NtfsNonPagedPool) WCHAR[StreamNameLength + 1];
    if (!*RequestedStream)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(*RequestedStream, ADSPtr, StreamNameLength * sizeof(WCHAR));
    (*RequestedStream)[StreamNameLength] = L'\0';
    return STATUS_SUCCESS;
}
