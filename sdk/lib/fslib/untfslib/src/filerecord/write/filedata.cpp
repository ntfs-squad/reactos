/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

NTSTATUS
FileRecord::WriteAttributeData(
    _In_ ATTRIBUTE_TYPE_CODE AttrType,
    _In_opt_z_ PWSTR StreamName,
    _In_reads_bytes_(*Length) const VOID* Buffer,
    _Inout_ PLONGLONG Length,
    _Inout_ PLONGLONG Offset)
{
    if (*Length == 0)
        return STATUS_SUCCESS;

    PATTRIBUTE_RECORD_HEADER TargetAttribute;
    NTSTATUS Status = GetAttribute(AttrType, StreamName, &TargetAttribute);
    if (!NT_SUCCESS(Status))
        return Status;
    return WriteAttributeData(TargetAttribute, Buffer, Length, Offset);
}

NTSTATUS
FileRecord::WriteAttributeData(
    _Inout_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
    _In_reads_bytes_(*Length) const VOID* Buffer,
    _Inout_ PLONGLONG Length,
    _Inout_ PLONGLONG Offset)
{
    if (*Length == 0)
        return STATUS_SUCCESS;

    // An offset of -1 appends to the end of the stream.
    if (*Offset == -1)
        *Offset = GetAttributeDataSize(TargetAttribute);

    NTSTATUS Status;
    if (TargetAttribute->FormCode)
        Status = UpdateNonResidentData(TargetAttribute, Buffer, Length, *Offset);
    else
        Status = UpdateResidentData(TargetAttribute, Buffer, Length, *Offset);
    return Status;
}

NTSTATUS
FileRecord::UpdateResidentData(
    _Inout_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
    _In_reads_bytes_(*Length) const VOID* Buffer,
    _Inout_ PLONGLONG Length,
    _In_ LONGLONG Offset)
{
    if (TargetAttribute->FormCode || *Length < 0 || Offset < 0)
        return STATUS_INVALID_PARAMETER;

    if (*Length > MAXLONGLONG - Offset)
        return STATUS_BUFFER_TOO_SMALL;
    const LONGLONG WriteEnd = Offset + *Length;
    if (WriteEnd > TargetAttribute->Form.Resident.ValueLength)
    {
        NTSTATUS Status = SetAttributeDataSize(TargetAttribute, WriteEnd);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    RtlCopyMemory(GetResidentDataPointer(TargetAttribute) + static_cast<ULONG>(Offset),
                  Buffer,
                  static_cast<SIZE_T>(*Length));
    *Length = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::UpdateNonResidentData(
    _In_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
    _In_reads_bytes_(*Length) const VOID* Buffer,
    _Inout_ PLONGLONG Length,
    _In_ LONGLONG Offset)
{
    if (!TargetAttribute->FormCode || *Length < 0 || Offset < 0)
        return STATUS_INVALID_PARAMETER;
    if (*Length == 0)
        return STATUS_SUCCESS;

    if ((TargetAttribute->Flags & (ATTRIBUTE_FLAG_COMPRESSION_MASK | ATTRIBUTE_FLAG_ENCRYPTED | ATTRIBUTE_FLAG_SPARSE)) ||
        TargetAttribute->Form.Nonresident.LowestVcn != 0)
        return STATUS_NOT_IMPLEMENTED;

    // Overwrite initialized data without changing the stream's size or allocation.
    const LONGLONG AllocatedSize = TargetAttribute->Form.Nonresident.AllocatedLength;
    const LONGLONG DataSize = TargetAttribute->Form.Nonresident.FileSize;
    const LONGLONG WritableSize = min(min(AllocatedSize, DataSize), TargetAttribute->Form.Nonresident.ValidDataLength);
    if (Offset > WritableSize
        || *Length > WritableSize - Offset)
        return STATUS_NOT_IMPLEMENTED;

    PNTFS_EXTENT Head;
    NTSTATUS Status = GetNonresidentExtents(TargetAttribute, &Head);
    if (!NT_SUCCESS(Status))
        return Status;

    const ULONG ClusterSize = BytesPerCluster(DiskVolume);
    const UCHAR* Source = static_cast<const UCHAR*>(Buffer);
    if (TargetAttribute->Form.Nonresident.HighestVcn != AllocatedSize / ClusterSize - 1)
    {
        // TODO: Look into other attributes for more of the stream's entire allocation.
        Status = STATUS_NOT_IMPLEMENTED;
        goto Done;
    }

    for (PNTFS_EXTENT Extent = Head; Extent && *Length != 0; Extent = Extent->NextExtent)
    {
        const ULONGLONG ExtentSize = GetExtentSize(Extent);
        if (static_cast<ULONGLONG>(Offset) >= ExtentSize)
        {
            Offset -= static_cast<LONGLONG>(ExtentSize);
            continue;
        }

        const LONGLONG BytesToWrite = static_cast<LONGLONG>(min(static_cast<ULONGLONG>(*Length),
                                                               ExtentSize - Offset));
        const ULONGLONG DiskOffset = static_cast<ULONGLONG>(Extent->LogicalClusterNumber) * ClusterSize + Offset;
        Status = DiskVolume->WriteVolume(static_cast<LONGLONG>(DiskOffset), BytesToWrite, Source);
        if (!NT_SUCCESS(Status))
            break;

        Source += BytesToWrite;
        *Length -= BytesToWrite;
        Offset = 0;
    }
    if (NT_SUCCESS(Status) && *Length != 0)
        Status = STATUS_FILE_CORRUPT_ERROR;

Done:
    FreeExtentList(Head);
    return Status;
}
