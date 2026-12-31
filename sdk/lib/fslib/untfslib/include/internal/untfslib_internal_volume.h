#ifdef __cplusplus
class FileRecord;
typedef FileRecord* PFileRecord;

typedef class Volume
{
public:
    NtfsVersion Version;
    ULONG  BytesPerSector;
    UINT8  SectorsPerCluster;
    UINT32 ClustersInVolume;
    INT8   ClustersPerIndexRecord;
    UINT64 SerialNumber;
    ULONG Flags;
    ULONG OpenHandleCount;
    NtfsConfiguration Configuration;
    NtfsDevice Device;

    ~Volume();
    ULONG
    GetFileRecordSize() const;
    NTSTATUS
    ReadFileRecord(
        _In_ ULONGLONG FileRecordNumber,
        _Outptr_ PFileRecord* File);
    NTSTATUS
    GetFileRecordFromQuery(
        _In_z_ PWCHAR Query,
        _Outptr_ PFileRecord* File,
        _Out_ PATTRIBUTE_TYPE_CODE RequestedType,
        _Outptr_result_maybenull_ PWSTR* RequestedStream);
    NTSTATUS
    GetMftInformation(
        _Out_ PNtfsMasterFileTableInfo MftInformation) const;
    NTSTATUS
    GetLfsClientVersion(
        _Out_ PNtfsLfsClientVersion ClientVersion) const;
    NTSTATUS
    WriteFileRecord(
        _Inout_ PFileRecord File);

    /**
     * Gets an attribute type value from the name of the attribute. This
     * performs a lookup against the $AttrDef metadata file on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    GetAttributeTypeFromName(
        _Inout_z_ PWSTR AttributeTypeName,
        _Out_ PATTRIBUTE_TYPE_CODE Type);

    /**
     * Gets the number of free clusters in the volume. This reads from the
     * $Bitmap metadata file on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    GetFreeClusters(
        _Out_ PULONGLONG FreeClusters);

    /**
     * Converts a UNICODE_STRING to uppercase using the code page stored on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    UpcaseUnicodeString(
        _Inout_ PUNICODE_STRING String);

    /**
     * Converts a 16-bit string to uppercase using the code page stored on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    UpcaseWideString(
        _Inout_updates_(CharacterCount) PWSTR WideString,
        _In_ ULONG CharacterCount);

    /**
     * Gets the volume label as a 16-bit string and its length in bytes.
     * This reads from the $Volume metadata file on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    GetVolumeLabel(
        _Out_writes_bytes_(*Length) PWSTR VolumeLabel,
        _Inout_ PUSHORT Length);

    /**
     * Sets the volume label from a 16-bit string and its length in bytes.
     * This writes to the $Volume metadata file on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    SetVolumeLabel(
        _In_reads_bytes_(Length) PWSTR VolumeLabel,
        _In_ ULONG Length);

    /**
     * Copies a specified number of bytes into a buffer from the volume at a
     * given offset. The offset and length do not have to be sector aligned.
     *
     * @param Offset
     * The offset, in bytes, to begin copying data from the volume.
     *
     * @param Length
     * The number of bytes to copy from the volume.
     *
     * @param Buffer
     * The buffer to copy data from the volume into.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    ReadVolume(
        _In_ LONGLONG Offset,
        _In_ LONGLONG Length,
        _Out_writes_bytes_all_(Length) PVOID Buffer);

    /**
     * Writes a specified number of bytes to the volume at a given offset. The
     * offset and length do not have to be sector aligned.
     *
     * @param Offset
     * The offset, in bytes, to begin writing data to the volume.
     *
     * @param Length
     * The number of bytes to write to the volume.
     *
     * @param Buffer
     * The buffer containing the data to write to the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    WriteVolume(
        _In_ LONGLONG Offset,
        _In_ LONGLONG Length,
        _In_reads_bytes_(Length) const VOID* Buffer);
    NTSTATUS
    Initialize(
        _In_ const BOOT_SECTOR* PartitionBootSector,
        _In_opt_ PNtfsConfiguration Configuration);
    NTSTATUS
    IsDirty(
        _Out_ PBOOLEAN Dirty);
    NTSTATUS
    SetDirty(
        _In_ BOOLEAN Dirty);

private:
    class MasterFileTable;
    class LogFileService;
    MasterFileTable* Mft = nullptr;
    LogFileService* Lfs = nullptr;
    NTSTATUS UpcaseStatus = STATUS_NOT_FOUND;
    PWCHAR UpcaseTable = nullptr;

    NTSTATUS
    GetAttributeFromFileRecordNumber(
        _In_ ATTRIBUTE_TYPE_CODE Type,
        _In_opt_z_ PWSTR Name,
        _In_ ULONGLONG FileRecordNumber,
        _Outptr_ PFileRecord* TargetFile,
        _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute);
    NTSTATUS
    LoadUpcaseTable();
} *PVolume;

class Volume::MasterFileTable
{
public:
    ULONG FileRecordSize;
    UINT64 MFTLCN;
    UINT64 MFTMirrLCN;
    UINT64 MFTZoneEndLCN;

    MasterFileTable(
        _In_ PVolume TargetVolume,
        _In_ UINT64 MFTLCN,
        _In_ UINT64 MFTMirrLCN,
        _In_ INT8 ClustersPerFileRecord);
    ~MasterFileTable();
    NTSTATUS
    InitializeMft(
        _In_ BOOLEAN AttemptedMftRecovery = FALSE);
    NTSTATUS
    WriteFileRecordToMFT(
        _Inout_ PFileRecord File);
    NTSTATUS
    ReadFileRecord(
        _In_ ULONGLONG FileRecordNumber,
        _Outptr_ PFileRecord* File,
        _In_ BOOLEAN MftMirrorPass = FALSE);
    NTSTATUS
    GetFileRecordFromQuery(
        _In_z_ PWCHAR Query,
        _Outptr_ PFileRecord* File,
        _Out_ PATTRIBUTE_TYPE_CODE RequestedType,
        _Outptr_result_maybenull_ PWSTR* RequestedStream);
    NTSTATUS
    GetAttributeFromFileRecordNumber(
        _In_ ATTRIBUTE_TYPE_CODE Type,
        _In_opt_z_ PWSTR Name,
        _In_ ULONGLONG FileRecordNumber,
        _Outptr_ PFileRecord* TargetFile,
        _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute);

private:
    PVolume DiskVolume;
    PFileRecord MFTFile = nullptr;
    PFileRecord MFTMirrFile = nullptr;

    NTSTATUS
    AttemptMftRecovery();
    ULONGLONG
    CalculateMftZoneEndLCN();
    NTSTATUS
    IsFileRecordNumberInUse(
        _In_ ULONGLONG FileRecordNumber,
        _Out_ PBOOLEAN InUse);
};
#endif // __cplusplus
