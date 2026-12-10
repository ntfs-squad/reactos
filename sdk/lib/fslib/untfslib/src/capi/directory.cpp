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
NtfsFileRecordFindNextFile(
    _In_ PNtfsFileRecord File,
    _In_ BOOLEAN RestartScan,
    _Inout_opt_ PUNICODE_STRING FileNameFilter,
    _Outptr_ PFileNameEx* Name,
    _Outptr_result_maybenull_ PFileNameEx* ShortName)
{
    return reinterpret_cast<PFileRecord>(File)->FindNextFile(RestartScan,
                                                             FileNameFilter,
                                                             Name,
                                                             ShortName);
}

VOID
NtfsFileRecordRetryOnNextFile(
    _In_ PNtfsFileRecord File)
{
    reinterpret_cast<PFileRecord>(File)->RetryOnNextFile();
}

#ifdef __cplusplus
}
#endif
