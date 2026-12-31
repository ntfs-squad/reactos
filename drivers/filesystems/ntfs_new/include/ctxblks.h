/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include <ntifs.h>
#include <pshpack1.h>
#include <poppack.h>

#define GetDisposition(x) ((x >> 24) & 0xFF)
#define GetCreateOptions(x) (x & 0xFFFFFF)

/* *** NODE TYPE CODE (NTC) ***
 * Identifies the structure in FsContext. Values are arbitrary.
 */
#define NTC_FILE    ((CSHORT)0x7700) // Raw volume files
#define NTC_FILE_EX ((CSHORT)0x7701) // Normal files

#define GetFsContext(_FileObject) \
    ((_FileObject) ? (_FileObject)->FsContext : NULL)
#define GetNodeTypeCode(_FileObject) \
    (GetFsContext(_FileObject) ? ((PFSRTL_ADVANCED_FCB_HEADER)GetFsContext(_FileObject))->NodeTypeCode : 0)
#define GetFileContextBlock(_FileObject) \
    (GetNodeTypeCode(_FileObject) == NTC_FILE || GetNodeTypeCode(_FileObject) == NTC_FILE_EX ? \
        (PFileContextBlock)GetFsContext(_FileObject) : NULL)
#define GetFileContextBlockEx(_FileObject) \
    (GetNodeTypeCode(_FileObject) == NTC_FILE_EX ? (PFileContextBlockEx)GetFsContext(_FileObject) : NULL)
#define VerifyVolumeContextBlock(_Vcb) \
    ((_Vcb) ? (FlagOn((_Vcb)->Flags, NTFS_VCB_DISMOUNTED) ? STATUS_VOLUME_DISMOUNTED : STATUS_SUCCESS) \
            : STATUS_INVALID_DEVICE_REQUEST)
#define IsVolumeOpen(_DeviceObject, _IrpSp) \
    ((_DeviceObject) != FileSystemDeviceObject && (_DeviceObject)->DeviceExtension != NULL && GetNodeTypeCode((_IrpSp)->FileObject) == NTC_FILE)


typedef struct NtfsVolume NtfsVolume;
typedef NtfsVolume* PNtfsVolume;

typedef struct NtfsFileRecord NtfsFileRecord;
typedef NtfsFileRecord* PNtfsFileRecord;

/* Volume context block flags */
#define NTFS_VCB_SHUTDOWN   1
#define NTFS_VCB_DISMOUNTED 2

typedef struct _VolumeContextBlock
{
    LIST_ENTRY VolumeLinks;
    PNtfsVolume DiskVolume;
    PDEVICE_OBJECT VolumeDeviceObject;
    PDEVICE_OBJECT StorageDevice;
    ERESOURCE WriteResource;
    ULONG Flags;
    LONG OpenFileCount;
    PVPB SwapVpb;
    PFILE_OBJECT StreamFileObject;
} VolumeContextBlock, *PVolumeContextBlock;

typedef struct _SCB
{
    SECTION_OBJECT_POINTERS SectionObjectPointers;
} StreamContextBlock, *PStreamContextBlock;

#define FCB_FLAGS_MANAGE_VOLUME_ACCESS 0x00000001

typedef struct _FileContextBlock
{
    FSRTL_ADVANCED_FCB_HEADER FCBHeader;
    SECTION_OBJECT_POINTERS SectionObjectPointers;
    ERESOURCE MainResource;
    ERESOURCE PagingIoResource;
    FAST_MUTEX HeaderMutex;
    ULONG Flags;
} FileContextBlock, *PFileContextBlock;

typedef struct _FileContextBlockEx
{
    FileContextBlock FileContext;
    FILE_LOCK FileLock;

    PNtfsFileRecord FileRec;
    ULONG CreateOptions;
    ACCESS_MASK DesiredAccess;
    UNICODE_STRING FileName;
    ATTRIBUTE_TYPE_CODE RequestedType;
    PWSTR RequestedStream;

    /* TODO: Move to FsContext2.
     * Multiple files can point to the same stream in NTFS.
     */
    PStreamContextBlock StreamCB;
} FileContextBlockEx, *PFileContextBlockEx;

// I/O manager and MM access FSRTL_ADVANCED_FCB_HEADER through FsContext.
C_ASSERT(FIELD_OFFSET(FileContextBlock, FCBHeader) == 0);
C_ASSERT(FIELD_OFFSET(FileContextBlockEx, FileContext) == 0);

VOID
NtfsReleaseFileContext(_In_ PIRP Irp);

_Requires_lock_held_(_Global_critical_region_)
VOID
NtfsPruneMountedVolumes(VOID);
