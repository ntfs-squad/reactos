#include <ndk/iotypes.h>
#include <ndk/rtlfuncs.h>

#include "untfslib.h"
#include "untfslib_internal_alloc.h"

/* Private macros */
#define ROUND_UP(N, S) ((((N) + (S) - 1) / (S)) * (S))
#define ULONG_ROUND_UP(x) ROUND_UP((x), (sizeof(ULONG)))

#define BytesPerCluster(Volume) (Volume->BytesPerSector * Volume->SectorsPerCluster)
#define FileRef(Key) ((Key)->Entry->Data.Directory.IndexedFile)
#define FileRecordIsDirectory(_File) \
    (!!(_File->Header->Flags & FR_IS_DIRECTORY))
#define IsFileRecordInMFTMirr(FileRecordNumber) \
    ((FileRecordNumber) < max(4u, BytesPerCluster(DiskVolume) / FileRecordSize))
#define LONGLONG_SIGN_EXTEND(Number, Bytes) \
    (Number << ((sizeof(LONGLONG) - Bytes) * 8)) >> ((sizeof(LONGLONG) - Bytes) * 8)
#define BytesPerIndexRecord(DiskVolume) \
    (BytesPerCluster(DiskVolume) * DiskVolume->ClustersPerIndexRecord)

#define MFTDiskOffset (MFTLCN * BytesPerCluster(DiskVolume))
#define MFTMirrDiskOffset (MFTMirrLCN * BytesPerCluster(DiskVolume))
#define FileRecordOffset(FileRecordNumber) (FileRecordNumber * FileRecordSize)
#define GetOffset(LCN) (LCN * BytesPerCluster(DiskVolume))
#define GetRunSize(Run) (Run->Length * BytesPerCluster(DiskVolume))

#define GetFileName(Key) \
    ((PFileNameEx)((Key)->Entry->IndexStream))
#define GetVCN(NodeKey) \
    (PULONGLONG)(NodeKey->Entry + NodeKey->Entry->EntryLength - sizeof(ULONGLONG))

// Hack for now so I know what maps to what
#define GetIndexEntryVCN(IndexEntry) *GetVCN(IndexEntry)

// Calculates start of Index Buffer relative to the index allocation, given the node's VCN
#define GetAllocationOffsetFromVCN(VCN) \
(BytesPerIndexRecord(DiskVolume) < BytesPerCluster(DiskVolume)) ? \
(VCN * (DiskVolume->BytesPerSector)) : \
(VCN * BytesPerCluster(DiskVolume))

#define IsLowercaseCharacterW(wchar) ((wchar) >= L'a' && (wchar) <= L'z')
#define IsDotOrDotDotDirW(Buffer, Length) \
    Buffer[0] == L'.' \
    ? Length == sizeof(WCHAR) || (Buffer[1] == L'.' && Length == 2 * sizeof(WCHAR)) \
    : FALSE

#define DIR_KEY_8DOT3 1

#define GetWStrLength(x) ((x) * sizeof(WCHAR))
#define MAX_SHORTNAME_LENGTH 12
#define GetSubnodeVCN(Entry) (PULONGLONG)((ULONG_PTR)Entry + Entry->EntryLength - 8)

// Macro to get data pointer from a resident attribute pointer.
#define GetResidentDataPointer(Attrib) (char*)(((ULONG_PTR)Attrib) + \
                                               (Attrib->Resident.DataOffset))

// Macro to free memory from data run.
#define FreeDataRun(x) while(x) { \
    PDataRun tmp = x->NextRun;    \
    delete x;                     \
    x = tmp;                      \
}

// Macros to get values from a file reference
#define GetFRNFromFileRef(x) (x & 0xFFFFFFFFFFFF)
#define GetSQNFromFileRef(x) ((x << 48) >> 48) & 0xFFFF
#define GetNamePointer(x) (((char*)x) + (x->NameOffset))
#define GetAttributeDataSize(Attribute1) \
Attribute1->IsNonResident ? Attribute1->NonResident.DataSize : Attribute1->Resident.DataLength

#define NUMBER_OF_UPCASE_ENTRIES 0x10000

#ifdef __cplusplus
extern "C" {
#endif

VOID
NtfsAssertPagedCode(VOID);

NTSTATUS
NtfsReadVolume(_In_    PNtfsDevice Device,
               _In_    ULONGLONG Offset,
               _In_    ULONGLONG Length,
               _Inout_ PUCHAR Buffer);

NTSTATUS
NtfsWriteVolume(_In_    PNtfsDevice Device,
                _In_    ULONGLONG Offset,
                _In_    ULONGLONG Length,
                _Inout_ PUCHAR Buffer);

#ifdef __cplusplus
}
#endif

