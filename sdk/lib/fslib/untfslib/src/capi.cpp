/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     C interface for Universal NTFS Library (untfslib)
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include "untfslib_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

VOID
NtfsFileRecordDestroy(
    _In_opt_ PNtfsFileRecord Fr)
{
    if (!Fr)
        return;
    delete reinterpret_cast<PFileRecord>(Fr);
}

PFILE_RECORD_SEGMENT_HEADER
NtfsFileRecordGetHeader(
    _In_ PNtfsFileRecord Fr)
{
    return reinterpret_cast<PFileRecord>(Fr)->Header;
}

PUCHAR
NtfsFileRecordGetData(
    _In_ PNtfsFileRecord Fr)
{
    return reinterpret_cast<PFileRecord>(Fr)->Data;
}

NTSTATUS
NtfsFileRecordFindNextFile(
    _In_ PNtfsFileRecord File,
    _In_ BOOLEAN RestartScan,
    _Inout_opt_ PUNICODE_STRING FileNameFilter,
    _Outptr_ PFILE_NAME* Name,
    _Outptr_result_maybenull_ PFILE_NAME* ShortName)
{
    return reinterpret_cast<PFileRecord>(File)->FindNextFile(RestartScan,
                                                             FileNameFilter,
                                                             Name,
                                                             ShortName);
}

VOID
NtfsFileRecordRetryOnNextFile(
    _In_ PNtfsFileRecord File)
{
    reinterpret_cast<PFileRecord>(File)->RetryOnNextFile();
}

NTSTATUS
NtfsFileRecordGetAttribute(
    _In_ PNtfsFileRecord Fr,
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute)
{
    return reinterpret_cast<PFileRecord>(Fr)->GetAttribute(Type, Name, TargetAttribute);
}

NTSTATUS
NtfsFileRecordReadAttributeData(
    _In_ PNtfsFileRecord Fr,
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PLONGLONG Length,
    _In_ LONGLONG Offset)
{
    return reinterpret_cast<PFileRecord>(Fr)->ReadAttributeData(Type, Name, Buffer, Length, Offset);
}

NTSTATUS
NtfsFileRecordReadAttributeDataFromAttribute(
    _In_ PNtfsFileRecord Fr,
    _In_ PATTRIBUTE_RECORD_HEADER Attr,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PLONGLONG Length,
    _In_ LONGLONG Offset)
{
    return reinterpret_cast<PFileRecord>(Fr)->ReadAttributeData(Attr, Buffer, Length, Offset);
}

NTSTATUS
NtfsFileRecordWriteAttributeData(
    _In_ PNtfsFileRecord Fr,
    _In_ ATTRIBUTE_TYPE_CODE AttrType,
    _In_opt_z_ PWSTR StreamName,
    _In_reads_bytes_(*Length) const VOID* Buffer,
    _Inout_ PLONGLONG Length,
    _Inout_ PLONGLONG Offset)
{
    return reinterpret_cast<PFileRecord>(Fr)->WriteAttributeData(AttrType, StreamName, Buffer, Length, Offset);
}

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

ULONGLONG
NtfsVolumeGetSize(
    _In_ PNtfsVolume DiskVolume)
{
    return static_cast<ULONGLONG>(NtfsVolumeGetBytesPerSector(DiskVolume)) *
           static_cast<ULONGLONG>(NtfsVolumeGetSectorsPerCluster(DiskVolume)) *
           static_cast<ULONGLONG>(NtfsVolumeGetClustersInVolume(DiskVolume));
}

NTSTATUS
NtfsVolumeGetFreeClusters(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PULONGLONG FreeClusters)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetFreeClusters(FreeClusters);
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

NTSTATUS
NtfsVolumeIsDirty(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PBOOLEAN Dirty)
{
    return reinterpret_cast<PVolume>(DiskVolume)->IsDirty(Dirty);
}

NTSTATUS
NtfsVolumeSetDirty(
    _In_ PNtfsVolume DiskVolume,
    _In_ BOOLEAN Dirty)
{
    return reinterpret_cast<PVolume>(DiskVolume)->SetDirty(Dirty);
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
