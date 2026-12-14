/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

NTSTATUS
FileRecord::Directory::FindNextFile(
    _In_ BOOLEAN RestartScan,
    _Inout_opt_ PUNICODE_STRING FileNameFilter,
    _Outptr_ PFileNameEx* Name,
    _Outptr_result_maybenull_ PFileNameEx* ShortName)
{
    // Hide metadata files in reserved file records 0-15 and entries in $Extend.
#define IsEligibleForEnumeration(_FileNameFilter, _Key)                          \
    (!(_Key)->IsLastEntry()                                                      \
    && !((_Key)->Flags & DIR_KEY_8DOT3)                                          \
    && ((GetFRNFromFileRef(FileRef(_Key)) > _ReservedMax                        \
        && GetFRNFromFileRef(GetFileName(_Key)->ParentFileReference) != _Extend) \
        || DiskVolume->Configuration.ShowHiddenMetadataFiles)                    \
    && DoesFileNameMatch(_FileNameFilter, _Key))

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

    PBTreeKey ShortNameKey = GetShortNameKey(CurrentKey);
    *Name = GetFileName(CurrentKey);
    *ShortName = ShortNameKey ? GetFileName(ShortNameKey) : nullptr;
    return STATUS_SUCCESS;
#undef IsEligibleForEnumeration
}

VOID
FileRecord::Directory::RetryOnNextFile()
{
    RetryOnNextFilePending = TRUE;
}