// =========================
// NTFS Memory Tags
// =========================
// HACK: These should probably only be in *km target.

#ifndef TAG_NTFS
#define TAG_NTFS 'NTFS'
#endif
#ifndef TAG_MFT
#define TAG_MFT '$MFT'
#endif
#ifndef TAG_FILE_RECORD
#define TAG_FILE_RECORD 'FREC'
#endif
#ifndef TAG_DATA_RUN
#define TAG_DATA_RUN 'DTRN'
#endif
#ifndef TAG_LOG_FILE_SERVICE
#define TAG_LOG_FILE_SERVICE 'LgFS'
#endif
#ifndef TAG_BTREE
#define TAG_BTREE 'BTRE'
#endif

// =========================
// NTFS C++ Classes
// =========================

#ifdef __cplusplus

enum FixupAction
{
    Apply,
    Commit
};

class IFixupProtected
{
protected:
    static NTSTATUS FixupWorker(_In_ const ULONG RecordSize,
                                _In_ PNtfsRecordHeader Record,
                                _In_ FixupAction Action,
                                _In_reads_bytes_opt_(4) const char TypeId[4])
    {
        /* Note: NTFS supports sector sizes of 512 and 4096.
         * However, NTFS places a USN on byte 512 regardless of sector size.
         * To represent this value, we use SequenceNumberStride.
         *
         * See: https://learn.microsoft.com/en-us/windows/win32/devnotes/multi-sector-header
         */
#define SequenceNumberStride  512
        ASSERT(RecordSize);
        ASSERT(Record);

        if (TypeId)
        {
            BOOL Result = RtlEqualMemory(Record->TypeID, TypeId, sizeof(Record->TypeID));
            if (!Result)
                return STATUS_FILE_CORRUPT_ERROR;
        }

        const ULONG UsaOffset = Record->UpdateSequenceOffset;
        const ULONG UsaCount = Record->SizeOfUpdateSequence;

        /* Check for corruption based on incompatible Usa data. */
        if (UsaCount == 0 ||
            UsaCount != ((RecordSize / SequenceNumberStride) + 1) ||
            UsaCount > ((RecordSize - UsaOffset) / sizeof(USHORT)) ||
            UsaOffset % sizeof(USHORT) != 0 ||
            UsaOffset > (RecordSize - sizeof(USHORT)))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        const PUSHORT UpdateSequenceArray = (PUSHORT)((PUCHAR)Record + UsaOffset);
        const USHORT UpdateSequenceNumber = UpdateSequenceArray[0];

// Hack: we aren't read for this yet. Requires LFS.
#if 0
        if (Action == Commit)
            IncrementUpdateSequenceNumber(Record);
#endif

        /* The end of a sector in a file record should always be the
         * Update Sequence Number (USN).
         */
        for (ULONG i = 1; i < UsaCount; i++)
        {
            PUSHORT SequenceNumber = (PUSHORT)((PUCHAR)Record + (i * SequenceNumberStride) - sizeof(USHORT));
            switch (Action)
            {
            case Apply:
                if (*SequenceNumber != UpdateSequenceNumber)
                    return STATUS_FILE_CORRUPT_ERROR;
                *SequenceNumber = UpdateSequenceArray[i];
                break;
            case Commit:
                UpdateSequenceArray[i] = *SequenceNumber;
                *SequenceNumber = UpdateSequenceNumber;
                break;
            }
        }
        return STATUS_SUCCESS;
#undef SequenceNumberStride
    }
};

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
    class MasterFileTable* MFT = nullptr;
    class LogFileService* LFS = nullptr;
    NtfsConfiguration Configuration;
    NtfsDevice Device;

    ~Volume();

    /**
     * Gets an attribute type value from the name of the attribute. This
     * performs a lookup against the $AttrDef metadata file on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    GetAttributeTypeFromName(_In_  PWSTR AttributeTypeName,
                             _Out_ AttributeType* Type);

    /**
     * Gets the number of free clusters in the volume. This reads from the
     * $Bitmap metadata file on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    GetFreeClusters(_Out_ PLARGE_INTEGER FreeClusters);

    /**
     * Converts a UNICODE_STRING to uppercase using the code page stored on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    UpcaseUnicodeString(_Inout_ PUNICODE_STRING String);

    /**
     * Converts a 16-bit string to uppercase using the code page stored on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    UpcaseWideString(_Inout_updates_(CharacterCount) PWSTR WideString,
                     _In_ ULONG CharacterCount);

    /**
     * Gets the volume label as a 16-bit string and its length in bytes.
     * This reads from the $Volume metadata file on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    GetVolumeLabel(_Inout_ PWSTR   VolumeLabel,
                   _Inout_ PUSHORT Length);

    /**
     * Sets the volume label from a 16-bit string and its length in bytes.
     * This writes to the $Volume metadata file on the volume.
     *
     * @return
     * STATUS_SUCCESS if successful.
     */
    NTSTATUS
    SetVolumeLabel(_In_ PWSTR VolumeLabel,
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
    NTSTATUS ReadVolume(_In_    ULONGLONG Offset,
                        _In_    ULONG Length,
                        _Inout_ PUCHAR Buffer);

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
    NTSTATUS WriteVolume(_In_    ULONGLONG Offset,
                         _In_    ULONG Length,
                         _Inout_ PUCHAR Buffer);

    NTSTATUS
    Initialize(_In_ const BootSector* PartitionBootSector,
               _In_opt_ PNtfsConfiguration Configuration);

    NTSTATUS
    GetADSPreference(_In_ PWSTR FileNameQuery,
                     _Out_ AttributeType* RequestedType,
                     _Out_ PWSTR* RequestedStream);

    // ./sanity.cpp
    // These functions will likely be removed before the driver is released.
    void RunSanityChecks();
    void SanityCheckBlockIO();

private:
    NTSTATUS UpcaseStatus = STATUS_NOT_FOUND;
    NTSTATUS LoadUpcaseTable();
    PWCHAR UpcaseTable = nullptr;

} *PVolume;

