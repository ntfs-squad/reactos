/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new volume management
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"
#include <ntdddisk.h>

static
DECLSPEC_NOINLINE_FROM_PAGED // IoAcquireVpbSpinLock
NTSTATUS
NtfsGetVolumeInformation(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_writes_bytes_(*Length) PVOID SystemBuffer,
    _Inout_ PULONG Length)
{
    NTSTATUS Status;
    const ULONG VolumeInfoSize = FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel);
    PFILE_FS_VOLUME_INFORMATION Buffer = SystemBuffer;
    PVolumeContextBlock VolumeCB = DeviceObject->DeviceExtension;

    Status = VerifyVolumeContextBlock(VolumeCB);
    if (!NT_SUCCESS(Status))
        return Status;

    if (*Length < sizeof(FILE_FS_VOLUME_INFORMATION))
        return STATUS_INFO_LENGTH_MISMATCH;

    RtlZeroMemory(Buffer, VolumeInfoSize);
    PNtfsFileRecord VolumeFile;

    Status = NtfsVolumeGetFileRecord(VolumeCB->DiskVolume, $Volume, &VolumeFile);
    if (!NT_SUCCESS(Status))
        goto Done;

    LARGE_INTEGER CreationTime;
    LONGLONG BytesToRead = sizeof(CreationTime);
    Status = NtfsFileRecordReadAttributeData(VolumeFile,
                                             $STANDARD_INFORMATION,
                                             NULL,
                                             &CreationTime,
                                             &BytesToRead,
                                             FIELD_OFFSET(STANDARD_INFORMATION, CreationTime));
    if (NT_SUCCESS(Status) && BytesToRead == 0)
        Buffer->VolumeCreationTime = CreationTime;

    NtfsFileRecordDestroy(VolumeFile);
Done: ;
    KIRQL OldIrql;
    ULONG LabelLength, BytesToCopy;
    IoAcquireVpbSpinLock(&OldIrql); {
    LabelLength = DeviceObject->Vpb->VolumeLabelLength;
    BytesToCopy = min(LabelLength, *Length - VolumeInfoSize);
    Buffer->VolumeSerialNumber = DeviceObject->Vpb->SerialNumber;
    Buffer->VolumeLabelLength = LabelLength;
    RtlCopyMemory(Buffer->VolumeLabel,
                  DeviceObject->Vpb->VolumeLabel,
                  BytesToCopy);
    } IoReleaseVpbSpinLock(OldIrql);
    *Length -= VolumeInfoSize + BytesToCopy;
    if (BytesToCopy < LabelLength)
        return STATUS_BUFFER_OVERFLOW;
    return STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
NtfsGetSizeInfo(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ FS_INFORMATION_CLASS Information,
    _Out_writes_bytes_(*Length) PVOID SystemBuffer,
    _Inout_ PULONG Length)
{
    NTSTATUS Status;
    PVolumeContextBlock VolumeCB = DeviceObject->DeviceExtension;
    PAGED_CODE();

    Status = VerifyVolumeContextBlock(VolumeCB);
    if (!NT_SUCCESS(Status))
        return Status;

    ULONGLONG FreeClusters;
    PNtfsVolume DiskVolume = VolumeCB->DiskVolume;
    Status = NtfsVolumeGetFreeClusters(DiskVolume, &FreeClusters);
    if (!NT_SUCCESS(Status))
        return Status;

    switch (Information)
    {
    case FileFsSizeInformation:
    {
        if (*Length < sizeof(FILE_FS_SIZE_INFORMATION))
            return STATUS_BUFFER_OVERFLOW;
        PFILE_FS_SIZE_INFORMATION Buffer = SystemBuffer;
        Buffer->TotalAllocationUnits.QuadPart = NtfsVolumeGetClustersInVolume(DiskVolume);
        Buffer->AvailableAllocationUnits.QuadPart = FreeClusters;
        Buffer->SectorsPerAllocationUnit = NtfsVolumeGetSectorsPerCluster(DiskVolume);
        Buffer->BytesPerSector = NtfsVolumeGetBytesPerSector(DiskVolume);
        *Length -= sizeof(FILE_FS_SIZE_INFORMATION);
        return STATUS_SUCCESS;
    }
    case FileFsFullSizeInformation:
    {
        if (*Length < sizeof(FILE_FS_FULL_SIZE_INFORMATION))
            return STATUS_BUFFER_OVERFLOW;
        PFILE_FS_FULL_SIZE_INFORMATION Buffer = SystemBuffer;
        Buffer->TotalAllocationUnits.QuadPart = NtfsVolumeGetClustersInVolume(DiskVolume);
        Buffer->CallerAvailableAllocationUnits.QuadPart = FreeClusters; // Without quotas, all free clusters are available to the caller.
        Buffer->ActualAvailableAllocationUnits.QuadPart = FreeClusters;
        Buffer->SectorsPerAllocationUnit = NtfsVolumeGetSectorsPerCluster(DiskVolume);
        Buffer->BytesPerSector = NtfsVolumeGetBytesPerSector(DiskVolume);
        *Length -= sizeof(FILE_FS_FULL_SIZE_INFORMATION);
        return STATUS_SUCCESS;
    }
    default:
        return STATUS_INVALID_PARAMETER;
    }
}

