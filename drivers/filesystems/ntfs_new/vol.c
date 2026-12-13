/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new volume management
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

extern NPAGED_LOOKASIDE_LIST FileCBLookasideList;
//TODO:

static
NTSTATUS
NtfsGetVolumeInformation(PDEVICE_OBJECT DeviceObject,
                         PFILE_FS_VOLUME_INFORMATION Buffer,
                         PULONG Length)
{
    NTSTATUS Status;
    const ULONG VolumeInfoSize = FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel);

    if (*Length < sizeof(FILE_FS_VOLUME_INFORMATION))
        return STATUS_INFO_LENGTH_MISMATCH;

    ULONG LabelLength = DeviceObject->Vpb->VolumeLabelLength;
    ULONG BytesToCopy = min(LabelLength, *Length - VolumeInfoSize);
    PVolumeContextBlock VolCB = DeviceObject->DeviceExtension;
    RtlZeroMemory(Buffer, VolumeInfoSize);
    PNtfsFileRecord VolumeFile;

    Status = NtfsVolumeGetFileRecord(VolCB->DiskVolume, _Volume, &VolumeFile);
    if (!NT_SUCCESS(Status))
        goto Done;

    PStandardInformationEx StdInfo;
    Status = NtfsFileRecordGetResidentAttributeData(VolumeFile,
                                                    TypeStandardInformation,
                                                    NULL,
                                                    (PUCHAR*)&StdInfo);
    if (NT_SUCCESS(Status))
        Buffer->VolumeCreationTime.QuadPart = StdInfo->CreationTime;

    NtfsFileRecordDestroy(VolumeFile);
Done:
    Buffer->VolumeSerialNumber = DeviceObject->Vpb->SerialNumber;
    Buffer->VolumeLabelLength = LabelLength;
    RtlCopyMemory(Buffer->VolumeLabel,
                  DeviceObject->Vpb->VolumeLabel,
                  BytesToCopy);
    *Length -= VolumeInfoSize + BytesToCopy;
    if (BytesToCopy < LabelLength)
        return STATUS_BUFFER_OVERFLOW;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsGetSizeInfo(PDEVICE_OBJECT DeviceObject,
                PFILE_FS_SIZE_INFORMATION Buffer,
                PULONG Length)
{
    if (*Length < sizeof(FILE_FS_SIZE_INFORMATION))
        return STATUS_BUFFER_OVERFLOW;

    PNtfsVolume DiskVolume = ((PVolumeContextBlock)(DeviceObject->DeviceExtension))->DiskVolume;
    if (!DiskVolume)
        return STATUS_INSUFFICIENT_RESOURCES;

    NTSTATUS Status = NtfsVolumeGetFreeClusters(DiskVolume, &Buffer->AvailableAllocationUnits);
    if (!NT_SUCCESS(Status))
        return Status;

    Buffer->TotalAllocationUnits.QuadPart = NtfsVolumeGetClustersInVolume(DiskVolume);
    Buffer->SectorsPerAllocationUnit = NtfsVolumeGetSectorsPerCluster(DiskVolume);
    Buffer->BytesPerSector = NtfsVolumeGetBytesPerSector(DiskVolume);
    *Length -= sizeof(FILE_FS_SIZE_INFORMATION);
    return Status;
}

