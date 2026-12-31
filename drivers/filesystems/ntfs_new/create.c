/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new file creation APIs
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

static CACHE_MANAGER_CALLBACKS NtfsCacheCallbacks =
{
    .AcquireForLazyWrite = NtfsAcqLazyWrite,
    .ReleaseFromLazyWrite = NtfsRelLazyWrite,
    .AcquireForReadAhead = NtfsAcqReadAhead,
    .ReleaseFromReadAhead = NtfsRelReadAhead,
};

CODE_SEG("PAGE")
static
ULONG
GetAccessFlags(
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PAGED_CODE();

    // TODO: Handle file access and volume access in this function.
    if (!IsVolumeOpen(IrpSp->DeviceObject, IrpSp))
        return 0;

    KPROCESSOR_MODE AccessMode = FlagOn(IrpSp->Flags, SL_FORCE_ACCESS_CHECK) ? UserMode : Irp->RequestorMode;
    PACCESS_STATE AccessState = IrpSp->Parameters.Create.SecurityContext->AccessState;
    const ACCESS_MASK RequiredAccess = FILE_READ_DATA | FILE_WRITE_DATA;

    if (FlagOn(AccessState->PreviouslyGrantedAccess, RequiredAccess) == RequiredAccess ||
        SeSinglePrivilegeCheck(SeExports->SeManageVolumePrivilege, AccessMode))
        return FCB_FLAGS_MANAGE_VOLUME_ACCESS;

    PSECURITY_DESCRIPTOR Descriptor;
    BOOLEAN Allocated;
    if (!NT_SUCCESS(ObGetObjectSecurity(IrpSp->FileObject->Vpb->RealDevice, &Descriptor, &Allocated)) || !Descriptor)
        return 0;

    ACCESS_MASK GrantedAccess;
    NTSTATUS AccessStatus;
    BOOLEAN Allowed = SeAccessCheck(Descriptor, &AccessState->SubjectSecurityContext, FALSE, RequiredAccess,
                                    0, NULL, IoGetFileObjectGenericMapping(), AccessMode, &GrantedAccess, &AccessStatus);
    ObReleaseObjectSecurity(Descriptor, Allocated);
    return Allowed ? FCB_FLAGS_MANAGE_VOLUME_ACCESS : 0;
}

