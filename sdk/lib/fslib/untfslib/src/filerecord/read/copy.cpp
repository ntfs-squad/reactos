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
    _Out_writes_bytes_(*Length) PUCHAR Buffer,
    _Inout_  PULONGLONG Length,
    _In_     ULONGLONG Offset)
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
    _Out_writes_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _In_    ULONGLONG Offset)
{
    ASSERT(Buffer);
    ASSERT(Attr);

    if (*Length == 0)
        return STATUS_SUCCESS;

    const ULONGLONG DataLength =  Attr->FormCode ? Attr->Form.Nonresident.FileSize : Attr->Form.Resident.ValueLength;
    if (Offset >= DataLength)
        return STATUS_END_OF_FILE;

    if (!(Attr->FormCode))
    {
        const ULONG Chunk = min(*Length, DataLength - Offset);
        RtlCopyMemory(Buffer,
                      GetResidentDataPointer(Attr) + Offset,
                      Chunk);
        *Length -= Chunk;
        return STATUS_SUCCESS;
    }

    PNTFS_EXTENT Head;
    NTSTATUS Status = GetNonresidentExtents(Attr, &Head);
    if (!NT_SUCCESS(Status))
        return Status;

    ULONGLONG BytesToRead = min(*Length, DataLength - Offset);
    ULONGLONG ExtentOffset = Offset;
    for (PNTFS_EXTENT Extent = Head; Extent && BytesToRead != 0; Extent = Extent->NextExtent)
    {
        const ULONGLONG ExtentSize = GetExtentSize(Extent);
        if (ExtentOffset >= ExtentSize)
        {
            ExtentOffset -= ExtentSize;
            continue;
        }

        const ULONGLONG ChunkSize = min(BytesToRead, ExtentSize - ExtentOffset);
        Status = DiskVolume->ReadVolume(GetOffset(Extent->LogicalClusterNumber) + ExtentOffset, ChunkSize, Buffer);
        if (!NT_SUCCESS(Status))
            break;

        Buffer += ChunkSize;
        *Length -= ChunkSize;
        BytesToRead -= ChunkSize;
        ExtentOffset = 0;
    }
    if (NT_SUCCESS(Status) && BytesToRead != 0)
        Status = STATUS_FILE_CORRUPT_ERROR;

    FreeExtentList(Head);
    return Status;
}
