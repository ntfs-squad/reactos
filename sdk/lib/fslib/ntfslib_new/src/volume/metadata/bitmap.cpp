/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfslib_new_internal.h"

// Macros for GetFreeClusters
const UINT8 Zeros[16] = { 4, 3, 3, 2, 3, 2, 2, 1, 3, 2, 2, 1, 2, 1, 1, 0 };
#define GetZerosFromNibble(x) Zeros[(UINT8)x]
#define GetZerosFromByte(x) GetZerosFromNibble(x & 0xF) + GetZerosFromNibble(x >> 4)
#define IsBitSet(Byte, Bit) !!((Byte >> Bit) & 1)

NTSTATUS
Volume::GetFreeClusters(_Out_ PLARGE_INTEGER FreeClusters)
{
    NTSTATUS Status;
    ULONG BytesToRead;
    PFileRecord BitmapFile = nullptr;
    PAttribute BitmapData = nullptr;
    PUCHAR BitmapBuffer = nullptr;

    // Note: $Bitmap is *always* non-resident on Windows.

    // Get file record for $Bitmap and $DATA attribute.
    Status = MFT->GetFileAttributeFromFileRecordNumber(TypeData,
                                                       NULL,
                                                       _Bitmap,
                                                       &BitmapFile,
                                                       &BitmapData);
    if (!NT_SUCCESS(Status))
        return Status;

    // Get the size of $Bitmap
    const ULONGLONG BitmapSize = GetAttributeDataSize(BitmapData);
    if (!BitmapSize || BitmapSize > MAXULONG)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    // Initialize bitmap buffer
    BitmapBuffer = new(NtfsNonPagedPool) UCHAR[BitmapSize];
    if (!BitmapBuffer)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    // Copy attribute data into this buffer.
    BytesToRead = static_cast<ULONG>(BitmapSize);
    Status = BitmapFile->CopyData(BitmapData, BitmapBuffer, &BytesToRead);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (BytesToRead)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    FreeClusters->QuadPart = 0;
    for (ULONG i = 0; i < BitmapSize; i++)
        FreeClusters->QuadPart += GetZerosFromByte(BitmapBuffer[i]);

Done:
    delete[] BitmapBuffer;
    delete BitmapFile;
    return Status;
}
