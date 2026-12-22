/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

NTSTATUS
FileRecord::CopyData(
    _In_     AttributeType Type,
    _In_opt_z_ PWSTR Name,
    _Out_writes_bytes_(*Length) PUCHAR Buffer,
    _Inout_  PULONGLONG Length,
    _In_     ULONGLONG Offset)
{
    PAttribute Attr;
    NTSTATUS Status = GetAttribute(Type, Name, &Attr);
    if (!NT_SUCCESS(Status))
        return Status;
    return CopyData(Attr, Buffer, Length, Offset);
}

NTSTATUS
FileRecord::CopyData(
    _In_    PAttribute Attr,
    _Out_writes_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _In_    ULONGLONG Offset)
{
    ASSERT(Buffer);
    ASSERT(Attr);

    if (*Length == 0)
        return STATUS_SUCCESS;

    const ULONGLONG DataLength =  Attr->IsNonResident ? Attr->NonResident.DataSize : Attr->Resident.DataLength;
    if (Offset >= DataLength)
        return STATUS_END_OF_FILE;

    if (!(Attr->IsNonResident))
    {
        const ULONG Chunk = min(*Length, DataLength - Offset);
        RtlCopyMemory(Buffer,
                      GetResidentDataPointer(Attr) + Offset,
                      Chunk);
        *Length -= Chunk;
        return STATUS_SUCCESS;
    }

    PDataRun Head;
    NTSTATUS Status = FindNonResidentData(Attr, &Head);
    if (!NT_SUCCESS(Status))
        return Status;

    ULONGLONG BytesToRead = min(*Length, DataLength - Offset);
    ULONGLONG RunOffset = Offset;
    for (PDataRun Run = Head; Run && BytesToRead != 0; Run = Run->NextRun)
    {
        const ULONGLONG BytesInRun = GetRunSize(Run);
        if (RunOffset >= BytesInRun)
        {
            RunOffset -= BytesInRun;
            continue;
        }

        const ULONGLONG ChunkSize = min(BytesToRead, BytesInRun - RunOffset);
        Status = DiskVolume->ReadVolume(GetOffset(Run->LCN) + RunOffset, ChunkSize, Buffer);
        if (!NT_SUCCESS(Status))
            break;

        Buffer += ChunkSize;
        *Length -= ChunkSize;
        BytesToRead -= ChunkSize;
        RunOffset = 0;
    }
    if (NT_SUCCESS(Status) && BytesToRead != 0)
        Status = STATUS_FILE_CORRUPT_ERROR;

    FreeDataRun(Head);
    return Status;
}
