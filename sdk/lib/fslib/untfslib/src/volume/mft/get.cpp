/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

NTSTATUS
Volume::MasterFileTable::GetFileRecord(
    _In_ ULONGLONG FileRecordNumber,
    _Out_ PFileRecord* File,
    _In_ BOOL MftMirrorPass)
{
    NTSTATUS Status;
    ULONGLONG BytesRemaining;

    NtfsAssertPagedCode();

    if (MftMirrorPass && !IsFileRecordInMFTMirr(FileRecordNumber))
        return STATUS_INVALID_PARAMETER;

    *File = new(NtfsPagedPool, TAG_MFT) FileRecord(DiskVolume);
    if (!*File)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (FileRecordNumber == _MFT)
    {
        // The $MFT file is calculated from the MFT LCN.
        Status = DiskVolume->ReadVolume(MFTDiskOffset,
                                        FileRecordSize,
                                        (*File)->Data);
        if (!NT_SUCCESS(Status))
            goto Done;
        goto FileCheck;
    }
    else if (FileRecordNumber == _MFTMirr)
    {
        // The $MFTMirr file is calculated from the MFTMirr LCN.
        Status = DiskVolume->ReadVolume(MFTMirrDiskOffset,
                                        FileRecordSize,
                                        (*File)->Data);
        if (!NT_SUCCESS(Status))
            goto Done;
        goto FileCheck;
    }

    /* All other files are found by querying the MFT file or if that fails
     * and the file is in $MFTMirr, the MFTMirr file.
     */

    // Grab file from $MFT or $MFTMirr
    BytesRemaining = FileRecordSize;
    if (!MftMirrorPass)
    {
        ASSERT(MFTFile);
        Status = MFTFile->CopyData(TypeData,
                                   NULL,
                                   (*File)->Data,
                                   &BytesRemaining,
                                   FileRecordOffset(FileRecordNumber));
    }
    else
    {
        ASSERT(MFTMirrFile);
        Status = MFTMirrFile->CopyData(TypeData,
                                       NULL,
                                       (*File)->Data,
                                       &BytesRemaining,
                                       FileRecordOffset(FileRecordNumber));
    }
    if (BytesRemaining && NT_SUCCESS(Status))
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (!NT_SUCCESS(Status))
        goto Done;

FileCheck:
    // Apply fixup for the file.
    Status = (*File)->Fixup(Apply);
    if (!NT_SUCCESS(Status))
        goto Done;

    // Check if file record is marked as in use.
    if (!FileRecordFlag(*File, FR_IN_USE))
    {
        Status = STATUS_NOT_FOUND;
        goto Done;
    }

    /* TODO: More extensive checking needed to pass file check here.
     * Probably need to make sure attributes are aligned to 8-byte boundaries
     * and that the length of attributes make sense.
     */

Done:
    if (!NT_SUCCESS(Status))
    {
        delete *File;
        *File = nullptr;
        if (IsFileRecordInMFTMirr(FileRecordNumber)
            && MftMirrorPass == FALSE
            && FileRecordNumber != _MFT
            && FileRecordNumber != _MFTMirr)
            return GetFileRecord(FileRecordNumber, File, TRUE);
        return Status;
    }
    return Status;
}

// Utilizes MFTMirr to find an attribute if the MFT version doesn't have it.
NTSTATUS
Volume::MasterFileTable::GetAttributeFromFileRecordNumber(
    _In_ AttributeType Type,
    _In_opt_ PWSTR Name,
    _In_ ULONGLONG FileRecordNumber,
    _Out_ PFileRecord* TargetFile,
    _Out_ PAttribute* TargetAttribute)
{
    NTSTATUS Status;

    // Grab the file using GetFileRecord().
    Status = GetFileRecord(FileRecordNumber, TargetFile);
    if (!NT_SUCCESS(Status))
        return Status;

    *TargetAttribute = (*TargetFile)->GetAttribute(Type, Name);

    if (!*TargetAttribute)
    {
        // Free current target file.
        delete *TargetFile;
        *TargetFile = nullptr;

        // Try getting the attribute using the file record from $MFTMirr.
        if (!IsFileRecordInMFTMirr(FileRecordNumber))
            return STATUS_NOT_FOUND;

        Status = GetFileRecord(FileRecordNumber, TargetFile, TRUE);
        if (!NT_SUCCESS(Status))
            return Status;

        *TargetAttribute = (*TargetFile)->GetAttribute(Type, Name);
        if (!*TargetAttribute)
        {
            // We still don't have the attribute.
            delete *TargetFile;
            *TargetFile = nullptr;
            return STATUS_NOT_FOUND;
        }
    }

    return Status;
}

