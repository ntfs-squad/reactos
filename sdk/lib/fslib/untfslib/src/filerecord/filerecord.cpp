/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

FileRecord::FileRecord(
    _In_ PVolume DiskVolume)
{
    // Save Volume pointer.
    this->DiskVolume = DiskVolume;

    // Initialize data buffer and header pointer.
    Data = new(NtfsPagedPool, TAG_FILE_RECORD) UCHAR[DiskVolume->GetFileRecordSize()];
    Header = (PFileRecordHeader)Data;
}

FileRecord::~FileRecord()
{
    delete DirectoryIndex;
    if (Data)
        delete[] Data;
}

NTSTATUS
FileRecord::Initialize()
{
    NTSTATUS Status = Fixup(Apply);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!FileRecordFlag(this, FR_IN_USE))
        return STATUS_NOT_FOUND;

    /* TODO: More extensive checking needed to pass file check here.
     * Probably need to make sure attributes are aligned to 8-byte boundaries
     * and that the length of attributes make sense.
     */

    if (!FileRecordFlag(this, FR_IS_DIRECTORY))
        return STATUS_SUCCESS;

    Directory* Index = new(NtfsPagedPool, TAG_BTREE) Directory(DiskVolume);
    if (!Index)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = Index->LoadDirectory(this);
    if (NT_SUCCESS(Status))
        DirectoryIndex = Index;
    else
        delete Index;
    return Status;
}

NTSTATUS
FileRecord::Fixup(
    _In_ FixupAction Action)
{
    const UINT FileRecordSize = DiskVolume->GetFileRecordSize();
    if (Header->AllocatedSize != FileRecordSize)
        return STATUS_FILE_CORRUPT_ERROR;

    return FixupWorker(FileRecordSize,
                       &(Header->Header), Action, "FILE");
}
