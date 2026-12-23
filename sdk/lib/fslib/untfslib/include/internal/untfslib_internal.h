#include <ndk/iotypes.h>
#include <ndk/rtlfuncs.h>

#include "untfslib.h"
#include "untfslib_internal_alloc.h"

/* Private macros */
#define ROUND_UP(N, S) ((((N) + (S) - 1) / (S)) * (S))

#define BytesPerCluster(Volume) (Volume->BytesPerSector * Volume->SectorsPerCluster)
#define FileRef(Key) ((Key)->Entry->Data.Directory.IndexedFile)
#define FileRecordFlag(_File, _Flag) \
    (!!((_File)->Header->Flags & _Flag))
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
#define GetRunSize(Run) (Run->ClusterCount * BytesPerCluster(DiskVolume))

#define GetFileName(Key) \
    ((PFILE_NAME)((Key)->Entry->IndexStream))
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

#define MAX_SHORTNAME_LENGTH 12
#define GetSubnodeVCN(Entry) (PULONGLONG)((ULONG_PTR)Entry + Entry->EntryLength - 8)

// Macro to get data pointer from a resident attribute pointer.
#define GetResidentDataPointer(Attrib) (char*)(((ULONG_PTR)Attrib) + \
                                               (Attrib->Form.Resident.ValueOffset))

// Macro to free memory from data run.
#define FreeDataRun(x) while(x) { \
    PNTFS_EXTENT tmp = x->NextExtent;    \
    delete x;                     \
    x = tmp;                      \
}

// Macros to get values from a file reference
#define GetFRNFromFileRef(_FileRef) (((ULONGLONG)(_FileRef).SegmentNumberHighPart << 32) | (_FileRef).SegmentNumberLowPart)
#define GetSQNFromFileRef(_FileRef) (_FileRef.SequenceNumber)
#define GetNamePointer(x) (((char*)x) + (x->NameOffset))
#define GetAttributeDataSize(Attribute1) \
    ((Attribute1)->FormCode ? (Attribute1)->Form.Nonresident.FileSize : (Attribute1)->Form.Resident.ValueLength)

#define NUMBER_OF_UPCASE_ENTRIES 0x10000
#ifndef MAXULONGLONG
#define MAXULONGLONG ((ULONGLONG)~((ULONGLONG)0))
#endif

#ifdef __cplusplus
extern "C" {
#endif
VOID
NtfsAssertPagedCode(VOID);
NTSTATUS
NtfsReadVolume(
    _In_ PNtfsDevice Device,
    _In_ ULONGLONG Offset,
    _In_ ULONGLONG Length,
    _Out_writes_bytes_all_(Length) PUCHAR Buffer);
NTSTATUS
NtfsWriteVolume(
    _In_ PNtfsDevice Device,
    _In_ ULONGLONG Offset,
    _In_ ULONGLONG Length,
    _In_reads_bytes_(Length) PUCHAR Buffer);
#ifdef __cplusplus
}
#endif

// =========================
// NTFS Memory Tags
// =========================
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
#include "untfslib_internal_volume.h"
#include "untfslib_internal_fixup.h"
#include "untfslib_internal_btree.h"
#include "untfslib_internal_filerecord.h"
#include "untfslib_internal_debug.h"
