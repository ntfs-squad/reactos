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
    PATTRIBUTE_RECORD_HEADER VolumeNameAttr;

    // Retrieve the $Volume file record and $VOLUME_NAME attribute
    Status = GetAttributeFromFileRecordNumber($VOLUME_NAME,
                                              NULL,
                                              $Volume,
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
    Status = VolumeFile->ReadAttributeData(VolumeNameAttr,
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
    if (this->Configuration.IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (Length && !VolumeLabel)
        return STATUS_INVALID_PARAMETER;
    if (Length % sizeof(WCHAR))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Length > 32 * sizeof(WCHAR))
        return STATUS_NAME_TOO_LONG;

    NTSTATUS Status;
    PFileRecord VolumeFile;
    PATTRIBUTE_RECORD_HEADER VolumeNameAttr;
    Status = GetAttributeFromFileRecordNumber($VOLUME_NAME,
                                              NULL,
                                              $Volume,
                                              &VolumeFile,
                                              &VolumeNameAttr);
    if (!NT_SUCCESS(Status))
        return Status;

    ULONGLONG BytesToWrite = Length;
    ULONGLONG Offset = 0;
    Status = VolumeFile->SetAttributeDataSize(VolumeNameAttr, Length);
    if (!NT_SUCCESS(Status))
        goto Done;

    Status = VolumeFile->WriteAttributeData(VolumeNameAttr, (PUCHAR)VolumeLabel, &BytesToWrite, &Offset);
    if (!NT_SUCCESS(Status))
        goto Done;

    if (BytesToWrite == 0)
        Status = WriteFileRecord(VolumeFile);
    else
        Status = STATUS_DEVICE_DATA_ERROR;

Done:
    delete VolumeFile;
    return Status;
}

NTSTATUS
Volume::IsDirty(
    _Out_ PBOOLEAN Dirty)
{
    NTSTATUS Status;
    PFileRecord VolumeFile;
    PATTRIBUTE_RECORD_HEADER VolumeInformationAttribute;

    Status = GetAttributeFromFileRecordNumber($VOLUME_INFORMATION,
                                              NULL,
                                              $Volume,
                                              &VolumeFile,
                                              &VolumeInformationAttribute);
    if (!NT_SUCCESS(Status))
        return Status;

    PVOLUME_INFORMATION VolumeInformation = (PVOLUME_INFORMATION)GetResidentDataPointer(VolumeInformationAttribute);
    *Dirty = (VolumeInformation->Flags & VOLUME_INFORMATION_DIRTY) != 0;
    delete VolumeFile;
    return Status;
}
