#ifdef __cplusplus
class FileRecord : public IUsaProtected
{
public:
    PFILE_RECORD_SEGMENT_HEADER Header = nullptr;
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
        _In_ UsaAction Action);

    NTSTATUS
    FindFile(
        _Inout_ PUNICODE_STRING FileName,
        _Out_ PULONGLONG FileRecordNumber);
    NTSTATUS
    FindNextFile(
        _In_ BOOLEAN RestartScan,
        _Inout_opt_ PUNICODE_STRING FileNameFilter,
        _Outptr_ PFILE_NAME* Name,
        _Outptr_result_maybenull_ PFILE_NAME* ShortName);
    VOID
    RetryOnNextFile();

    // ./find.cpp
    NTSTATUS
    GetAttribute(
        _In_ ATTRIBUTE_TYPE_CODE Type,
        _In_opt_z_ PCWSTR Name,
        _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute);
    NTSTATUS
    GetResidentAttributeData(
        _In_ ATTRIBUTE_TYPE_CODE Type,
        _In_opt_z_ PWSTR Name,
        _Outptr_ PUCHAR *Data);
    NTSTATUS
    FindNonResidentData(
        _In_ PATTRIBUTE_RECORD_HEADER DataAttr,
        _Outptr_result_maybenull_ PNTFS_EXTENT* ExtentList);
    NTSTATUS
    FindNonResidentData(
        _In_ ATTRIBUTE_TYPE_CODE Type,
        _In_opt_z_ PWSTR Name,
        _Outptr_result_maybenull_ PNTFS_EXTENT* ExtentList);

    // ./copy.cpp
    NTSTATUS
    CopyData(
        _In_ ATTRIBUTE_TYPE_CODE Type,
        _In_opt_z_ PWSTR Name,
        _Out_writes_bytes_(*Length) PUCHAR Buffer,
        _Inout_ PULONGLONG Length,
        _In_ ULONGLONG Offset = 0);
    NTSTATUS
    CopyData(
        _In_ PATTRIBUTE_RECORD_HEADER Attr,
        _Out_writes_bytes_(*Length) PUCHAR Buffer,
        _Inout_ PULONGLONG Length,
        _In_ ULONGLONG Offset = 0);

    // ./write.cpp
    NTSTATUS
    WriteAttributeData(
    _In_ ATTRIBUTE_TYPE_CODE AttrType,
    _In_opt_z_ PWSTR StreamName,
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _Inout_ PULONGLONG Offset);

    NTSTATUS
    WriteAttributeData(
        _Inout_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
        _In_reads_bytes_(*Length) PUCHAR Buffer,
        _Inout_ PULONGLONG Length,
        _Inout_ PULONGLONG Offset);

    NTSTATUS
    SetAttributeDataSize(
        _Inout_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
        _In_ ULONGLONG NewDataSize);

private:
    class Directory;
    Directory* DirectoryIndex = nullptr;
    PVolume DiskVolume;

    // ./write.cpp
    NTSTATUS
    UpdateResidentData(
        _Inout_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
        _In_reads_bytes_(*Length) PUCHAR Buffer,
        _Inout_ PULONGLONG Length,
        _In_ ULONGLONG Offset = 0);
    NTSTATUS
    UpdateNonResidentData(
        _In_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
        _In_reads_bytes_(*Length) PUCHAR Buffer,
        _Inout_ PULONGLONG Length,
        _In_ ULONGLONG Offset = 0);
};

class FileRecord::Directory : public IUsaProtected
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
        _In_ BOOLEAN RestartScan,
        _Inout_opt_ PUNICODE_STRING FileNameFilter,
        _Outptr_ PFILE_NAME* Name,
        _Outptr_result_maybenull_ PFILE_NAME* ShortName);
    VOID
    RetryOnNextFile();

    // ./editdir.cpp
    NTSTATUS
    AddFileToDirectory(
        _In_ PFILE_NAME FileToAdd);
    NTSTATUS
    RemoveFileFromDirectory(
        _In_ PBTreeKey FileToRemove);

private:
    PVolume DiskVolume;
    BTreeNode RootNode;
    PBTreeKey CurrentKey = NULL;
    BOOLEAN RetryOnNextFilePending = FALSE;
    // TODO: Consider removing
    BOOLEAN ShortNamesMarked = FALSE;

    // ./directory.cpp
    NTSTATUS
    Fixup(
        _In_ UsaAction Action,
        _Inout_ PMULTI_SECTOR_HEADER Record);
    NTSTATUS
    CreateNode(
        _In_ PFileRecord File,
        _In_ PATTRIBUTE_RECORD_HEADER IndexAllocationAttribute,
        _Inout_ PBTreeKey ParentNodeKey);
    NTSTATUS
    LoadRootNode(
        _In_ PFileRecord File,
        _Inout_ PBTreeNode Node);
    NTSTATUS
    LoadNodeEntries(
        _In_ PFileRecord File,
        _In_opt_ PATTRIBUTE_RECORD_HEADER IndexAllocation,
        _In_reads_bytes_(HeaderBytes) const INDEX_HEADER* Header,
        _In_ ULONG HeaderBytes,
        _Inout_ PBTreeNode Node,
        _In_opt_ PBTreeKey ParentKey);
    BOOLEAN
    DoesFileNameMatch(
        _Inout_opt_ PUNICODE_STRING NameFilter,
        _In_ PBTreeKey Key,
        _In_ BOOLEAN IgnoreCase = TRUE);
    _Ret_maybenull_
    PBTreeKey
    GetShortNameKey(
        _In_ PBTreeKey Key,
        _In_ BOOLEAN SkipNonShortNames = TRUE);

    // ./find.cpp
    _Ret_maybenull_
    PBTreeKey
    FindKeyInNode(
        _Inout_ PUNICODE_STRING FileName,
        _In_opt_ PBTreeKey Key);

    // ./util.cpp
    BOOLEAN
    IsLegalShortNameCharacterW(
        _In_ WCHAR Char);
    BOOLEAN
    IsLegal8Dot3ShortName(
        _In_reads_(Length) PWSTR Buffer,
        _In_ USHORT Length);
};
#endif // __cplusplus
