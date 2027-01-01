#include <ndk/iotypes.h>
#include <ndk/rtlfuncs.h>

#include "untfslib.h"
#include "untfslib_internal_alloc.h"

/* Private macros */
#define ROUND_UP(N, S) ((((N) + (S) - 1) / (S)) * (S))

#define BytesPerCluster(Volume) (Volume->BytesPerSector * Volume->SectorsPerCluster)
/* Calculate the record size, in bytes.
 * If UnitsPerRecord is less than 0, the record size is 2^(-UnitsPerRecord).
 * Otherwise, the record size is UnitsPerRecord * BytesPerUnit.
 */
#define BytesPerRecord(UnitsPerRecord, BytesPerUnit) \
    ((UnitsPerRecord) < 0 ? (1UL << -(UnitsPerRecord)) : (UnitsPerRecord) * (BytesPerUnit))
#define FileRef(Key) ((Key)->Entry->Data.Directory.IndexedFile)
#define FileRecordFlag(_File, _Flag) \
    (!!((_File)->Header->Flags & _Flag))
#define IsFileRecordInMFTMirr(FileRecordNumber) \
    ((FileRecordNumber) < max(4u, BytesPerCluster(DiskVolume) / FileRecordSize))

#define FileRecordOffset(FileRecordNumber) (FileRecordNumber * FileRecordSize)

#define GetFileName(Key) \
    reinterpret_cast<PFILE_NAME>((Key)->Entry->IndexStream)
#define GetVCN(NodeKey) \
    reinterpret_cast<PULONGLONG>((NodeKey)->Entry + (NodeKey)->Entry->EntryLength - sizeof(ULONGLONG))

// Hack for now so I know what maps to what
#define GetIndexEntryVCN(IndexEntry) *GetVCN(IndexEntry)

#define GetSubnodeVCN(Entry) \
    reinterpret_cast<PULONGLONG>(reinterpret_cast<ULONG_PTR>(Entry) + (Entry)->EntryLength - 8)

// Macro to get data pointer from a resident attribute pointer.
#define GetResidentDataPointer(Attrib) \
    reinterpret_cast<char*>(reinterpret_cast<ULONG_PTR>(Attrib) + (Attrib)->Form.Resident.ValueOffset)

#define GetMappingPairs(Attrib) \
    reinterpret_cast<PNTFS_MAPPING_PAIR>(reinterpret_cast<PUCHAR>(Attrib) + (Attrib)->Form.Nonresident.MappingPairsOffset)

// Macros to get values from a file reference
#define GetSegmentNumberFromFileReference(_FileRef) \
    ((static_cast<ULONGLONG>((_FileRef).SegmentNumberHighPart) << 32) | (_FileRef).SegmentNumberLowPart)
#define GetAttributeDataSize(Attribute1) \
    ((Attribute1)->FormCode ? (Attribute1)->Form.Nonresident.FileSize : (Attribute1)->Form.Resident.ValueLength)

#ifdef __cplusplus
extern "C" {
#endif
VOID
NtfsAssertPagedCode(VOID);
NTSTATUS
NtfsReadVolume(
    _In_ PNtfsDevice Device,
    _In_ LONGLONG Offset,
    _In_ LONGLONG Length,
    _Out_writes_bytes_all_(Length) PVOID Buffer);
NTSTATUS
NtfsWriteVolume(
    _In_ PNtfsDevice Device,
    _In_ LONGLONG Offset,
    _In_ LONGLONG Length,
    _In_reads_bytes_(Length) const VOID* Buffer);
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
#include "untfslib_internal_lfs.h"
#include "untfslib_internal_usa.h"
#include "untfslib_internal_btree.h"
#include "untfslib_internal_filerecord.h"
#include "untfslib_internal_debug.h"
