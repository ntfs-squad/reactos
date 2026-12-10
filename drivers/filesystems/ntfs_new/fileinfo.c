/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new file information
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

static
NTSTATUS
GetFileBasicInformation(_In_ PFILE_OBJECT FileObject,
                        _Out_ PFILE_BASIC_INFORMATION Buffer,
                        _Inout_ PULONG Length)
{
    PFileContextBlock FileCB = (PFileContextBlock)FileObject->FsContext;

    if (FileCB->IsVolume)
        return STATUS_INVALID_DEVICE_REQUEST;

    if (*Length < sizeof(FILE_BASIC_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    NTSTATUS Status;
    PStandardInformationEx StdInfo;
    Status = NtfsFileRecordGetResidentAttributeData(FileCB->FileRec,
                                                    TypeStandardInformation,
                                                    NULL,
                                                    (PUCHAR*)&StdInfo);
    if (!NT_SUCCESS(Status))
        return Status;

    Buffer->CreationTime.QuadPart = StdInfo->CreationTime;
    Buffer->LastAccessTime.QuadPart = StdInfo->LastAccessTime;
    Buffer->LastWriteTime.QuadPart = StdInfo->LastWriteTime;
    Buffer->ChangeTime.QuadPart = StdInfo->ChangeTime;
    Buffer->FileAttributes = StdInfo->FilePermissions;
    *Length -= sizeof(FILE_BASIC_INFORMATION);
    return Status;
}

static
NTSTATUS
GetFileStandardInformation(_In_ PFILE_OBJECT FileObject,
                           _Out_ PFILE_STANDARD_INFORMATION Buffer,
                           _Inout_ PULONG Length)
{
    if (*Length < sizeof(FILE_STANDARD_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    PFileContextBlock FileCB = (PFileContextBlock)FileObject->FsContext;
    if (FileCB->IsVolume)
    {
        RtlZeroMemory(Buffer, sizeof(FILE_STANDARD_INFORMATION));
        Buffer->NumberOfLinks = 1;
        goto Done;
    }

    PFileRecordHeader Header = NtfsFileRecordGetHeader(FileCB->FileRec);
    Buffer->Directory = !!(Header->Flags & FR_IS_DIRECTORY);
    Buffer->NumberOfLinks = Header->HardLinkCount;
    Buffer->DeletePending = !!(FileCB->CreateOptions & FILE_DELETE_ON_CLOSE);

Done:
    Buffer->AllocationSize = FileCB->CommonFCBHeader.AllocationSize;
    Buffer->EndOfFile = FileCB->CommonFCBHeader.FileSize;
    *Length -= sizeof(FILE_STANDARD_INFORMATION);
    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileNameInformation(_In_ PFILE_OBJECT FileObject,
                       _Out_ PFILE_NAME_INFORMATION Buffer,
                       _Inout_ PULONG Length)
{
    PFileContextBlock FileCB = (PFileContextBlock)FileObject->FsContext;
    const ULONG FileNameInfoSize = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);

    if (FileCB->IsVolume)
        return STATUS_INVALID_DEVICE_REQUEST;

    if (*Length < FileNameInfoSize)
        return STATUS_BUFFER_TOO_SMALL;

    Buffer->FileNameLength = FileCB->FileName.Length;
    ULONG BytesToCopy = min(Buffer->FileNameLength, *Length - FileNameInfoSize);
    RtlCopyMemory(Buffer->FileName, FileCB->FileName.Buffer, BytesToCopy);
    *Length -= FileNameInfoSize + BytesToCopy;
    if (BytesToCopy < Buffer->FileNameLength)
        return STATUS_BUFFER_OVERFLOW;
    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileInternalInformation(_In_ PFILE_OBJECT FileObject,
                           _Out_ PFILE_INTERNAL_INFORMATION Buffer,
                           _Inout_ PULONG Length)
{
    /* From Microsoft Learn:
     * The FILE_INTERNAL_INFORMATION structure is used to query for the file
     * system's 8-byte file reference number for a file.
     */
    PFileContextBlock FileCB = (PFileContextBlock)FileObject->FsContext;

    if (FileCB->IsVolume)
        return STATUS_INVALID_DEVICE_REQUEST;

    if (*Length < sizeof(FILE_INTERNAL_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    Buffer->IndexNumber.QuadPart = NtfsFileRecordGetHeader(FileCB->FileRec)->MFTRecordNumber;
    *Length -= sizeof(FILE_INTERNAL_INFORMATION);
    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFilePositionInformation(_In_ PFILE_OBJECT FileObject,
                           _Out_ PFILE_POSITION_INFORMATION Buffer,
                           _Inout_ PULONG Length)
{
    if (*Length < sizeof(FILE_POSITION_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    Buffer->CurrentByteOffset = FileObject->CurrentByteOffset;
    *Length -= sizeof(FILE_POSITION_INFORMATION);
    return STATUS_SUCCESS;
}

static
NTSTATUS
SetFilePositionInformation(_Inout_ PFILE_OBJECT FileObject,
                           _In_ PVolumeContextBlock VolCB,
                           _In_ const PFILE_POSITION_INFORMATION Buffer,
                           _In_ ULONG Length)
{
    if (Length < sizeof(*Buffer))
        return STATUS_BUFFER_TOO_SMALL;

    ULONG BytesPerSector = NtfsVolumeGetBytesPerSector(VolCB->DiskVolume);
    if (Buffer->CurrentByteOffset.QuadPart < 0 ||
        ((FileObject->Flags & FO_NO_INTERMEDIATE_BUFFERING) &&
         (!BytesPerSector || Buffer->CurrentByteOffset.QuadPart % BytesPerSector)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    FileObject->CurrentByteOffset = Buffer->CurrentByteOffset;
    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileNetworkOpenInformation(_In_ PFILE_OBJECT FileObject,
                              _Out_ PFILE_NETWORK_OPEN_INFORMATION Buffer,
                              _Inout_ PULONG Length)
{
    PFileContextBlock FileCB = (PFileContextBlock)FileObject->FsContext;

    if (FileCB->IsVolume)
        return STATUS_INVALID_DEVICE_REQUEST;

    if (*Length < sizeof(FILE_NETWORK_OPEN_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    NTSTATUS Status;
    PStandardInformationEx StdInfo;
    Status = NtfsFileRecordGetResidentAttributeData(FileCB->FileRec,
                                                    TypeStandardInformation,
                                                    NULL,
                                                    (PUCHAR*)&StdInfo);
    if (!NT_SUCCESS(Status))
        return Status;

    Buffer->AllocationSize = FileCB->CommonFCBHeader.AllocationSize;
    Buffer->EndOfFile = FileCB->CommonFCBHeader.FileSize;
    Buffer->CreationTime.QuadPart = StdInfo->CreationTime;
    Buffer->LastAccessTime.QuadPart = StdInfo->LastAccessTime;
    Buffer->LastWriteTime.QuadPart = StdInfo->LastWriteTime;
    Buffer->ChangeTime.QuadPart = StdInfo->ChangeTime;
    Buffer->FileAttributes = StdInfo->FilePermissions;
    *Length -= (sizeof(FILE_NETWORK_OPEN_INFORMATION));
    return Status;
}

static
inline
BOOLEAN
ContainsWildcard(PUNICODE_STRING String)
{
    USHORT charCount = (USHORT)(String->Length / sizeof(WCHAR));
    for (USHORT i = 0; i < charCount; i++)
    {
        if (String->Buffer[i] == L'*'    ||
            String->Buffer[i] == L'?'    ||
            String->Buffer[i] == DOS_DOT ||
            String->Buffer[i] == DOS_QM  ||
            String->Buffer[i] == DOS_STAR)
            return TRUE;
    }
    return FALSE;
}

static
NTSTATUS
GetFileBothDirectoryInformation(_In_    PFILE_OBJECT FileObject,
                                _In_    UCHAR IrpFlags,
                                _Inout_opt_ PUNICODE_STRING FileNameFilter,
                                _Out_   PFILE_BOTH_DIR_INFORMATION Buffer,
                                _Inout_ PULONG Length)
{
    NTSTATUS Status;
    PFileContextBlock FileCB = (PFileContextBlock)FileObject->FsContext;
    PFILE_BOTH_DIR_INFORMATION PreviousEntry = NULL;
    BOOLEAN ReturnSingleEntry = !!(IrpFlags & SL_RETURN_SINGLE_ENTRY);
    BOOLEAN RestartScan = !!(IrpFlags & SL_RESTART_SCAN);

    if (!FileCB || !FileCB->FileRec)
        return STATUS_INVALID_PARAMETER;

    /* Optimization: If there's no wild cards and a file name filter
     * is specified, we will only return one entry.
     */
    if (FileNameFilter &&
        !ContainsWildcard(FileNameFilter))
        ReturnSingleEntry = TRUE;

    ExEnterCriticalRegionAndAcquireResourceExclusive(&FileCB->MainResource);
    for (;;)
    {
        PFileNameEx Name, ShortName;
        Status = NtfsFileRecordFindNextFile(FileCB->FileRec, RestartScan, FileNameFilter, &Name, &ShortName);
        if (!NT_SUCCESS(Status))
            break;
        RestartScan = FALSE;

        ULONG NameLength = Name->NameLength * sizeof(WCHAR);
        ULONG EntrySize = (ULONG)ALIGN_UP(sizeof(*Buffer) + NameLength, LONGLONG);
        if (*Length < EntrySize)
        {
            NtfsFileRecordRetryOnNextFile(FileCB->FileRec);
            break;
        }

        Buffer->NextEntryOffset = EntrySize;
        Buffer->FileIndex = 0;
        Buffer->CreationTime.QuadPart = Name->CreationTime;
        Buffer->LastAccessTime.QuadPart = Name->LastAccessTime;
        Buffer->LastWriteTime.QuadPart = Name->LastWriteTime;
        Buffer->ChangeTime.QuadPart = Name->ChangeTime;
        Buffer->EndOfFile.QuadPart = Name->DataSize;
        Buffer->AllocationSize.QuadPart = Name->AllocatedSize;
        Buffer->FileAttributes = Name->Flags;
        if (Name->Flags & FN_DIRECTORY)
            Buffer->FileAttributes |= FILE_ATTRIBUTE_DIRECTORY;
        Buffer->FileNameLength = NameLength;
        Buffer->EaSize = Name->Extended.EAInfo.PackedEASize;
        RtlCopyMemory(Buffer->FileName, Name->Name, NameLength);

        Buffer->ShortNameLength = 0;
        RtlZeroMemory(Buffer->ShortName, sizeof(Buffer->ShortName));
        if (ShortName)
        {
            Buffer->ShortNameLength = ShortName->NameLength * sizeof(WCHAR);
            RtlCopyMemory(Buffer->ShortName, ShortName->Name, Buffer->ShortNameLength);
        }

        *Length -= EntrySize;
        PreviousEntry = Buffer;
        if (ReturnSingleEntry)
            break;

        Buffer = (PFILE_BOTH_DIR_INFORMATION)((PUCHAR)Buffer + EntrySize);
    }
    if (PreviousEntry)
    {
        PreviousEntry->NextEntryOffset = 0;
        if (Status == STATUS_NO_MORE_FILES)
            Status = STATUS_SUCCESS;
    }
    ExReleaseResourceAndLeaveCriticalRegion(&FileCB->MainResource);
    return Status;
}

/* GLOBALS *****************************************************************/

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsFsdQueryInformation)
#pragma alloc_text(PAGE, NtfsFsdSetInformation)
#pragma alloc_text(PAGE, NtfsFsdDirectoryControl)
#endif

/* FUNCTIONS ****************************************************************/

_Function_class_(IRP_MJ_QUERY_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdQueryInformation(_In_    PDEVICE_OBJECT VolumeDeviceObject,
                        _Inout_ PIRP Irp)
{
    /* Overview:
     * Determine if file information request is appropriate.
     * If it is, fulfill it. If it isn't, return STATUS_INVALID_DEVICE_REQUEST.
     *
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/irp-mj-query-information
     */
    NTSTATUS Status;
    ULONG Information = 0;
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    FILE_INFORMATION_CLASS FileInfoRequest = IoStack->Parameters.QueryFile.FileInformationClass;
    PFILE_OBJECT FileObject = IoStack->FileObject;
    PVOID Buffer = GetBuffer(Irp);
    ULONG BufferLength = IoStack->Parameters.QueryFile.Length;

    UNREFERENCED_PARAMETER(VolumeDeviceObject);

    if (!FileObject->FsContext)
    {
        DPRINT1("NtfsFsdQueryInformation() called with NULL FsContext!\n");
        Status = STATUS_INVALID_DEVICE_REQUEST;
        goto Done;
    }
    if (!Buffer)
    {
        Status = STATUS_INVALID_USER_BUFFER;
        goto Done;
    }

    switch (FileInfoRequest)
    {
    case FileBasicInformation:
        Status = GetFileBasicInformation(FileObject,
                                         (PFILE_BASIC_INFORMATION)Buffer,
                                         &BufferLength);
        break;
    case FileStandardInformation:
        Status = GetFileStandardInformation(FileObject,
                                            (PFILE_STANDARD_INFORMATION)Buffer,
                                            &BufferLength);
        break;
    case FileInternalInformation:
        Status = GetFileInternalInformation(FileObject,
                                            (PFILE_INTERNAL_INFORMATION)Buffer,
                                            &BufferLength);
        break;
    case FileNameInformation:
        Status = GetFileNameInformation(FileObject,
                                        (PFILE_NAME_INFORMATION)Buffer,
                                        &BufferLength);
        break;
    case FilePositionInformation:
        Status = GetFilePositionInformation(FileObject,
                                            (PFILE_POSITION_INFORMATION)Buffer,
                                            &BufferLength);
        break;
    case FileNetworkOpenInformation:
        Status = GetFileNetworkOpenInformation(FileObject,
                                               (PFILE_NETWORK_OPEN_INFORMATION)Buffer,
                                               &BufferLength);
        break;
    default:
        DPRINT1("Unhandled file information request %d!\n", FileInfoRequest);
        Status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    Information = IoStack->Parameters.QueryFile.Length - BufferLength;
Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

_Function_class_(IRP_MJ_SET_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdSetInformation(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                      _Inout_ PIRP Irp)
{
    /* Overview:
     * Check if a requested file is open.
     * If it is, set information in the file as requested.
     *
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-set-information
     */
    NTSTATUS Status;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PVolumeContextBlock VolCB = VolumeDeviceObject->DeviceExtension;
    FILE_INFORMATION_CLASS FileInfoRequest = IrpSp->Parameters.SetFile.FileInformationClass;
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
    ULONG BufferLength = IrpSp->Parameters.SetFile.Length;

    if (!FileObject->FsContext)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
        goto Done;
    }
    if (!Buffer)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }

    switch (FileInfoRequest)
    {
    case FilePositionInformation:
        Status = SetFilePositionInformation(FileObject,
                                            VolCB,
                                            Buffer,
                                            BufferLength);
        break;
    default:
        Status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }

Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

_Function_class_(IRP_MJ_DIRECTORY_CONTROL)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdDirectoryControl(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                        _Inout_ PIRP Irp)
{
    /* Overview:
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-directory-control
     */
    NTSTATUS Status;
    ULONG Information = 0;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PVOID Buffer = GetBuffer(Irp);
    ULONG BufferLength = IrpSp->Parameters.QueryDirectory.Length;

    UNREFERENCED_PARAMETER(VolumeDeviceObject);

    if (!IrpSp->FileObject->FsContext)
    {
        DPRINT1("NtfsFsdDirectoryControl() called with NULL FsContext!\n");
        Status = STATUS_INVALID_DEVICE_REQUEST;
        goto Done;
    }
    if (!Buffer)
    {
        Status = STATUS_INVALID_USER_BUFFER;
        goto Done;
    }

    if (IrpSp->MinorFunction == IRP_MN_QUERY_DIRECTORY)
    {
        FILE_INFORMATION_CLASS FileInformationRequest = IrpSp->Parameters.QueryDirectory.FileInformationClass;
        switch(FileInformationRequest)
        {
        case FileBothDirectoryInformation:
            Status = GetFileBothDirectoryInformation(IrpSp->FileObject,
                                                     IrpSp->Flags,
                                                     IrpSp->Parameters.QueryDirectory.FileName,
                                                     (PFILE_BOTH_DIR_INFORMATION)Buffer,
                                                     &BufferLength);
            break;
        case FileDirectoryInformation:
        case FileFullDirectoryInformation:
        case FileIdBothDirectoryInformation:
        case FileIdFullDirectoryInformation:
        case FileNamesInformation:
        case FileObjectIdInformation:
        case FileReparsePointInformation:
        default:
            DPRINT1("Unknown directory query request! %lu\n", FileInformationRequest);
            Status = STATUS_NOT_IMPLEMENTED;
            break;
        }
    }
    else if (IrpSp->MinorFunction == IRP_MN_NOTIFY_CHANGE_DIRECTORY)
    {
        DPRINT1("IRP_MN_NOTIFY_CHANGE_DIRECTORY\n");
        Status = STATUS_SUCCESS;
    }
    else
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    Information = IrpSp->Parameters.QueryDirectory.Length - BufferLength;
Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
