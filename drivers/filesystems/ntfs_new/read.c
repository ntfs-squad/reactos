/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new entry point
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

static
CODE_SEG("PAGE")
NTSTATUS
ReadVolumeFile(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _Out_ PULONG Information)
{
    NTSTATUS Status;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP ReadIrp;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PVolumeContextBlock VolCB = VolumeDeviceObject->DeviceExtension;
    LARGE_INTEGER ReadOffset = IrpSp->Parameters.Read.ByteOffset;
    ULONG RequestedLength = IrpSp->Parameters.Read.Length;
    ULONG BytesPerSector = NtfsVolumeGetBytesPerSector(VolCB->DiskVolume);
    PAGED_CODE();

    ASSERT(GetNodeTypeCode(FileObject) == NTC_FILE);

    if (ReadOffset.QuadPart < 0 || !BytesPerSector ||
        ReadOffset.QuadPart % BytesPerSector || RequestedLength % BytesPerSector)
        return STATUS_INVALID_PARAMETER;

    ULONGLONG VolumeSize = NtfsVolumeGetSize(VolCB->DiskVolume);
    if (ReadOffset.QuadPart >= VolumeSize)
        return STATUS_END_OF_FILE;

    /* Subtract before comparing to avoid overflowing ReadOffset + RequestedLength. */
    if ((ULONGLONG)RequestedLength > (ULONGLONG)(VolumeSize - ReadOffset.QuadPart))
        RequestedLength = (ULONG)(VolumeSize - ReadOffset.QuadPart);

    /* The volume device uses neither I/O. Lock the caller's pages before
     * handing a system mapping to the storage stack's synchronous IRP. */
    if (!Irp->MdlAddress && !Irp->AssociatedIrp.SystemBuffer)
    {
        if (!IoAllocateMdl(Irp->UserBuffer, RequestedLength, FALSE, FALSE, Irp))
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = STATUS_SUCCESS;
        _SEH2_TRY
        {
            MmProbeAndLockPages(Irp->MdlAddress, Irp->RequestorMode, IoWriteAccess);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status))
        {
            IoFreeMdl(Irp->MdlAddress);
            Irp->MdlAddress = NULL;
            return Status;
        }
        /* The I/O manager unlocks and frees this MDL when Irp completes. */
    }

    PUCHAR Buffer = GetBuffer(Irp);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    ReadIrp = IoBuildSynchronousFsdRequest(IRP_MJ_READ,
                                          VolCB->StorageDevice,
                                          Buffer,
                                          RequestedLength,
                                          &ReadOffset,
                                          &Event,
                                          &IoStatus);
    if (!ReadIrp)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = IoCallDriver(VolCB->StorageDevice, ReadIrp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    *Information = IoStatus.Information;
    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
        FileObject->CurrentByteOffset.QuadPart = ReadOffset.QuadPart + *Information;
    return Status;
}

_Function_class_(IRP_MJ_READ)
_Function_class_(DRIVER_DISPATCH)
DECLSPEC_NOINLINE_FROM_PAGED // Manipulates paging file
NTSTATUS
NTAPI
NtfsFsdRead(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
    /* Overview:
     * Handles read requests.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-read
     */
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Information = 0;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PFileContextBlock FileContext = GetFileContextBlock(FileObject);
    LARGE_INTEGER ReadOffset = IrpSp->Parameters.Read.ByteOffset;
    ULONGLONG RequestedLength = IrpSp->Parameters.Read.Length;

    if (!FileContext)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }

    // Optimization: If we aren't reading anything, we're already done.
    if (!RequestedLength)
        goto Done;

    if (FileContext->FCBHeader.NodeTypeCode == NTC_FILE)
    {
        Status = ReadVolumeFile(VolumeDeviceObject, Irp, &Information);
        goto Done;
    }

    PFileContextBlockEx FileCB = (PFileContextBlockEx)FileContext;
    if (!FileCB->FileRec || !FileCB->RequestedType)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }

    // Ensure the file has a valid resident StandardInformation attribute
    ULONG FileAttributes;
    ULONGLONG BytesToRead = sizeof(FileAttributes);
    Status = NtfsFileRecordReadAttributeData(FileCB->FileRec,
                                             $STANDARD_INFORMATION,
                                             NULL,
                                             (PUCHAR)&FileAttributes,
                                             &BytesToRead,
                                             FIELD_OFFSET(STANDARD_INFORMATION, FileAttributes));
    if (!NT_SUCCESS(Status))
        goto Done;
    if (BytesToRead != 0)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    ASSERT(!(FileAttributes & FILE_ATTRIBUTE_COMPRESSED));
    ASSERT(!(FileAttributes & FILE_ATTRIBUTE_ENCRYPTED));

    // TODO: Investigate minor function before reading
    if (IrpSp->MinorFunction == IRP_MN_COMPLETE)
        __debugbreak();

    // Copy data from $DATA into file buffer.
    Status = NtfsFileRecordReadAttributeData(FileCB->FileRec,
                                             FileCB->RequestedType,
                                             FileCB->RequestedStream,
                                             (PUCHAR)(GetBuffer(Irp)),
                                             &RequestedLength,
                                             ReadOffset.QuadPart);
    if (!NT_SUCCESS(Status))
        goto Done;

    Information = IrpSp->Parameters.Read.Length - RequestedLength;
    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
        FileObject->CurrentByteOffset.QuadPart = ReadOffset.QuadPart + Information;

Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