static
CODE_SEG("PAGE")
NTSTATUS
NtfsGetAttributeInfo(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Out_writes_bytes_(*Length) PVOID SystemBuffer,
    _Inout_ PULONG Length)
{
    NTSTATUS Status;
    size_t BytesToWrite;
    PFILE_FS_ATTRIBUTE_INFORMATION Buffer = SystemBuffer;
    PVolumeContextBlock VolumeCB = VolumeDeviceObject->DeviceExtension;
    PAGED_CODE();

    Status = VerifyVolumeContextBlock(VolumeCB);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!gShowVersionInfo)
        goto Fallback;

    UNICODE_STRING NTFSVer;
    NtfsVersion Version;
    NtfsVolumeGetVersion(VolumeCB->DiskVolume, &Version);

    // ShowVersionInfo doesn't account for versions with 2+ digits
    if (Version.MajorVersion > 9 || Version.MinorVersion > 9)
        goto Fallback;

    if (NtfsVolumeIsReadOnly(VolumeCB->DiskVolume))
    {
        // Report "NTFS x.x"
        const UNICODE_STRING Format = RTL_CONSTANT_STRING(L"NTFS %c.%c");
        const ULONG FsNameSize = Format.Length - (2 * sizeof(WCHAR));
        BytesToWrite = FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName) + FsNameSize;
        if (*Length < BytesToWrite)
            goto Fallback;
        RtlInitEmptyUnicodeString(&NTFSVer,
                                  Buffer->FileSystemName,
                                  FsNameSize);
        Status = RtlUnicodeStringPrintf(&NTFSVer,
                                        Format.Buffer,
                                        (WCHAR)(L'0' + Version.MajorVersion),
                                        (WCHAR)(L'0' + Version.MinorVersion));
        if (!NT_SUCCESS(Status))
            goto Fallback;
        Buffer->FileSystemNameLength = FsNameSize;
    }
    else
    {
        // Report "NTFS x.x, Client x.x"
        const UNICODE_STRING Format = RTL_CONSTANT_STRING(L"NTFS %c.%c, Client %c.%c");
        const ULONG FsNameSize = Format.Length - (4 * sizeof(WCHAR));
        NtfsLfsClientVersion LfsClientVersion;
        Status = NtfsVolumeGetLfsClientVersion(VolumeCB->DiskVolume, &LfsClientVersion);
        if (!NT_SUCCESS(Status))
            goto Fallback;
        BytesToWrite = FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName) + FsNameSize;
        if (*Length < BytesToWrite)
            goto Fallback;
        RtlInitEmptyUnicodeString(&NTFSVer,
                                  Buffer->FileSystemName,
                                  FsNameSize);
        Status = RtlUnicodeStringPrintf(&NTFSVer,
                                        Format.Buffer,
                                        (WCHAR)(L'0' + Version.MajorVersion),
                                        (WCHAR)(L'0' + Version.MinorVersion),
                                        (WCHAR)(L'0' + LfsClientVersion.MajorVersion),
                                        (WCHAR)(L'0' + LfsClientVersion.MinorVersion));
        if (!NT_SUCCESS(Status))
            goto Fallback;
        Buffer->FileSystemNameLength = FsNameSize;
    }
    goto Complete;

