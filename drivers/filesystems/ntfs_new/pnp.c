/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new entry point
 * COPYRIGHT:   Copyright 2024 Justin Miller <justin.miller@reactos.org>
 *              Copyright 2024 Carl J. Bialorucki <carl.bialorucki@reactos.org>
 */

#include "ntfspch.h"

/* GLOBALS *****************************************************************/

#ifdef ALLOC_PRAGMA
// NtfsFsdPnp cannot live in PAGE because of IoAcquireVpbSpinLock()
#endif

/* FUNCTIONS ****************************************************************/

_Function_class_(IRP_MJ_PNP)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdPnp(_In_ PDEVICE_OBJECT VolumeDeviceObject,
           _Inout_ PIRP Irp)
{
    /* Overview:
     * Handles PnP requests.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-pnp
     */
    NTSTATUS Status = STATUS_SUCCESS;
    PVolumeContextBlock VolumeCB = VolumeDeviceObject->DeviceExtension;
    PAGED_CODE();

    if (VolumeDeviceObject == FileSystemDeviceObject)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
        goto Done;
    }

    const UCHAR MinorFunction = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;
    switch (MinorFunction)
    {
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_SURPRISE_REMOVAL:
    case IRP_MN_REMOVE_DEVICE:
    {
        KIRQL OldIrql;
        PFILE_OBJECT StreamFileObject = NULL;

        ExEnterCriticalRegionAndAcquireResourceExclusive(&MountedVolumesResource); {
        PVPB Vpb = VolumeDeviceObject->Vpb;
        if (!Vpb)
        {
            if (MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            goto RemovalDone;
        }

        if (MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE)
        {
            IoAcquireVpbSpinLock(&OldIrql); {
            if (VolumeCB->OpenFileCount == 0
                && Vpb->ReferenceCount == 0
                && !FlagOn(Vpb->Flags, VPB_LOCKED)
                && !FlagOn(VolumeCB->Flags, NTFS_VCB_DISMOUNTED))
                SetFlag(Vpb->Flags, VPB_LOCKED);
            else
                Status = STATUS_ACCESS_DENIED;
            } IoReleaseVpbSpinLock(OldIrql);
        }
        if (!NT_SUCCESS(Status))
            goto RemovalDone;

        const ULONG PreviousFlags = InterlockedOr((PLONG)&VolumeCB->Flags, NTFS_VCB_DISMOUNTED);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        if (!IoForwardIrpSynchronously(VolumeCB->StorageDevice, Irp))
            Status = STATUS_INVALID_DEVICE_REQUEST;
        else if (MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE)
            Status = Irp->IoStatus.Status;
        if (!NT_SUCCESS(Status) && MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE)
        {
            /* We only fail the dismount on a query.
             * Surprise and force removals can't be cancelled.
             */
            InterlockedAnd((PLONG)&VolumeCB->Flags, ~NTFS_VCB_DISMOUNTED);
            IoAcquireVpbSpinLock(&OldIrql); {
            ClearFlag(Vpb->Flags, VPB_LOCKED);
            } IoReleaseVpbSpinLock(OldIrql);
            goto RemovalDone;
        }

        if (!FlagOn(PreviousFlags, NTFS_VCB_DISMOUNTED))
        {
            StreamFileObject = VolumeCB->StreamFileObject;

            /* Assign SwapVpb to the volume to allow it to dismount while
             * existing file objects keep their old VPB for cleanup and close.
             */
            IoAcquireVpbSpinLock(&OldIrql); {
            if (Vpb->RealDevice->Vpb == Vpb)
            {
                VolumeCB->SwapVpb->Flags = Vpb->Flags & VPB_REMOVE_PENDING;
                VolumeCB->SwapVpb->RealDevice = Vpb->RealDevice;
                Vpb->RealDevice->Vpb = VolumeCB->SwapVpb;
                VolumeCB->SwapVpb = NULL;
                SetFlag(Vpb->Flags, VPB_PERSISTENT);
            }
            } IoReleaseVpbSpinLock(OldIrql);
        }
        if (MinorFunction != IRP_MN_QUERY_REMOVE_DEVICE)
            Status = STATUS_SUCCESS;
RemovalDone: ;
        } ExReleaseResourceAndLeaveCriticalRegion(&MountedVolumesResource);
        if (StreamFileObject)
            ObDereferenceObject(StreamFileObject);
        break;
    }
    case IRP_MN_CANCEL_REMOVE_DEVICE:
    case IRP_MN_QUERY_DEVICE_RELATIONS:
    default: /* If we don't handle the PnP request, forward to next driver. */
    {
        PDEVICE_OBJECT StorageDevice = NULL;

        ExEnterCriticalRegionAndAcquireResourceExclusive(&MountedVolumesResource); {
        if (VolumeDeviceObject->Vpb)
        {
            StorageDevice = VolumeCB->StorageDevice;
            ObReferenceObject(StorageDevice);
        }
        } ExReleaseResourceAndLeaveCriticalRegion(&MountedVolumesResource);
        if (!StorageDevice)
        {
            if (MinorFunction != IRP_MN_CANCEL_REMOVE_DEVICE)
                Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
        }

        // IRP_MN_CANCEL_REMOVE_DEVICE must always succeed.
        if (MinorFunction == IRP_MN_CANCEL_REMOVE_DEVICE)
            Irp->IoStatus.Status = STATUS_SUCCESS;
        IoSkipCurrentIrpStackLocation(Irp);
        Status = IoCallDriver(StorageDevice, Irp);
        ObDereferenceObject(StorageDevice);
        return Status;
    }
    }

Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
