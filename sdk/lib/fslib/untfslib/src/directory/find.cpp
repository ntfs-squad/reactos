/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

static LONG
CompareName(const PUNICODE_STRING FileName,
            PFileNameEx IndexFileName)
{
    const USHORT Length = IndexFileName->NameLength * sizeof(WCHAR);
    const UNICODE_STRING IndexName = {Length, Length, IndexFileName->Name};

    return RtlCompareUnicodeString(FileName, &IndexName, TRUE);
}

PBTreeKey
FileRecord::Directory::FindKeyInNode(
    PUNICODE_STRING FileName,
    PBTreeKey Key)
{
    for (PBTreeKey CurrentKey = Key; CurrentKey; CurrentKey = CurrentKey->NextKey)
    {
        if (DoesFileNameMatch(FileName, CurrentKey))
            return CurrentKey;

        if (CurrentKey->ChildNode &&
            (CurrentKey->IsLastEntry() || CompareName(FileName, GetFileName(CurrentKey)) <= 0))
        {
            return FindKeyInNode(FileName, CurrentKey->ChildNode->FirstKey);
        }
    }

    return NULL;
}

NTSTATUS
FileRecord::Directory::FindFile(
    _Inout_ PUNICODE_STRING FileName,
    _Out_ PULONGLONG FileRecordNumber)
{
    PBTreeKey FoundKey = FindKeyInNode(FileName, RootNode.FirstKey);
    if (!FoundKey)
        return STATUS_NOT_FOUND;

    *FileRecordNumber = GetFRNFromFileRef(FileRef(FoundKey));
    return STATUS_SUCCESS;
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