typedef class FileRecord : public IFixupProtected
{
public:
    PFileRecordHeader Header;
    PUCHAR Data = NULL;

    // ./filerecord.cpp
    FileRecord(_In_ PVolume DiskVolume);
    ~FileRecord();
    NTSTATUS Fixup(_In_ FixupAction Action);

    // ./find.cpp
    PAttribute GetAttribute(_In_     AttributeType Type,
                            _In_opt_ PCWSTR Name);
    NTSTATUS GetAttributeData(_In_     AttributeType Type,
                              _In_opt_ PWSTR Name,
                              _Out_    PUCHAR *Data);
    PDataRun FindNonResidentData(_In_ PAttribute DataAttr);
    PDataRun FindNonResidentData(_In_     AttributeType Type,
                                 _In_opt_ PWSTR Name);

    // ./copy.cpp
    NTSTATUS CopyData(_In_ AttributeType Type,
                      _In_opt_ PWSTR Name,
                      _In_ PUCHAR Buffer,
                      _Inout_ PULONGLONG Length,
                      _In_ ULONGLONG Offset = 0);
    NTSTATUS CopyData(_In_ PAttribute Attr,
                      _In_ PUCHAR Buffer,
                      _Inout_ PULONGLONG Length,
                      _In_ ULONGLONG Offset = 0);

    // ./write.cpp
    NTSTATUS
    WriteFileData(_In_     AttributeType AttrType,
                  _In_opt_ PWSTR StreamName,
                  _In_     PUCHAR Buffer,
                  _Inout_  PULONG Length,
                  _In_     PLARGE_INTEGER Offset);

    NTSTATUS
    UpdateResidentData(_In_ PAttribute TargetAttribute,
                       _In_ PUCHAR Buffer,
                       _In_ PULONG Length,
                       _In_ ULONGLONG Offset = 0);

private:
    PVolume DiskVolume;

    // ./write.cpp
    NTSTATUS
    UpdateNonResidentData(_In_ PAttribute TargetAttribute,
                          _In_ PUCHAR Buffer,
                          _In_ PULONG Length,
                          _In_ ULONGLONG Offset = 0);
} *PFileRecord;

