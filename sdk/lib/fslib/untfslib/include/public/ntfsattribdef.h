/*
 * PROJECT:     Universal NTFS (UNTFS)
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS on-disk data structures
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

/* Attribute flags
 *
 * Note: COMPRESSION_MASK suggests there can be more than one flag value for
 * compression. Flatcap documents only 0x01 being set for compressed flags.
 */
#define ATTRIBUTE_FLAG_ENCRYPTED        0x4000
#define ATTRIBUTE_FLAG_SPARSE           0x8000
#define ATTRIBUTE_FLAG_COMPRESSION_MASK 0x00FF

/* $FILE_NAME attributes
 *
 * Note: NTFS mostly shares the same FILE_ATTRIBUTE_* values as Windows.
 * Unfortunately, FILE_ATTRIBUTE_DIRECTORY must be translated to
 * FILE_ATTRIBUTE_NTFS_DIRECTORY and FILE_ATTRIBUTE_STRICTLY_SEQUENTIAL
 * overlaps with FILE_ATTRIBUTE_NTFS_VIEW_INDEX_PRESENT.
 * These values supplement the FILE_ATTRIBUTE_* values from the Windows SDK.
 */
#define FILE_ATTRIBUTE_NTFS_DIRECTORY          0x10000000
#define FILE_ATTRIBUTE_NTFS_VIEW_INDEX_PRESENT 0x20000000

// $FILE_NAME flags
#define FILE_NAME_NTFS         0x01 // 0b01
#define FILE_NAME_DOS          0x02 // 0b10

// $VOLUME_INFORMATION flags
#define VOLUME_INFORMATION_DIRTY               0x0001
#define VOLUME_INFORMATION_RESIZE_LOG          0x0002
#define VOLUME_INFORMATION_UPGRADE_ON_MNT      0x0004
#define VOLUME_INFORMATION_USN_DEL_INPROG      0x0010
#define VOLUME_INFORMATION_REPAIR_OBJ_IDS      0x0020
#define VOLUME_INFORMATION_FULL_CHKDSK_NEEDED  0x0100
#define VOLUME_INFORMATION_ONLINE_SCAN_NEEDED  0x0200
#define VOLUME_INFORMATION_CHECKED             0x8000

typedef LONGLONG VCN;
typedef LONGLONG LCN;

/* Attribute type codes
 * Note: $VOLUME_VERSION and $SYMBOLIC_LINK existed in Windows NT 4 and
 * older but was unused. They were superseded by $OBJECT_ID and
 * $REPARSE_POINT. $PROPERTY_SET existed in Windows 2000 beta builds for
 * Native Structured Storage (NSS) before being canceled for Beta 3.
 */
typedef enum _ATTRIBUTE_TYPE_CODE
{
    $STANDARD_INFORMATION  = 0x10,
    $ATTRIBUTE_LIST        = 0x20,
    $FILE_NAME             = 0x30,
    $VOLUME_VERSION        = 0x40,
    $OBJECT_ID             = 0x40,
    $SECURITY_DESCRIPTOR   = 0x50,
    $VOLUME_NAME           = 0x60,
    $VOLUME_INFORMATION    = 0x70,
    $DATA                  = 0x80,
    $INDEX_ROOT            = 0x90,
    $INDEX_ALLOCATION      = 0xA0,
    $BITMAP                = 0xB0,
    $REPARSE_POINT         = 0xC0,
    $SYMBOLIC_LINK         = 0xC0,
    $EA_INFORMATION        = 0xD0,
    $EA                    = 0xE0,
    $PROPERTY_SET          = 0xF0,
    $LOGGED_UTILITY_STREAM = 0x100
} ATTRIBUTE_TYPE_CODE, *PATTRIBUTE_TYPE_CODE;
#define ATTRIBUTE_END_MARKER 0xFFFFFFFF

