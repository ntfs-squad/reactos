/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Kernelmode glue
 * COPYRIGHT:   Copyright 2024 Justin Miller <justin.miller@reactos.org>
 *              Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include <ntifs.h>
#include <ntdddisk.h>
#include <ntfs_km.h>
#include "untfslib_internal.h"

void* __cdecl operator new(size_t Size, NTFS_POOL PoolType, ULONG Tag) noexcept
{
    Size = (Size != 0) ? Size : 1;
    void* Object = ExAllocatePoolWithTag(static_cast<POOL_TYPE>(PoolType), Size, Tag);
#if DBG
    if (Object)
        RtlFillMemory(Object, Size, 0xCD);
#endif
    return Object;
}

void* __cdecl operator new(size_t Size, NTFS_POOL PoolType) noexcept
{
    return ::operator new(Size, PoolType, TAG_NTFS);
}

void* __cdecl operator new[](size_t Size, NTFS_POOL PoolType, ULONG Tag) noexcept
{
    return ::operator new(Size, PoolType, Tag);
}

void* __cdecl operator new[](size_t Size, NTFS_POOL PoolType) noexcept
{
    return ::operator new(Size, PoolType, TAG_NTFS);
}

void __cdecl operator delete(void* Object)
{
    if (Object)
        ExFreePool(Object);
}

void __cdecl operator delete(void* Object, size_t Size)
{
    UNREFERENCED_PARAMETER(Size);
    ::operator delete(Object);
}

void __cdecl operator delete[](void* Object)
{
    ::operator delete(Object);
}

/* We can only transfer what can be represented in one MDL at a time. The
 * maximum size that can be represented in one MDL varies by NT version and
 * architecture.
 *
 * The calculation for Windows XP/Windows Server 2003/NT5.2 and older is:
 *     PAGE_SIZE * (MaxMDLPayloadSize / sizeof(PFN_NUMBER)), where:
 *         - MaxMDLPayloadSize = MAXUSHORT - sizeof(MDL)
 *     Note: MAXUSHORT is 65535, and PFN_NUMBER is a typedef of ULONG_PTR.
 *
 * The calculation for Windows Vista/Server 2008/NT6.0 is:
 *     2 GiB - PAGE_SIZE
 *
 * The calculation for Windows 7/Server 2008 R2/NT 6.1 and newer is:
 *     4 GiB - PAGE_SIZE
 *
 * See also: https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-ioallocatemdl#remarks
 */
#if NTDDI_VERSION <= NTDDI_WS03SP4 || defined(__REACTOS__) // TODO: Get rid of this pin when ReactOS can support larger MDLs.
#define MDL_MAX_PAYLOAD_SIZE (MAXUSHORT - sizeof(MDL))
#define MAX_BYTES_PER_MDL static_cast<ULONG>(PAGE_SIZE * (MDL_MAX_PAYLOAD_SIZE / sizeof(PFN_NUMBER)))
#elif NTDDI_VERSION <= NTDDI_VISTASP4
#define MAX_BYTES_PER_MDL static_cast<ULONG>((1ULL << 31) - PAGE_SIZE)
#else
#define MAX_BYTES_PER_MDL static_cast<ULONG>((1ULL << 32) - PAGE_SIZE)
#endif

NTSTATUS
NtfsDiskInitializeKm(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PNtfsDevice DeviceOut)
{
    NTSTATUS Status;
    DISK_GEOMETRY DiskGeometry;

    if (!DeviceObject || !DeviceOut)
        return STATUS_INVALID_PARAMETER;

    /* Get disk geometry information */
    KEVENT Event;
    PIRP Irp;
    IO_STATUS_BLOCK IoStatus;

    // Build IRP to receive disk geometry information
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_DISK_GET_DRIVE_GEOMETRY,
                                        DeviceObject,
                                        NULL,
                                        0,
                                        &DiskGeometry,
                                        sizeof(DISK_GEOMETRY),
                                        FALSE,
                                        &Event,
                                        &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoGetNextIrpStackLocation(Irp)->Flags |= SL_OVERRIDE_VERIFY_VOLUME;

    // Call driver with our IRP
    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Suspended, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    *DeviceOut = NtfsDevice();
    DeviceOut->BytesPerSector = DiskGeometry.BytesPerSector;
    DeviceOut->Internal = reinterpret_cast<PVOID*>(DeviceObject);
    return Status;
}

