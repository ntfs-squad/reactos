/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

EXTERN_C
NTSTATUS
NtfsProbePartition(
    _In_      PNtfsDevice Device,
    _In_opt_  PNtfsConfiguration Configuration,
    _Outptr_opt_ PNtfsVolume* VolumeOut,
    _Out_opt_ PBOOT_SECTOR BootSectorOut)
{
    NTSTATUS Status;
    BOOT_SECTOR PartitionBootSector;

    if (!Device)
        return STATUS_INVALID_PARAMETER;

    const ULONG BytesPerSector = Device->BytesPerSector;

    // TODO: Check backup boot sector in failure states

    // Check bytes per sector.
    if (BytesPerSector != 512 && BytesPerSector != 4096)
    {
        /* NOTE: Per Microsoft's documentation, bytes per sector can either be 4096 bytes or 512 bytes.
         * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-iobuildsynchronousfsdrequest
         */
        DPRINT1("Volume has invalid sector size! (%ld bytes)\n", BytesPerSector);
        return STATUS_UNRECOGNIZED_VOLUME;
    }

    // Get partition boot sector
    Status = NtfsReadVolume(Device, 0, sizeof(PartitionBootSector), &PartitionBootSector);
    if (!NT_SUCCESS(Status))
        return Status;

    // Check if OEM_ID is "NTFS    ".
    if (RtlCompareMemory(PartitionBootSector.OEM_ID, "NTFS    ", 8) != 8)
    {
        DPRINT1("Failed with NTFS identifier: [%.8s]\n", PartitionBootSector.OEM_ID);
        return STATUS_UNRECOGNIZED_VOLUME;
    }

    // Check if Reserved0 is NULL.
    for (INT i = 0; i < 7; i++)
    {
        if (PartitionBootSector.Reserved0[i] != 0)
        {
            DPRINT1("Failed in field Reserved0: [%.7s]\n", PartitionBootSector.Reserved0);
            return STATUS_UNRECOGNIZED_VOLUME;
        }
    }

#if 0
    // Check if Reserved3 is NULL. TODO: Why doesn't this check work?
    for (i = 0; i < 7; i++)
    {
        if (PartitionBootSector->Reserved3[i] != 0)
        {
            DPRINT1("Failed in field Reserved3: [%.7s]\n", PartitionBootSector->Reserved3);
            return STATUS_UNRECOGNIZED_VOLUME;
        }
    }
#endif

    // Check cluster size.
    const ULONG ClusterSize = PartitionBootSector.BytesPerSector * PartitionBootSector.SectorsPerCluster;
    if (ClusterSize != 512 && ClusterSize != 1024 &&
        ClusterSize != 2048 && ClusterSize != 4096 &&
        ClusterSize != 8192 && ClusterSize != 16384 &&
        ClusterSize != 32768 && ClusterSize != 65536)
    {
        DPRINT1("Cluster size failed: %hu, %hu, %hu\n",
                PartitionBootSector.BytesPerSector,
                PartitionBootSector.SectorsPerCluster,
                ClusterSize);
        return STATUS_UNRECOGNIZED_VOLUME;
    }

    /* We are NTFS. */
    Status = STATUS_SUCCESS;
#ifdef NTFS_DEBUG
    PrintNTFSBootSector(&PartitionBootSector);
#endif

    if (VolumeOut)
    {
        PVolume VolumeObject = new(NtfsNonPagedPool) Volume();
        if (!VolumeObject)
            return STATUS_INSUFFICIENT_RESOURCES;

        VolumeObject->Device = *Device;
        Status = VolumeObject->Initialize(&PartitionBootSector, Configuration);
        if (!NT_SUCCESS(Status) && Status != STATUS_LOG_BLOCK_VERSION)
        {
            DPRINT1("Failed to initialize volume object! (Status %lx)\n", Status);
            delete VolumeObject;
            return Status;
        }
        *VolumeOut = reinterpret_cast<PNtfsVolume>(VolumeObject);
    }

    if (BootSectorOut)
        *BootSectorOut = PartitionBootSector;

    return Status;
}

Volume::~Volume()
{
    delete Mft;
    delete[] UpcaseTable;
    delete Lfs;
}

