/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     C interface for FileRecord class
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include "untfslib_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

void
NtfsFileRecordDestroy(
    _In_opt_ PNtfsFileRecord Fr)
{
    if (!Fr)
        return;
    delete reinterpret_cast<PFileRecord>(Fr);
}

PFileRecordHeader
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
NtfsFileRecordGetAttribute(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_ PAttribute* TargetAttribute)
{
    return reinterpret_cast<PFileRecord>(Fr)->GetAttribute(Type, Name, TargetAttribute);
}

NTSTATUS
NtfsFileRecordGetResidentAttributeData(
    _In_     PNtfsFileRecord Fr,
    _In_     AttributeType Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_ PUCHAR *Data)
{
    return reinterpret_cast<PFileRecord>(Fr)->GetResidentAttributeData(Type, Name, Data);
}

_Ret_maybenull_
PDataRun
NtfsFileRecordFindNonResidentDataFromAttribute(
    _In_ PNtfsFileRecord Fr,
    _In_ PAttribute DataAttr)
{
    return reinterpret_cast<PFileRecord>(Fr)->FindNonResidentData(DataAttr);
}

_Ret_maybenull_
PDataRun
NtfsFileRecordFindNonResidentData(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType Type,
    _In_opt_z_ PWSTR Name)
{
    return reinterpret_cast<PFileRecord>(Fr)->FindNonResidentData(Type, Name);
}

NTSTATUS
NtfsFileRecordCopyData(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType Type,
    _In_opt_z_ PWSTR Name,
    _Out_writes_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _In_ ULONGLONG Offset)
{
    return reinterpret_cast<PFileRecord>(Fr)->CopyData(Type, Name, Buffer, Length, Offset);
}

NTSTATUS
NtfsFileRecordCopyDataFromAttribute(
    _In_ PNtfsFileRecord Fr,
    _In_ PAttribute Attr,
    _Out_writes_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _In_ ULONGLONG Offset)
{
    return reinterpret_cast<PFileRecord>(Fr)->CopyData(Attr, Buffer, Length, Offset);
}

NTSTATUS
NtfsFileRecordWriteFileData(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType AttrType,
    _In_opt_z_ PWSTR StreamName,
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONG Length,
    _Inout_ PLARGE_INTEGER Offset)
{
    return reinterpret_cast<PFileRecord>(Fr)->WriteFileData(AttrType, StreamName, Buffer, Length, Offset);
}

NTSTATUS
NtfsFileRecordUpdateResidentData(
    _In_ PNtfsFileRecord Fr,
    _Inout_ PAttribute TargetAttribute,
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _In_ PULONG Length,
    _In_ ULONGLONG Offset)
{
    return reinterpret_cast<PFileRecord>(Fr)->UpdateResidentData(TargetAttribute, Buffer, Length, Offset);
}

#ifdef __cplusplus
}
#endif

