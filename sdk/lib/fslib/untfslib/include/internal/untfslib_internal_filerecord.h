#ifdef __cplusplus
class FileRecord : public IFixupProtected
{
public:
    PFileRecordHeader Header;
    PUCHAR Data = NULL;

    // ./filerecord.cpp
    FileRecord(_In_ PVolume DiskVolume);
    ~FileRecord();
    NTSTATUS
    Initialize();
    NTSTATUS
    Fixup(
        _In_ FixupAction Action);

    NTSTATUS
    FindFile(
        _Inout_ PUNICODE_STRING FileName,
        _Out_ PULONGLONG FileRecordNumber);
    NTSTATUS
    GetFileBothDirInfo(
        _In_ BOOLEAN ReturnSingleEntry,
        _In_ BOOLEAN RestartScan,
        _In_opt_ PUNICODE_STRING FileNameFilter,
        _Inout_ PFILE_BOTH_DIR_INFORMATION Buffer,
        _Inout_ PULONG BufferLength);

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
#endif // __cplusplus
