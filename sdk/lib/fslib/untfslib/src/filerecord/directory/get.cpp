/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

// Hide metadata files in reserved file records 0-15 and entries in $Extend.
#define IsEligibleForEnumeration(_FileNameFilter, _Key) \
    (!(_Key)->IsLastEntry() \
    && GetFileName(_Key)->Flags != FILE_NAME_DOS \
    && ((GetSegmentNumberFromFileReference(FileRef(_Key)) > LAST_RESERVED_MFT_RECORD_NUMBER \
        && GetSegmentNumberFromFileReference(GetFileName(_Key)->ParentDirectory) != $Extend) \
        || DiskVolume->Configuration.ShowHiddenMetadataFiles) \
    && DoesFileNameMatch(_FileNameFilter, _Key))
NTSTATUS
FileRecord::Directory::FindNextFile(
    _In_ BOOLEAN RestartScan,
    _Inout_opt_ PUNICODE_STRING FileNameFilter,
    _Outptr_ PFILE_NAME* Name,
    _Outptr_result_maybenull_ PFILE_NAME* ShortName)
{
    if (RestartScan)
        CurrentKey = RootNode.FirstKey;
    else if (!RetryOnNextFilePending)
        CurrentKey = CurrentKey ? CurrentKey->NextInTree() : RootNode.FirstKey;
    RetryOnNextFilePending = FALSE;

    while (CurrentKey && !IsEligibleForEnumeration(FileNameFilter, CurrentKey))
        CurrentKey = CurrentKey->NextInTree();

    if (!CurrentKey)
    {
        /* We reached the end. Return STATUS_NO_MORE_FILES
         * until RestartScan is set.
         */
        RetryOnNextFilePending = TRUE;
        return STATUS_NO_MORE_FILES;
    }

    PBTreeKey ShortNameKey = FindShortNameKey(CurrentKey);
    if (ShortNameKey == CurrentKey)
        ShortNameKey = nullptr;
    *Name = GetFileName(CurrentKey);
    *ShortName = ShortNameKey ? GetFileName(ShortNameKey) : nullptr;
    return STATUS_SUCCESS;
}
#undef IsEligibleForEnumeration

VOID
FileRecord::Directory::RetryOnNextFile()
{
    RetryOnNextFilePending = TRUE;
}