_Function_class_(IRP_MJ_CREATE)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
NTSTATUS
NTAPI
NtfsFsdCreate(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
    /* Overview:
     * Handle creation or opening of a file, device, directory, or volume.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-create
     */
    NTSTATUS Status;
    ULONG Information = 0;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    const ULONG CreateOptions = IrpSp->Parameters.Create.Options;
    const UINT8 Disposition = GetDisposition(CreateOptions);
    PAGED_CODE();

    if (VolumeDeviceObject == FileSystemDeviceObject)
    {
        // DeviceObject represents the file system instead of a logical volume.
        DPRINT1("Opening file system\n");
        Status = STATUS_SUCCESS;
        Information = FILE_OPENED;
        goto Done;
    }
    if (!FileObject)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }

    const BOOLEAN IsVolume = FileObject->FileName.Length == 0 && FileObject->RelatedFileObject == NULL;
    const SIZE_T ContextSize = IsVolume ? sizeof(FileContextBlock) : sizeof(FileContextBlockEx);
    PFileContextBlock FileContext = ExAllocatePoolZero(NonPagedPool, ContextSize, TAG_NTFS);
    if (!FileContext)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    FileContext->FCBHeader.NodeTypeCode = IsVolume ? NTC_FILE : NTC_FILE_EX;
    FileContext->FCBHeader.NodeByteSize = (CSHORT)ContextSize;

    Status = ExInitializeResourceLite(&FileContext->MainResource);
    if (!NT_SUCCESS(Status))
    {
        ExFreePool(FileContext);
        goto Done;
    }
    FileContext->FCBHeader.Resource = &FileContext->MainResource;

    Status = ExInitializeResourceLite(&FileContext->PagingIoResource);
    if (!NT_SUCCESS(Status))
    {
        ExDeleteResourceLite(&FileContext->MainResource);
        ExFreePool(FileContext);
        goto Done;
    }
    FileContext->FCBHeader.PagingIoResource = &FileContext->PagingIoResource;

    ExInitializeFastMutex(&FileContext->HeaderMutex);
    FsRtlSetupAdvancedHeader(&FileContext->FCBHeader, &FileContext->HeaderMutex);

    /* Find the volume context block.
     * Creation is rejected if the volume is dismounted.
     */
    PVolumeContextBlock VolumeCB = VolumeDeviceObject->DeviceExtension;
    ExEnterCriticalRegionAndAcquireResourceShared(&MountedVolumesResource); {
    Status = VerifyVolumeContextBlock(VolumeCB);
    if (NT_SUCCESS(Status))
        InterlockedIncrement(&VolumeCB->OpenFileCount);
    } ExReleaseResourceAndLeaveCriticalRegion(&MountedVolumesResource);
    if (!NT_SUCCESS(Status))
    {
        ExDeleteResourceLite(&FileContext->PagingIoResource);
        ExDeleteResourceLite(&FileContext->MainResource);
        ExFreePool(FileContext);
        goto Done;
    }

    FileObject->FsContext = FileContext;
    FileObject->SectionObjectPointer = &FileContext->SectionObjectPointers;
    FileObject->Vpb = VolumeDeviceObject->Vpb;
    SetFlag(FileContext->Flags, GetAccessFlags(Irp));

    if (IsVolume)
    {
        if (Disposition != FILE_OPEN && Disposition != FILE_OPEN_IF)
            Status = STATUS_ACCESS_DENIED;
        else if (CreateOptions & FILE_DIRECTORY_FILE)
            Status = STATUS_NOT_A_DIRECTORY;
        else if (CreateOptions & (FILE_DELETE_ON_CLOSE | FILE_OPEN_BY_FILE_ID))
            Status = STATUS_INVALID_PARAMETER;
        if (!NT_SUCCESS(Status))
            goto Done;

        LARGE_INTEGER VolumeSize;
        VolumeSize.QuadPart = NtfsVolumeGetSize(VolumeCB->DiskVolume);
        FileContext->FCBHeader.IsFastIoPossible = FastIoIsNotPossible;
        FileContext->FCBHeader.AllocationSize = VolumeSize;
        FileContext->FCBHeader.FileSize = VolumeSize;
        FileContext->FCBHeader.ValidDataLength = VolumeSize;
        FileObject->Flags |= FO_NO_INTERMEDIATE_BUFFERING;
        Information = FILE_OPENED;
        goto Done;
    }

    PFileContextBlockEx FileCB = (PFileContextBlockEx)FileContext;
    FsRtlInitializeFileLock(&FileCB->FileLock, NULL, NULL);
#if 0
    // TODO: Check file access rights for user requests or SL_FORCE_ACCESS_CHECK.
    BOOLEAN PerformAccessChecks = (Irp->RequestorMode == UserMode) ||
                                  (IrpSp->Flags & SL_FORCE_ACCESS_CHECK);
