
#ifndef _WINNT_
#include <ntdef.h>
#endif

#define ASSERT_FIELD_OFFSET_AND_LENGTH(_Struct, _Field, _Offset, _Length) \
    C_ASSERT(offsetof(_Struct, _Field) == _Offset);                       \
    C_ASSERT(sizeof(((_Struct *)0)->_Field) == _Length)

#include "ntfsattribdef.h"

#pragma pack(push, 1)
typedef struct _BOOT_SECTOR
{
    UCHAR JumpInstruction[3];
    UCHAR OEM_ID[8];
    USHORT BytesPerSector;
    UCHAR SectorsPerCluster;
    UCHAR Reserved0[7];
    UCHAR MediaDescriptor;
    UCHAR Reserved1[2];
    USHORT SectorsPerTrack;
    USHORT NumberOfHeads;
    UCHAR Reserved2[4];
    UCHAR Reserved3[4];
    ULONG Unknown;
    ULONGLONG SectorsInVolume;
    ULONGLONG MFTLCN;
    ULONGLONG MFTMirrLCN;
    CHAR ClustersPerFileRecord;
    UCHAR Reserved4[3];
    CHAR ClustersPerIndexRecord;
    UCHAR Reserved5[3];
    LONGLONG SerialNumber;
    ULONG Checksum;
    UCHAR BootStrap[426];
    USHORT EndSector;
} BOOT_SECTOR, *PBOOT_SECTOR;
#pragma pack(pop)
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, JumpInstruction,        0x0000, 3);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, OEM_ID,                 0x0003, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, BytesPerSector,         0x000B, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, SectorsPerCluster,      0x000D, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, Reserved0,              0x000E, 7);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, MediaDescriptor,        0x0015, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, Reserved1,              0x0016, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, SectorsPerTrack,        0x0018, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, NumberOfHeads,          0x001A, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, Reserved2,              0x001C, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, Reserved3,              0x0020, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, Unknown,                0x0024, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, SectorsInVolume,        0x0028, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, MFTLCN,                 0x0030, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, MFTMirrLCN,             0x0038, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, ClustersPerFileRecord,  0x0040, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, Reserved4,              0x0041, 3);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, ClustersPerIndexRecord, 0x0044, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, Reserved5,              0x0045, 3);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, SerialNumber,           0x0048, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, Checksum,               0x0050, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, BootStrap,              0x0054, 426);
ASSERT_FIELD_OFFSET_AND_LENGTH(BOOT_SECTOR, EndSector,              0x01FE, 2);
C_ASSERT(sizeof(BOOT_SECTOR) == 0x0200);

/* NTFS file record numbers */
typedef enum _RESERVED_MFT_RECORD_NUMBER
{
    $MFT         = 0,
    $MFTMirr     = 1,
    $LogFile     = 2,
    $Volume      = 3,
    $AttrDef     = 4,
    $Root        = 5,
    $Bitmap      = 6,
    $Boot        = 7,
    $BadClus     = 8,
    $Quota       = 9,
    $Secure      = 9,
    $UpCase      = 10,
    $Extend      = 11,
} RESERVED_MFT_RECORD_NUMBER, *PRESERVED_MFT_RECORD_NUMBER;
#define LAST_RESERVED_MFT_RECORD_NUMBER 15

// File record flags
#define FILE_RECORD_IN_USE        0x01
#define FILE_RECORD_IS_DIRECTORY  0x02
#define FILE_RECORD_IS_EXTENSION  0x04
#define FILE_RECORD_SPECIAL_INDEX 0x08

typedef struct _NTFS_EXTENT
{
    struct _NTFS_EXTENT *NextExtent;
    LCN LogicalClusterNumber;
    ULONGLONG ClusterCount;
} NTFS_EXTENT, *PNTFS_EXTENT;