NTSTATUS
Volume::MasterFileTable::GetFileRecordFromQuery(
    _In_ PWCHAR Query,
    _Out_ PFileRecord* File,
    _Out_ AttributeType* RequestedType,
    _Out_ PWSTR* RequestedStream)
{
    NTSTATUS Status;
    PFileRecord Record;

    if (!Query)
        return STATUS_INVALID_PARAMETER;

    *RequestedType = TypeData;
    *RequestedStream = nullptr;

    if (*Query == L'\\')
        ++Query;

    Status = GetFileRecord(_Root, &Record);
    if (!NT_SUCCESS(Status))
        return Status;

    while (*Query)
    {
        // Find the next separator to get to the end of the current file path token.
        PWCHAR End = Query;
        while (*End && *End != L'\\' && *End != L':')
            ++End;

        // Determine string length for current file path token.
        USHORT Length = (End - Query) * sizeof(WCHAR);
        if (!Length)
        {
            delete Record;
            return STATUS_NOT_FOUND;
        }

        UNICODE_STRING Component;
        RtlInitEmptyUnicodeString(&Component, Query, Length);
        Component.Length = Component.MaximumLength;

        // Find the file record that represents the current file path token.
        ULONGLONG FileRecordNumber;
        {
            // Optimization: We don't need to worry about short name keys for this lookup.
            Directory Index(DiskVolume);
            Status = Index.LoadDirectory(Record, TRUE);
            delete Record;
            if (!NT_SUCCESS(Status))
                return STATUS_NOT_FOUND;

            Status = Index.FindFile(&Component, &FileRecordNumber);
        }
        if (!NT_SUCCESS(Status))
            return Status;

        // Get the file record from the file record number
        Status = GetFileRecord(FileRecordNumber, &Record);
        if (!NT_SUCCESS(Status))
            return Status;

        // A stream has the form filename:stream[:$TYPE].
        if (*End == L':')
        {
            PWSTR ADSPtr = End + 1;
            PWSTR ADSTypePtr = wcschr(ADSPtr, L':');
            if (ADSTypePtr)
            {
                // The attribute type lookup uppercases its input.
                WCHAR TypeName[RTL_NUMBER_OF_FIELD(AttrDefEntry, Label)];
                SIZE_T TypeLength = wcslen(ADSTypePtr + 1);
                if (TypeLength >= RTL_NUMBER_OF(TypeName))
                {
                    delete Record;
                    return STATUS_OBJECT_NAME_INVALID;
                }
                RtlCopyMemory(TypeName, ADSTypePtr + 1, (TypeLength + 1) * sizeof(WCHAR));
                Status = DiskVolume->GetAttributeTypeFromName(TypeName, RequestedType);
                if (!NT_SUCCESS(Status))
                {
                    delete Record;
                    return STATUS_OBJECT_NAME_INVALID;
                }

                // filename::$TYPE selects the unnamed attribute.
                if (ADSTypePtr == ADSPtr)
                    break;
            }

            SIZE_T StreamNameLength = ADSTypePtr ? ADSTypePtr - ADSPtr : wcslen(ADSPtr);
            *RequestedStream = new(NtfsNonPagedPool) WCHAR[StreamNameLength + 1];
            if (!*RequestedStream)
            {
                delete Record;
                return STATUS_INSUFFICIENT_RESOURCES;
            }

            RtlCopyMemory(*RequestedStream, ADSPtr, StreamNameLength * sizeof(WCHAR));
            (*RequestedStream)[StreamNameLength] = L'\0';
        }

        if (*End != L'\\')
            break;

        // Advance Query to after the last separator
        Query = End + 1;
    }

    *File = Record;
    return STATUS_SUCCESS;
}
