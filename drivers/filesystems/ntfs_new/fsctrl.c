/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the filesystem controls
 * COPYRIGHT:   Copyright 2024 Carl J. Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

static
CODE_SEG("PAGE")
NTSTATUS
NtfsIsVolumeDirty(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information)
{
    NTSTATUS Status;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PVolumeContextBlock VolumeCB = VolumeDeviceObject->DeviceExtension;
    PULONG Flags = Irp->AssociatedIrp.SystemBuffer;
    BOOLEAN Dirty;
    PAGED_CODE();

    *Information = 0;
    if (!IsVolumeOpen(VolumeDeviceObject, IrpSp)
        || IrpSp->Parameters.FileSystemControl.InputBufferLength != 0 || !Flags)
        return STATUS_INVALID_PARAMETER;
    if (IrpSp->Parameters.FileSystemControl.OutputBufferLength < sizeof(ULONG))
        return STATUS_INVALID_USER_BUFFER;

    ExAcquireResourceSharedLite(&VolumeCB->WriteResource, TRUE); {
    Status = VerifyVolumeContextBlock(VolumeCB);
    if (!NT_SUCCESS(Status))
        goto Unlock;
    Status = NtfsVolumeIsDirty(VolumeCB->DiskVolume, &Dirty);
    Unlock: ;
    } ExReleaseResourceLite(&VolumeCB->WriteResource);

    if (!NT_SUCCESS(Status))
        return Status;

    *Flags = Dirty ? VOLUME_IS_DIRTY : 0;
    *Information = sizeof(ULONG);
    return Status;
}

static
CODE_SEG("PAGE")
NTSTATUS
NtfsMarkVolumeDirty(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _In_ PIRP Irp)
{
    NTSTATUS Status;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PVolumeContextBlock VolumeCB = VolumeDeviceObject->DeviceExtension;
    PAGED_CODE();

    if (!IsVolumeOpen(VolumeDeviceObject, IrpSp)
        || IrpSp->Parameters.FileSystemControl.InputBufferLength != 0
        || IrpSp->Parameters.FileSystemControl.OutputBufferLength != 0)
        return STATUS_INVALID_PARAMETER;
    PFileContextBlock FileCB = GetFileContextBlock(IrpSp->FileObject);
    if (!FlagOn(FileCB->Flags, FCB_FLAGS_MANAGE_VOLUME_ACCESS))
        return STATUS_ACCESS_DENIED;
    if (NtfsVolumeIsReadOnly(VolumeCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;

    ExAcquireResourceExclusiveLite(&VolumeCB->WriteResource, TRUE); {
    Status = VerifyVolumeContextBlock(VolumeCB);
    if (!NT_SUCCESS(Status))
        goto Unlock;
    if (FlagOn(VolumeCB->Flags, NTFS_VCB_SHUTDOWN))
        Status = STATUS_TOO_LATE;
    else
        Status = NtfsVolumeSetDirty(VolumeCB->DiskVolume, TRUE);
    Unlock: ;
    } ExReleaseResourceLite(&VolumeCB->WriteResource);
    return Status;
}

/* INCOMPLETE */
#define IsIrpTopLevel(_Irp) \
    ((BOOLEAN)(IoGetTopLevelIrp() ? FALSE : (IoSetTopLevelIrp((_Irp)), TRUE)))
_Function_class_(IRP_MJ_FILE_SYSTEM_CONTROL)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
NTSTATUS
NTAPI
NtfsFsdFileSystemControl(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
    /* Overview:
     * Handles FSCTL requests.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-file-system-control
     */
    NTSTATUS Status;
    ULONG_PTR Information = 0;
    BOOLEAN TopLevel;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PAGED_CODE();

    FsRtlEnterFileSystem(); {
    TopLevel = IsIrpTopLevel(Irp);

    /* TODO: Handle exceptions raised during mount. */
    switch (IrpSp->MinorFunction)
    {
    case IRP_MN_USER_FS_REQUEST:
    case IRP_MN_KERNEL_CALL:
        switch (IrpSp->Parameters.FileSystemControl.FsControlCode)
        {
        case FSCTL_IS_VOLUME_DIRTY:
            Status = NtfsIsVolumeDirty(VolumeDeviceObject, Irp, &Information);
            break;
        case FSCTL_MARK_VOLUME_DIRTY:
            Status = NtfsMarkVolumeDirty(VolumeDeviceObject, Irp);
            break;
        case FSCTL_INVALIDATE_VOLUMES:
            Status = STATUS_UNRECOGNIZED_VOLUME;
            break;
        default:
            Status = STATUS_NOT_IMPLEMENTED;
            break;
        }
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
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
#undef IsIrpTopLevel

_Function_class_(IRP_MJ_FLUSH_BUFFERS)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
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
    PAGED_CODE();

    UNREFERENCED_PARAMETER(VolumeDeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    DPRINT1("NtfsFsdFlushBuffers() called, which is a STUB!\n");

    Irp->IoStatus.Status = STATUS_NOT_IMPLEMENTED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return STATUS_NOT_IMPLEMENTED;
}