#endif
    Status = NtfsVolumeGetFileRecordFromQuery(VolumeCB->DiskVolume,
                                              FileObject->FileName.Buffer,
                                              &FileCB->FileRec,
                                              &FileCB->RequestedType,
                                              &FileCB->RequestedStream);
    if (Status == STATUS_OBJECT_NAME_INVALID)
    {
        Information = FILE_DOES_NOT_EXIST;
        goto Done;
    }
    if (Status == STATUS_INSUFFICIENT_RESOURCES)
        goto Done;

    /* What we do here depends on the CreateDisposition value.
     * See https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-ntcreatefile
     */
    if (NT_SUCCESS(Status))
    {
        // The file was found.
        if (Disposition == FILE_CREATE)
        {
            // In this case, return an error.
            Status = STATUS_INVALID_PARAMETER;
            Information = FILE_EXISTS;
            goto Done;
        }
        // In every other case, we should continue to open the file.
    }
    else
    {
        // The file was not found.
        switch (Disposition)
        {
        case FILE_SUPERSEDE:
        case FILE_CREATE:
        case FILE_OPEN_IF:
        case FILE_OVERWRITE_IF:
            /* In these cases, create the file and open it.
             * Algorithm will probably be something like:
             *     - Call MFT to allocate a new file record.
             *     - Add $FILE_NAME attribute to parent directory tree.
             *     - Set FileCB->FileRec to the new file record.
             * MFT will handle finding a free RecordID and calling LFS.
             */
            DPRINT1("File creation not implemented! File: \"%S\"\n",
                    FileObject->FileName.Buffer);
            Status = STATUS_NOT_IMPLEMENTED;
            Information = FILE_DOES_NOT_EXIST;
            goto Done;
        case FILE_OPEN:
        case FILE_OVERWRITE:
        default:
            // In these cases, return an error.
            Status = STATUS_INVALID_PARAMETER;
            Information = FILE_DOES_NOT_EXIST;
            goto Done;
        }
    }

    FileContext->FCBHeader.IsFastIoPossible = FastIoIsPossible;
    FileCB->CreateOptions = CreateOptions;
    FileCB->DesiredAccess = IrpSp->Parameters.Create.SecurityContext->DesiredAccess;

    // Set file name
    USHORT FileNameLength = IrpSp->FileObject->FileName.Length;
    PWCHAR FileNameBuffer = (PWCHAR)ExAllocatePoolWithTag(PagedPool, FileNameLength * sizeof(WCHAR), TAG_NTFS);
    if (!FileNameBuffer)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        Information = FILE_DOES_NOT_EXIST;
        goto Done;
    }
    RtlCopyMemory(FileNameBuffer, IrpSp->FileObject->FileName.Buffer, FileNameLength);
    FileCB->FileName.Buffer = FileNameBuffer;
    FileCB->FileName.Length = FileNameLength;
    FileCB->FileName.MaximumLength = FileNameLength;
    // NOTE: FileNameBuffer gets freed when the FileCB is cleaned up.

    /* Assume that this is the first file stream request.
     * For more details see:
     * https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-_section_object_pointers
     *
     * TODO: Handle multiple opened files pointing to the same stream properly.
     */
    FileCB->StreamCB = (StreamContextBlock*)ExAllocatePoolWithTag(NonPagedPool, sizeof(StreamContextBlock), TAG_NTFS);
    if (!FileCB->StreamCB)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        Information = FILE_DOES_NOT_EXIST;
        goto Done;
    }
    RtlZeroMemory(&FileCB->StreamCB->SectionObjectPointers, sizeof(SECTION_OBJECT_POINTERS));

    // Special case: We don't need a file size for the NULL $DATA stream of a directory.
    PFILE_RECORD_SEGMENT_HEADER FRHeader = NtfsFileRecordGetHeader(FileCB->FileRec);
    if ((FRHeader->Flags & FILE_RECORD_IS_DIRECTORY)
        && FileCB->RequestedType == $DATA
        && FileCB->RequestedStream == NULL)
    {
        FileContext->FCBHeader.AllocationSize.QuadPart = 0;
        FileContext->FCBHeader.FileSize.QuadPart       = 0;
        FileContext->FCBHeader.ValidDataLength.QuadPart= 0;
        goto InitializeCacheMap;
    }

    PATTRIBUTE_RECORD_HEADER DataAttr;
    Status = NtfsFileRecordGetAttribute(FileCB->FileRec,
                                        FileCB->RequestedType,
                                        FileCB->RequestedStream,
                                        &DataAttr);
    if (Status == STATUS_NOT_FOUND)
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (!NT_SUCCESS(Status))
        goto Done;
    if (DataAttr->FormCode)
    {
        FileContext->FCBHeader.AllocationSize.QuadPart = DataAttr->Form.Nonresident.AllocatedLength;
        FileContext->FCBHeader.FileSize.QuadPart       = DataAttr->Form.Nonresident.FileSize;
        FileContext->FCBHeader.ValidDataLength.QuadPart= DataAttr->Form.Nonresident.ValidDataLength;
    }
    else
    {
        FileContext->FCBHeader.AllocationSize.QuadPart = 0;
        FileContext->FCBHeader.FileSize.QuadPart       = DataAttr->Form.Resident.ValueLength;
        FileContext->FCBHeader.ValidDataLength.QuadPart= DataAttr->Form.Resident.ValueLength;
    }

InitializeCacheMap:
    if (FileObject->PrivateCacheMap == NULL)
    {
        PCC_FILE_SIZES CCFileSizes = (PCC_FILE_SIZES)(&FileContext->FCBHeader.AllocationSize);
        CcInitializeCacheMap(FileObject,
                             CCFileSizes,
                             FALSE,
                             &NtfsCacheCallbacks,
                             FileCB);
        CcSetFileSizes(FileObject, CCFileSizes);
        CcSetReadAheadGranularity(FileObject, 0x10000);
        FileObject->Flags |= FO_CACHE_SUPPORTED;
    }

    Status = STATUS_SUCCESS;
    Information = FILE_OPENED;

Done:
    if (!NT_SUCCESS(Status))
        NtfsReleaseFileContext(Irp);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