NTSTATUS
Volume::Initialize(
    _In_ const BOOT_SECTOR* PartitionBootSector,
    _In_opt_ PNtfsConfiguration Configuration)
{
    NTSTATUS Status;
    PVOLUME_INFORMATION VolumeInfo;
    PATTRIBUTE_RECORD_HEADER VolumeInfoAttribute;
    PFileRecord VolumeFile = NULL;

    if (Configuration)
    {
        // Copy the configuration into the Volume object.
        this->Configuration = *Configuration;
    }
    else
    {
        // Set default configuration
        this->Configuration.IsReadOnly = TRUE;
        this->Configuration.MftZoneReservation = 1;
        this->Configuration.ShowHiddenMetadataFiles = FALSE;
        this->Configuration.UseLegacyMftZoneScaling = FALSE;
    }

    // Pull in relevant information from the boot sector.
    BytesPerSector = PartitionBootSector->BytesPerSector;
    SectorsPerCluster = PartitionBootSector->SectorsPerCluster;
    ClustersInVolume = (PartitionBootSector->SectorsInVolume) / (PartitionBootSector->SectorsPerCluster);
    ClustersPerIndexRecord = PartitionBootSector->ClustersPerIndexRecord;
    SerialNumber = PartitionBootSector->SerialNumber;

    // Check for signs of corruption based on invalid boot sector information.
    if ((BytesPerSector != 512 && BytesPerSector != 4096)
        || BytesPerRecord(ClustersPerIndexRecord, BytesPerCluster(this)) < sizeof(INDEX_BUFFER))
    {
        // TODO: Check backup boot sector and try to continue.
        __debugbreak();
    }

    // Initialize Master File Table
    Mft = new(NtfsPagedPool, TAG_MFT) MasterFileTable(this,
                                                      PartitionBootSector->MFTLCN,
                                                      PartitionBootSector->MFTMirrLCN,
                                                      PartitionBootSector->ClustersPerFileRecord);
    if (!Mft)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = Mft->InitializeMft();
    if (!NT_SUCCESS(Status))
        return Status;

    // Get the NTFS Major and Minor versions from $Volume.
    Status = GetAttributeFromFileRecordNumber($VOLUME_INFORMATION,
                                              NULL,
                                              $Volume,
                                              &VolumeFile,
                                              &VolumeInfoAttribute);
    if (!NT_SUCCESS(Status))
        return Status;

    // Get version information
    VolumeInfo = reinterpret_cast<PVOLUME_INFORMATION>(GetResidentDataPointer(VolumeInfoAttribute));
    Version.MajorVersion = VolumeInfo->MajorVersion;
    Version.MinorVersion = VolumeInfo->MinorVersion;
    delete VolumeFile;
    DPRINT1("NTFS Version %ld.%ld\n", Version.MajorVersion, Version.MinorVersion);

    // Attempt to load the Upcase Table
    UpcaseStatus = LoadUpcaseTable();

    // Optimization: if we are read only, we are done
    if (this->Configuration.IsReadOnly)
        return Status;

    // Initialize Log File Service
    Lfs = new(NtfsPagedPool, TAG_LOG_FILE_SERVICE) LogFileService(this);
    if (!Lfs)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = Lfs->InitializeLFS();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("There was an issue initializing LFS. Opening disk as readonly.\n");
        delete Lfs;
        Lfs = nullptr;
        this->Configuration.IsReadOnly = TRUE;
    }

    return Status;
}

NTSTATUS
Volume::GetLfsClientVersion(
    _Out_ PNtfsLfsClientVersion ClientVersion) const
{
    if (!Lfs)
        return STATUS_NOT_SUPPORTED;

    *ClientVersion = Lfs->ClientVersion;
    return STATUS_SUCCESS;
}

NTSTATUS
Volume::ReadFileRecord(
    _In_ ULONGLONG FileRecordNumber,
    _Outptr_ PFileRecord* File)
{
    return Mft->ReadFileRecord(FileRecordNumber, File);
}

NTSTATUS
Volume::GetFileRecordFromQuery(
    _In_z_ PWCHAR Query,
    _Outptr_ PFileRecord* File,
    _Out_ ATTRIBUTE_TYPE_CODE* RequestedType,
    _Outptr_result_maybenull_ PWSTR* RequestedStream)
{
    return Mft->GetFileRecordFromQuery(Query, File, RequestedType, RequestedStream);
}

NTSTATUS
Volume::GetAttributeFromFileRecordNumber(
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _In_ ULONGLONG FileRecordNumber,
    _Outptr_ PFileRecord* TargetFile,
    _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute)
{
    return Mft->GetAttributeFromFileRecordNumber(Type, Name, FileRecordNumber, TargetFile, TargetAttribute);
}

ULONG
Volume::GetFileRecordSize() const
{
    return Mft->FileRecordSize;
}

NTSTATUS
Volume::GetMftInformation(
    _Out_ PNtfsMasterFileTableInfo MftInformation) const
{
    MftInformation->MFTLCN = Mft->MFTLCN;
    MftInformation->MFTMirrLCN = Mft->MFTMirrLCN;
    MftInformation->MFTZoneEndLCN = Mft->MFTZoneEndLCN;
    return STATUS_SUCCESS;
}

NTSTATUS
Volume::WriteFileRecord(
    _Inout_ PFileRecord File)
{
    return Mft->WriteFileRecordToMFT(File);
}

NTSTATUS
Volume::ReadVolume(
    _In_    LONGLONG Offset,
    _In_    LONGLONG Length,
    _Out_writes_bytes_all_(Length) PVOID Buffer)
{
    return NtfsReadVolume(&Device, Offset, Length, Buffer);
}

NTSTATUS
Volume::WriteVolume(
    _In_    LONGLONG Offset,
    _In_    LONGLONG Length,
    _In_reads_bytes_(Length) const VOID* Buffer)
{
    if (Configuration.IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;

    return NtfsWriteVolume(&Device, Offset, Length, Buffer);
}