typedef struct _MFT_SEGMENT_REFERENCE
{
    ULONG SegmentNumberLowPart;
    USHORT SegmentNumberHighPart;
    USHORT SequenceNumber;
} MFT_SEGMENT_REFERENCE, *PMFT_SEGMENT_REFERENCE;
ASSERT_FIELD_OFFSET_AND_LENGTH(MFT_SEGMENT_REFERENCE, SegmentNumberLowPart,  0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(MFT_SEGMENT_REFERENCE, SegmentNumberHighPart, 0x04, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(MFT_SEGMENT_REFERENCE, SequenceNumber,        0x06, 2);
C_ASSERT(sizeof(MFT_SEGMENT_REFERENCE) == 0x08);
typedef MFT_SEGMENT_REFERENCE FILE_REFERENCE, *PFILE_REFERENCE;

typedef struct _NTFS_MAPPING_PAIR
{
    UCHAR VcnDeltaSize : 4;
    UCHAR LcnDeltaSize : 4;
    UCHAR Deltas[ANYSIZE_ARRAY];
} NTFS_MAPPING_PAIR, *PNTFS_MAPPING_PAIR;
ASSERT_FIELD_OFFSET_AND_LENGTH(NTFS_MAPPING_PAIR, Deltas, 0x01, 1);
C_ASSERT(sizeof(NTFS_MAPPING_PAIR) == 0x02);

typedef struct _ATTRIBUTE_RECORD_HEADER
{
    ATTRIBUTE_TYPE_CODE TypeCode;
    ULONG RecordLength;
    UCHAR FormCode;
    UCHAR NameLength;
    USHORT NameOffset;
    USHORT Flags;
    USHORT Instance;
    union
    {
        struct
        {
            /* Value of AttributeOffset should be (2 * NameLength + 0x18).
             * Size of AttributeName should be (2 * NameLength).
             * Attribute contents has an offset of (2 * NameLength + 0x18).
             */
            UINT32 ValueLength;
            UINT16 ValueOffset;
            UCHAR Indexed;
            UCHAR Reserved;
        } Resident;
        struct
        {
            /* Value of DataRunsOffset should be (2 * NameLength + 0x40).
            * Size of AttributeName should be (2 * NameLength).
            * Data Run has an offset of (2 * NameLength + 0x40).
            */
            VCN LowestVcn;
            VCN HighestVcn;
            USHORT MappingPairsOffset;
            USHORT CompressionUnitShift;
            UCHAR Reserved[4];
            LONGLONG AllocatedLength;
            LONGLONG FileSize;
            LONGLONG ValidDataLength;
            LONGLONG TotalAllocated;
        } Nonresident;
    } Form;
} ATTRIBUTE_RECORD_HEADER, *PATTRIBUTE_RECORD_HEADER;
#define ATTR_RESIDENT_HEADER_SIZE RTL_SIZEOF_THROUGH_FIELD(ATTRIBUTE_RECORD_HEADER, Form.Resident)
#define ATTR_NONRESIDENT_HEADER_SIZE RTL_SIZEOF_THROUGH_FIELD(ATTRIBUTE_RECORD_HEADER, Form.Nonresident)
C_ASSERT(ATTR_RESIDENT_HEADER_SIZE == 0x18);
C_ASSERT(ATTR_NONRESIDENT_HEADER_SIZE == 0x48);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, TypeCode,                              0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, RecordLength,                          0x04, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, FormCode,                              0x08, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, NameLength,                            0x09, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, NameOffset,                            0x0A, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Flags,                                 0x0C, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Instance,                              0x0E, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Resident.ValueLength,             0x10, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Resident.ValueOffset,             0x14, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Resident.Indexed,                 0x16, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Resident.Reserved,                0x17, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.LowestVcn,            0x10, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.HighestVcn,           0x18, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.MappingPairsOffset,   0x20, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.CompressionUnitShift, 0x22, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.Reserved,             0x24, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.AllocatedLength,      0x28, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.FileSize,             0x30, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.ValidDataLength,      0x38, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_RECORD_HEADER, Form.Nonresident.TotalAllocated,       0x40, 8);
C_ASSERT(sizeof(ATTRIBUTE_RECORD_HEADER) == 0x48);

/* *** $ATTRDEF ENTRIES *** */

// Collation Rules
#define ATTRDEF_COLLATION_BINARY      0x00
#define ATTRDEF_COLLATION_FILENAME    0x01
#define ATTRDEF_COLLATION_WSTR        0x02
#define ATTRDEF_COLLATION_ULONG       0x10
#define ATTRDEF_COLLATION_SID         0x11
#define ATTRDEF_COLLATION_SEC_HASH    0x12
#define ATTRDEF_COLLATION_ULONG_MULTI 0x13

// Entry Flags
#define ATTRDEF_INDEXED      0x02
#define ATTRDEF_RESIDENT     0x40
#define ATTRDEF_NON_RESIDENT 0x80

typedef struct _AttrDefEntry
{
    WCHAR  Label[64];
    UINT32 AttributeType;
    UINT32 DisplayRule;
    UINT32 CollationRule;
    UINT32 Flags;
    UINT64 MinimumSize;
    UINT64 MaximumSize;
} AttrDefEntry, *PAttrDefEntry;

/* *** EXTENDED ATTRIBUTE HEADERS *** */

// $STANDARD_INFORMATION (0x10)
typedef struct _STANDARD_INFORMATION
{
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    LARGE_INTEGER LastAccessTime;
    ULONG FileAttributes;
    ULONG MaxVersionCount;
    ULONG VersionNumber;
    ULONG ClassId;
    ULONG OwnerId;
    ULONG SecurityId;
    ULONGLONG QuotaCharged;
    ULONGLONG UpdateSequenceNumber;
} STANDARD_INFORMATION, *PSTANDARD_INFORMATION;
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, CreationTime,         0x00, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, LastWriteTime,        0x08, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, ChangeTime,           0x10, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, LastAccessTime,       0x18, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, FileAttributes,       0x20, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, MaxVersionCount,      0x24, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, VersionNumber,        0x28, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, ClassId,              0x2C, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, OwnerId,              0x30, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, SecurityId,           0x34, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, QuotaCharged,         0x38, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(STANDARD_INFORMATION, UpdateSequenceNumber, 0x40, 8);
C_ASSERT(sizeof(STANDARD_INFORMATION) == 0x48);

// $ATTRIBUTE_LIST (0x20)
typedef struct _ATTRIBUTE_LIST_ENTRY
{
    ATTRIBUTE_TYPE_CODE AttributeTypeCode;
    USHORT RecordLength;
    UCHAR AttributeNameLength;
    UCHAR AttributeNameOffset;
    VCN LowestVcn;
    MFT_SEGMENT_REFERENCE SegmentReference;
    USHORT AttributeId;
    WCHAR AttributeName[ANYSIZE_ARRAY];
} ATTRIBUTE_LIST_ENTRY, *PATTRIBUTE_LIST_ENTRY;
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_LIST_ENTRY, AttributeTypeCode,   0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_LIST_ENTRY, RecordLength,        0x04, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_LIST_ENTRY, AttributeNameLength, 0x06, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_LIST_ENTRY, AttributeNameOffset, 0x07, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_LIST_ENTRY, LowestVcn,           0x08, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_LIST_ENTRY, SegmentReference,    0x10, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_LIST_ENTRY, AttributeId,         0x18, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(ATTRIBUTE_LIST_ENTRY, AttributeName,       0x1A, 2);
C_ASSERT(sizeof(ATTRIBUTE_LIST_ENTRY) == 0x20);

// $FILE_NAME (0x30)
typedef struct _FILE_NAME
{
    FILE_REFERENCE ParentDirectory;
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    LARGE_INTEGER LastAccessTime;
    LONGLONG AllocatedSize;
    LONGLONG FileSize;
    ULONG FileAttributes;
    union
    {
        struct
        {
            USHORT PackedEASize;
            USHORT Padding;
        } EAInfo;
        ULONG ReparseTag;
    } Extended;
    UCHAR FileNameLength;
    UCHAR Flags;
    WCHAR FileName[ANYSIZE_ARRAY];
} FILE_NAME, *PFILE_NAME;
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, ParentDirectory,              0x00, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, CreationTime,                 0x08, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, LastWriteTime,                0x10, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, ChangeTime,                   0x18, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, LastAccessTime,               0x20, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, AllocatedSize,                0x28, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, FileSize,                     0x30, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, FileAttributes,               0x38, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, Extended.EAInfo.PackedEASize, 0x3C, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, Extended.EAInfo.Padding,      0x3E, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, Extended.ReparseTag,          0x3C, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, FileNameLength,               0x40, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, Flags,                        0x41, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(FILE_NAME, FileName,                     0x42, 2);
C_ASSERT(sizeof(FILE_NAME) == 0x48);

// $OBJECT_ID (0x40)
typedef struct _OBJECT_ID
{
    GUID ObjectId;
    GUID BirthVolId;
    GUID BirthObjId;
    GUID DomainId;
} OBJECT_ID, *POBJECT_ID;
ASSERT_FIELD_OFFSET_AND_LENGTH(OBJECT_ID, ObjectId,   0x00, 16);
ASSERT_FIELD_OFFSET_AND_LENGTH(OBJECT_ID, BirthVolId, 0x10, 16);
ASSERT_FIELD_OFFSET_AND_LENGTH(OBJECT_ID, BirthObjId, 0x20, 16);
ASSERT_FIELD_OFFSET_AND_LENGTH(OBJECT_ID, DomainId,   0x30, 16);
C_ASSERT(sizeof(OBJECT_ID) == 0x40);

// $SECURITY_DESCRIPTOR (0x50)
/*struct SECURITY_DESCRIPTOR
{
    // TODO: Complete
};*/

// $VOLUME_INFORMATION (0x70)
typedef struct _VOLUME_INFORMATION
{
    ULONGLONG Reserved1;
    UCHAR MajorVersion;
    UCHAR MinorVersion;
    USHORT Flags;
    ULONG Reserved2;
} VOLUME_INFORMATION, *PVOLUME_INFORMATION;
ASSERT_FIELD_OFFSET_AND_LENGTH(VOLUME_INFORMATION, Reserved1,    0x00, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(VOLUME_INFORMATION, MajorVersion, 0x08, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(VOLUME_INFORMATION, MinorVersion, 0x09, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(VOLUME_INFORMATION, Flags,        0x0A, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(VOLUME_INFORMATION, Reserved2,    0x0C, 4);
C_ASSERT(sizeof(VOLUME_INFORMATION) == 0x10);

// $INDEX_ROOT (0x90)
typedef struct _INDEX_HEADER
{
    ULONG IndexOffset;
    ULONG TotalIndexSize;
    ULONG AllocatedSize;
    UCHAR Flags;
    UCHAR Padding[3];
} INDEX_HEADER, *PINDEX_HEADER;
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_HEADER, IndexOffset,    0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_HEADER, TotalIndexSize, 0x04, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_HEADER, AllocatedSize,  0x08, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_HEADER, Flags,          0x0C, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_HEADER, Padding,        0x0D, 3);
C_ASSERT(sizeof(INDEX_HEADER) == 0x10);

typedef struct _INDEX_ROOT
{
    ULONG AttributeType;
    ULONG CollationRule;
    ULONG BytesPerIndexRec;
    UCHAR ClusPerIndexRec;
    UCHAR Padding[3];
    INDEX_HEADER Header;
} INDEX_ROOT, *PINDEX_ROOT;
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_ROOT, AttributeType,    0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_ROOT, CollationRule,    0x04, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_ROOT, BytesPerIndexRec, 0x08, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_ROOT, ClusPerIndexRec,  0x0C, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_ROOT, Padding,          0x0D, 3);
ASSERT_FIELD_OFFSET_AND_LENGTH(INDEX_ROOT, Header,           0x10, 16);
C_ASSERT(sizeof(INDEX_ROOT) == 0x20);

typedef struct _IndexEntry
{
    union
    {
        struct
        {
            FILE_REFERENCE IndexedFile;
        } Directory;
        struct
        {
            USHORT    DataOffset;
            USHORT    DataLength;
            ULONG     Reserved;
        } ViewIndex;
    } Data;
    USHORT EntryLength;
    USHORT StreamLength;
    UCHAR Flags;
    UCHAR Reserved[3];
    UCHAR IndexStream[ANYSIZE_ARRAY];
} IndexEntry, *PIndexEntry;
/* Note: NTFS-3G and Linux NTFS3 sets IndexEntry.Flags to size 2, and Reserved
 * to size 2. We believe IndexEntry.Flags is size 1 until proven otherwise.
 *
 * Known flags for IndexEntry.Flags are 0x01 and 0x02
 */
ASSERT_FIELD_OFFSET_AND_LENGTH(IndexEntry, Data.Directory.IndexedFile, 0x00, 8);
ASSERT_FIELD_OFFSET_AND_LENGTH(IndexEntry, Data.ViewIndex.DataOffset,  0x00, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(IndexEntry, Data.ViewIndex.DataLength,  0x02, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(IndexEntry, Data.ViewIndex.Reserved,    0x04, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(IndexEntry, EntryLength,                0x08, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(IndexEntry, StreamLength,               0x0A, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(IndexEntry, Flags,                      0x0C, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(IndexEntry, Reserved,                   0x0D, 3);
C_ASSERT(offsetof(IndexEntry, IndexStream) == 0x10);
C_ASSERT(sizeof(IndexEntry) == 0x14);

// $REPARSE_POINT (0xC0)
typedef struct _REPARSE_POINT
{
    ULONG ReparseTag;
    USHORT ReparseDataLength;
    USHORT Reserved;
} REPARSE_POINT, *PREPARSE_POINT;
ASSERT_FIELD_OFFSET_AND_LENGTH(REPARSE_POINT, ReparseTag,       0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(REPARSE_POINT, ReparseDataLength, 0x04, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(REPARSE_POINT, Reserved,           0x06, 2);
C_ASSERT(sizeof(REPARSE_POINT) == 0x08);

#ifndef REPARSE_GUID_DATA_BUFFER_HEADER_SIZE
typedef struct _REPARSE_GUID_DATA_BUFFER
{
    ULONG ReparseTag;
    USHORT ReparseDataLength;
    USHORT Reserved;
    GUID ReparseGuid;
} REPARSE_GUID_DATA_BUFFER, *PREPARSE_GUID_DATA_BUFFER;
C_ASSERT(sizeof(REPARSE_GUID_DATA_BUFFER) == 0x18);
#else
C_ASSERT(offsetof(REPARSE_GUID_DATA_BUFFER, GenericReparseBuffer) == 0x18);
#endif
ASSERT_FIELD_OFFSET_AND_LENGTH(REPARSE_GUID_DATA_BUFFER, ReparseTag,        0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(REPARSE_GUID_DATA_BUFFER, ReparseDataLength, 0x04, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(REPARSE_GUID_DATA_BUFFER, Reserved,          0x06, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(REPARSE_GUID_DATA_BUFFER, ReparseGuid,       0x08, 16);

// $EA_INFORMATION (0xD0)
typedef struct _EA_INFORMATION
{
    UINT16 PackedEASize;      // Offset 0x00, Size 2
    UINT16 NumEAWithNEED_EA;  // Offset 0x02, Size 2
    UINT32 UnpackedEASize;    // Offset 0x04, Size 4
} EA_INFORMATION, *PEA_INFORMATION;
ASSERT_FIELD_OFFSET_AND_LENGTH(EA_INFORMATION, PackedEASize,     0x00, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(EA_INFORMATION, NumEAWithNEED_EA, 0x02, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(EA_INFORMATION, UnpackedEASize,   0x04, 4);
C_ASSERT(sizeof(EA_INFORMATION) == 0x08);

// $EA (0xE0)
#pragma pack(push, 1)
typedef struct _EA
{
    ULONG NextEntryOffset;
    UCHAR Flags;
    UCHAR EaNameLength;
    USHORT EaValueLength;
    CHAR EaName[ANYSIZE_ARRAY];
} EA, *PEA;
#pragma pack(pop)
ASSERT_FIELD_OFFSET_AND_LENGTH(EA, NextEntryOffset, 0x00, 4);
ASSERT_FIELD_OFFSET_AND_LENGTH(EA, Flags,           0x04, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(EA, EaNameLength,    0x05, 1);
ASSERT_FIELD_OFFSET_AND_LENGTH(EA, EaValueLength,   0x06, 2);
ASSERT_FIELD_OFFSET_AND_LENGTH(EA, EaName,          0x08, 1);
C_ASSERT(sizeof(EA) == 0x09);
