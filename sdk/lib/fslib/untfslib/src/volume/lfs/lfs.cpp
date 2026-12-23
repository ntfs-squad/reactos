/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Log File Service (LFS) Implementation
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

#define RESTART_PAGE_2_OFFSET 4096

Volume::LogFileService::LogFileService(
    _In_ PVolume TargetVolume)
{
    // Store volume pointer
    DiskVolume = TargetVolume;
}

Volume::LogFileService::~LogFileService()
{
    delete[] LogFileData;
    delete LogFile;
}

NTSTATUS
Volume::LogFileService::InitializeLFS()
{
    NTSTATUS Status;
    PATTRIBUTE_RECORD_HEADER FileDataAttr;
    LONGLONG LogFileSize;

    // We don't need to initialize Lfs if the volume is readonly.
    ASSERT(!DiskVolume->Configuration.IsReadOnly);

    Status = DiskVolume->GetAttributeFromFileRecordNumber($DATA,
                                                          NULL,
                                                          $LogFile,
                                                          &LogFile,
                                                          &FileDataAttr);
    if (!NT_SUCCESS(Status))
        return Status;

    // Initialize the logfile data buffer
    LogFileSize = GetAttributeDataSize(FileDataAttr);
    LogFileData = new(NtfsPagedPool) UCHAR[LogFileSize];
    if (!LogFileData)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    // Copy the data from the log file
    Status = LogFile->ReadAttributeData(FileDataAttr,
                                        LogFileData,
                                        &LogFileSize);
    if (!NT_SUCCESS(Status))
        goto Done;

    // Set the restart page pointers.
    RestartPage1 = reinterpret_cast<PLfsRestartPage>(LogFileData);
    RestartPage2 = reinterpret_cast<PLfsRestartPage>(LogFileData + RESTART_PAGE_2_OFFSET);

    // TODO: Pick a best restart page based on corruption and recency.
    ClientVersion.MajorVersion = RestartPage1->MajorVersion;
    ClientVersion.MinorVersion = RestartPage1->MinorVersion;

    if (!IsSupportedClientVersion())
    {
        DPRINT1("Client version not supported! (%ld.%ld)\n", ClientVersion.MajorVersion, ClientVersion.MinorVersion);
        Status = STATUS_LOG_BLOCK_VERSION;
        goto Done;
    }

    // Perform file system recovery.
    Status = PerformFileSystemRecovery();
    if (!NT_SUCCESS(Status))
        DPRINT1("Failed to perform self-healing!\n");

Done:
    if (!NT_SUCCESS(Status))
    {
        RestartPage1 = nullptr;
        RestartPage2 = nullptr;
        delete[] LogFileData;
        LogFileData = nullptr;
        delete LogFile;
        LogFile = nullptr;
    }
    return Status;
}

BOOLEAN
Volume::LogFileService::IsSupportedClientVersion() const
{
    for (const NtfsLfsClientVersion Version : SupportedLfsClientVersions)
    {
        if (ClientVersion.MajorVersion == Version.MajorVersion &&
            ClientVersion.MinorVersion == Version.MinorVersion)
        {
            return TRUE;
        }
    }
    return FALSE;
}

NTSTATUS
Volume::LogFileService::PerformFileSystemRecovery()
{
    /* Scan $LogFile and the file system for issues.
     *     - If gBugCheckOnCorrupt is FALSE (default):
     *         Fix found issues, if possible.
     *     - If gBugCheckOnCorrupt is TRUE:
     *         Bugcheck on found issues.
     */

    DPRINT1("PerformFileSystemRecovery() is a STUB!\n");
    return STATUS_SUCCESS;
}

NTSTATUS
Volume::LogFileService::ShutdownLFS()
{
    /* Perform any cleanup necessary before shutting down LFS.
     * MS NTFS does at least these things:
     *     - Ensure RestartPage1 and RestartPage2 are identical.
     *     - Convert client version back from 2.0 to 1.1
     */

    DPRINT1("ShutdownLFS() is a STUB!\n");
    return STATUS_SUCCESS;
}
