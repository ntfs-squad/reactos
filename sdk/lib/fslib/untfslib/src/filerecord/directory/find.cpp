/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

static
LONG
CompareName(
    _In_ const PUNICODE_STRING FileName,
    _In_ PFILE_NAME IndexFileName)
{
    const USHORT Length = IndexFileName->FileNameLength * sizeof(WCHAR);
    const UNICODE_STRING IndexName = {Length, Length, IndexFileName->FileName};

    return RtlCompareUnicodeString(FileName, &IndexName, TRUE);
}

_Ret_maybenull_
PBTreeKey
FileRecord::Directory::FindKeyInNode(
    _Inout_ PUNICODE_STRING FileName,
    _In_opt_ PBTreeKey Key)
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

    *FileRecordNumber = GetSegmentNumberFromFileReference(FileRef(FoundKey));
    return STATUS_SUCCESS;
}
