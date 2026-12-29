

// TODO: Maybe we should remove this if NTFS_DEBUG isn't defined?
#include <debug.h>
#define NTFS_DEBUG
#ifdef NTFS_DEBUG

static inline void PrintNTFSBootSector(_In_ PBOOT_SECTOR PartBootSector)
{
    DbgPrint("OEM ID            %s\n", PartBootSector->OEM_ID);
    DbgPrint("Bytes per sector  %ld\n", PartBootSector->BytesPerSector);
    DbgPrint("Sectors/cluster   %ld\n", PartBootSector->SectorsPerCluster);
    DbgPrint("Sectors per track %ld\n", PartBootSector->SectorsPerTrack);
    DbgPrint("Number of heads   %ld\n", PartBootSector->NumberOfHeads);
    DbgPrint("Sectors in volume %ld\n", PartBootSector->SectorsInVolume);
    DbgPrint("LCN for $MFT      %ld\n", PartBootSector->MFTLCN);
    DbgPrint("LCN for $MFT_MIRR %ld\n", PartBootSector->MFTMirrLCN);
    DbgPrint("Clusters/MFT Rec  %d\n", PartBootSector->ClustersPerFileRecord);
    DbgPrint("Clusters/IndexRec %d\n", PartBootSector->ClustersPerIndexRecord);
    DbgPrint("Serial number     0x%X\n", PartBootSector->SerialNumber);
};

static inline void PrintUpCaseTable(_In_reads_bytes_(Length) PUCHAR UpCaseData,
                                    _In_ ULONG Length)
{
    DbgPrint("Offset | Value\n");
    for (ULONG i = 0; i < Length; i += 2)
    {
        DbgPrint("0x%2X   | %C\n", i, static_cast<WCHAR>(UpCaseData[i]));
    }
}

static inline void PrintAttrDefTable(_In_ PFileRecord AttrDef)
{
    PAttrDefEntry TableEntry;
    PUCHAR Buffer;
    PATTRIBUTE_RECORD_HEADER DataAttr;

    NTSTATUS Status = AttrDef->GetAttribute($DATA, NULL, &DataAttr);
    if (!NT_SUCCESS(Status))
        return;
    LONGLONG AttrDefDataSize = DataAttr->Form.Nonresident.FileSize;
    Buffer = new(NtfsNonPagedPool) UCHAR[AttrDefDataSize];
    AttrDef->ReadAttributeData(DataAttr,
                               Buffer,
                               &AttrDefDataSize,
                               0);
    ULONG MaxIndex = DataAttr->Form.Nonresident.FileSize / sizeof(AttrDefEntry);
    TableEntry = reinterpret_cast<PAttrDefEntry>(Buffer);

    DbgPrint(" Type  | Name                       | Flags | Min  | Max  \n");
    DbgPrint("==========================================================\n");
    for (ULONG i = 0; i < MaxIndex; i++)
    {
        DbgPrint(" 0x%03X | %-26S | 0x%02X  | 0x%02X | 0x%X\n",
                 TableEntry->AttributeType,
                 TableEntry->Label,
                 TableEntry->Flags,
                 TableEntry->MinimumSize,
                 TableEntry->MaximumSize);
        // Move onto the next element
        TableEntry++;
    }
    delete[] Buffer;
}

static inline void PrintFileRecordHeader(_In_ PFILE_RECORD_SEGMENT_HEADER FRH)
{
    DbgPrint("MFT Record Number: %ld\n", FRH->UpdateSequenceArray.FileRecordNumber);
}

