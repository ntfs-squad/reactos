/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

NTSTATUS
FileRecord::ReadAttributeData(
    _In_     ATTRIBUTE_TYPE_CODE Type,
    _In_opt_z_ PWSTR Name,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_  PLONGLONG Length,
    _In_     LONGLONG Offset)
{
    PATTRIBUTE_RECORD_HEADER Attr;
    NTSTATUS Status = GetAttribute(Type, Name, &Attr);
    if (!NT_SUCCESS(Status))
        return Status;
    return ReadAttributeData(Attr, Buffer, Length, Offset);
}

NTSTATUS
FileRecord::ReadAttributeData(
    _In_    PATTRIBUTE_RECORD_HEADER Attr,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PLONGLONG Length,
    _In_    LONGLONG Offset)
{
    ASSERT(Buffer);
    ASSERT(Attr);

    if (*Length < 0 || Offset < 0)
        return STATUS_INVALID_PARAMETER;
    if (*Length == 0)
        return STATUS_SUCCESS;

    const LONGLONG DataLength = GetAttributeDataSize(Attr);
    if (DataLength < 0)
        return STATUS_FILE_CORRUPT_ERROR;
    if (Offset >= DataLength)
        return STATUS_END_OF_FILE;

    if (!(Attr->FormCode))
    {
        const LONGLONG Chunk = min(*Length, DataLength - Offset);
        RtlCopyMemory(Buffer,
                      GetResidentDataPointer(Attr) + Offset,
                      static_cast<SIZE_T>(Chunk));
        *Length -= Chunk;
        return STATUS_SUCCESS;
    }

    PNTFS_EXTENT Head;
    NTSTATUS Status = GetNonresidentExtents(Attr, &Head);
    if (!NT_SUCCESS(Status))
        return Status;

    LONGLONG BytesToRead = min(*Length, DataLength - Offset);
    LONGLONG ExtentOffset = Offset;
    PUCHAR Destination = static_cast<PUCHAR>(Buffer);
    for (PNTFS_EXTENT Extent = Head; Extent && BytesToRead != 0; Extent = Extent->NextExtent)
    {
        const ULONGLONG ExtentSize = GetExtentSize(Extent);
        if (static_cast<ULONGLONG>(ExtentOffset) >= ExtentSize)
        {
            ExtentOffset -= static_cast<LONGLONG>(ExtentSize);
            continue;
        }

        const LONGLONG ChunkSize = static_cast<LONGLONG>(min(static_cast<ULONGLONG>(BytesToRead),
                                                            ExtentSize - ExtentOffset));
        const ULONGLONG DiskOffset = GetOffset(static_cast<ULONGLONG>(Extent->LogicalClusterNumber)) + ExtentOffset;
        Status = DiskVolume->ReadVolume(static_cast<LONGLONG>(DiskOffset), ChunkSize, Destination);
        if (!NT_SUCCESS(Status))
            break;

        Destination += ChunkSize;
        *Length -= ChunkSize;
        BytesToRead -= ChunkSize;
        ExtentOffset = 0;
    }
    if (NT_SUCCESS(Status) && BytesToRead != 0)
        Status = STATUS_FILE_CORRUPT_ERROR;

    FreeExtentList(Head);
    return Status;
}
