/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Usermode glue
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <ndk/umtypes.h>
#include <ndk/mmtypes.h>
#include <ntfs_um.h>
#include <debug.h>
#include "untfslib_internal.h"

void* __cdecl operator new(size_t Size, NTFS_POOL PoolType, ULONG Tag) noexcept
{
    UNREFERENCED_PARAMETER(PoolType);
    UNREFERENCED_PARAMETER(Tag);

    Size = (Size != 0) ? Size : 1;
    void* Object = HeapAlloc(GetProcessHeap(), 0, Size);
#if DBG
    if (Object)
        FillMemory(Object, Size, 0xCD);
#endif
    return Object;
}

void* __cdecl operator new(size_t Size, NTFS_POOL PoolType) noexcept
{
    return ::operator new(Size, PoolType, TAG_NTFS);
}

void* __cdecl operator new[](size_t Size, NTFS_POOL PoolType, ULONG Tag) noexcept
{
    return ::operator new(Size, PoolType, Tag);
}

void* __cdecl operator new[](size_t Size, NTFS_POOL PoolType) noexcept
{
    return ::operator new(Size, PoolType, TAG_NTFS);
}

void __cdecl operator delete(void* Object)
{
    if (Object)
        HeapFree(GetProcessHeap(), 0, Object);
}

void __cdecl operator delete(void* Object, size_t Size)
{
    UNREFERENCED_PARAMETER(Size);
    ::operator delete(Object);
}

void __cdecl operator delete[](void* Object)
{
    ::operator delete(Object);
}

/* In theory, as documented, we can call ReadFile() and WriteFile() with any
 * length. In practice, if the length is larger than what can be represented
 * in one MDL, it fails -- even on Windows. The maximum size that can be
 * represented in one MDL varies by NT version and architecture.
 *
 * The calculation for Windows XP/Windows Server 2003/NT5.2 and older is:
 *     PAGE_SIZE * (MaxMDLPayloadSize / sizeof(PFN_NUMBER)), where:
 *         - MaxMDLPayloadSize = MAXUSHORT - sizeof(MDL)
 *     Note: MAXUSHORT is 65535, and PFN_NUMBER is a typedef of ULONG_PTR.
 *
 * The calculation for Windows Vista/Server 2008/NT6.0 is:
 *     2 GiB - PAGE_SIZE
 *
 * The calculation for Windows 7/Server 2008 R2/NT 6.1 and newer is:
 *     4 GiB - PAGE_SIZE
 *
 * See also: https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-ioallocatemdl#remarks
 *           https://mskb.pkisolutions.com/kb/2484430
 */
#if NTDDI_VERSION <= NTDDI_WS03SP4 || defined(__REACTOS__) // TODO: Get rid of this pin when ReactOS can support larger MDLs.
#define MDL_SIZE \
    ALIGN_UP(4 * sizeof(PVOID) + 2 * sizeof(CSHORT) + 2 * sizeof(ULONG), PVOID)
#define MDL_MAX_PAYLOAD_SIZE (MAXUSHORT - MDL_SIZE)
#define MAX_BYTES_PER_MDL static_cast<ULONG>(PAGE_SIZE * (MDL_MAX_PAYLOAD_SIZE / sizeof(ULONG_PTR)))
#elif NTDDI_VERSION <= NTDDI_VISTASP4
#define MAX_BYTES_PER_MDL static_cast<ULONG>((1ULL << 31) - PAGE_SIZE)
#else
#define MAX_BYTES_PER_MDL static_cast<ULONG>((1ULL << 32) - PAGE_SIZE)
#endif

typedef BOOLEAN (NTAPI *PRtlIsNameInExpression)(
    _In_     PUNICODE_STRING Expression,
    _In_     PUNICODE_STRING Name,
    _In_     BOOLEAN         IgnoreCase,
    _In_opt_ PWCH            UpcaseTable
);

static PRtlIsNameInExpression pRtlIsNameInExpression;