typedef struct _MULTI_SECTOR_HEADER
{
    UCHAR Signature[4]; // 'FILE' or 'INDX'
    USHORT UpdateSequenceArrayOffset;
    USHORT UpdateSequenceArraySize;
} MULTI_SECTOR_HEADER, *PMULTI_SECTOR_HEADER;
ASSERT_FIELD_OFFSET_AND_LENGTH(MULTI_SECTOR_HEADER, Signature,                 0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(MULTI_SECTOR_HEADER, UpdateSequenceArrayOffset, 0x04, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(MULTI_SECTOR_HEADER, UpdateSequenceArraySize,   0x06, 2);

typedef struct _UPDATE_SEQUENCE_ARRAY
{
    ULONG FileRecordNumber;
    USHORT UpdateSequenceNumber;
    USHORT SavedWords[ANYSIZE_ARRAY];
} UPDATE_SEQUENCE_ARRAY, *PUPDATE_SEQUENCE_ARRAY;
ASSERT_FIELD_OFFSET_AND_LENGTH(UPDATE_SEQUENCE_ARRAY, FileRecordNumber,     0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(UPDATE_SEQUENCE_ARRAY, UpdateSequenceNumber, 0x04, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(UPDATE_SEQUENCE_ARRAY, SavedWords,           0x06, 2);
C_ASSERT(sizeof(UPDATE_SEQUENCE_ARRAY) == 0x08);

typedef struct _FILE_RECORD_SEGMENT_HEADER
{
    MULTI_SECTOR_HEADER MultiSectorHeader;
    ULONGLONG LogFileSequenceNumber;
    USHORT SequenceNumber;
    USHORT HardLinkCount;
    USHORT FirstAttributeOffset;
    USHORT Flags;
    ULONG ActualSize;
    ULONG AllocatedSize;
    FILE_REFERENCE BaseFileRecordSegment;
    USHORT NextAttributeID;
    UPDATE_SEQUENCE_ARRAY UpdateSequenceArray;
} FILE_RECORD_SEGMENT_HEADER, *PFILE_RECORD_SEGMENT_HEADER;
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, MultiSectorHeader,     0x00, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, LogFileSequenceNumber, 0x08, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, SequenceNumber,        0x10, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, HardLinkCount,         0x12, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, FirstAttributeOffset,  0x14, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, Flags,                 0x16, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, ActualSize,            0x18, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, AllocatedSize,         0x1C, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, BaseFileRecordSegment, 0x20, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, NextAttributeID,       0x28, 2);
// Padding @ 0x2A for 2 bytes
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_RECORD_SEGMENT_HEADER, UpdateSequenceArray,   0x2C, 8);
// Padding @ 0x34 for 4 bytes
C_ASSERT(sizeof(FILE_RECORD_SEGMENT_HEADER) == 0x38);

typedef struct _INDEX_BUFFER
{
    MULTI_SECTOR_HEADER MultiSectorHeader;
    ULONGLONG LogSequenceNumber;
    VCN VirtualClusterNumber;
    INDEX_HEADER IndexHeader;
} INDEX_BUFFER, *PINDEX_BUFFER;
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_BUFFER, MultiSectorHeader,    0x00, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_BUFFER, LogSequenceNumber,    0x08, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_BUFFER, VirtualClusterNumber, 0x10, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_BUFFER, IndexHeader,          0x18, 16);
C_ASSERT(sizeof(INDEX_BUFFER) == 0x28);

typedef struct _NtfsMasterFileTableInfo
{
    UINT64 MFTLCN;
    UINT64 MFTMirrLCN;
    UINT64 MFTZoneEndLCN;
    UINT8  ZoneReservationMultiplier;
} NtfsMasterFileTableInfo, *PNtfsMasterFileTableInfo;

typedef struct _NtfsConfiguration
{
    INT     MftZoneReservation;
    BOOLEAN IsReadOnly;
    BOOLEAN ShowHiddenMetadataFiles;
    BOOLEAN UseLegacyMftZoneScaling;
} NtfsConfiguration, *PNtfsConfiguration;

typedef struct _NtfsVersion
{
    ULONG MajorVersion;
    ULONG MinorVersion;
} NtfsVersion, *PNtfsVersion;

typedef NtfsVersion NtfsLfsClientVersion, *PNtfsLfsClientVersion;

// =========================
// NTFS C API
// =========================

/* Forward declarations */
typedef struct NtfsFileRecord NtfsFileRecord;
typedef NtfsFileRecord* PNtfsFileRecord;

typedef struct NtfsVolume NtfsVolume;
typedef NtfsVolume* PNtfsVolume;

#ifdef __cplusplus
extern "C" {
#endif

/* FileRecord functions */
void
NtfsFileRecordDestroy(
    _In_opt_ NtfsFileRecord* FileRecord);

PFILE_RECORD_SEGMENT_HEADER
NtfsFileRecordGetHeader(
    _In_ NtfsFileRecord* FileRecord);

PUCHAR
NtfsFileRecordGetData(
    _In_ NtfsFileRecord* FileRecord);

NTSTATUS
NtfsFileRecordFindNextFile(
    _In_ PNtfsFileRecord File,
    _In_ BOOLEAN RestartScan,
    _Inout_opt_ PUNICODE_STRING FileNameFilter,
    _Outptr_ PFILE_NAME* Name,
    _Outptr_result_maybenull_ PFILE_NAME* ShortName);

VOID
NtfsFileRecordRetryOnNextFile(
    _In_ PNtfsFileRecord File);

NTSTATUS
NtfsFileRecordGetAttribute(
    _In_ NtfsFileRecord* FileRecord,
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute);

NTSTATUS
NtfsFileRecordGetResidentAttributeData(
    _In_     PNtfsFileRecord Fr,
    _In_     ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_ PUCHAR* Data);

NTSTATUS
NtfsFileRecordFindNonResidentDataFromAttribute(
    _In_ NtfsFileRecord* FileRecord,
    _In_ PATTRIBUTE_RECORD_HEADER DataAttr,
    _Outptr_result_maybenull_ PNTFS_EXTENT* ExtentList);

NTSTATUS
NtfsFileRecordFindNonResidentData(
    _In_ NtfsFileRecord* FileRecord,
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_result_maybenull_ PNTFS_EXTENT* ExtentList);

NTSTATUS
NtfsFileRecordCopyData(
    _In_ NtfsFileRecord* FileRecord,
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Out_writes_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _In_ ULONGLONG Offset);

NTSTATUS
NtfsFileRecordCopyDataFromAttribute(
    _In_ NtfsFileRecord* FileRecord,
    _In_ PATTRIBUTE_RECORD_HEADER Attr,
    _Out_writes_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _In_ ULONGLONG Offset);

NTSTATUS
NtfsFileRecordWriteAttributeData(
    _In_ NtfsFileRecord* FileRecord,
    _In_ ATTRIBUTE_TYPE_CODE AttrType,
    _In_opt_z_ PWSTR StreamName,
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _Inout_ PULONGLONG Offset);

/* Format functions */
// NTSTATUS
// NtfsFormatPartition();

typedef struct _NtfsDevice
{
    ULONG BytesPerSector;
    PVOID* Internal;
} NtfsDevice, *PNtfsDevice;

NTSTATUS
NtfsProbePartition(
    _In_      PNtfsDevice Device,
    _In_opt_  PNtfsConfiguration Configuration,
    _Outptr_opt_ PNtfsVolume* VolumeOut,
    _Out_opt_ PBOOT_SECTOR BootSectorOut);

/* Volume functions */
VOID
NtfsVolumeDestroy(
    _In_opt_ PNtfsVolume DiskVolume);

ULONG
NtfsVolumeGetBytesPerSector(
    _In_ PNtfsVolume DiskVolume);

UINT8
NtfsVolumeGetSectorsPerCluster(
    _In_ PNtfsVolume DiskVolume);

ULONG
NtfsVolumeGetClustersInVolume(
    _In_ PNtfsVolume DiskVolume);

ULONGLONG
NtfsVolumeGetSize(
    _In_ PNtfsVolume DiskVolume);

NTSTATUS
NtfsVolumeGetFreeClusters(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PULONGLONG FreeClusters);

NTSTATUS
NtfsVolumeGetLfsClientVersion(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PNtfsLfsClientVersion ClientVersion);

NTSTATUS
NtfsVolumeGetMftInformation(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PNtfsMasterFileTableInfo MftInformation);

NTSTATUS
NtfsVolumeGetFileRecord(
    _In_ PNtfsVolume DiskVolume,
    _In_ ULONGLONG FileRecordNumber,
    _Outptr_ PNtfsFileRecord* File);

NTSTATUS
NtfsVolumeWriteFileRecord(
    _In_ PNtfsVolume DiskVolume,
    _Inout_ PNtfsFileRecord File);

NTSTATUS
NtfsVolumeGetFileRecordFromQuery(
    _In_ PNtfsVolume DiskVolume,
    _In_z_ PWCHAR Query,
    _Outptr_ PNtfsFileRecord* File,
    _Out_ ATTRIBUTE_TYPE_CODE* RequestedType,
    _Outptr_result_maybenull_ PWSTR* RequestedStream);

VOID
NtfsVolumeGetVersion(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PNtfsVersion NtfsVersion);

UINT8
NtfsVolumeGetSectorsPerCluster(
    _In_ PNtfsVolume DiskVolume);

UINT64
NtfsVolumeGetSerialNumber(
    _In_ PNtfsVolume DiskVolume);

NTSTATUS
NtfsVolumeGetVolumeLabel(
    _In_ PNtfsVolume DiskVolume,
    _Out_writes_bytes_(*Length) PWSTR VolumeLabel,
    _Inout_ PUSHORT Length);

BOOLEAN
NtfsVolumeIsReadOnly(
    _In_ PNtfsVolume DiskVolume);

NTSTATUS
NtfsVolumeSetVolumeLabel(
    _In_ PNtfsVolume DiskVolume,
    _In_reads_bytes_(Length) PWSTR VolumeLabel,
    _In_ ULONG Length);

#ifdef __cplusplus
}
#endif

// =========================
// NTFS C++ Classes
// =========================
#ifdef __cplusplus
// TODO: Add Pimpl classes for Volume and FileRecord.
#endif
