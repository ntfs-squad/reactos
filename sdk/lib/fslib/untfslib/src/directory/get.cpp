/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

BOOLEAN
FileRecord::Directory::IsEligibleForEnumeration(
    PBTreeKey Key,
    PUNICODE_STRING FileNameFilter)
{
    // Is this a dummy key?
    if (Key->IsLastEntry())
        return FALSE;

    // Does this match the file name filter?
    if (FileNameFilter
        && !DoesFileNameMatch(FileNameFilter, Key))
        return FALSE;

    // Is this a duplicated short name?
    if (Key->Flags & DIR_KEY_8DOT3)
        return FALSE;

    // Is this a super hidden metadata file (MFT file records 0-26)?
    if (GetFRNFromFileRef(FileRef(Key)) <= 26
        && !DiskVolume->Configuration.ShowHiddenMetadataFiles)
        return FALSE;

    return TRUE;
}

NTSTATUS
FileRecord::Directory::FindNextFile(
    _In_ BOOL RestartScan,
    _Inout_opt_ PUNICODE_STRING FileNameFilter,
    _Outptr_ PFileNameEx* Name,
    _Outptr_result_maybenull_ PFileNameEx* ShortName)
{
    // Only enumeration needs short-name aliases marked.
    if (!ShortNamesMarked)
    {
        for (PBTreeKey Key = RootNode.FirstKey; Key; Key = Key->NextInTree())
        {
            if (!Key->IsLastEntry() && !(Key->Flags & DIR_KEY_8DOT3))
            {
                PBTreeKey ShortNameKey = GetShortNameKey(Key, FALSE);
                if (ShortNameKey)
                    ShortNameKey->Flags |= DIR_KEY_8DOT3;
            }
        }
        ShortNamesMarked = TRUE;
    }

    if (RestartScan)
        CurrentKey = RootNode.FirstKey;
    else if (!RetryOnNextFilePending)
        CurrentKey = CurrentKey ? CurrentKey->NextInTree() : RootNode.FirstKey;
    RetryOnNextFilePending = FALSE;

    while (CurrentKey && !IsEligibleForEnumeration(CurrentKey, FileNameFilter))
        CurrentKey = CurrentKey->NextInTree();

    if (!CurrentKey)
    {
        /* We reached the end. Return STATUS_NO_MORE_FILES
         * until RestartScan is set.
         */
        RetryOnNextFilePending = TRUE;
        return STATUS_NO_MORE_FILES;
    }

    PBTreeKey ShortNameKey = GetShortNameKey(CurrentKey);
    *Name = GetFileName(CurrentKey);
    *ShortName = ShortNameKey ? GetFileName(ShortNameKey) : nullptr;
    return STATUS_SUCCESS;
}

VOID
FileRecord::Directory::RetryOnNextFile()
{
    RetryOnNextFilePending = TRUE;
}

NTSTATUS
FileRecord::FindNextFile(
    _In_ BOOL RestartScan,
    _Inout_opt_ PUNICODE_STRING FileNameFilter,
    _Outptr_ PFileNameEx* Name,
    _Outptr_result_maybenull_ PFileNameEx* ShortName)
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
