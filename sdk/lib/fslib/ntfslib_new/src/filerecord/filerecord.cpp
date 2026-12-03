/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfslib_new_internal.h"

FileRecord::FileRecord(_In_ PVolume DiskVolume)
{
    // Save Volume pointer.
    this->DiskVolume = DiskVolume;

    // Initialize data buffer and header pointer.
    Data = new(NtfsPagedPool, TAG_FILE_RECORD) UCHAR[DiskVolume->MFT->FileRecordSize];
    Header = (PFileRecordHeader)Data;
}

FileRecord::~FileRecord()
{
    if (Data)
        delete[] Data;
}
