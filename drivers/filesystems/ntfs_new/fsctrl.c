/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the filesystem controls
 * COPYRIGHT:   Copyright 2024 Carl J. Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

/* GLOBALS *****************************************************************/

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsFsdFileSystemControl)
#pragma alloc_text(PAGE, NtfsFsdFlushBuffers)
#endif

/* FUNCTIONS ****************************************************************/

/* INCOMPLETE */
_Function_class_(IRP_MJ_FILE_SYSTEM_CONTROL)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdFileSystemControl(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
#define IsIrpTopLevel(_Irp) \
    ((BOOLEAN)(IoGetTopLevelIrp() ? FALSE : (IoSetTopLevelIrp((_Irp)), TRUE)))

    /* Overview:
     * Handles FSCTL requests.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-file-system-control
     */
    NTSTATUS Status;
    BOOLEAN TopLevel;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PAGED_CODE();

    UNREFERENCED_PARAMETER(VolumeDeviceObject);

    FsRtlEnterFileSystem(); {
    TopLevel = IsIrpTopLevel(Irp);

    /* TODO: Handle exceptions raised during mount. */
    switch (IrpSp->MinorFunction)
    {
    case IRP_MN_USER_FS_REQUEST:
        if (IrpSp->MajorFunction == IRP_MJ_FILE_SYSTEM_CONTROL
            && IrpSp->Parameters.FileSystemControl.FsControlCode == FSCTL_INVALIDATE_VOLUMES)
        {
            Status = STATUS_UNRECOGNIZED_VOLUME;
            break;
        }
        Status = STATUS_NOT_IMPLEMENTED;
        break;
    case IRP_MN_MOUNT_VOLUME:
        Status = NtfsMountVolume(IrpSp->Parameters.MountVolume.DeviceObject,
                                 IrpSp->Parameters.MountVolume.Vpb);
        break;
    case IRP_MN_VERIFY_VOLUME:
        __debugbreak();
        Status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    default:
        DPRINT("Invalid FS Control Minor Function %08lx\n", IrpSp->MinorFunction);
        Status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    if (TopLevel)
        IoSetTopLevelIrp(NULL);
    } FsRtlExitFileSystem();

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
#undef IsIrpTopLevel
}

_Function_class_(IRP_MJ_FLUSH_BUFFERS)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdFlushBuffers(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
    /* Overview:
     * Write all changes from buffer to disk.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-flush-buffers
     */

    UNREFERENCED_PARAMETER(VolumeDeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    DPRINT1("NtfsFsdFlushBuffers() called, which is a STUB!\n");

    Irp->IoStatus.Status = STATUS_NOT_IMPLEMENTED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return STATUS_NOT_IMPLEMENTED;
}
