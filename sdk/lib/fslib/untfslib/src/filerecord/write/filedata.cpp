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
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _Inout_ PULONGLONG Offset)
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
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _Inout_ PULONGLONG Offset)
{
    if (*Length == 0)
        return STATUS_SUCCESS;

    // MAXULONGLONG offset is reserved for appending to the end of a data stream.
    if (*Offset == MAXULONGLONG)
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
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _In_ ULONGLONG Offset)
{
    if (TargetAttribute->FormCode)
        return STATUS_INVALID_PARAMETER;

    const ULONGLONG WriteEnd = Offset + *Length;
    if (WriteEnd < Offset)
        return STATUS_BUFFER_TOO_SMALL;
    if (WriteEnd > TargetAttribute->Form.Resident.ValueLength)
    {
        NTSTATUS Status = SetAttributeDataSize(TargetAttribute, WriteEnd);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    RtlCopyMemory(GetResidentDataPointer(TargetAttribute) + (ULONG)Offset, Buffer, (SIZE_T)*Length);
    *Length = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::UpdateNonResidentData(
    _In_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _In_ ULONGLONG Offset)
{
    if (!TargetAttribute->FormCode)
        return STATUS_INVALID_PARAMETER;
    if (*Length == 0)
        return STATUS_SUCCESS;

    if ((TargetAttribute->Flags & (ATTRIBUTE_FLAG_COMPRESSION_MASK | ATTRIBUTE_FLAG_ENCRYPTED | ATTRIBUTE_FLAG_SPARSE)) ||
        TargetAttribute->Form.Nonresident.LowestVcn != 0)
        return STATUS_NOT_IMPLEMENTED;

    // Overwrite initialized data without changing the stream's size or allocation.
    const ULONGLONG AllocatedSize = TargetAttribute->Form.Nonresident.AllocatedLength;
    const ULONGLONG DataSize = TargetAttribute->Form.Nonresident.FileSize;
    const ULONGLONG WritableSize = min(min(AllocatedSize, DataSize), (ULONGLONG)TargetAttribute->Form.Nonresident.ValidDataLength);
    if (Offset > WritableSize
        || *Length > WritableSize - Offset)
        return STATUS_NOT_IMPLEMENTED;

    PNTFS_EXTENT Head;
    NTSTATUS Status = GetNonresidentExtents(TargetAttribute, &Head);
    if (!NT_SUCCESS(Status))
        return Status;

    const ULONG ClusterSize = BytesPerCluster(DiskVolume);
    if ((ULONGLONG)TargetAttribute->Form.Nonresident.HighestVcn != AllocatedSize / ClusterSize - 1)
    {
        // TODO: Look into other attributes for more of the stream's entire allocation.
        Status = STATUS_NOT_IMPLEMENTED;
        goto Done;
    }

    for (PNTFS_EXTENT Extent = Head; Extent && *Length != 0; Extent = Extent->NextExtent)
    {
        const ULONGLONG ExtentSize = GetExtentSize(Extent);
        if (Offset >= ExtentSize)
        {
            Offset -= ExtentSize;
            continue;
        }

        const ULONGLONG BytesToWrite = min(*Length, ExtentSize - Offset);
        Status = DiskVolume->WriteVolume(Extent->LogicalClusterNumber * ClusterSize + Offset, BytesToWrite, Buffer);
        if (!NT_SUCCESS(Status))
            break;

        Buffer += BytesToWrite;
        *Length -= BytesToWrite;
        Offset = 0;
    }
    if (NT_SUCCESS(Status) && *Length != 0)
        Status = STATUS_FILE_CORRUPT_ERROR;

Done:
    FreeExtentList(Head);
    return Status;
}
