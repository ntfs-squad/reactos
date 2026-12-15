/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Justin Miller <justin.miller@reactos.org>
 *              Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include "ntfspch.h"

CODE_SEG("PAGE")
NTSTATUS
DeviceIoControl(
    _In_    PDEVICE_OBJECT DeviceObject,
    _In_    ULONG ControlCode,
    _In_    PVOID InputBuffer,
    _In_    ULONG InputBufferSize,
    _Inout_ PVOID OutputBuffer,
    _Inout_ PULONG OutputBufferSize,
    _In_    BOOLEAN Override)
{
    PAGED_CODE();

    KEVENT Event;
    IO_STATUS_BLOCK IoStatus;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    PIRP Irp = IoBuildDeviceIoControlRequest(ControlCode,
                                             DeviceObject,
                                             InputBuffer,
                                             InputBufferSize,
                                             OutputBuffer,
                                             (OutputBufferSize) ? *OutputBufferSize : 0,
                                             FALSE,
                                             &Event,
                                             &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (Override)
    {
        PIO_STACK_LOCATION IrpSp = IoGetNextIrpStackLocation(Irp);
        IrpSp->Flags |= SL_OVERRIDE_VERIFY_VOLUME;
    }

    NTSTATUS Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Suspended, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    if (OutputBufferSize)
        *OutputBufferSize = IoStatus.Information;

    return Status;
}
