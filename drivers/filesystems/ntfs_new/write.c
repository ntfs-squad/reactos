/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new write APIs
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

_Function_class_(IRP_MJ_WRITE)
_Function_class_(DRIVER_DISPATCH)
DECLSPEC_NOINLINE_FROM_PAGED // Manipulates paging file
NTSTATUS
NTAPI
NtfsFsdWrite(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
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
    LARGE_INTEGER RequestedOffset = IrpSp->Parameters.Write.ByteOffset;
    ULONG RequestedLength = IrpSp->Parameters.Write.Length;
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PVolumeContextBlock VolumeCB = VolumeDeviceObject->DeviceExtension;
    PFileContextBlockEx FileCB = GetFileContextBlockEx(FileObject);
    PNtfsVolume DiskVolume = VolumeCB ? VolumeCB->DiskVolume : NULL;

    if (!FileCB || !DiskVolume || NtfsVolumeIsReadOnly(DiskVolume))
    {
        Status = GetFsContext(FileObject) ? STATUS_INVALID_DEVICE_REQUEST : STATUS_INVALID_PARAMETER;
        goto Done;
    }
    if (RequestedOffset.QuadPart < -1)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }

    PNtfsFileRecord FileRec = FileCB->FileRec;
    ATTRIBUTE_TYPE_CODE RequestedType = FileCB->RequestedType;
    PWSTR RequestedStream = FileCB->RequestedStream;
    ULONGLONG Length = RequestedLength;
    ULONGLONG Offset = RequestedOffset.QuadPart;

    // Set the offset to end of file if FILE_APPEND_DATA is set
    if (FileCB->DesiredAccess == FILE_APPEND_DATA || RequestedOffset.QuadPart == -1)
        Offset = MAXULONGLONG;

    ExEnterCriticalRegionAndAcquireResourceExclusive(&VolumeCB->WriteResource); {
    Status = VerifyVolumeContextBlock(VolumeCB);
    if (!NT_SUCCESS(Status))
        goto Unlock;
    if (FlagOn(VolumeCB->Flags, NTFS_VCB_SHUTDOWN))
        Status = STATUS_TOO_LATE;
    else
        Status = NtfsFileRecordWriteAttributeData(FileRec,
                                                  RequestedType,
                                                  RequestedStream,
                                                  Buffer,
                                                  &Length,
                                                  &Offset);
    if (!NT_SUCCESS(Status))
        goto Unlock;

    Status = NtfsVolumeWriteFileRecord(DiskVolume, FileRec);
Unlock: ;
    } ExReleaseResourceAndLeaveCriticalRegion(&VolumeCB->WriteResource);
    if (!NT_SUCCESS(Status))
        goto Done;

    Information = (ULONG)(RequestedLength - Length);
    if (Information && (FileObject->Flags & FO_SYNCHRONOUS_IO))
        FileObject->CurrentByteOffset.QuadPart = Offset + Information;

Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