#include "untfslib_internal_btree.h"
typedef class Directory : public IFixupProtected
{
public:
    // ./directory.cpp
    Directory(_In_ PVolume DiskVolume);
    NTSTATUS
    LoadDirectory(_In_ PFileRecord File,
                  _In_ BOOL SkipShortNameMarking = FALSE);

    // ./find.cpp
    NTSTATUS
    FindFile(_Inout_ PUNICODE_STRING FileName,
             _Out_   PULONGLONG FileRecordNumber);

    // ./get.cpp
    NTSTATUS
    GetFileBothDirInfo(_In_    BOOLEAN ReturnSingleEntry,
                       _In_    BOOLEAN RestartScan,
                       _In_    PUNICODE_STRING FileNameFilter,
                       _Inout_ PFILE_BOTH_DIR_INFORMATION Buffer,
                       _Inout_ PULONG BufferLength);

    // ./editdir.cpp
    NTSTATUS
    AddFileToDirectory(_In_ PFileNameEx FileToAdd);

    NTSTATUS
    RemoveFileFromDirectory(_In_ PBTreeKey FileToRemove);

private:
    PVolume DiskVolume;
    BTreeNode RootNode;
    PBTreeKey CurrentKey = NULL;

    // ./directory.cpp
    NTSTATUS Fixup(_In_ FixupAction Action, _In_ PNtfsRecordHeader Header);
    NTSTATUS
    CreateNode(_In_    PFileRecord File,
               _In_    PAttribute  IndexAllocationAttribute,
               _Inout_ PBTreeKey   ParentNodeKey);
    NTSTATUS
    LoadRootNode(_In_ PFileRecord File,
                 _Inout_ PBTreeNode Node);
    NTSTATUS
    LoadNodeEntries(_In_ PFileRecord File,
                    _In_opt_ PAttribute IndexAllocation,
                    _In_ const IndexNodeHeader* Header,
                    _In_ ULONG HeaderBytes,
                    _Inout_ PBTreeNode Node,
                    _In_opt_ PBTreeKey ParentKey);
    BOOLEAN
    DoesFileNameMatch(PUNICODE_STRING NameFilter,
                      PBTreeKey Key,
                      BOOLEAN IgnoreCase = TRUE);
    PBTreeKey
    GetShortNameKey(_In_ PBTreeKey Key,
                    _In_ BOOLEAN SkipNonShortNames = TRUE);

    // ./find.cpp
    PBTreeKey
    FindKeyInNode(PUNICODE_STRING FileName,
                  PBTreeKey Key);

    // ./get.cpp
    BOOLEAN
    IsEligibleForFileDir(PBTreeKey Key,
                         PUNICODE_STRING FileNameFilter);

    // ./util.cpp
    BOOLEAN
    IsLegalShortNameCharacterW(_In_ WCHAR Char);
    BOOLEAN
    IsLegal8Dot3ShortName(_In_ PWSTR Buffer,
                          _In_ USHORT Length);
} *PDirectory;

typedef class MasterFileTable
{
public:
    UINT FileRecordSize;
    UINT64 MFTLCN;
    UINT64 MFTMirrLCN;
    UINT64 MFTZoneEndLCN;

    // ./ mft.cpp
    MasterFileTable(_In_ PVolume TargetVolume,
                    _In_ UINT64  MFTLCN,
                    _In_ UINT64  MFTMirrLCN,
                    _In_ INT8    ClustersPerFileRecord);

    ~MasterFileTable();

    NTSTATUS
    InitializeMft(_In_ BOOL AttemptedMftRecovery = FALSE);

    NTSTATUS
    WriteFileRecordToMFT(_In_ PFileRecord File);

    NTSTATUS
    IsFileRecordNumberInUse(_In_  ULONGLONG FileRecordNumber,
                            _Out_ PBOOLEAN InUse);

    // ./get.cpp
    NTSTATUS
    GetFileRecord(_In_ ULONGLONG FileRecordNumber,
                  _Out_ PFileRecord* File,
                  _In_ BOOL MftMirrorPass = FALSE);

    NTSTATUS
    GetFileRecordFromQuery(_In_  PWCHAR Query,
                           _Out_ PFileRecord* File);

    NTSTATUS
    GetFileAttributeFromFileRecordNumber(_In_  AttributeType Type,
                                         _In_  PWSTR Name,
                                         _In_  ULONGLONG FileRecordNumber,
                                         _Out_ PFileRecord* TargetFile,
                                         _Out_ PAttribute* TargetAttribute);

private:
    NTSTATUS AttemptMftRecovery();
    ULONGLONG CalculateMftZoneEndLCN();

    PVolume DiskVolume;
    PFileRecord MFTFile = nullptr;
    PFileRecord MFTMirrFile = nullptr;
} *PMasterFileTable;
#endif // __cplusplus

#include "untfslib_internal_lfs.h"
#include <debug.h>
#include "untfslib_internal_debug.h"
