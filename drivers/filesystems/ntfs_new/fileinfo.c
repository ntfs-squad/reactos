/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new file information
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

static
CODE_SEG("PAGE")
NTSTATUS
GetFileBasicInformation(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PFILE_BASIC_INFORMATION Buffer,
    _Inout_ PULONG Length)
{
    PFileContextBlockEx FileCB = GetFileContextBlockEx(FileObject);
    PAGED_CODE();

    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;
    if (!FileCB)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (*Length < sizeof(FILE_BASIC_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    NTSTATUS Status;
    STANDARD_INFORMATION StdInfo;
    LONGLONG BytesToRead = FIELD_OFFSET(STANDARD_INFORMATION, OwnerId);
    Status = NtfsFileRecordReadAttributeData(FileCB->FileRec,
                                             $STANDARD_INFORMATION,
                                             NULL,
                                             &StdInfo,
                                             &BytesToRead,
                                             0);
    if (!NT_SUCCESS(Status))
        return Status;
    if (BytesToRead != 0)
        return STATUS_FILE_CORRUPT_ERROR;

    Buffer->CreationTime = StdInfo.CreationTime;
    Buffer->LastAccessTime = StdInfo.LastAccessTime;
    Buffer->LastWriteTime = StdInfo.LastWriteTime;
    Buffer->ChangeTime = StdInfo.ChangeTime;
    Buffer->FileAttributes = StdInfo.FileAttributes;
    *Length -= sizeof(FILE_BASIC_INFORMATION);
    return Status;
}

static
CODE_SEG("PAGE")
NTSTATUS
GetFileStandardInformation(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PFILE_STANDARD_INFORMATION Buffer,
    _Inout_ PULONG Length)
{
    PFileContextBlock FileContext = GetFileContextBlock(FileObject);
    PAGED_CODE();

    if (!FileContext)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;
    if (*Length < sizeof(FILE_STANDARD_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    PFSRTL_ADVANCED_FCB_HEADER FCBHeader = &FileContext->FCBHeader;
    switch(FCBHeader->NodeTypeCode)
    {
    case NTC_FILE_EX:
    {
        PFileContextBlockEx FileCB = FileObject->FsContext;
        PFILE_RECORD_SEGMENT_HEADER FileRecordHeader = NtfsFileRecordGetHeader(FileCB->FileRec);
        Buffer->Directory = !!(FileRecordHeader->Flags & FILE_RECORD_IS_DIRECTORY);
        Buffer->NumberOfLinks = FileRecordHeader->HardLinkCount;
        Buffer->DeletePending = !!(FileCB->CreateOptions & FILE_DELETE_ON_CLOSE);
        break;
    }
    case NTC_FILE:
    {
        RtlZeroMemory(Buffer, sizeof(FILE_STANDARD_INFORMATION));
        Buffer->NumberOfLinks = 1;
    }
    }

    Buffer->AllocationSize = FCBHeader->AllocationSize;
    Buffer->EndOfFile = FCBHeader->FileSize;
    *Length -= sizeof(FILE_STANDARD_INFORMATION);
    return STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
GetFileNameInformation(
    _In_ PFILE_OBJECT FileObject,
    _Out_writes_bytes_(*Length) PFILE_NAME_INFORMATION Buffer,
    _Inout_ PULONG Length)
{
    PFileContextBlockEx FileCB = GetFileContextBlockEx(FileObject);
    const ULONG FileNameInfoSize = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);
    PAGED_CODE();

    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;
    if (!FileCB)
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
CODE_SEG("PAGE")
NTSTATUS
GetFileInternalInformation(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PFILE_INTERNAL_INFORMATION Buffer,
    _Inout_ PULONG Length)
{
    /* From Microsoft Learn:
     * The FILE_INTERNAL_INFORMATION structure is used to query for the file
     * system's 8-byte file reference number for a file.
     */
    PFileContextBlockEx FileCB = GetFileContextBlockEx(FileObject);
    PAGED_CODE();

    if (!FileCB)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;
    if (*Length < sizeof(FILE_INTERNAL_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    Buffer->IndexNumber.QuadPart = NtfsFileRecordGetHeader(FileCB->FileRec)->UpdateSequenceArray.FileRecordNumber;
    *Length -= sizeof(FILE_INTERNAL_INFORMATION);
    return STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
GetFilePositionInformation(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PFILE_POSITION_INFORMATION Buffer,
    _Inout_ PULONG Length)
{
    PAGED_CODE();

    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;
    if (*Length < sizeof(FILE_POSITION_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    Buffer->CurrentByteOffset = FileObject->CurrentByteOffset;
    *Length -= sizeof(FILE_POSITION_INFORMATION);
    return STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
SetFilePositionInformation(
    _Inout_ PFILE_OBJECT FileObject,
    _In_ PVolumeContextBlock VolCB,
    _In_ const PFILE_POSITION_INFORMATION Buffer,
    _In_ ULONG Length)
{
    PAGED_CODE();

    if (!VolCB || !Buffer)
        return STATUS_INVALID_PARAMETER;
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
CODE_SEG("PAGE")
NTSTATUS
GetFileNetworkOpenInformation(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PFILE_NETWORK_OPEN_INFORMATION Buffer,
    _Inout_ PULONG Length)
{
    PFileContextBlockEx FileCB = GetFileContextBlockEx(FileObject);
    PAGED_CODE();

    if (!FileCB)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;
    if (*Length < sizeof(FILE_NETWORK_OPEN_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    NTSTATUS Status;
    STANDARD_INFORMATION StdInfo;
    LONGLONG BytesToRead = FIELD_OFFSET(STANDARD_INFORMATION, OwnerId);
    Status = NtfsFileRecordReadAttributeData(FileCB->FileRec,
                                             $STANDARD_INFORMATION,
                                             NULL,
                                             &StdInfo,
                                             &BytesToRead,
                                             0);
    if (!NT_SUCCESS(Status))
        return Status;
    if (BytesToRead != 0)
        return STATUS_FILE_CORRUPT_ERROR;

    Buffer->AllocationSize = FileCB->FileContext.FCBHeader.AllocationSize;
    Buffer->EndOfFile = FileCB->FileContext.FCBHeader.FileSize;
    Buffer->CreationTime = StdInfo.CreationTime;
    Buffer->LastAccessTime = StdInfo.LastAccessTime;
    Buffer->LastWriteTime = StdInfo.LastWriteTime;
    Buffer->ChangeTime = StdInfo.ChangeTime;
    Buffer->FileAttributes = StdInfo.FileAttributes;
    *Length -= (sizeof(FILE_NETWORK_OPEN_INFORMATION));
    return Status;
}

static
inline
BOOLEAN
ContainsWildcard(
    _In_ PUNICODE_STRING String)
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
CODE_SEG("PAGE")
NTSTATUS
GetFileBothDirectoryInformation(
    _In_    PIO_STACK_LOCATION IrpSp,
    _Out_writes_bytes_(*Length) PFILE_BOTH_DIR_INFORMATION Buffer,
    _Inout_ PULONG Length)
{
    NTSTATUS Status;
    PFILE_BOTH_DIR_INFORMATION PreviousEntry = NULL;
    BOOLEAN ReturnSingleEntry = !!(IrpSp->Flags & SL_RETURN_SINGLE_ENTRY);
    BOOLEAN RestartScan = !!(IrpSp->Flags & SL_RESTART_SCAN);
    PUNICODE_STRING FileNameFilter = IrpSp->Parameters.QueryDirectory.FileName;
    PFileContextBlockEx FileCB = GetFileContextBlockEx(IrpSp->FileObject);
    PAGED_CODE();

    if (!FileCB)
        return STATUS_INVALID_PARAMETER;
    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;

    /* Optimization: If there's no wild cards and a file name filter
     * is specified, we will only return one entry.
     */
    if (FileNameFilter &&
        !ContainsWildcard(FileNameFilter))
        ReturnSingleEntry = TRUE;

    ExEnterCriticalRegionAndAcquireResourceExclusive(&FileCB->FileContext.MainResource); {
    for (;;)
    {
        PFILE_NAME Name, ShortName;
        Status = NtfsFileRecordFindNextFile(FileCB->FileRec, RestartScan, FileNameFilter, &Name, &ShortName);
        if (!NT_SUCCESS(Status))
            break;
        RestartScan = FALSE;

        ULONG NameLength = Name->FileNameLength * sizeof(WCHAR);
        ULONG EntrySize = (ULONG)ALIGN_UP(sizeof(*Buffer) + NameLength, LONGLONG);
        if (*Length < EntrySize)
        {
            NtfsFileRecordRetryOnNextFile(FileCB->FileRec);
            break;
        }

        Buffer->NextEntryOffset = EntrySize;
        Buffer->FileIndex = 0;
        Buffer->CreationTime = Name->CreationTime;
        Buffer->LastAccessTime = Name->LastAccessTime;
        Buffer->LastWriteTime = Name->LastWriteTime;
        Buffer->ChangeTime = Name->ChangeTime;
        Buffer->EndOfFile.QuadPart = Name->FileSize;
        Buffer->AllocationSize.QuadPart = Name->AllocatedSize;
        Buffer->FileAttributes = Name->FileAttributes;
        if (Name->FileAttributes & FILE_ATTRIBUTE_NTFS_DIRECTORY)
            Buffer->FileAttributes |= FILE_ATTRIBUTE_DIRECTORY;
        Buffer->FileNameLength = NameLength;
        Buffer->EaSize = Name->Extended.EAInfo.PackedEASize;
        RtlCopyMemory(Buffer->FileName, Name->FileName, NameLength);

        Buffer->ShortNameLength = 0;
        RtlZeroMemory(Buffer->ShortName, sizeof(Buffer->ShortName));
        if (ShortName)
        {
            Buffer->ShortNameLength = min(ShortName->FileNameLength, RTL_NUMBER_OF(Buffer->ShortName)) * sizeof(WCHAR);
            RtlCopyMemory(Buffer->ShortName, ShortName->FileName, Buffer->ShortNameLength);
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
    } ExReleaseResourceAndLeaveCriticalRegion(&FileCB->FileContext.MainResource);
    return Status;
}

_Function_class_(IRP_MJ_QUERY_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
NTSTATUS
NTAPI
NtfsFsdQueryInformation(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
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
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    FILE_INFORMATION_CLASS FileInfoRequest = IrpSp->Parameters.QueryFile.FileInformationClass;
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PVOID Buffer = GetBuffer(Irp);
    ULONG BufferLength = IrpSp->Parameters.QueryFile.Length;
    PAGED_CODE();

    UNREFERENCED_PARAMETER(VolumeDeviceObject);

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

    Information = IrpSp->Parameters.QueryFile.Length - BufferLength;

Done:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

_Function_class_(IRP_MJ_SET_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
NTSTATUS
NTAPI
NtfsFsdSetInformation(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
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
    PAGED_CODE();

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

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

_Function_class_(IRP_MJ_DIRECTORY_CONTROL)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
NTSTATUS
NTAPI
NtfsFsdDirectoryControl(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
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
    PAGED_CODE();

    UNREFERENCED_PARAMETER(VolumeDeviceObject);

    if (IrpSp->MinorFunction == IRP_MN_QUERY_DIRECTORY)
    {
        FILE_INFORMATION_CLASS FileInformationRequest = IrpSp->Parameters.QueryDirectory.FileInformationClass;
        switch(FileInformationRequest)
        {
        case FileBothDirectoryInformation:
            Status = GetFileBothDirectoryInformation(IrpSp,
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