static inline void PrintAttributeHeader(_In_ PATTRIBUTE_RECORD_HEADER Attr)
{
    DbgPrint("Attribute Type:         0x%X\n", Attr->TypeCode);
    DbgPrint("Record Length:          %ld\n", Attr->RecordLength);
    DbgPrint("Form Code:              %ld\n", Attr->FormCode);
    DbgPrint("Name Length:            %ld\n", Attr->NameLength);
    DbgPrint("Name Offset:            %ld\n", Attr->NameOffset);
    DbgPrint("Flags:                  0x%X\n", Attr->Flags);
    DbgPrint("Instance:               %ld\n", Attr->Instance);
    if (!(Attr->FormCode))
    {
        DbgPrint("Value Length:            %ld\n", Attr->Form.Resident.ValueLength);
        DbgPrint("Value Offset:            0x%X\n", Attr->Form.Resident.ValueOffset);
        DbgPrint("Indexed Flag:            %ld\n", Attr->Form.Resident.Indexed);
    }
    else
    {
        DbgPrint("Lowest VCN:             %ld\n", Attr->Form.Nonresident.LowestVcn);
        DbgPrint("Highest VCN:            %ld\n", Attr->Form.Nonresident.HighestVcn);
        DbgPrint("Mapping Pairs Offset:   %ld\n", Attr->Form.Nonresident.MappingPairsOffset);
        DbgPrint("Compression Unit Shift: %ld\n", Attr->Form.Nonresident.CompressionUnitShift);
        DbgPrint("Allocated Size:         %ld\n", Attr->Form.Nonresident.AllocatedLength);
        DbgPrint("Data Size:              %ld\n", Attr->Form.Nonresident.FileSize);
        DbgPrint("Initialized Data Size:  %ld\n", Attr->Form.Nonresident.ValidDataLength);
    }
}

static inline void PrintFilenameAttrHeader(_In_ PFILE_NAME Attr)
{
    ULONGLONG SegmentNumber = GetSegmentNumberFromFileReference(Attr->ParentDirectory);
    USHORT SequenceNumber = Attr->ParentDirectory.SequenceNumber;

    DbgPrint("Parent Dir FRN:   %ld\n", SegmentNumber);
    DbgPrint("Parent Dir SQN:   %ld\n", SequenceNumber);
    DbgPrint("Creation Time:    %I64d\n", Attr->CreationTime.QuadPart);
    DbgPrint("Last Write Time:  %I64d\n", Attr->LastWriteTime.QuadPart);
    DbgPrint("Change Time:      %I64d\n", Attr->ChangeTime.QuadPart);
    DbgPrint("Last Access Time: %I64d\n", Attr->LastAccessTime.QuadPart);
    DbgPrint("Allocated Size:   %ld\n", Attr->AllocatedSize);
    DbgPrint("Data Size:        %ld\n", Attr->FileSize);
    DbgPrint("Flags:            0x%X\n", Attr->FileAttributes);
    DbgPrint("Filename:        \"%S\"\n", Attr->FileName);
}

static inline void PrintStdInfoEx(_In_ PSTANDARD_INFORMATION StdInfo)
{
    DbgPrint("Change Time:      %I64d\n", StdInfo->ChangeTime.QuadPart);
    DbgPrint("Last Access Time: %I64d\n", StdInfo->LastAccessTime.QuadPart);
    DbgPrint("Last Write Time:  %I64d\n", StdInfo->LastWriteTime.QuadPart);
    DbgPrint("Creation Time:    %I64d\n", StdInfo->CreationTime.QuadPart);
}

static inline void PrintIndexRootEx(_In_ PINDEX_ROOT IndexRootData)
{
    DbgPrint("Attribute Type:            0x%X\n", IndexRootData->AttributeType);
    DbgPrint("Collation Rule:            0x%X\n", IndexRootData->CollationRule);
    DbgPrint("Bytes per Index Record:    %ld\n", IndexRootData->BytesPerIndexRec);
    DbgPrint("Clusters per Index Record: %ld\n", IndexRootData->ClusPerIndexRec);
}

