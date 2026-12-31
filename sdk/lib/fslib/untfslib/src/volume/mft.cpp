/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

#ifndef clamp
#define clamp(x, min, max) ((x) < (min) ? (min) : ((x) > (max) ? (max) : (x)))
#endif

Volume::MasterFileTable::MasterFileTable(
    _In_ PVolume TargetVolume,
    _In_ UINT64 MFTLCN,
    _In_ UINT64 MFTMirrLCN,
    _In_ INT8 ClustersPerFileRecord)
{
    DiskVolume = TargetVolume;
    this->MFTLCN = MFTLCN;
    this->MFTMirrLCN = MFTMirrLCN;

    /* Set the file record size, in bytes.
     * If clusters per file record is less than 0, the file record size is 2^(-ClustersPerFileRecord).
     * Otherwise, the file record size is ClustersPerFileRecord * SectorsPerCluster * BytesPerSector.
     */
    FileRecordSize = ClustersPerFileRecord < 0 ?
                     1 << (-(ClustersPerFileRecord))
                     : ClustersPerFileRecord * BytesPerCluster(DiskVolume);

    MFTZoneEndLCN = CalculateMftZoneEndLCN();
}

Volume::MasterFileTable::~MasterFileTable()
{
    delete MFTFile;
    delete MFTMirrFile;
}

NTSTATUS
Volume::MasterFileTable::InitializeMft(
    _In_ BOOLEAN AttemptedMftRecovery)
{
    NTSTATUS Status;

    if (FileRecordSize < FIELD_OFFSET(FILE_RECORD_SEGMENT_HEADER, UpdateSequenceArray.UpdateSequenceNumber))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    // Initialize $MFT
    Status = ReadFileRecord($MFT, &MFTFile);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Failed to get $MFT!\n");
        goto Done;
    }

    // Initialize $MFTMirr
    Status = ReadFileRecord($MFTMirr, &MFTMirrFile);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Failed to get $MFTMirr!\n");
        goto Done;
    }

Done:
    if (NT_SUCCESS(Status))
        return Status;

    delete MFTFile;
    MFTFile = nullptr;
    delete MFTMirrFile;
    MFTMirrFile = nullptr;
    if (!AttemptedMftRecovery)
    {
        Status = AttemptMftRecovery();
        if (!NT_SUCCESS(Status))
            return Status;
        return InitializeMft(TRUE);
    }
    return Status;
}

NTSTATUS
Volume::MasterFileTable::AttemptMftRecovery()
{
    // This was called because either $MFT or $MFTMirr is corrupt.
    __debugbreak();
    return STATUS_NOT_IMPLEMENTED;
}

ULONGLONG
Volume::MasterFileTable::CalculateMftZoneEndLCN()
{
    /* Calculate MFTZoneEndLCN
     *
     * TODO: Should we also walk $BITMAP to figure out if the zone includes used clusters?
     * Or should we assume it doesn't and check if a cluster is used before writing to it?
     *
     * OPTIONS FOR MFT_ZONE_RESERVATION
     *     For Windows 7 and earlier:
     *     0 - 12.5% of the disk (same as 1)
     *     1 - 12.5% of the disk (default)
     *     2 - 25.0% of the disk
     *     3 - 37.5% of the disk
     *     4 - 50.0% of the disk
     *
     *     For Windows 8+:
     *     if (PartitionSize >= 2GB)
     *         MftZoneSize = 200MB * gMftZoneReservation;
     *     else
     *         MftZoneSize = min(MftZoneReservation * PartitionSize / 8, 2 * PartitionSize / 3);
     *         Note: In practice this is the same as legacy scaling for MFT zone reservation values 1-4
     */

    ULONGLONG RequestedMftZoneEndLCN;
    const ULONGLONG ClustersInVolume = DiskVolume->ClustersInVolume;
    const ULONGLONG VolumeSize = ClustersInVolume * BytesPerCluster(DiskVolume);

    // MftZoneReservation values are limited to 1-100
    DiskVolume->Configuration.MftZoneReservation = clamp(DiskVolume->Configuration.MftZoneReservation, 1, 100);

    // Calculate MFT Zone size, in clusters
    if (VolumeSize < (1ULL << 31 /* 2GB */) ||
        DiskVolume->Configuration.UseLegacyMftZoneScaling)
    {
        /* Technically, MFTZoneReservation values greater than 4 are ignored
         * for legacy MFT zone scaling. I don't think that's worth preserving.
         */
        RequestedMftZoneEndLCN = min((ClustersInVolume * DiskVolume->Configuration.MftZoneReservation) >> 3 /* 1/8 * MftZoneReservation of volume */,
                                      (ClustersInVolume << 1) / 3 /* 2/3 of volume */);
    }

    else
    {
        /* RequestedMftZoneEndLCN = (200MB * MftZoneReservation) / BytesPerCluster */
        RequestedMftZoneEndLCN = ((100ULL << 21) * DiskVolume->Configuration.MftZoneReservation) / (DiskVolume->SectorsPerCluster * DiskVolume->BytesPerSector);
    }

    // MFT Zone starts at MFTLCN
    RequestedMftZoneEndLCN += MFTLCN;

    // Don't return an MFTZoneEndLCN that's larger than the volume
    return min(RequestedMftZoneEndLCN, ClustersInVolume);
}