Fallback: ;
    // Report "NTFS"
    const ULONG FsNameSize = 8;
    BytesToWrite = FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName) + FsNameSize;
    if (*Length < BytesToWrite)
        return STATUS_BUFFER_TOO_SMALL;
    Buffer->FileSystemNameLength = FsNameSize;
    RtlCopyMemory(Buffer->FileSystemName, L"NTFS", FsNameSize);
    *Length -= BytesToWrite;

Complete:
    /* For more information on FileSystemAttributes:
     * https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-smb/3065351b-0b78-4976-9a5a-11657d8857c7
     *
     * TODO: Add attributes as needed.
     */
    Buffer->FileSystemAttributes = FILE_CASE_PRESERVED_NAMES
                                   | FILE_UNICODE_ON_DISK
                                   | FILE_NAMED_STREAMS;

    if (NtfsVolumeIsReadOnly(VolumeCB->DiskVolume))
        Buffer->FileSystemAttributes |= FILE_READ_ONLY_VOLUME;

    Buffer->MaximumComponentNameLength = 255;
    *Length -= BytesToWrite;
    return STATUS_SUCCESS;
}

static
DECLSPEC_NOINLINE_FROM_PAGED // IoAcquireVpbSpinLock
NTSTATUS
NtfsSetVolumeLabel(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_reads_bytes_(Length) PFILE_FS_LABEL_INFORMATION NewLabel,
    _In_ ULONG Length)
{
    NTSTATUS Status;
    PVolumeContextBlock VolumeCB = DeviceObject->DeviceExtension;
    const ULONG LabelOffset = FIELD_OFFSET(FILE_FS_LABEL_INFORMATION, VolumeLabel);

    if (!VolumeCB)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (!NewLabel
        || Length < LabelOffset
        || NewLabel->VolumeLabelLength > Length - LabelOffset)
        return STATUS_INFO_LENGTH_MISMATCH;

    ExEnterCriticalRegionAndAcquireResourceExclusive(&VolumeCB->WriteResource); {
    Status = VerifyVolumeContextBlock(VolumeCB);
    if (!NT_SUCCESS(Status))
        goto Unlock;
    if (FlagOn(VolumeCB->Flags, NTFS_VCB_SHUTDOWN))
    {
        Status = STATUS_TOO_LATE;
        goto Unlock;
    }

    Status = NtfsVolumeSetVolumeLabel(VolumeCB->DiskVolume,
                                      NewLabel->VolumeLabel,
                                      NewLabel->VolumeLabelLength);
    if (!NT_SUCCESS(Status))
        goto Unlock;

    KIRQL OldIrql;
    IoAcquireVpbSpinLock(&OldIrql); {
    DeviceObject->Vpb->VolumeLabelLength = NewLabel->VolumeLabelLength;
    RtlCopyMemory(DeviceObject->Vpb->VolumeLabel,
                  NewLabel->VolumeLabel,
                  NewLabel->VolumeLabelLength);
    } IoReleaseVpbSpinLock(OldIrql);

Unlock: ;
    } ExReleaseResourceAndLeaveCriticalRegion(&VolumeCB->WriteResource);
    return Status;
}

