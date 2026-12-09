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
GetFileBasicInformation(_In_ PFileContextBlock FileCB,
                        _Out_ PFILE_BASIC_INFORMATION Buffer,
                        _Inout_ PULONG Length)
{
   NTSTATUS Status;
   PNtfsFileRecord File;
   PStandardInformationEx StdInfo;

   if (!FileCB)
       return STATUS_INVALID_PARAMETER;

   if (*Length < sizeof(FILE_BASIC_INFORMATION))
       return STATUS_BUFFER_TOO_SMALL;

   File = FileCB->FileRec;

   // From $STANDARD_INFORMATION
   Status = NtfsFileRecordGetAttributeData(File,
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

   return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileStandardInformation(_In_ PFileContextBlock FileCB,
                           _Out_ PFILE_STANDARD_INFORMATION Buffer,
                           _Inout_ PULONG Length)
{
    PNtfsFileRecord File;
    PAttribute DataAttribute;
    size_t FileInfoSize = sizeof(FILE_STANDARD_INFORMATION);

    if (*Length < FileInfoSize)
        return STATUS_BUFFER_TOO_SMALL;

    if (!FileCB)
        return STATUS_NOT_FOUND;

    File = FileCB->FileRec;

    DataAttribute = NtfsFileRecordGetAttribute(File, FileCB->RequestedType, FileCB->RequestedStream);

    if (DataAttribute)
    {
        if (DataAttribute->IsNonResident)
        {
            Buffer->EndOfFile.QuadPart = DataAttribute->NonResident.DataSize;
            Buffer->AllocationSize.QuadPart = DataAttribute->NonResident.AllocatedSize;
        }

        else
        {
            Buffer->EndOfFile.QuadPart = DataAttribute->Resident.DataLength;
            Buffer->AllocationSize.QuadPart = 0;
        }
    }

    else
    {
        Buffer->EndOfFile.QuadPart = 0;
        Buffer->AllocationSize.QuadPart = 0;
    }

    Buffer->Directory = !!(NtfsFileRecordGetHeader(File)->Flags & FR_IS_DIRECTORY);
    Buffer->NumberOfLinks = NtfsFileRecordGetHeader(File)->HardLinkCount;
    Buffer->DeletePending = !!(FileCB->CreateOptions & FILE_DELETE_ON_CLOSE);
    *Length -= FileInfoSize;

    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileNameInformation(_In_ PFileContextBlock FileCB,
                       _Out_ PFILE_NAME_INFORMATION Buffer,
                       _Inout_ PULONG Length)
{
    ULONG BytesToCopy;
    ULONG FileNameInfoSize = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);

    if (*Length < FileNameInfoSize)
        return STATUS_BUFFER_TOO_SMALL;

    Buffer->FileNameLength = FileCB->FileName.Length;
    BytesToCopy = min(Buffer->FileNameLength, *Length - FileNameInfoSize);
    RtlCopyMemory(Buffer->FileName, FileCB->FileName.Buffer, BytesToCopy);
    *Length -= FileNameInfoSize + BytesToCopy;

    return BytesToCopy < Buffer->FileNameLength ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

static
NTSTATUS
GetFileInternalInformation(_In_ PFileContextBlock FileCB,
                           _Out_ PFILE_INTERNAL_INFORMATION Buffer,
                           _Inout_ PULONG Length)
{

    /* From Microsoft Learn:
     * The FILE_INTERNAL_INFORMATION structure is used to query for the file
     * system's 8-byte file reference number for a file.
     */

    if (*Length < sizeof(FILE_INTERNAL_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    Buffer->IndexNumber.QuadPart = NtfsFileRecordGetHeader(FileCB->FileRec)->MFTRecordNumber;
    *Length -= sizeof(FILE_INTERNAL_INFORMATION);

    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileNetworkOpenInformation(_In_ PFileContextBlock FileCB,
                              _Out_ PFILE_NETWORK_OPEN_INFORMATION Buffer,
                              _Inout_ PULONG Length)
{
    NTSTATUS Status;
    PAttribute DataAttribute;
    PStandardInformationEx StdInfo;
    PNtfsFileRecord File;

    ASSERT(Buffer);
    ASSERT(FileCB);

    File = FileCB->FileRec;

    DataAttribute = NtfsFileRecordGetAttribute(File, FileCB->RequestedType, FileCB->RequestedStream);

    if (DataAttribute)
    {
        if (DataAttribute->IsNonResident)
        {
            Buffer->EndOfFile.QuadPart = DataAttribute->NonResident.DataSize;
            Buffer->AllocationSize.QuadPart = DataAttribute->NonResident.AllocatedSize;
        }

        else
        {
            Buffer->EndOfFile.QuadPart = DataAttribute->Resident.DataLength;
            Buffer->AllocationSize.QuadPart = 0;
        }
    }

    else
    {
        Buffer->EndOfFile.QuadPart = 0;
        Buffer->AllocationSize.QuadPart = 0;
    }

    File = FileCB->FileRec;

    // From $STANDARD_INFORMATION
    Status = NtfsFileRecordGetAttributeData(File,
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
    *Length -= (sizeof(PFILE_NETWORK_OPEN_INFORMATION));

    return STATUS_SUCCESS;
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
GetFileBothDirectoryInformation(_In_    PFileContextBlock FileCB,
                                _In_    UCHAR IrpFlags,
                                _Inout_opt_ PUNICODE_STRING FileNameFilter,
                                _Out_   PFILE_BOTH_DIR_INFORMATION Buffer,
                                _Inout_ PULONG Length)
{
    NTSTATUS Status;
    PFILE_BOTH_DIR_INFORMATION PreviousEntry = NULL;
    BOOL ReturnSingleEntry = !!(IrpFlags & SL_RETURN_SINGLE_ENTRY);
    BOOL RestartScan = !!(IrpFlags & SL_RESTART_SCAN);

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

    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    FILE_INFORMATION_CLASS FileInfoRequest = IoStack->Parameters.QueryFile.FileInformationClass;
    PFILE_OBJECT FileObject = IoStack->FileObject;
    PVolumeContextBlock VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    PFileContextBlock FileCB = (PFileContextBlock)FileObject->FsContext;
    NTSTATUS Status;
    ULONG Information = 0;
    PVOID SystemBuffer;
    ULONG BufferLength;

    if (!FileCB)
    {
        DPRINT1("NtfsFsdQueryInformation() called with NULL file context block!\n");
        Status = STATUS_INVALID_DEVICE_REQUEST;
        goto Done;
    }

    SystemBuffer = GetBuffer(Irp);
    BufferLength = IoStack->Parameters.QueryFile.Length;

    if (FileInfoRequest == FilePositionInformation)
    {
        if (BufferLength < sizeof(FILE_POSITION_INFORMATION))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
            goto Done;
        }

        ((PFILE_POSITION_INFORMATION)SystemBuffer)->CurrentByteOffset = FileObject->CurrentByteOffset;
        BufferLength -= sizeof(FILE_POSITION_INFORMATION);
        Status = STATUS_SUCCESS;
        goto Done;
    }

    if (FileCB->IsVolume)
    {
        if (FileInfoRequest != FileStandardInformation)
        {
            Status = STATUS_INVALID_DEVICE_REQUEST;
            goto Done;
        }

        if (BufferLength < sizeof(FILE_STANDARD_INFORMATION))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
            goto Done;
        }

        LARGE_INTEGER VolumeSize;
        VolumeSize.QuadPart = NtfsVolumeGetSize(VolCB->DiskVolume);
        PFILE_STANDARD_INFORMATION Info = SystemBuffer;
        RtlZeroMemory(Info, sizeof(*Info));
        Info->AllocationSize = VolumeSize;
        Info->EndOfFile = VolumeSize;
        Info->NumberOfLinks = 1;
        BufferLength -= sizeof(*Info);
        Status = STATUS_SUCCESS;
        goto Done;
    }

    switch (FileInfoRequest)
    {
        case FileBasicInformation:
            Status = GetFileBasicInformation(FileCB,
                                             (PFILE_BASIC_INFORMATION)SystemBuffer,
                                             &BufferLength);
            break;
        case FileStandardInformation:
            Status = GetFileStandardInformation(FileCB,
                                                (PFILE_STANDARD_INFORMATION)SystemBuffer,
                                                &BufferLength);
            break;
        case FileInternalInformation:
            Status = GetFileInternalInformation(FileCB,
                                                (PFILE_INTERNAL_INFORMATION)SystemBuffer,
                                                &BufferLength);
            break;
        case FileNameInformation:
            Status = GetFileNameInformation(FileCB,
                                            (PFILE_NAME_INFORMATION)SystemBuffer,
                                            &BufferLength);
            break;
        case FileNetworkOpenInformation:
            Status = GetFileNetworkOpenInformation(FileCB,
                                                   (PFILE_NETWORK_OPEN_INFORMATION)SystemBuffer,
                                                   &BufferLength);
            break;
        default:
            DPRINT1("Unhandled file information request %d!\n", FileInfoRequest);
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

Done:
    if (NT_SUCCESS(Status))
        Information = IoStack->Parameters.QueryFile.Length - BufferLength;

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
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PVolumeContextBlock VolCB = VolumeDeviceObject->DeviceExtension;
    PFILE_POSITION_INFORMATION Position = Irp->AssociatedIrp.SystemBuffer;
    ULONG BytesPerSector;
    NTSTATUS Status;

    if (!FileObject->FsContext ||
        IrpSp->Parameters.SetFile.FileInformationClass != FilePositionInformation)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
        goto Done;
    }

    if (IrpSp->Parameters.SetFile.Length < sizeof(*Position))
    {
        Status = STATUS_BUFFER_TOO_SMALL;
        goto Done;
    }

    BytesPerSector = NtfsVolumeGetBytesPerSector(VolCB->DiskVolume);

    if (Position->CurrentByteOffset.QuadPart < 0 ||
        ((FileObject->Flags & FO_NO_INTERMEDIATE_BUFFERING) &&
         (!BytesPerSector || Position->CurrentByteOffset.QuadPart % BytesPerSector)))
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }

    FileObject->CurrentByteOffset = Position->CurrentByteOffset;
    Status = STATUS_SUCCESS;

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

    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    ULONG Information = 0;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    FILE_INFORMATION_CLASS FileInformationRequest;
    // PVolumeContextBlock VolCB = (PVolumeContextBlock)(VolumeDeviceObject->DeviceExtension);
    PFileContextBlock FileCB = (PFileContextBlock)(IrpSp->FileObject->FsContext);
    PVOID SystemBuffer = GetBuffer(Irp);
    ULONG BufferLength = IrpSp->Parameters.QueryDirectory.Length;

    if (!SystemBuffer)
    {
        Status = STATUS_INVALID_USER_BUFFER;
        goto Done;
    }

    if (IrpSp->MinorFunction == IRP_MN_QUERY_DIRECTORY)
    {
        FileInformationRequest = IrpSp->Parameters.QueryDirectory.FileInformationClass;

        switch(FileInformationRequest)
        {
            case FileBothDirectoryInformation:
                Status = GetFileBothDirectoryInformation(FileCB,
                                                         IrpSp->Flags,
                                                         IrpSp->Parameters.QueryDirectory.FileName,
                                                         (PFILE_BOTH_DIR_INFORMATION)SystemBuffer,
                                                         &BufferLength);
                break;
            case FileDirectoryInformation:
                DPRINT1("FileDirectoryInformation request!\n");
                break;
            case FileFullDirectoryInformation:
                DPRINT1("FileFullDirectoryInformation request!\n");
                break;
            case FileIdBothDirectoryInformation:
                DPRINT1("FileIdBothDirectoryInformation request!\n");
                break;
            case FileIdFullDirectoryInformation:
                DPRINT1("FileIdFullDirectoryInformation request!\n");
                break;
            case FileNamesInformation:
                DPRINT1("FileNamesInformation request!\n");
                break;
            case FileObjectIdInformation:
                DPRINT1("FileObjectIdInformation request!\n");
                break;
            case FileReparsePointInformation:
                DPRINT1("FileReparsePointInformation request!\n");
                break;
            default:
                DPRINT1("Unknown directory query request! %lu\n", FileInformationRequest);
                break;
        }
    }

    else
    {
        if (IrpSp->MinorFunction == IRP_MN_NOTIFY_CHANGE_DIRECTORY)
        {
            DPRINT1("IRP_MN_NOTIFY_CHANGE_DIRECTORY\n");
            Status = STATUS_SUCCESS;
        }

        else
        {
            Status = STATUS_INVALID_DEVICE_REQUEST;
        }
    }

Done:
    // Set to number of bytes written
    if (NT_SUCCESS(Status))
        Information = IrpSp->Parameters.QueryDirectory.Length - BufferLength;
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
