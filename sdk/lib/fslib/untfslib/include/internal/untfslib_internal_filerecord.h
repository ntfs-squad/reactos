#ifdef __cplusplus
class FileRecord : public IFixupProtected
{
public:
    PFileRecordHeader Header = nullptr;
    PUCHAR Data = NULL;

    // ./filerecord.cpp
    FileRecord(_In_ PVolume DiskVolume);
    ~FileRecord();
    NTSTATUS
    Initialize();
    NTSTATUS
    Verify();
    NTSTATUS
    Fixup(
        _In_ FixupAction Action);

    NTSTATUS
    FindFile(
        _Inout_ PUNICODE_STRING FileName,
        _Out_ PULONGLONG FileRecordNumber);
    NTSTATUS
    FindNextFile(
        _In_ BOOL RestartScan,
        _Inout_opt_ PUNICODE_STRING FileNameFilter,
        _Outptr_ PFileNameEx* Name,
        _Outptr_result_maybenull_ PFileNameEx* ShortName);
    VOID
    RetryOnNextFile();

    // ./find.cpp
    PAttribute
    GetAttribute(
        _In_ AttributeType Type,
        _In_opt_ PCWSTR Name);
    NTSTATUS
    GetAttributeData(
        _In_ AttributeType Type,
        _In_opt_ PWSTR Name,
        _Out_ PUCHAR *Data);
    PDataRun
    FindNonResidentData(
        _In_ PAttribute DataAttr);
    PDataRun
    FindNonResidentData(
        _In_ AttributeType Type,
        _In_opt_ PWSTR Name);

    // ./copy.cpp
    NTSTATUS
    CopyData(
        _In_ AttributeType Type,
        _In_opt_ PWSTR Name,
        _In_ PUCHAR Buffer,
        _Inout_ PULONGLONG Length,
        _In_ ULONGLONG Offset = 0);
    NTSTATUS
    CopyData(
        _In_ PAttribute Attr,
        _In_ PUCHAR Buffer,
        _Inout_ PULONGLONG Length,
        _In_ ULONGLONG Offset = 0);

    // ./write.cpp
    NTSTATUS
    WriteFileData(
        _In_ AttributeType AttrType,
        _In_opt_ PWSTR StreamName,
        _In_ PUCHAR Buffer,
        _Inout_ PULONG Length,
        _In_ PLARGE_INTEGER Offset);
    NTSTATUS
    UpdateResidentData(
        _In_ PAttribute TargetAttribute,
        _In_ PUCHAR Buffer,
        _In_ PULONG Length,
        _In_ ULONGLONG Offset = 0);

private:
    class Directory;
    Directory* DirectoryIndex = nullptr;
    PVolume DiskVolume;

    // ./write.cpp
    NTSTATUS
    UpdateNonResidentData(
        _In_ PAttribute TargetAttribute,
        _In_ PUCHAR Buffer,
        _In_ PULONG Length,
        _In_ ULONGLONG Offset = 0);
};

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
    FindNextFile(
        _In_ BOOL RestartScan,
        _Inout_opt_ PUNICODE_STRING FileNameFilter,
        _Outptr_ PFileNameEx* Name,
        _Outptr_result_maybenull_ PFileNameEx* ShortName);
    VOID
    RetryOnNextFile();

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
    BOOL RetryOnNextFilePending = FALSE;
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
    IsEligibleForEnumeration(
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