static
_Function_class_(IO_COMPLETION_ROUTINE)
NTSTATUS
NTAPI
BypassCompletion(_In_ PDEVICE_OBJECT DeviceObject,
                 _In_ PIRP Irp,
                 _Inout_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    /* Paging reads can wait at APC_LEVEL, where completion APCs cannot run.
     * Bypass the completion APC to avoid deadlock.
     */
    KeSetEvent(static_cast<PKEVENT>(Context), IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS
AccessVolumeAligned(_In_ ULONG MajorFunction,
                    _In_ PNtfsDevice Device,
                    _In_ LONGLONG Offset,
                    _In_ LONGLONG Length,
                    _Inout_ PVOID Buffer)
{
    PAGED_CODE();
    ASSERT(Offset % Device->BytesPerSector == 0); /* Offset is sector aligned */
    ASSERT(Length % Device->BytesPerSector == 0); /* Length is sector aligned */
    ASSERT(BYTE_OFFSET(Buffer) == 0);     /* Buffer is page aligned */
    ASSERT(MajorFunction == IRP_MJ_READ || MajorFunction == IRP_MJ_WRITE);
    PDEVICE_OBJECT DeviceObject = reinterpret_cast<PDEVICE_OBJECT>(Device->Internal);
    PUCHAR CurrentBuffer = static_cast<PUCHAR>(Buffer);

    while (Length)
    {
        KEVENT Event;
        IO_STATUS_BLOCK Iosb;
        LARGE_INTEGER ByteOffset;
        ULONG RequestedLength = static_cast<ULONG>(min(Length, MAX_BYTES_PER_MDL));
        NTSTATUS Status;
        ULONG Information;
        PIRP Irp;

        ByteOffset.QuadPart = Offset;
        KeInitializeEvent(&Event, NotificationEvent, FALSE);

        Irp = IoBuildAsynchronousFsdRequest(MajorFunction,
                                            DeviceObject,
                                            CurrentBuffer,
                                            RequestedLength,
                                            &ByteOffset,
                                            &Iosb);
        if (!Irp)
            return STATUS_INSUFFICIENT_RESOURCES;

        SetFlag(IoGetNextIrpStackLocation(Irp)->Flags, SL_OVERRIDE_VERIFY_VOLUME);
        IoSetCompletionRoutine(Irp, BypassCompletion, &Event, TRUE, TRUE, TRUE);

        Status = IoCallDriver(DeviceObject, Irp);
        if (Status == STATUS_PENDING)
            KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);

        Iosb = Irp->IoStatus;
        Status = Iosb.Status;
        Information = Iosb.Information;

        if (!NT_SUCCESS(Status))
            goto Cleanup;

        if (Information != RequestedLength)
        {
            Status = STATUS_DEVICE_DATA_ERROR;
            goto Cleanup;
        }

        /* Buffered reads return data to the IRP system buffer instead of our own.
         * Copy the IRP system buffer into our buffer before freeing the IRP.
         */
        if ((Irp->Flags & IRP_BUFFERED_IO) && (Irp->Flags & IRP_INPUT_OPERATION))
            RtlCopyMemory(CurrentBuffer, Irp->AssociatedIrp.SystemBuffer, Information);

Cleanup:
        // Free IRP buffer, MDLs, and the IRP
        if (Irp->Flags & IRP_DEALLOCATE_BUFFER)
            ExFreePool(Irp->AssociatedIrp.SystemBuffer);
        while (Irp->MdlAddress)
        {
            PMDL Mdl = Irp->MdlAddress;
            Irp->MdlAddress = Mdl->Next;
            MmUnlockPages(Mdl);
            IoFreeMdl(Mdl);
        }
        IoFreeIrp(Irp);

        if (!NT_SUCCESS(Status))
            return Status;

        Offset += RequestedLength;
        CurrentBuffer += RequestedLength;
        Length -= RequestedLength;
    }

    return STATUS_SUCCESS;
}

static NTSTATUS
AccessVolume(_In_ ULONG MajorFunction,
             _In_ PNtfsDevice Device,
             _In_ LONGLONG Offset,
             _In_ LONGLONG Length,
             _Inout_ PVOID Buffer)
{
    NTSTATUS Status;
    PUCHAR TemporaryBuffer;
    LONGLONG AlignedOffset, AlignedLength;
    const ULONG BytesPerSector = Device->BytesPerSector;
    ASSERT(MajorFunction == IRP_MJ_READ || MajorFunction == IRP_MJ_WRITE);

    if (!Length)
        return STATUS_SUCCESS;

    AlignedOffset = Offset - (Offset % BytesPerSector);
    AlignedLength = static_cast<LONGLONG>(
        ALIGN_UP_BY(static_cast<ULONGLONG>(Offset % BytesPerSector) + Length, BytesPerSector));

    // Optimization: if the read/write is already page and sector aligned, do it directly.
    if (AlignedOffset == Offset
        && AlignedLength == Length
        && BYTE_OFFSET(Buffer) == 0)
    {
        return AccessVolumeAligned(MajorFunction,
                                   Device,
                                   AlignedOffset,
                                   AlignedLength,
                                   Buffer);
    }

    /* Allocations of at least PAGE_SIZE are page-aligned.
     * Ensure the temporary buffer is page aligned by allocating at least a page.
     */
    TemporaryBuffer = static_cast<PUCHAR>(ExAllocatePoolWithTag(NonPagedPool,
                                                               max(static_cast<SIZE_T>(AlignedLength),
                                                                   static_cast<SIZE_T>(PAGE_SIZE)),
                                                               TAG_NTFS));
    if (!TemporaryBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    // Optimization: If we are writing to an already sector aligned region, we can skip the disk read.
    if (MajorFunction == IRP_MJ_WRITE
        && AlignedOffset == Offset
        && AlignedLength == Length)
    {
        goto Complete;
    }

    // Fill the temporary buffer with an aligned read.
    Status = AccessVolumeAligned(IRP_MJ_READ,
                                 Device,
                                 AlignedOffset,
                                 AlignedLength,
                                 TemporaryBuffer);

    if (!NT_SUCCESS(Status))
        goto Done;

Complete:
    if (MajorFunction == IRP_MJ_READ)
    {
        RtlCopyMemory(Buffer,
                      TemporaryBuffer + (Offset % BytesPerSector),
                      static_cast<SIZE_T>(Length));
    }

    else /* MajorFunction == IRP_MJ_WRITE */
    {
        RtlCopyMemory(TemporaryBuffer + (Offset % BytesPerSector),
                      Buffer,
                      static_cast<SIZE_T>(Length));

        Status = AccessVolumeAligned(MajorFunction,
                                     Device,
                                     AlignedOffset,
                                     AlignedLength,
                                     TemporaryBuffer);
    }

Done:
    ExFreePool(TemporaryBuffer);
    return Status;
}

#ifdef __cplusplus
extern "C" {
#endif

VOID
NtfsAssertPagedCode(VOID)
{
    PAGED_CODE();
}

NTSTATUS
NtfsReadVolume(_In_    PNtfsDevice Device,
               _In_    LONGLONG Offset,
               _In_    LONGLONG Length,
               _Out_writes_bytes_all_(Length) PVOID Buffer)
{
    return AccessVolume(IRP_MJ_READ, Device, Offset, Length, Buffer);
}

NTSTATUS
NtfsWriteVolume(_In_    PNtfsDevice Device,
                _In_    LONGLONG Offset,
                _In_    LONGLONG Length,
                _In_reads_bytes_(Length) const VOID* Buffer)
{
    return AccessVolume(IRP_MJ_WRITE, Device, Offset, Length, const_cast<PVOID>(Buffer));
}

BOOLEAN
NtfsIsNameInExpression(_In_     PUNICODE_STRING Expression,
                       _In_     PUNICODE_STRING Name,
                       _In_     BOOLEAN IgnoreCase,
                       _In_opt_ PWCHAR UpcaseTable)
{
    return FsRtlIsNameInExpression(Expression,
                                   Name,
                                   IgnoreCase,
                                   UpcaseTable);
}

#ifdef __cplusplus
}
#endif