_Function_class_(IRP_MJ_QUERY_VOLUME_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
NTSTATUS
NTAPI
NtfsFsdQueryVolumeInformation(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
    /* Overview:
     * Returns file system information.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-query-volume-information
     */
    NTSTATUS Status;
    ULONG Information = 0;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    FS_INFORMATION_CLASS FsInfoRequest = IrpSp->Parameters.QueryVolume.FsInformationClass;
    PVOID SystemBuffer = Irp->AssociatedIrp.SystemBuffer;
    ULONG BufferLength = IrpSp->Parameters.QueryVolume.Length;
    PAGED_CODE();

    switch (FsInfoRequest)
    {
    case FileFsVolumeInformation:
        Status = NtfsGetVolumeInformation(VolumeDeviceObject,
                                          SystemBuffer,
                                          &BufferLength);
        break;
    case FileFsSizeInformation:
    case FileFsFullSizeInformation:
        Status = NtfsGetSizeInfo(VolumeDeviceObject,
                                 FsInfoRequest,
                                 SystemBuffer,
                                 &BufferLength);
        break;
    case FileFsAttributeInformation:
        Status = NtfsGetAttributeInfo(VolumeDeviceObject,
                                      SystemBuffer,
                                      &BufferLength);
        break;
    case FileFsControlInformation:
    case FileFsDeviceInformation:
    case FileFsDriverPathInformation:
    case FileFsObjectIdInformation:
    // case FileFsSectorSizeInformation:  // Windows 7+
    default:
        DPRINT1("Unhandled File System Information Request %d!\n", FsInfoRequest);
        Status = STATUS_NOT_IMPLEMENTED;
        break;
    }
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW)
        goto Done;

    Information = IrpSp->Parameters.QueryVolume.Length - BufferLength;

Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

_Function_class_(IRP_MJ_SET_VOLUME_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
NTSTATUS
NTAPI
NtfsFsdSetVolumeInformation(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
    /* Overview:
     * Handles requests to change file system information.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-set-volume-information
     */

    NTSTATUS Status;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    FS_INFORMATION_CLASS FSInfoRequest = IrpSp->Parameters.SetVolume.FsInformationClass;
    PVOID SystemBuffer = Irp->AssociatedIrp.SystemBuffer;
    ULONG BufferLength = IrpSp->Parameters.SetVolume.Length;
    PAGED_CODE();

    if (GetNodeTypeCode(IrpSp->FileObject) != NTC_FILE)
    {
        Status = STATUS_ACCESS_DENIED;
        goto Done;
    }

    switch (FSInfoRequest)
    {
    case FileFsLabelInformation:
        Status = NtfsSetVolumeLabel(VolumeDeviceObject,
                                    (PFILE_FS_LABEL_INFORMATION)SystemBuffer,
                                    BufferLength);
        break;
    case FileFsControlInformation:
    case FileFsObjectIdInformation:
    default:
        DPRINT1("Unhandled File System Set Information Request %d!\n", FSInfoRequest);
        Status = STATUS_NOT_IMPLEMENTED;
        break;
    }

Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

_Requires_lock_held_(_Global_critical_region_)
DECLSPEC_NOINLINE_FROM_PAGED // IoAcquireVpbSpinLock
NTSTATUS
NtfsMountVolume(
    _In_ PDEVICE_OBJECT TargetDeviceObject,
    _Inout_ PVPB Vpb)
{
    /* A failed create can drop the last VPB reference without firing a close IRP.
     * Release these orphaned mounted volumes.
     */
    NtfsPruneMountedVolumes();

    // Set up NTFS library to use disk routines.
    NtfsDevice Device;
    NTSTATUS Status = NtfsDiskInitializeKm(TargetDeviceObject,
                                           &Device);
    if (!NT_SUCCESS(Status))
        return Status;

    // Populate NTFS configuration settings
    NtfsConfiguration Configuration;
    Status = DeviceIoControl(TargetDeviceObject,
                             IOCTL_DISK_IS_WRITABLE,
                             NULL,
                             0,
                             NULL,
                             NULL,
                             TRUE);
    Configuration.IsReadOnly = (Status == STATUS_MEDIA_WRITE_PROTECTED); // TODO: add reg key to set NTFS FSD to readonly?
    Configuration.MftZoneReservation = gMftZoneReservation;
    Configuration.ShowHiddenMetadataFiles = gShowHiddenMetadataFiles;
    Configuration.UseLegacyMftZoneScaling = gUseLegacyMftZoneScaling;

    /* Check if we're really NTFS. It's OK if we're not. We're a boot driver,
     * NT will try every possible filesystem.
     *
     * If the client version is not compatible with untfslib, it will return
     * STATUS_LOG_BLOCK_VERSION and set configuration to readonly. Do not exit
     * on this failure. Continue to open the volume as readonly.
     */
    PNtfsVolume DiskVolume;
    Status = NtfsProbePartition(&Device,
                                &Configuration,
                                &DiskVolume,
                                NULL);
    if (!NT_SUCCESS(Status) && Status != STATUS_LOG_BLOCK_VERSION)
        return Status;

    // Create the file system device object.
    PDEVICE_OBJECT FsDeviceObject;
    Status = IoCreateDevice(NtfsDriverObject,
                            sizeof(VolumeContextBlock),
                            NULL,
                            FILE_DEVICE_DISK_FILE_SYSTEM,
                            0,
                            FALSE,
                            &FsDeviceObject);
    if (!NT_SUCCESS(Status))
    {
        NtfsVolumeDestroy(DiskVolume);
        return Status;
    }

    PVolumeContextBlock VolumeCB = FsDeviceObject->DeviceExtension;
    VolumeCB->DiskVolume = DiskVolume;
    VolumeCB->VolumeDeviceObject = FsDeviceObject;
    VolumeCB->StorageDevice = TargetDeviceObject;
    FsDeviceObject->StackSize = TargetDeviceObject->StackSize + 1;

    Status = ExInitializeResourceLite(&VolumeCB->WriteResource);
    if (!NT_SUCCESS(Status))
    {
        NtfsVolumeDestroy(DiskVolume);
        IoDeleteDevice(FsDeviceObject);
        return Status;
    }

    /* Allocate a swap Vpb so suddenly removed PnP volumes can immediately
     * dismount without waiting for all open file objects to close.
     */
    VolumeCB->SwapVpb = ExAllocatePoolZero(NonPagedPool, sizeof(VPB), TAG_NTFS);
    if (!VolumeCB->SwapVpb)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Failed;
    }
    VolumeCB->SwapVpb->Type = IO_TYPE_VPB;
    VolumeCB->SwapVpb->Size = sizeof(VPB);

    // Create the file stream object.
    PFILE_OBJECT StreamFileObject = NULL;
    _SEH2_TRY
    {
        StreamFileObject = IoCreateStreamFileObjectLite(NULL, FsDeviceObject);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        goto Failed;

    VolumeCB->StreamFileObject = StreamFileObject;
    // VolumeCB->StreamFileObject gets dereferenced on PnP removal.
    ObReferenceObject(VolumeCB->StreamFileObject);

    // Get the label and serial number.
    ULONG SerialNumber = NtfsVolumeGetSerialNumber(DiskVolume);
    WCHAR VolumeLabel[RTL_NUMBER_OF(Vpb->VolumeLabel)];
    USHORT VolumeLabelLength = sizeof(VolumeLabel);
    Status = NtfsVolumeGetVolumeLabel(DiskVolume, VolumeLabel, &VolumeLabelLength);
    if (!NT_SUCCESS(Status))
        VolumeLabelLength = 0;

    // Set the VPB label and serial number, and link the volume device.
    KIRQL OldIrql;
    IoAcquireVpbSpinLock(&OldIrql); {
    Vpb->SerialNumber = SerialNumber;
    Vpb->VolumeLabelLength = VolumeLabelLength;
    RtlCopyMemory(Vpb->VolumeLabel, VolumeLabel, VolumeLabelLength);
    FsDeviceObject->Vpb = Vpb;
    Vpb->DeviceObject = FsDeviceObject;
    } IoReleaseVpbSpinLock(OldIrql);

    // Add ourselves to the list of mounted volumes.
    ExAcquireResourceExclusiveLite(&MountedVolumesResource, TRUE); {
    InsertTailList(&MountedVolumes, &VolumeCB->VolumeLinks);
    } ExReleaseResourceLite(&MountedVolumesResource);

    /* Tell IO manager we are done initializing.
     * Do not set DO_BUFFERED_IO or DO_DIRECT_IO as FS; leave to I/O manager/CC.
     */
    ClearFlag(FsDeviceObject->Flags, DO_DEVICE_INITIALIZING);

    // Mount the volume.
    FsRtlNotifyVolumeEvent(StreamFileObject, FSRTL_VOLUME_MOUNT);
    /* This dereferences the first reference initialized by the
     * IoCreateStreamFileObjectLite call to create StreamFileObject.
     *
     * The VolumeCB->StreamFileObject reference is still live, and will be
     * dereferenced on PnP removal.
     */
    ObDereferenceObject(StreamFileObject);
    return STATUS_SUCCESS;

Failed:
    if (VolumeCB->SwapVpb)
        ExFreePool(VolumeCB->SwapVpb);
    ExDeleteResourceLite(&VolumeCB->WriteResource);
    NtfsVolumeDestroy(DiskVolume);
    IoDeleteDevice(FsDeviceObject);
    return Status;
}
