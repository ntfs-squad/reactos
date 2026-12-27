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
    const LONGLONG DataLength = GetAttributeDataSize(Attr);
    ASSERT(Buffer);
    ASSERT(Attr);

    if (*Length < 0 || Offset < 0)
        return STATUS_INVALID_PARAMETER;
    if (DataLength < 0)
        return STATUS_FILE_CORRUPT_ERROR;
    if (Offset >= DataLength)
        return STATUS_END_OF_FILE;
    if (*Length == 0)
        return STATUS_SUCCESS;
    if (Attr->Flags & ATTRIBUTE_FLAG_COMPRESSION_MASK)
        return STATUS_NOT_IMPLEMENTED;

    if (!(Attr->FormCode))
    {
        const LONGLONG Chunk = min(*Length, DataLength - Offset);
        RtlCopyMemory(Buffer,
                      GetResidentDataPointer(Attr) + Offset,
                      static_cast<SIZE_T>(Chunk));
        *Length -= Chunk;
        return STATUS_SUCCESS;
    }

    PNTFS_MAPPING_PAIR MappingPair = GetMappingPairs(Attr);
    const LONGLONG ClusterSize = BytesPerCluster(DiskVolume);
    LONGLONG BytesToRead = min(*Length, DataLength - Offset);
    LONGLONG ExtentOffset = Offset;
    LCN CurrentLcn = 0;
    PUCHAR Destination = static_cast<PUCHAR>(Buffer);
    while (BytesToRead != 0)
    {
        LONGLONG ClusterCount;
        const BOOLEAN IsSparseExtent = MappingPair->LcnDeltaSize == 0;
        NTSTATUS Status = ReadNextMappingPair(&MappingPair, &CurrentLcn, &ClusterCount);
        if (Status == STATUS_NO_MORE_ENTRIES)
            return STATUS_FILE_CORRUPT_ERROR;
        if (!NT_SUCCESS(Status))
            return Status;

        const LONGLONG ExtentSize = ClusterCount * ClusterSize;
        if (ExtentOffset >= ExtentSize)
        {
            ExtentOffset -= ExtentSize;
            continue;
        }

        const LONGLONG ChunkSize = min(BytesToRead, ExtentSize - ExtentOffset);
        if (IsSparseExtent)
        {
            RtlZeroMemory(Destination, static_cast<SIZE_T>(ChunkSize));
        }
        else
        {
            const LONGLONG DiskOffset = CurrentLcn * ClusterSize + ExtentOffset;
            Status = DiskVolume->ReadVolume(DiskOffset, ChunkSize, Destination);
            if (!NT_SUCCESS(Status))
                return Status;
        }

        Destination += ChunkSize;
        *Length -= ChunkSize;
        BytesToRead -= ChunkSize;
        ExtentOffset = 0;
    }
    return STATUS_SUCCESS;
}
