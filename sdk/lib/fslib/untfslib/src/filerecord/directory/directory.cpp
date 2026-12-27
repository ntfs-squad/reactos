/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

#define GetAllocationOffsetFromVCN(VCN) \
    (BytesPerIndexRecord(DiskVolume) < BytesPerCluster(DiskVolume)) ? \
    (VCN * (DiskVolume->BytesPerSector)) : \
    (VCN * BytesPerCluster(DiskVolume))
NTSTATUS
FileRecord::Directory::CreateNode(
    _In_ PFileRecord File,
    _In_ PATTRIBUTE_RECORD_HEADER IndexAllocation,
    _Inout_ PBTreeKey ParentKey)
{
    NTSTATUS Status;
    const ULONG RecordSize = BytesPerIndexRecord(DiskVolume);
    ULONGLONG Vcn;
    RtlCopyMemory(&Vcn,
                  reinterpret_cast<PUCHAR>(ParentKey->Entry) + ParentKey->Entry->EntryLength - sizeof(Vcn),
                  sizeof(Vcn));

    PUCHAR BufferData = new(NtfsPagedPool, TAG_BTREE) UCHAR[RecordSize];
    if (!BufferData)
        return STATUS_INSUFFICIENT_RESOURCES;

    PINDEX_BUFFER Buffer = reinterpret_cast<PINDEX_BUFFER>(BufferData);
    LONGLONG BytesRemaining = RecordSize;
    // TODO: Check the directory bitmap before loading this index record.
    Status = File->ReadAttributeData(IndexAllocation,
                                     BufferData,
                                     &BytesRemaining,
                                     static_cast<LONGLONG>(GetAllocationOffsetFromVCN(Vcn)));
    if (BytesRemaining && NT_SUCCESS(Status))
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (!NT_SUCCESS(Status))
        goto Done;

    Status = VerifyAndRevertUsaBlock(RecordSize, &Buffer->MultiSectorHeader, "INDX");
    if (!NT_SUCCESS(Status))
        goto Done;
    if (static_cast<ULONGLONG>(Buffer->VirtualClusterNumber) != Vcn)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    ParentKey->ChildNode = new(NtfsPagedPool, TAG_BTREE) BTreeNode();
    if (!ParentKey->ChildNode)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    ParentKey->ChildNode->VCN = Vcn;
    Status = LoadNodeEntries(File, IndexAllocation, &Buffer->IndexHeader,
                             RecordSize - FIELD_OFFSET(INDEX_BUFFER, IndexHeader),
                             ParentKey->ChildNode, ParentKey);

Done:
    delete[] BufferData;
    return Status;
}
#undef GetAllocationOffsetFromVCN

NTSTATUS
FileRecord::Directory::LoadRootNode(
    _In_ PFileRecord File,
    _Inout_ PBTreeNode Node)
{
    PATTRIBUTE_RECORD_HEADER Root;
    NTSTATUS Status = File->GetAttribute($INDEX_ROOT, NULL, &Root);
    if (Status == STATUS_NOT_FOUND)
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (!NT_SUCCESS(Status))
        return Status;

    PINDEX_ROOT IndexRoot = reinterpret_cast<PINDEX_ROOT>(GetResidentDataPointer(Root));
    PATTRIBUTE_RECORD_HEADER IndexAllocation;
    Status = File->GetAttribute($INDEX_ALLOCATION, L"$I30", &IndexAllocation);
    if (!NT_SUCCESS(Status) && Status != STATUS_NOT_FOUND)
        return Status;

    return LoadNodeEntries(File, IndexAllocation,
                           &IndexRoot->Header,
                           Root->Form.Resident.ValueLength - FIELD_OFFSET(INDEX_ROOT, Header),
                           Node, NULL);
}

NTSTATUS
FileRecord::Directory::LoadNodeEntries(
    _In_ PFileRecord File,
    _In_opt_ PATTRIBUTE_RECORD_HEADER IndexAllocation,
    _In_reads_bytes_(HeaderBytes) const INDEX_HEADER* Header,
    _In_ ULONG HeaderBytes,
    _Inout_ PBTreeNode Node,
    _In_opt_ PBTreeKey ParentKey)
{
    if (Header->IndexOffset < sizeof(*Header) ||
        Header->IndexOffset > Header->TotalIndexSize ||
        Header->TotalIndexSize > HeaderBytes)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    const UCHAR* Bytes = reinterpret_cast<const UCHAR*>(Header);
    const ULONG EntryHeaderSize = FIELD_OFFSET(IndexEntry, IndexStream);
    PBTreeKey* Next = &Node->FirstKey;
    for (ULONG Offset = Header->IndexOffset; Offset < Header->TotalIndexSize;)
    {
        const ULONG Remaining = Header->TotalIndexSize - Offset;
        if (Remaining < EntryHeaderSize)
            return STATUS_FILE_CORRUPT_ERROR;

        const IndexEntry* Entry = reinterpret_cast<const IndexEntry*>(Bytes + Offset);
        const BOOLEAN HasChild = (Entry->Flags & INDEX_ENTRY_NODE) != 0;
        const ULONG Overhead = EntryHeaderSize + (HasChild ? sizeof(ULONGLONG) : 0);
        if (Entry->EntryLength < Overhead ||
            Entry->EntryLength > Remaining ||
            Entry->StreamLength > Entry->EntryLength - Overhead ||
            (HasChild && !IndexAllocation))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        if (!(Entry->Flags & INDEX_ENTRY_END))
        {
            const ULONG NameOffset = FIELD_OFFSET(FILE_NAME, FileName);
            if (Entry->StreamLength < NameOffset)
                return STATUS_FILE_CORRUPT_ERROR;

            const FILE_NAME* Name = reinterpret_cast<const FILE_NAME*>(Entry->IndexStream);
            if (Name->FileNameLength * sizeof(WCHAR) > Entry->StreamLength - NameOffset)
                return STATUS_FILE_CORRUPT_ERROR;
        }

        PBTreeKey Key = new(NtfsPagedPool, TAG_BTREE) BTreeKey();
        if (!Key)
            return STATUS_INSUFFICIENT_RESOURCES;
        *Next = Key;
        Next = &Key->NextKey;
        Key->ParentNodeKey = ParentKey;
        PUCHAR EntryData = new(NtfsPagedPool, TAG_BTREE) UCHAR[Entry->EntryLength];
        if (!EntryData)
            return STATUS_INSUFFICIENT_RESOURCES;
        Key->Entry = reinterpret_cast<PIndexEntry>(EntryData);
        RtlCopyMemory(EntryData, Entry, Entry->EntryLength);

        if (HasChild)
        {
            NTSTATUS Status = CreateNode(File, IndexAllocation, Key);
            if (!NT_SUCCESS(Status))
                return Status;
        }

        if (Key->IsLastEntry())
            return STATUS_SUCCESS;

        Offset += Entry->EntryLength;
    }

    return STATUS_FILE_CORRUPT_ERROR;
}

