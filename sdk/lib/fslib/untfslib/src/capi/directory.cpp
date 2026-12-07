/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     C interface for file record directory queries
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include "untfslib_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

NTSTATUS
NtfsFileRecordGetFileBothDirInfo(
    _In_    PNtfsFileRecord File,
    _In_    BOOLEAN ReturnSingleEntry,
    _In_    BOOLEAN RestartScan,
    _In_opt_ PUNICODE_STRING FileNameFilter,
    _Inout_ PFILE_BOTH_DIR_INFORMATION Buffer,
    _Inout_ PULONG BufferLength)
{
    return reinterpret_cast<PFileRecord>(File)->GetFileBothDirInfo(ReturnSingleEntry,
                                                                   RestartScan,
                                                                   FileNameFilter,
                                                                   Buffer,
                                                                   BufferLength);
}

#ifdef __cplusplus
}
#endif
