/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfslib_new_internal.h"

NTSTATUS
Volume::GetVolumeLabel(_Inout_ PWSTR   VolumeLabel,
                       _Inout_ PUSHORT Length)
{
    NTSTATUS Status;
    PFileRecord VolumeFile;
    PAttribute VolumeNameAttr;

    // Retrieve the $Volume file record and $VOLUME_NAME attribute
    Status = MFT->GetFileAttributeFromFileRecordNumber(TypeVolumeName,
                                                       NULL,
                                                       _Volume,
                                                       &VolumeFile,
                                                       &VolumeNameAttr);
    if (!NT_SUCCESS(Status))
        return Status;

    const ULONGLONG LabelLength = GetAttributeDataSize(VolumeNameAttr);
    ULONGLONG BytesToRead = LabelLength;
    if (LabelLength > MAXUSHORT)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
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
Volume::SetVolumeLabel(_In_ PWSTR VolumeLabel,
                       _In_ ULONG Length)
{
    NTSTATUS Status;
    FileRecord* VolumeFile;
    PAttribute VolumeNameAttr;

    /* Allocate memory for $Volume file record, retrieve the file record, and
     * get a pointer to the $VOLUME_NAME attribute.
     */
    Status = MFT->GetFileAttributeFromFileRecordNumber(TypeVolumeName,
                                                       NULL,
                                                       _Volume,
                                                       &VolumeFile,
                                                       &VolumeNameAttr);
    if (!NT_SUCCESS(Status))
        return Status;

    // Update the resident data attribute for volume name
    Status = VolumeFile->UpdateResidentData(VolumeNameAttr,
                                            (PUCHAR)VolumeLabel,
                                            &Length);
    if (!NT_SUCCESS(Status))
        goto Done;

    // Write the volume file to disk.
    Status = MFT->WriteFileRecordToMFT(VolumeFile);
    if (!NT_SUCCESS(Status))
        goto Done;

Done:
    delete VolumeFile;
    return Status;
}