NTSTATUS
Volume::MasterFileTable::IsFileRecordNumberInUse(
    _In_  ULONGLONG FileRecordNumber,
    _Out_ PBOOLEAN InUse)
{
    NTSTATUS Status;
    UCHAR BitmapSection;

    LONGLONG Size = 1;
    Status = MFTFile->ReadAttributeData($BITMAP,
                                        NULL,
                                        &BitmapSection,
                                        &Size,
                                        static_cast<LONGLONG>(FileRecordNumber >> 3));
    if(!NT_SUCCESS(Status))
        return Status;

    USHORT Bitmask = 1 << (FileRecordNumber % 8);
    *InUse = !!(BitmapSection & Bitmask);
    return Status;
}

#define MFTDiskOffset (MFTLCN * BytesPerCluster(DiskVolume))
#define MFTMirrDiskOffset (MFTMirrLCN * BytesPerCluster(DiskVolume))
NTSTATUS
Volume::MasterFileTable::ReadFileRecord(
    _In_ ULONGLONG FileRecordNumber,
    _Outptr_ PFileRecord* File,
    _In_ BOOLEAN MftMirrorPass)
{
    NTSTATUS Status;
    NtfsAssertPagedCode();

    if (MftMirrorPass && !IsFileRecordInMFTMirr(FileRecordNumber))
        return STATUS_INVALID_PARAMETER;

    *File = new(NtfsPagedPool, TAG_MFT) FileRecord(DiskVolume);
    if (!*File)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = (*File)->Initialize();
    if (!NT_SUCCESS(Status))
        goto Done;

    if (FileRecordNumber == $MFT || FileRecordNumber == $MFTMirr)
    {
        ULONGLONG DiskOffset = MftMirrorPass ? MFTMirrDiskOffset : MFTDiskOffset;
        // $MFT is file record 0, $MFTMirr is file record 1, skip one file for $MFTMirr.
        if (FileRecordNumber == $MFTMirr)
            DiskOffset += FileRecordSize;
        Status = DiskVolume->ReadVolume(static_cast<LONGLONG>(DiskOffset), FileRecordSize, (*File)->Data);
        if (!NT_SUCCESS(Status))
            goto Done;
        goto VerifyFile;
    }

    /* All other files are found by querying the MFT file or if that fails
     * and the file is in $MFTMirr, the MFTMirr file.
     */
    {
        LONGLONG BytesRemaining = FileRecordSize;
        PFileRecord ChosenMftFile = MftMirrorPass ? MFTMirrFile : MFTFile;
        if (ChosenMftFile)
            Status = ChosenMftFile->ReadAttributeData($DATA,
                                                      NULL,
                                                      (*File)->Data,
                                                      &BytesRemaining,
                                                      static_cast<LONGLONG>(FileRecordOffset(FileRecordNumber)));
        else
            Status = STATUS_FILE_CORRUPT_ERROR;
        if (BytesRemaining && NT_SUCCESS(Status))
            Status = STATUS_FILE_CORRUPT_ERROR;
        if (!NT_SUCCESS(Status))
            goto Done;
    }

VerifyFile:
    Status = (*File)->Verify();
    if (!NT_SUCCESS(Status))
        goto Done;

    // Ensure the file record we got is the same file record we requested.
    if ((*File)->Header->UpdateSequenceArray.FileRecordNumber != FileRecordNumber)
        Status = STATUS_FILE_CORRUPT_ERROR;

Done:
    if (!NT_SUCCESS(Status))
    {
        delete *File;
        *File = nullptr;
        if (IsFileRecordInMFTMirr(FileRecordNumber)
            && MftMirrorPass == FALSE)
            return ReadFileRecord(FileRecordNumber, File, TRUE);
        return Status;
    }
    return Status;
}
#undef MFTDiskOffset
#undef MFTMirrDiskOffset

