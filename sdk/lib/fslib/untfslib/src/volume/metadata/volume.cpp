/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

NTSTATUS
Volume::GetVolumeLabel(
    _Out_writes_bytes_(*Length) PWSTR VolumeLabel,
    _Inout_ PUSHORT Length)
{
    NTSTATUS Status;
    PFileRecord VolumeFile;
    PAttribute VolumeNameAttr;

    // Retrieve the $Volume file record and $VOLUME_NAME attribute
    Status = GetAttributeFromFileRecordNumber(TypeVolumeName,
                                              NULL,
                                              _Volume,
                                              &VolumeFile,
                                              &VolumeNameAttr);
    if (!NT_SUCCESS(Status))
        return Status;

    const ULONGLONG LabelLength = GetAttributeDataSize(VolumeNameAttr);
    ULONGLONG BytesToRead = LabelLength;
    if (LabelLength > *Length)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
        goto Done;
    }

    // Get the data from the attribute
    Status = VolumeFile->CopyData(VolumeNameAttr,
                                  (PUCHAR)VolumeLabel,
                                  &BytesToRead);
    if (!NT_SUCCESS(Status) || BytesToRead != 0)
        goto Done;

    *Length = LabelLength;

Done:
    delete VolumeFile;
    return Status;
}

NTSTATUS
Volume::SetVolumeLabel(
    _In_reads_bytes_(Length) PWSTR VolumeLabel,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(VolumeLabel);
    UNREFERENCED_PARAMETER(Length);

    if (this->Configuration.IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;

    // This isn't implemented yet anyways.
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
Volume::IsDirty(
    _Out_ PBOOLEAN Dirty)
{
    NTSTATUS Status;
    PFileRecord VolumeFile;
    PAttribute VolumeInformationAttribute;

    Status = GetAttributeFromFileRecordNumber(TypeVolumeInformation,
                                              NULL,
                                              _Volume,
                                              &VolumeFile,
                                              &VolumeInformationAttribute);
    if (!NT_SUCCESS(Status))
        return Status;

    PVolumeInformationEx VolumeInformation = (PVolumeInformationEx)GetResidentDataPointer(VolumeInformationAttribute);
    *Dirty = (VolumeInformation->Flags & VOL_DIRTY) != 0;
    delete VolumeFile;
    return Status;
}