#define PrintFlag(Item, Flag, FlagName) if(Item & Flag) DbgPrint("    %s\n", FlagName)
static inline void PrintFileCreateOptions(_In_ UINT8 Disposition, _In_ ULONG CreateOptions)
{
    switch (Disposition)
    {
    case FILE_SUPERSEDE:
        DbgPrint("Disposition: FILE_SUPERSEDE\n");
        break;
    case FILE_CREATE:
        DbgPrint("Disposition: FILE_CREATE\n");
        break;
    case FILE_OPEN:
        DbgPrint("Disposition: FILE_OPEN\n");
        break;
    case FILE_OPEN_IF:
        DbgPrint("Disposition: FILE_OPEN_IF\n");
        break;
    case FILE_OVERWRITE:
        DbgPrint("Disposition: FILE_OVERWRITE\n");
        break;
    case FILE_OVERWRITE_IF:
        DbgPrint("Disposition: FILE_OVERWRITE_IF\n");
        break;
    default:
        DbgPrint("Disposition: UNKNOWN\n");
        break;
    }

    DbgPrint("Create Options Flags:\n");
    PrintFlag(CreateOptions, FILE_DIRECTORY_FILE, "FILE_DIRECTORY_FILE");
    PrintFlag(CreateOptions, FILE_NON_DIRECTORY_FILE, "FILE_NON_DIRECTORY_FILE");
    PrintFlag(CreateOptions, FILE_WRITE_THROUGH, "FILE_WRITE_THROUGH");
    PrintFlag(CreateOptions, FILE_SEQUENTIAL_ONLY, "FILE_SEQUENTIAL_ONLY");
    PrintFlag(CreateOptions, FILE_RANDOM_ACCESS, "FILE_RANDOM_ACCESS");
    PrintFlag(CreateOptions, FILE_NO_INTERMEDIATE_BUFFERING, "FILE_NO_INTERMEDIATE_BUFFERING");
    PrintFlag(CreateOptions, FILE_SYNCHRONOUS_IO_ALERT, "FILE_SYNCHRONOUS_IO_ALERT");
    PrintFlag(CreateOptions, FILE_SYNCHRONOUS_IO_NONALERT, "FILE_SYNCHRONOUS_IO_NONALERT");
    PrintFlag(CreateOptions, FILE_CREATE_TREE_CONNECTION, "FILE_CREATE_TREE_CONNECTION");
    PrintFlag(CreateOptions, FILE_COMPLETE_IF_OPLOCKED, "FILE_COMPLETE_IF_OPLOCKED");
    PrintFlag(CreateOptions, FILE_NO_EA_KNOWLEDGE, "FILE_NO_EA_KNOWLEDGE");
    PrintFlag(CreateOptions, FILE_OPEN_REPARSE_POINT, "FILE_OPEN_REPARSE_POINT");
    PrintFlag(CreateOptions, FILE_DELETE_ON_CLOSE, "FILE_DELETE_ON_CLOSE");
    PrintFlag(CreateOptions, FILE_OPEN_BY_FILE_ID, "FILE_OPEN_BY_FILE_ID");
    PrintFlag(CreateOptions, FILE_OPEN_FOR_BACKUP_INTENT, "FILE_OPEN_FOR_BACKUP_INTENT");
    // PrintFlag(CreateOptions, FILE_OPEN_REQUIRING_OPLOCK, "FILE_OPEN_REQUIRING_OPLOCK");
    PrintFlag(CreateOptions, FILE_RESERVE_OPFILTER, "FILE_RESERVE_OPFILTER");
}
#undef PrintFlag

static void PrintBTreeNode(_In_ PBTreeNode Node, _In_ ULONG Depth);

static void PrintBTreeKey(_In_ PBTreeKey Key, _In_ ULONG Depth)
{
    for (ULONG i = 0; i < Depth; i++)
        DbgPrint("    ");

    if (!Key->IsLastEntry())
    {
        UNICODE_STRING FileName;
        FileName.Length = GetFileName(Key)->FileNameLength * sizeof(WCHAR);
        FileName.MaximumLength = FileName.Length;
        FileName.Buffer = GetFileName(Key)->FileName;
        DbgPrint("|===%wZ (MFT ID: %I64u, Name flags: 0x%X)\n",
                 &FileName,
                 GetSegmentNumberFromFileReference(FileRef(Key)),
                 GetFileName(Key)->Flags);
    }
    else
    {
        DbgPrint("L===(Dummy Key)\n");
    }

    // Is there a child node?
    if (Key->ChildNode)
        PrintBTreeNode(Key->ChildNode, (Depth + 1));
}

static void PrintBTreeNode(_In_ PBTreeNode Node, _In_ ULONG Depth)
{
    PBTreeKey CurrentKey = Node->FirstKey;
    while(CurrentKey)
    {
        PrintBTreeKey(CurrentKey, Depth);
        CurrentKey = CurrentKey->NextKey;
    }
}

#define PrintFileTree(RootNode) do { DbgPrint("Index Root\n"); PrintBTreeNode(RootNode, 0); } while (0)

#endif // NTFS_DEBUG
