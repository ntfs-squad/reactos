/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     C interface for Volume class
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include "untfslib_internal.h"

#ifdef __cplusplus
extern "C" {
#endif
VOID
NtfsVolumeDestroy(
    _In_opt_ PNtfsVolume DiskVolume)
{
    delete reinterpret_cast<PVolume>(DiskVolume);
}

ULONG
NtfsVolumeGetBytesPerSector(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->BytesPerSector;
}

ULONG
NtfsVolumeGetClustersInVolume(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->ClustersInVolume;
}

NTSTATUS
NtfsVolumeGetLfsClientVersion(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PNtfsLfsClientVersion ClientVersion)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetLfsClientVersion(ClientVersion);
}

NTSTATUS
NtfsVolumeGetMftInformation(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PNtfsMasterFileTableInfo MftInformation)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetMftInformation(MftInformation);
}

ULONGLONG
NtfsVolumeGetSize(
    _In_ PNtfsVolume DiskVolume)
{
    return static_cast<ULONGLONG>(NtfsVolumeGetBytesPerSector(DiskVolume)) *
           static_cast<ULONGLONG>(NtfsVolumeGetSectorsPerCluster(DiskVolume)) *
           static_cast<ULONGLONG>(NtfsVolumeGetClustersInVolume(DiskVolume));
}

NTSTATUS
NtfsVolumeGetFileRecord(
    _In_  PNtfsVolume DiskVolume,
    _In_  ULONGLONG FileRecordNumber,
    _Outptr_ PNtfsFileRecord* File)
{
    return reinterpret_cast<PVolume>(DiskVolume)->ReadFileRecord(FileRecordNumber,
                                                                 reinterpret_cast<PFileRecord*>(File));
}

NTSTATUS
NtfsVolumeWriteFileRecord(
    _In_ PNtfsVolume DiskVolume,
    _Inout_ PNtfsFileRecord File)
{
    return reinterpret_cast<PVolume>(DiskVolume)->WriteFileRecord(reinterpret_cast<PFileRecord>(File));
}

NTSTATUS
NtfsVolumeGetFileRecordFromQuery(
    _In_ PNtfsVolume DiskVolume,
    _In_z_ PWCHAR Query,
    _Outptr_ PNtfsFileRecord* File,
    _Out_ ATTRIBUTE_TYPE_CODE* RequestedType,
    _Outptr_result_maybenull_ PWSTR* RequestedStream)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetFileRecordFromQuery(Query,
                                                                         reinterpret_cast<PFileRecord*>(File),
                                                                         RequestedType,
                                                                         RequestedStream);
}

NTSTATUS
NtfsVolumeGetFreeClusters(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PULONGLONG FreeClusters)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetFreeClusters(FreeClusters);
}

VOID
NtfsVolumeGetVersion(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PNtfsVersion Version)
{
    // Do not return raw pointer to our version struct, return a copy
    Version->MajorVersion = reinterpret_cast<PVolume>(DiskVolume)->Version.MajorVersion;
    Version->MinorVersion = reinterpret_cast<PVolume>(DiskVolume)->Version.MinorVersion;
}

UINT8
NtfsVolumeGetSectorsPerCluster(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->SectorsPerCluster;
}

UINT64
NtfsVolumeGetSerialNumber(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->SerialNumber;
}

NTSTATUS
NtfsVolumeGetVolumeLabel(
    _In_ PNtfsVolume DiskVolume,
    _Out_writes_bytes_(*Length) PWSTR VolumeLabel,
    _Inout_ PUSHORT Length)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetVolumeLabel(VolumeLabel, Length);
}

BOOLEAN
NtfsVolumeIsReadOnly(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->Configuration.IsReadOnly;
}

NTSTATUS
NtfsVolumeSetVolumeLabel(
    _In_ PNtfsVolume DiskVolume,
    _In_reads_bytes_(Length) PWSTR VolumeLabel,
    _In_ ULONG Length)
{
    return reinterpret_cast<PVolume>(DiskVolume)->SetVolumeLabel(VolumeLabel, Length);
}

#ifdef __cplusplus
}
#endif