NTSTATUS
Volume::MasterFileTable::WriteFileRecordToMFT(
    _Inout_ PFileRecord File)
{
    NTSTATUS Status;

    // TODO: Add logging here
    // TODO: Update file timestamps

    // Insert the fixup array into the file record in memory.
    Status = File->TransformUsaBlock();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Unable to commit fixup! (Status: 0x%X)\n", Status);
        return Status;
    }

    LONGLONG MFTWriteSize = FileRecordSize;
    LONGLONG MFTOffset = static_cast<LONGLONG>(
        FileRecordOffset(static_cast<ULONGLONG>(File->Header->UpdateSequenceArray.FileRecordNumber)));
    // Write file record to $MFT.
    Status = MFTFile->WriteAttributeData($DATA,
                                         NULL,
                                         File->Data,
                                         &MFTWriteSize,
                                         &MFTOffset);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Unable to write to disk! (Status: 0x%X)\n", Status);
        File->VerifyAndRevertUsaBlock();
        return Status;
    }
    // TODO: Do something with MFTWriteSize.

    if (IsFileRecordInMFTMirr(File->Header->UpdateSequenceArray.FileRecordNumber))
    {
        // Write file record to $MFTMirr.
        LONGLONG MFTMirrWriteSize = FileRecordSize;
        Status = MFTMirrFile->WriteAttributeData($DATA,
                                                 NULL,
                                                 File->Data,
                                                 &MFTMirrWriteSize,
                                                 &MFTOffset);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Unable to write to MFT Mirror! (Status: 0x%X)\n", Status);
            File->VerifyAndRevertUsaBlock();
            return Status;
        }
        // TODO: Do something with MFTMirrWriteSize.
    }

    // Undo the fixup array to fix the file record in memory.
    Status = File->VerifyAndRevertUsaBlock();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Unable to revert fixup! (Status: 0x%X)\n", Status);
        return Status;
    }

    return Status;
}

// Utilizes MFTMirr to find an attribute if the MFT version doesn't have it.
NTSTATUS
Volume::MasterFileTable::GetAttributeFromFileRecordNumber(
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _In_ ULONGLONG FileRecordNumber,
    _Outptr_ PFileRecord* TargetFile,
    _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute)
{
    NTSTATUS Status;

    // Grab the file using ReadFileRecord().
    Status = ReadFileRecord(FileRecordNumber, TargetFile);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = (*TargetFile)->GetAttribute(Type, Name, TargetAttribute);
    if (!NT_SUCCESS(Status))
    {
        // Free current target file.
        delete *TargetFile;
        *TargetFile = nullptr;

        // Try getting the attribute using the file record from $MFTMirr.
        if (!IsFileRecordInMFTMirr(FileRecordNumber))
            return Status;

        Status = ReadFileRecord(FileRecordNumber, TargetFile, TRUE);
        if (!NT_SUCCESS(Status))
            return Status;

        Status = (*TargetFile)->GetAttribute(Type, Name, TargetAttribute);
        if (!NT_SUCCESS(Status))
        {
            // We still don't have the attribute.
            delete *TargetFile;
            *TargetFile = nullptr;
            return Status;
        }
    }
    return Status;
}

NTSTATUS
Volume::MasterFileTable::GetFileRecordFromQuery(
    _In_z_ PWCHAR Query,
    _Outptr_ PFileRecord* File,
    _Out_ PATTRIBUTE_TYPE_CODE RequestedType,
    _Outptr_result_maybenull_ PWSTR* RequestedStream)
{
    NTSTATUS Status;
    PFileRecord Record;

    if (!Query)
        return STATUS_INVALID_PARAMETER;

    *RequestedType = $DATA;
    *RequestedStream = nullptr;

    if (*Query == L'\\')
        ++Query;

    Status = ReadFileRecord($Root, &Record);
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
        Status = Record->FindFile(&Component, &FileRecordNumber);
        delete Record;
        if (!NT_SUCCESS(Status))
            return STATUS_NOT_FOUND;

        // Get the file record from the file record number
        Status = ReadFileRecord(FileRecordNumber, &Record);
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