static BOOLEAN NTAPI
NtfsIsNameInExpressionStub(_In_     PUNICODE_STRING Expression,
                           _In_     PUNICODE_STRING Name,
                           _In_     BOOLEAN         IgnoreCase,
                           _In_opt_ PWCH            UpcaseTable)
{
    UNREFERENCED_PARAMETER(Expression);
    UNREFERENCED_PARAMETER(Name);
    UNREFERENCED_PARAMETER(IgnoreCase);
    UNREFERENCED_PARAMETER(UpcaseTable);

    /* This is just enough to get Ntfsinfo to work on Windows Sever 2003.
     * Ntfsinfo doesn't need to use this function, since it queries files by FRN.
     */
    return FALSE;
}

NTSTATUS
NtfsDiskInitializeUm(
    _In_  HANDLE FileHandle,
    _Out_ PNtfsDevice DeviceOut)
{
    BOOL Result;
    DISK_GEOMETRY DiskGeometry;
    ULONG BytesReturned;

    if (!DeviceOut || !FileHandle || FileHandle == INVALID_HANDLE_VALUE)
        return STATUS_INVALID_PARAMETER;

    /* Get an implementation for RtlIsNameInExpression */
    pRtlIsNameInExpression = reinterpret_cast<PRtlIsNameInExpression>(
        GetProcAddress(GetModuleHandleA("ntdll.dll"),
                       "RtlIsNameInExpression"));

    if (!pRtlIsNameInExpression)
    {
        // ReactOS has an RtlIsNameInExpression implementation in ntdll_vista.
        HMODULE NtDllVista = GetModuleHandleA("ntdll_vista.dll");
        if (NtDllVista)
        {
            pRtlIsNameInExpression = reinterpret_cast<PRtlIsNameInExpression>(
                GetProcAddress(NtDllVista, "RtlIsNameInExpression"));
        }
    }

    /* Windows Vista/NT 6.0 and older don't have an RtlIsNameInExpression
     * implementation. Use a stub.
     */
    if (!pRtlIsNameInExpression)
        pRtlIsNameInExpression = NtfsIsNameInExpressionStub;

    ASSERT(pRtlIsNameInExpression);

    /* Get disk geometry */
    Result = DeviceIoControl(FileHandle,
                             IOCTL_DISK_GET_DRIVE_GEOMETRY,
                             NULL,
                             0,
                             &DiskGeometry,
                             sizeof(DiskGeometry),
                             &BytesReturned,
                             NULL);

    if (!Result)
        return STATUS_INVALID_DEVICE_REQUEST;

    *DeviceOut = NtfsDevice();
    DeviceOut->BytesPerSector = DiskGeometry.BytesPerSector;
    DeviceOut->Internal = static_cast<PVOID*>(FileHandle);
    return STATUS_SUCCESS;
}

#ifdef __cplusplus
extern "C" {
#endif

VOID
NtfsAssertPagedCode(VOID)
{
}

#ifdef __cplusplus
}
#endif

static NTSTATUS
AccessVolumeAligned(_In_    PNtfsDevice Device,
                    _In_    LONGLONG Offset,
                    _In_    LONGLONG Length,
                    _Inout_ PVOID Buffer,
                    _In_    BOOLEAN Write)
{
    BOOL Result;
    DWORD BytesAccessed;
    HANDLE VolumeHandle = static_cast<HANDLE>(Device->Internal);

    // Assert that the buffer is page aligned
    ASSERT(Device->BytesPerSector);
    ASSERT(Offset % Device->BytesPerSector == 0);                 /* Offset is sector aligned */
    ASSERT(Length % Device->BytesPerSector == 0);                 /* Length is sector aligned */
    ASSERT(reinterpret_cast<ULONG_PTR>(Buffer) % PAGE_SIZE == 0); /* Buffer is page aligned */

    PUCHAR CurrentBuffer = static_cast<PUCHAR>(Buffer);
    while (Length)
    {
        OVERLAPPED Position = {};
        ULONG ChunkLength = static_cast<ULONG>(min(Length, MAX_BYTES_PER_MDL));
        Position.Offset = static_cast<DWORD>(Offset);
        Position.OffsetHigh = static_cast<DWORD>(Offset >> 32);

        if (Write)
            Result = WriteFile(VolumeHandle, CurrentBuffer, ChunkLength, &BytesAccessed, &Position);
        else
            Result = ReadFile(VolumeHandle, CurrentBuffer, ChunkLength, &BytesAccessed, &Position);

        if (!Result || BytesAccessed != ChunkLength)
            return STATUS_UNSUCCESSFUL;

        Offset += ChunkLength;
        CurrentBuffer += ChunkLength;
        Length -= ChunkLength;
    }

    return STATUS_SUCCESS;
}

