/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new write APIs
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

/* GLOBALS *****************************************************************/

/* FUNCTIONS ****************************************************************/

_Function_class_(IRP_MJ_WRITE)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdWrite(_In_ PDEVICE_OBJECT VolumeDeviceObject,
             _Inout_ PIRP Irp)
{
    /* Overview:
     * Handles write requests.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-write
     */
    NTSTATUS Status;
    ULONG Information = 0;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PUCHAR Buffer = (PUCHAR)(GetBuffer(Irp));
    LARGE_INTEGER ByteOffset = IrpSp->Parameters.Write.ByteOffset;
    ULONG Length = IrpSp->Parameters.Write.Length;
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PVolumeContextBlock VolumeCB = VolumeDeviceObject->DeviceExtension;
    PFileContextBlockEx FileCB = GetFileContextBlockEx(FileObject);
    PNtfsVolume DiskVolume = VolumeCB ? VolumeCB->DiskVolume : NULL;

    if (!FileCB || !DiskVolume || NtfsVolumeIsReadOnly(DiskVolume))
    {
        Status = GetFsContext(FileObject) ? STATUS_INVALID_DEVICE_REQUEST : STATUS_INVALID_PARAMETER;
        goto Done;
    }

    PNtfsFileRecord FileRec = FileCB->FileRec;
    AttributeType RequestedType = FileCB->RequestedType;
    PWSTR RequestedStream = FileCB->RequestedStream;

    // Set the offset to end of file if FILE_APPEND_DATA is set
    if (FileCB->DesiredAccess == FILE_APPEND_DATA)
    {
        ByteOffset.HighPart = -1;
        ByteOffset.LowPart = FILE_WRITE_TO_END_OF_FILE;
    }

    ExEnterCriticalRegionAndAcquireResourceShared(&VolumeCB->WriteResource); {
    Status = VerifyVolumeContextBlock(VolumeCB);
    if (!NT_SUCCESS(Status))
        goto Unlock;
    if (FlagOn(VolumeCB->Flags, NTFS_VCB_SHUTDOWN))
        Status = STATUS_TOO_LATE;
    else
        Status = NtfsFileRecordWriteFileData(FileRec,
                                             RequestedType,
                                             RequestedStream,
                                             Buffer,
                                             &Length,
                                             &ByteOffset);
Unlock: ;
    } ExReleaseResourceAndLeaveCriticalRegion(&VolumeCB->WriteResource);
    if (!NT_SUCCESS(Status))
        goto Done;

    Information = Length;
    if (Length && (FileObject->Flags & FO_SYNCHRONOUS_IO))
        FileObject->CurrentByteOffset.QuadPart = ByteOffset.QuadPart + Length;

Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
