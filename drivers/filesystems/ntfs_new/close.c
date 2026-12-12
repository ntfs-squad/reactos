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
#pragma alloc_text(PAGE, NtfsFsdClose)
#endif

/* FUNCTIONS ****************************************************************/
NTSTATUS
NtfsDestroyFileContextBlock(_In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PFileContextBlock FileContext = GetFileContextBlock(FileObject);

    PAGED_CODE();

    if (!FileContext)
        return STATUS_INVALID_PARAMETER;

    PFSRTL_ADVANCED_FCB_HEADER FCBHeader = &FileContext->FCBHeader;
    if (FileObject->SectionObjectPointer == &FileContext->SectionObjectPointers)
    {
        if (FileObject->PrivateCacheMap)
            CcUninitializeCacheMap(FileObject, NULL, NULL);
        FileObject->SectionObjectPointer = NULL;
    }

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

    if (VolumeDeviceObject == FileSystemDeviceObject)
    {
        // DeviceObject represents the file system instead of a logical volume.
        DPRINT1("Closing global NTFS!\n");
        Irp->IoStatus.Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    }

    NTSTATUS Status = NtfsDestroyFileContextBlock(Irp);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
