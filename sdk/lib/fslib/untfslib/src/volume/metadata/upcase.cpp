/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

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
