#ifdef __cplusplus
class FileRecord::Directory : public IFixupProtected
{
public:
    // ./directory.cpp
    Directory(
        _In_ PVolume DiskVolume);
    NTSTATUS
    LoadDirectory(
        _In_ PFileRecord File);

    // ./find.cpp
    NTSTATUS
    FindFile(
        _Inout_ PUNICODE_STRING FileName,
        _Out_ PULONGLONG FileRecordNumber);

    // ./get.cpp
    NTSTATUS
    GetFileBothDirInfo(
        _In_ BOOLEAN ReturnSingleEntry,
        _In_ BOOLEAN RestartScan,
        _In_opt_ PUNICODE_STRING FileNameFilter,
        _Inout_ PFILE_BOTH_DIR_INFORMATION Buffer,
        _Inout_ PULONG BufferLength);

    // ./editdir.cpp
    NTSTATUS
    AddFileToDirectory(
        _In_ PFileNameEx FileToAdd);
    NTSTATUS
    RemoveFileFromDirectory(
        _In_ PBTreeKey FileToRemove);

private:
    PVolume DiskVolume;
    BTreeNode RootNode;
    PBTreeKey CurrentKey = NULL;
    // TODO: Consider removing
    BOOL ShortNamesMarked = FALSE;

    // ./directory.cpp
    NTSTATUS
    Fixup(
        _In_ FixupAction Action,
        _In_ PNtfsRecordHeader Header);
    NTSTATUS
    CreateNode(
        _In_ PFileRecord File,
        _In_ PAttribute IndexAllocationAttribute,
        _Inout_ PBTreeKey ParentNodeKey);
    NTSTATUS
    LoadRootNode(
        _In_ PFileRecord File,
        _Inout_ PBTreeNode Node);
    NTSTATUS
    LoadNodeEntries(
        _In_ PFileRecord File,
        _In_opt_ PAttribute IndexAllocation,
        _In_ const IndexNodeHeader* Header,
        _In_ ULONG HeaderBytes,
        _Inout_ PBTreeNode Node,
        _In_opt_ PBTreeKey ParentKey);
    BOOLEAN
    DoesFileNameMatch(
        PUNICODE_STRING NameFilter,
        PBTreeKey Key,
        BOOLEAN IgnoreCase = TRUE);
    PBTreeKey
    GetShortNameKey(
        _In_ PBTreeKey Key,
        _In_ BOOLEAN SkipNonShortNames = TRUE);

    // ./find.cpp
    PBTreeKey
    FindKeyInNode(
        PUNICODE_STRING FileName,
        PBTreeKey Key);

    // ./get.cpp
    BOOLEAN
    IsEligibleForFileDir(
        PBTreeKey Key,
        PUNICODE_STRING FileNameFilter);

    // ./util.cpp
    BOOLEAN
    IsLegalShortNameCharacterW(
        _In_ WCHAR Char);
    BOOLEAN
    IsLegal8Dot3ShortName(
        _In_ PWSTR Buffer,
        _In_ USHORT Length);
};
#endif // __cplusplus