NTSTATUS
FileRecord::Directory::LoadDirectory(
    _In_ PFileRecord File)
{
    if (!FileRecordFlag(File, FILE_RECORD_IS_DIRECTORY))
        return STATUS_NOT_A_DIRECTORY;

    BTreeNode NewRoot;
    NTSTATUS Status = LoadRootNode(File, &NewRoot);
    if (!NT_SUCCESS(Status))
        return Status;

    // Update keys
    PBTreeKey OldFirstKey = RootNode.FirstKey;
    RootNode.FirstKey = NewRoot.FirstKey;
    NewRoot.FirstKey = OldFirstKey;

    return Status;
}

BOOLEAN
FileRecord::Directory::DoesFileNameMatch(
    _Inout_opt_ PUNICODE_STRING NameFilter,
    _In_ PBTreeKey Key,
    _In_ BOOLEAN IgnoreCase)
{
    UNICODE_STRING FileNameString;
    PFILE_NAME FileNameData;

    // Optimization: last key is a dummy key and won't match with any file.
    if (!Key || Key->IsLastEntry())
        return FALSE;

    // Optimization: a null name filter matches with everything.
    if (!NameFilter)
        return TRUE;

    FileNameData = GetFileName(Key);
    RtlInitEmptyUnicodeString(&FileNameString,
                              FileNameData->FileName,
                              ((FileNameData->FileNameLength) * sizeof(WCHAR)));
    FileNameString.Length = FileNameString.MaximumLength;

    if (IgnoreCase)
    {
        /* Note: if we want to do case-insensitive searching, we must make
         * NameFilter all uppercase.
         *
         * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-_fsrtl_advanced_fcb_header-fsrtlisnameinexpression
        */
        NTSTATUS Status = DiskVolume->UpcaseUnicodeString(NameFilter);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Failed to upcase name filter! Performing case sensitive matching...\n");
            IgnoreCase = FALSE;
        }
    }

    return NtfsIsNameInExpression(NameFilter,
                                  &FileNameString,
                                  IgnoreCase,
                                  NULL);
}

_Ret_maybenull_
PBTreeKey
FileRecord::Directory::GetShortNameKey(
    _In_ PBTreeKey Key,
    _In_ BOOLEAN SkipNonShortNames)
{
    /* Search file tree for the next entry with the same file record
     * number (FRN).
     *
     * NOTE: I have seen short file name entries 3+ keys after
     * the long file name entry, but never before the long name entry
     * (see: system32). Most of the time, it's the next key.
     *
     * If you do observe a short file name entry before the long file
     * name entry, please update the search algorithm.
     */

    PBTreeKey FoundKey;
    PFILE_NAME FileNameData;
    ULONGLONG TargetSegmentNumber;

    // If this is a dummy key, there is no short name
    if (Key->IsLastEntry())
    {
        DPRINT1("Tried to find short name for a dummy key!\n");
        DPRINT1("FIXME: Rework whatever algorithm to prevent this.\n");
        return NULL;
    }

    // If the key is already a legal short name, there isn't another short name
    FileNameData = GetFileName(Key);
    if (IsNameLegalDOS8Dot3(FileNameData->FileName, FileNameData->FileNameLength))
        return NULL;

    TargetSegmentNumber = GetSegmentNumberFromFileReference(FileRef(Key));
    FoundKey = Key->NextInTree();

    /* This algorithm does not go back to search from the beginning of the tree.
     * If you observe a short name bug, this is probably it.
     */
    while (FoundKey)
    {
        if (!FoundKey->IsLastEntry() &&
            (!SkipNonShortNames || (FoundKey->Flags & DIR_KEY_8DOT3)))
        {
            FileNameData = GetFileName(FoundKey);
            if (GetSegmentNumberFromFileReference(FileRef(FoundKey)) == TargetSegmentNumber
                && IsNameLegalDOS8Dot3(FileNameData->FileName, FileNameData->FileNameLength))
            {
                return FoundKey;
            }
        }
        FoundKey = FoundKey->NextInTree();
    }

    /* If we don't find the short name, no short file name was generated.
     * This is not necessarily an error.
     */

    return NULL;
}

FileRecord::Directory::Directory(
    _In_ PVolume DiskVolume)
{
    this->DiskVolume = DiskVolume;
}
