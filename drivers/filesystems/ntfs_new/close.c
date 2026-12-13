/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new file close APIs
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */


#include "ntfspch.h"

/* GLOBALS *****************************************************************/

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsDestroyFileContextBlock)
#pragma alloc_text(PAGE, NtfsFsdCleanup)
#pragma alloc_text(PAGE, NtfsFsdClose)
#pragma alloc_text(PAGE, NtfsFsdShutdown)
#pragma alloc_text(PAGE, NtfsUnload)
#endif

/* FUNCTIONS ****************************************************************/
VOID
NtfsDestroyFileContextBlock(_In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PFileContextBlock FileContext = GetFileContextBlock(FileObject);

    PAGED_CODE();

    if (!FileContext)
        return;

    if (FileObject->SectionObjectPointer == &FileContext->SectionObjectPointers)
        FileObject->SectionObjectPointer = NULL;

    PFSRTL_ADVANCED_FCB_HEADER FCBHeader = &FileContext->FCBHeader;
    FsRtlTeardownPerStreamContexts(FCBHeader);

    if (FCBHeader->NodeTypeCode == NTC_FILE_EX)
    {
        PFileContextBlockEx FileCB = FileObject->FsContext;
        if (FileCB->StreamCB)
            ExFreePool(FileCB->StreamCB);
        if (FileCB->FileName.Buffer)
            ExFreePool(FileCB->FileName.Buffer);
        if (FileCB->RequestedStream)
            ExFreePool(FileCB->RequestedStream);
        FsRtlUninitializeFileLock(&FileCB->FileLock);
        NtfsFileRecordDestroy(FileCB->FileRec);
    }

    if (FCBHeader->PagingIoResource)
        ExDeleteResourceLite(FCBHeader->PagingIoResource);
    if (FCBHeader->Resource)
        ExDeleteResourceLite(FCBHeader->Resource);
    FileObject->FsContext = NULL;
    ExFreePool(FileContext);
}

_Function_class_(IRP_MJ_CLEANUP)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdCleanup(_In_ PDEVICE_OBJECT VolumeDeviceObject,
               _Inout_ PIRP Irp)
{
    /* Overview:
     * If the device object is the control device, complete the IRP.
     * Otherwise, perform any cleanup as needed.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-cleanup
     */
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;

    PAGED_CODE();
    if (VolumeDeviceObject != FileSystemDeviceObject &&
        GetFileContextBlock(FileObject) &&
        !FlagOn(FileObject->Flags, FO_CLEANUP_COMPLETE))
    {
        FsRtlEnterFileSystem();
        CcUninitializeCacheMap(FileObject, NULL, NULL);
        SetFlag(FileObject->Flags, FO_CLEANUP_COMPLETE);
        FsRtlExitFileSystem();
    }

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

_Function_class_(IRP_MJ_CLOSE)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdClose(_In_ PDEVICE_OBJECT VolumeDeviceObject,
             _Inout_ PIRP Irp)
{
    /* Overview:
     * All instances of a file object have been closed.
     * Do any processing required and complete the IRP.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-close
     */
    PAGED_CODE();

    if (VolumeDeviceObject == FileSystemDeviceObject)
    {
        DPRINT1("Closing global NTFS!\n");
        goto Done;
    }

    NtfsDestroyFileContextBlock(Irp);

Done:
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

_Function_class_(IRP_MJ_SHUTDOWN)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdShutdown(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                _Inout_ PIRP Irp)
{
    /* Overview:
     * Occurs when the system is being shutdown.
     * Do any cleanup needed and return STATUS_SUCCESS.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-shutdown
     */
    PAGED_CODE();
    if (VolumeDeviceObject != FileSystemDeviceObject)
        goto Done;

    FsRtlEnterFileSystem();
    ExAcquireResourceExclusiveLite(&MountedVolumesResource, TRUE);
    for (PLIST_ENTRY Entry = MountedVolumes.Flink; Entry != &MountedVolumes; Entry = Entry->Flink)
    {
        PVolumeContextBlock VolumeCB = CONTAINING_RECORD(Entry, VolumeContextBlock, VolumeLinks);
        ExAcquireResourceExclusiveLite(&VolumeCB->WriteResource, TRUE);

        KEVENT Event;
        IO_STATUS_BLOCK IoStatus;
        KeInitializeEvent(&Event, NotificationEvent, FALSE);
        PIRP ShutdownIrp = IoBuildSynchronousFsdRequest(IRP_MJ_SHUTDOWN,
                                                        VolumeCB->StorageDevice,
                                                        NULL,
                                                        0,
                                                        NULL,
                                                        &Event,
                                                        &IoStatus);
        if (ShutdownIrp)
        {
            NTSTATUS Status = IoCallDriver(VolumeCB->StorageDevice, ShutdownIrp);
            if (Status == STATUS_PENDING)
            {
                KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
                Status = IoStatus.Status;
            }
            if (!NT_SUCCESS(Status))
                DPRINT("NTFS storage shutdown returned 0x%08lx\n", Status);
        }

        SetFlag(VolumeCB->Flags, NTFS_VCB_SHUTDOWN);
        ExReleaseResourceLite(&VolumeCB->WriteResource);
    }
    ExReleaseResourceLite(&MountedVolumesResource);
    IoUnregisterFileSystem(VolumeDeviceObject);
    IoDeleteDevice(VolumeDeviceObject);
    FsRtlExitFileSystem();

Done:
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

_Function_class_(DRIVER_UNLOAD)
VOID
NTAPI
NtfsUnload(_In_ _Unreferenced_parameter_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    ExDeleteResourceLite(&MountedVolumesResource);
    ObDereferenceObject(FileSystemDeviceObject);
    FileSystemDeviceObject = NULL;
}