static NTSTATUS
AccessVolume(_In_    PNtfsDevice Device,
             _In_    LONGLONG Offset,
             _In_    LONGLONG Length,
             _Inout_ PVOID Buffer,
             _In_    BOOLEAN Write)
{
    NTSTATUS Status;
    const ULONG BytesPerSector = Device->BytesPerSector;

    if (!Length)
        return STATUS_SUCCESS;

    if (!Buffer || !BytesPerSector)
        return STATUS_INVALID_PARAMETER;

    LONGLONG AlignedOffset = Offset - (Offset % BytesPerSector);
    LONGLONG AlignedLength = static_cast<LONGLONG>(
        ROUND_UP(static_cast<ULONGLONG>(Offset % BytesPerSector) + Length, static_cast<ULONGLONG>(BytesPerSector)));
    // Optimization: if the buffer is already aligned, we can call AccessVolumeAligned directly.
    if (AlignedOffset == Offset
        && AlignedLength == Length
        && reinterpret_cast<ULONG_PTR>(Buffer) % PAGE_SIZE == 0)
    {
        return AccessVolumeAligned(Device, Offset, Length, Buffer, Write);
    }

    // Buffer is not page aligned, create a temporary buffer that is page aligned.
    PUCHAR TemporaryBuffer = static_cast<PUCHAR>(VirtualAlloc(NULL,
                                                              static_cast<SIZE_T>(AlignedLength),
                                                              MEM_RESERVE | MEM_COMMIT,
                                                              PAGE_READWRITE));
    if (!TemporaryBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    // Optimization: If we are writing to an already sector aligned region, we can skip the disk read.
    if (Write
        && AlignedOffset == Offset
        && AlignedLength == Length)
    {
        goto Complete;
    }

    // Fill the temporary buffer with an aligned read.
    Status = AccessVolumeAligned(Device, AlignedOffset, AlignedLength, TemporaryBuffer, FALSE);
    if (!NT_SUCCESS(Status))
        goto Done;

Complete:
    if (!Write)
    {
        CopyMemory(Buffer, TemporaryBuffer + (Offset - AlignedOffset), static_cast<SIZE_T>(Length));
    }
    else /* Write */
    {
        RtlCopyMemory(TemporaryBuffer + (Offset % BytesPerSector),
                      Buffer,
                      static_cast<SIZE_T>(Length));

        Status = AccessVolumeAligned(Device,
                                     AlignedOffset,
                                     AlignedLength,
                                     TemporaryBuffer,
                                     Write);
    }

Done:
    DWORD Error = GetLastError();
    VirtualFree(TemporaryBuffer, 0, MEM_RELEASE);
    SetLastError(Error);
    return Status;
}

#ifdef __cplusplus
extern "C" {
#endif

NTSTATUS
NtfsReadVolume(_In_    PNtfsDevice Device,
               _In_    LONGLONG Offset,
               _In_    LONGLONG Length,
               _Out_writes_bytes_all_(Length) PVOID Buffer)
{
    return AccessVolume(Device, Offset, Length, Buffer, FALSE);
}

NTSTATUS
NtfsWriteVolume(_In_    PNtfsDevice Device,
                _In_    LONGLONG Offset,
                _In_    LONGLONG Length,
                _In_reads_bytes_(Length) const VOID* Buffer)
{
    return AccessVolume(Device, Offset, Length, const_cast<PVOID>(Buffer), TRUE);
}

BOOLEAN
NtfsIsNameInExpression(_In_     PUNICODE_STRING Expression,
                       _In_     PUNICODE_STRING Name,
                       _In_     BOOLEAN IgnoreCase,
                       _In_opt_ PWCHAR UpcaseTable)
{
    return pRtlIsNameInExpression(Expression,
                                  Name,
                                  IgnoreCase,
                                  UpcaseTable);
}

#ifdef __cplusplus
}
#endif
