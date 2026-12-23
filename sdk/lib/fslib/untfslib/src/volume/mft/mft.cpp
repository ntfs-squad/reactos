/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

#define clamp(x, min, max) ((x) < (min) ? (min) : ((x) > (max) ? (max) : (x)))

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
