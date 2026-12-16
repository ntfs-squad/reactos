/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Header file for the ntfs_new procs
 * COPYRIGHT:   Copyright 2024 Justin Miller <justin.miller@reactos.org>
 *              Copyright 2024 Carl J. Bialorucki <carl.bialorucki@reactos.org>
 */

#ifndef _NTFSPROCS_
#define _NTFSPROCS_

#include <ntifs.h>
#include <ntddscsi.h>
#include <pseh/pseh2.h>
#include <ntstrsafe.h>
#include <debug.h>

#define NTFS_DEBUG
#include <untfslib.h>
#include <ntfs_km.h>
#include "include/dispatch.h"
#include "include/ctxblks.h"

// io/registry.cpp
VOID
GetGlobalSettingsFromRegistry(VOID);

#define GetUserBuffer(Irp) Irp->MdlAddress ?\
MmGetSystemAddressForMdlSafe(Irp->MdlAddress, ((Irp->Flags & IRP_PAGING_IO) ? HighPagePriority : NormalPagePriority)) :\
Irp->UserBuffer
#define GetBuffer(Irp) Irp->AssociatedIrp.SystemBuffer ? Irp->AssociatedIrp.SystemBuffer : GetUserBuffer(Irp)
#if DBG
#define INIT_CODE() ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL)
#else
#define INIT_CODE() NOP_FUNCTION
#endif
#ifndef MAXULONGLONG
#define MAXULONGLONG ((ULONGLONG)~((ULONGLONG)0))
#endif

#ifndef TAG_NTFS
#define TAG_NTFS 'NTFS'
#endif

/* Redefine DECLSPEC_NOINLINE_FROM_PAGED, CODE_SEG, and DATA_SEG so we can
 * build the driver using MS headers.
 */
#ifndef CODE_SEG
#if defined(__GNUC__)
#define CODE_SEG(_Segment) __attribute__((section(_Segment)))
#elif defined(_MSC_VER)
#define CODE_SEG(_Segment) __declspec(code_seg(_Segment))
#endif
#endif
#ifndef DATA_SEG
#if defined(__GNUC__)
#define DATA_SEG(_Segment) __attribute__((section(_Segment)))
#elif defined(_MSC_VER)
#define DATA_SEG(_Segment) __declspec(allocate(_Segment))
#endif
#endif
#ifndef DECLSPEC_NOINLINE_FROM_PAGED
#define DECLSPEC_NOINLINE_FROM_PAGED DECLSPEC_NOINLINE
#endif

typedef enum _TYPE_OF_OPEN {
    UnopenedFileObject = 1,
    UserFileOpen,
    UserDirectoryOpen,
    UserVolumeOpen,
    VirtualVolumeFile,
    DirectoryFile,
    EaFile,
} TYPE_OF_OPEN;

extern PDEVICE_OBJECT FileSystemDeviceObject;
extern PDRIVER_OBJECT NtfsDriverObject;
extern FAST_IO_DISPATCH FastIoDispatch;
extern LIST_ENTRY MountedVolumes;
extern ERESOURCE MountedVolumesResource;

extern BOOLEAN gAllowExtChar8dot3;
extern BOOLEAN gShowHiddenMetadataFiles;
extern BOOLEAN gShowVersionInfo;
extern BOOLEAN gBugCheckOnCorrupt;
extern BOOLEAN gDisable8dot3NameCreation;
extern INT gDisableLastAccessUpdate;
extern BOOLEAN gDisableLfsDowngrade;
extern BOOLEAN gDisableLfsUpgrade;
extern INT gMftZoneReservation;
extern BOOLEAN gUseLegacyMftZoneScaling;

#endif // _NTFSPROCS_
