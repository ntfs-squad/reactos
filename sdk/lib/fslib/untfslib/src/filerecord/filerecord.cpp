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
    this->DiskVolume = DiskVolume;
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
    if (Data)
        return STATUS_SUCCESS;

    Data = new(NtfsPagedPool, TAG_FILE_RECORD) UCHAR[DiskVolume->GetFileRecordSize()];
    if (!Data)
        return STATUS_INSUFFICIENT_RESOURCES;

    Header = reinterpret_cast<PFILE_RECORD_SEGMENT_HEADER>(Data);
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::Verify()
{
    NTSTATUS Status = VerifyAndRevertUsaBlock();
    if (!NT_SUCCESS(Status))
        return Status;

    if (!FileRecordFlag(this, FILE_RECORD_IN_USE))
        return STATUS_NOT_FOUND;

    /* TODO: More extensive checking needed to pass file check here.
     * Probably need to make sure attributes are aligned to 8-byte boundaries
     * and that the length of attributes make sense.
     */

    if (!FileRecordFlag(this, FILE_RECORD_IS_DIRECTORY))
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
FileRecord::VerifyAndRevertUsaBlock()
{
    const ULONG FileRecordSize = DiskVolume->GetFileRecordSize();
    if (Header->AllocatedSize != FileRecordSize)
        return STATUS_FILE_CORRUPT_ERROR;

    return IUsaProtected::VerifyAndRevertUsaBlock(FileRecordSize, &Header->MultiSectorHeader, "FILE");
}

NTSTATUS
FileRecord::TransformUsaBlock()
{
    const ULONG FileRecordSize = DiskVolume->GetFileRecordSize();
    if (Header->AllocatedSize != FileRecordSize)
        return STATUS_FILE_CORRUPT_ERROR;

    return IUsaProtected::TransformUsaBlock(FileRecordSize, &Header->MultiSectorHeader, "FILE");
}

NTSTATUS
FileRecord::FindFile(
    _Inout_ PUNICODE_STRING FileName,
    _Out_ PULONGLONG FileRecordNumber)
{
    if (!DirectoryIndex)
        return STATUS_NOT_A_DIRECTORY;

    return DirectoryIndex->FindFile(FileName, FileRecordNumber);
}

NTSTATUS
FileRecord::FindNextFile(
    _In_ BOOLEAN RestartScan,
    _Inout_opt_ PUNICODE_STRING FileNameFilter,
    _Outptr_ PFILE_NAME* Name,
    _Outptr_result_maybenull_ PFILE_NAME* ShortName)
{
    if (!DirectoryIndex)
        return STATUS_NOT_A_DIRECTORY;

    return DirectoryIndex->FindNextFile(RestartScan, FileNameFilter, Name, ShortName);
}

VOID
FileRecord::RetryOnNextFile()
{
    if (DirectoryIndex)
        DirectoryIndex->RetryOnNextFile();
}
