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
NtfsFileRecordGetAttribute(
    _In_ PNtfsFileRecord Fr,
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_ PATTRIBUTE_RECORD_HEADER* TargetAttribute)
{
    return reinterpret_cast<PFileRecord>(Fr)->GetAttribute(Type, Name, TargetAttribute);
}

NTSTATUS
NtfsFileRecordGetResidentAttributeData(
    _In_     PNtfsFileRecord Fr,
    _In_     ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_ PUCHAR *Data)
{
    return reinterpret_cast<PFileRecord>(Fr)->GetResidentAttributeData(Type, Name, Data);
}

NTSTATUS
NtfsFileRecordFindNonResidentDataFromAttribute(
    _In_ PNtfsFileRecord Fr,
    _In_ PATTRIBUTE_RECORD_HEADER DataAttr,
    _Outptr_result_maybenull_ PNTFS_EXTENT* ExtentList)
{
    return reinterpret_cast<PFileRecord>(Fr)->GetNonResidentExtents(DataAttr, ExtentList);
}

NTSTATUS
NtfsFileRecordFindNonResidentData(
    _In_ PNtfsFileRecord Fr,
    _In_ ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Outptr_result_maybenull_ PNTFS_EXTENT* ExtentList)
{
    return reinterpret_cast<PFileRecord>(Fr)->GetNonResidentExtents(Type, Name, ExtentList);
}

NTSTATUS
NtfsFileRecordCopyData(
    _In_ PNtfsFileRecord Fr,
    _In_ ATTRIBUTE_TYPE_CODE Type,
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
    _In_ PATTRIBUTE_RECORD_HEADER Attr,
    _Out_writes_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _In_ ULONGLONG Offset)
{
    return reinterpret_cast<PFileRecord>(Fr)->CopyData(Attr, Buffer, Length, Offset);
}

NTSTATUS
NtfsFileRecordWriteAttributeData(
    _In_ PNtfsFileRecord Fr,
    _In_ ATTRIBUTE_TYPE_CODE AttrType,
    _In_opt_z_ PWSTR StreamName,
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _Inout_ PULONGLONG Offset)
{
    return reinterpret_cast<PFileRecord>(Fr)->WriteAttributeData(AttrType, StreamName, Buffer, Length, Offset);
}

#ifdef __cplusplus
}
#endif

