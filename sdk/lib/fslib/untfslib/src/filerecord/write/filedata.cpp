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
    _In_ AttributeType AttrType,
    _In_opt_z_ PWSTR StreamName,
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONGLONG Length,
    _Inout_ PULONGLONG Offset)
{
    /* Notes:
     * *Length end value should be *Length - BytesWritten.
     * If *Offset == MAXULONGLONG, resolve it to the end of file before writing new data.
     * Otherwise, leave *Offset alone.
     */
    UNREFERENCED_PARAMETER(AttrType);
    UNREFERENCED_PARAMETER(StreamName);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(Offset);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
FileRecord::UpdateNonResidentData(
    _In_ PAttribute TargetAttribute,
    _In_reads_bytes_(*Length) PUCHAR Buffer,
    _Inout_ PULONG Length,
    _In_ ULONGLONG Offset)
{
    NTSTATUS Status;
    ULONGLONG BytesInRun;
    ULONG BytesWritten;
    PDataRun CurrentRun, Head;

    // TODO:
    /* Algorithm (WIP)
     *   - Update clusters marked in use (in file: $Bitmap)
     *   - Update data runs
     *   - Write data to disk
     *       * Note: This action is not journaled by LFS.
     */

    // If this is a resident attribute, fail.
    if (!(TargetAttribute->IsNonResident))
        return STATUS_INVALID_PARAMETER;

    // Do we need to allocate more space?
    if ((Offset + *Length) > TargetAttribute->NonResident.AllocatedSize)
    {
        // Adjust the data runs.
        DPRINT1("Allocating more data space is not implemented!\n");
        return STATUS_NOT_IMPLEMENTED;
    }

    Head = FindNonResidentData(TargetAttribute);
    CurrentRun = Head;
    BytesWritten = 0;

    while (CurrentRun)
    {
        BytesInRun = GetRunSize(CurrentRun);

        if (Offset >= BytesInRun)
        {
            // Skip over this entire data run
            Offset -= BytesInRun;
        }
        else
        {
            // Get data
            Status = DiskVolume->WriteVolume(GetOffset(CurrentRun->LCN) + Offset,
                                             min(*Length, (BytesInRun - Offset)),
                                             Buffer);
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("Failed to write data contents!\n");
                __debugbreak();
                return Status;
            }

            // Adjust bytes written
            BytesWritten += min(*Length, (BytesInRun - Offset));

            // Are we done writing?
            if (BytesWritten == *Length)
                break;

            // Clear offset
            if (Offset)
                Offset = 0;
        }

        // Set up next data run
        CurrentRun = CurrentRun->NextRun;
    }

    // Free data run
    FreeDataRun(Head);

    // Check to make sure we wrote what was requested
    if (BytesWritten != *Length)
    {
        DPRINT1("Failed to write file data!\n");
        __debugbreak();
        return STATUS_NOT_FOUND;
    }

    // Adjust length for caller
    *Length -= BytesWritten;

    return STATUS_SUCCESS;

}