static
NTSTATUS
NtfsGetAttributeInfo(PDEVICE_OBJECT VolumeDeviceObject,
                     PFILE_FS_ATTRIBUTE_INFORMATION Buffer,
                     PULONG Length)
{
    NTSTATUS Status;
    size_t BytesToWrite;

    if (!gShowVersionInfo)
        goto Fallback;

    PVolumeContextBlock VolCB = VolumeDeviceObject->DeviceExtension;
    PNtfsVolume DiskVolume = VolCB->DiskVolume;
    UNICODE_STRING NTFSVer;
    NtfsVersion Version;
    NtfsVolumeGetVersion(DiskVolume, &Version);

    // ShowVersionInfo doesn't account for versions with 2+ digits
    if (Version.MajorVersion > 9 || Version.MinorVersion > 9)
        goto Fallback;

    if (NtfsVolumeIsReadOnly(DiskVolume))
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
        Status = NtfsVolumeGetLfsClientVersion(DiskVolume, &LfsClientVersion);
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

    if (NtfsVolumeIsReadOnly(DiskVolume))
        Buffer->FileSystemAttributes |= FILE_READ_ONLY_VOLUME;

    Buffer->MaximumComponentNameLength = 255;
    *Length -= BytesToWrite;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsSetVolumeLabel(_In_ PDEVICE_OBJECT DeviceObject,
                   _In_ PFILE_FS_LABEL_INFORMATION NewLabel,
                   _In_ PULONG Length)
{
#if 0
    // This is wrong.
    NTSTATUS Status;
    PNtfsVolume DiskVolume;
    DiskVolume = ((PVolumeContextBlock)(DeviceObject->DeviceExtension))->DiskVolume;

    if (!DiskVolume || !NewLabel)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = NtfsVolumeSetVolumeLabel(DiskVolume,
                                      NewLabel->VolumeLabel,
                                      NewLabel->VolumeLabelLength);
    if (!NT_SUCCESS(Status))
        return Status;

    // Re-read volume label.
    Status = NtfsVolumeGetVolumeLabel(DiskVolume,
                                      DeviceObject->Vpb->VolumeLabel,
                                      &DeviceObject->Vpb->VolumeLabelLength);
    return Status;
#endif
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(NewLabel);
    UNREFERENCED_PARAMETER(Length);

    return STATUS_NOT_IMPLEMENTED;
}

/* GLOBALS *****************************************************************/
#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsFsdQueryVolumeInformation)
#pragma alloc_text(PAGE, NtfsFsdSetVolumeInformation)
#pragma alloc_text(PAGE, NtfsMountVolume)
#endif

/* FUNCTIONS ****************************************************************/
_Function_class_(IRP_MJ_QUERY_VOLUME_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdQueryVolumeInformation(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                              _Inout_ PIRP Irp)
{
    /* Overview:
     * Returns file system information.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-query-volume-information
     */
    NTSTATUS Status;
    ULONG Information = 0;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    FS_INFORMATION_CLASS FSInfoRequest = IrpSp->Parameters.QueryVolume.FsInformationClass;
    PVOID SystemBuffer = Irp->AssociatedIrp.SystemBuffer;
    ULONG BufferLength = IrpSp->Parameters.QueryVolume.Length;

    switch (FSInfoRequest)
    {
    case FileFsVolumeInformation:
        Status = NtfsGetVolumeInformation(VolumeDeviceObject,
                                          (PFILE_FS_VOLUME_INFORMATION)SystemBuffer,
                                          &BufferLength);
        break;
    case FileFsSizeInformation:
        Status = NtfsGetSizeInfo(VolumeDeviceObject,
                                 (PFILE_FS_SIZE_INFORMATION)SystemBuffer,
                                 &BufferLength);
        break;
    case FileFsAttributeInformation:
        Status = NtfsGetAttributeInfo(VolumeDeviceObject,
                                      (PFILE_FS_ATTRIBUTE_INFORMATION)SystemBuffer,
                                      &BufferLength);
        break;
    case FileFsControlInformation:
    case FileFsDeviceInformation:
    case FileFsDriverPathInformation:
    case FileFsFullSizeInformation:
    case FileFsObjectIdInformation:
    // case FileFsSectorSizeInformation:  // Windows 7+
    default:
        DPRINT1("Unhandled File System Information Request %d!\n", FSInfoRequest);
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
NTSTATUS
NTAPI
NtfsFsdSetVolumeInformation(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                            _Inout_ PIRP Irp)
{
    /* Overview:
     * Handles requests to change file system information.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-set-volume-information
     */

    NTSTATUS Status;
    ULONG Information = 0;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    FS_INFORMATION_CLASS FSInfoRequest = IrpSp->Parameters.QueryVolume.FsInformationClass;
    PVOID SystemBuffer = Irp->AssociatedIrp.SystemBuffer;
    ULONG BufferLength = IrpSp->Parameters.QueryFile.Length;

    switch (FSInfoRequest)
    {
    case FileFsLabelInformation:
        Status = NtfsSetVolumeLabel(VolumeDeviceObject,
                                    (PFILE_FS_LABEL_INFORMATION)SystemBuffer,
                                    &BufferLength);
        break;
    case FileFsControlInformation:
    case FileFsObjectIdInformation:
    default:
        DPRINT1("Unhandled File System Set Information Request %d!\n", FSInfoRequest);
        Status = STATUS_NOT_IMPLEMENTED;
        break;
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    Information = IrpSp->Parameters.QueryFile.Length - BufferLength;

Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

_Requires_lock_held_(_Global_critical_region_)
NTSTATUS
NtfsMountVolume(IN PDEVICE_OBJECT TargetDeviceObject,
                IN PVPB Vpb)
{
    NTSTATUS Status;

    PAGED_CODE();

    // Set up NTFS library to use disk routines.
    NtfsDevice Device;
    Status = NtfsDiskInitializeKm(TargetDeviceObject,
                                  &Device);
    if (!NT_SUCCESS(Status))
        return Status;

    // Populate NTFS configuration settings
    NtfsConfiguration Configuration;
    Configuration.IsReadOnly = FALSE; // TODO: add reg key to set NTFS FSD to readonly
    Configuration.MftZoneReservation = gMftZoneReservation;
    Configuration.ShowHiddenMetadataFiles = gShowHiddenMetadataFiles;
    Configuration.UseLegacyMftZoneScaling = gUseLegacyMftZoneScaling;

    /* Check if we're really NTFS. It's OK if we're not. We're a boot driver,
     * NT will try every possible filesystem.
     *
     * If the client version is not compatible with our Ntfslib, it will return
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

    PVolumeContextBlock VolCB = FsDeviceObject->DeviceExtension;
    VolCB->DiskVolume = DiskVolume;
    VolCB->StorageDevice = TargetDeviceObject;
    FsDeviceObject->StackSize = TargetDeviceObject->StackSize + 1;

    Status = ExInitializeResourceLite(&VolCB->WriteResource);
    if (!NT_SUCCESS(Status))
    {
        NtfsVolumeDestroy(DiskVolume);
        IoDeleteDevice(FsDeviceObject);
        return Status;
    }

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
    {
        ExDeleteResourceLite(&VolCB->WriteResource);
        NtfsVolumeDestroy(DiskVolume);
        IoDeleteDevice(FsDeviceObject);
        return Status;
    }

    // Get serial number.
    Vpb->SerialNumber = NtfsVolumeGetSerialNumber(DiskVolume);

    // Get volume label.
    Status = NtfsVolumeGetVolumeLabel(DiskVolume,
                                      Vpb->VolumeLabel,
                                      &Vpb->VolumeLabelLength);
    if (!NT_SUCCESS(Status))
        Vpb->VolumeLabelLength = 0;

    // Link the VPB and the volume device.
    KIRQL OldIrql;
    IoAcquireVpbSpinLock(&OldIrql);
    FsDeviceObject->Vpb = Vpb;
    Vpb->DeviceObject = FsDeviceObject;
    IoReleaseVpbSpinLock(OldIrql);

    /* Tell IO manager we are done initializing.
     * Do not set DO_BUFFERED_IO or DO_DIRECT_IO as FS; leave to I/O manager/CC.
     */
    ClearFlag(FsDeviceObject->Flags, DO_DEVICE_INITIALIZING);

    // Add ourselves to the list of mounted volumes.
    ExAcquireResourceExclusiveLite(&MountedVolumesResource, TRUE);
    InsertTailList(&MountedVolumes, &VolCB->VolumeLinks);
    ExReleaseResourceLite(&MountedVolumesResource);

    // Mount the volume.
    FsRtlNotifyVolumeEvent(StreamFileObject, FSRTL_VOLUME_MOUNT);
    ObDereferenceObject(StreamFileObject);
    return STATUS_SUCCESS;
}
