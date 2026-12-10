

#define WIN32_NO_STATUS
#include <windows.h>
#include <ndk/umtypes.h>
#include <stdio.h>
#include <wchar.h>
#include <ntfs_um.h>
#include <untfslib.h>

typedef struct _NTFS_INFORMATION
{
    ULONGLONG VolumeSize;
    ULONGLONG TotalClusters;
    ULONGLONG FreeClusters;
    ULONGLONG MftSize;
    ULONGLONG MftStartCluster;
    ULONGLONG MftZoneStartCluster;
    ULONGLONG MftZoneEndCluster;
    ULONGLONG MftMirrorStartCluster;
    ULONGLONG _MftSize;
    ULONGLONG _MftMirrSize;
    ULONGLONG _LogFileSize;
    ULONGLONG _VolumeSize;
    ULONGLONG _AttrDefSize;
    ULONGLONG _DotSize;
    ULONGLONG _BitmapSize;
    ULONGLONG _BootSize;
    ULONGLONG _BadClusSize;
    ULONGLONG _UpCaseSize;
    ULONG SectorsPerCluster;
    ULONG BytesPerSector;
    ULONG BytesPerCluster;
    LONG  ClustersPerMftRecord;
} NTFS_INFORMATION, *PNTFS_INFORMATION;

void PrintBanner()
{
    printf("\nNtfsInfo v1.0 - NTFS Information Dump\n");
    printf("Copyright (C) 2026 Carl Bialorucki\n");
    printf("ReactOS - reactos.org\n\n");
}

void PrintUsage()
{
    printf("Usage: ntfsinfo [-nobanner] <volume>\n");
    printf("-nobanner    Do not display the startup banner and copyright message.\n\n");
    printf("Volume formats:\n");
    printf("    %-32sDrive letter\n", "C:");
    printf("    %-32sNT native path\n", "\\Device\\Harddisk0\\Partition1");
}

void PrintTableHeader(const char* header)
{
    unsigned int width = strlen(header);

    printf("\n%s\n", header);
    for (unsigned int i = 0; i < width; i++)
        putchar('-');
    putchar('\n');
}

void PrintRow(const char* label, const char* value)
{
    printf("%-23s: %s\n", label, value);
}

char* FormatSize(ULONGLONG size)
{
    static char buffer[50];
    if (size < 1024)
        sprintf(buffer, "%I64u B", size);
    else if (size < 1024 * 1024)
        sprintf(buffer, "%I64u KB", size / 1024);
    else if (size < 1024ull * 1024 * 1024)
        sprintf(buffer, "%I64u MB", size / (1024 * 1024));
    else if (size < 1024ull * 1024 * 1024 * 1024)
        sprintf(buffer, "%I64u GB", size / (1024 * 1024 * 1024));
    else
        sprintf(buffer, "%I64u TB", size / (1024ull * 1024 * 1024 * 1024));
    return buffer;
}

char* FormatSizeWithPercentVolume(ULONGLONG size, ULONGLONG total)
{
    static char buffer[100];
    sprintf(buffer, "%s (%.2f%% of volume)", FormatSize(size), ((double)size / total) * 100.0);
    return buffer;
}

char* FormatNumberEx(ULONGLONG Number, const char* Format)
{
    static char buffer[50];
    sprintf(buffer, Format, Number);
    return buffer;
}

char* FormatNumber(ULONGLONG Number)
{
    return FormatNumberEx(Number, "%I64u");
}

char* FormatRange(ULONGLONG Number1, ULONGLONG Number2)
{
    static char buffer[50];
    sprintf(buffer, "%I64u - %I64u", Number1, Number2);
    return buffer;
}

void PrintNtfsInformation(PNTFS_INFORMATION NtfsInformation)
{
    PrintTableHeader("Volume size");
    PrintRow("Volume size", FormatSize(NtfsInformation->VolumeSize));
    PrintRow("Total sectors", FormatNumber(NtfsInformation->SectorsPerCluster * NtfsInformation->TotalClusters));
    PrintRow("Total clusters", FormatNumber(NtfsInformation->TotalClusters));
    PrintRow("Free clusters", FormatNumber(NtfsInformation->FreeClusters));
    PrintRow("Free space", FormatSizeWithPercentVolume(NtfsInformation->FreeClusters
                                                       * NtfsInformation->BytesPerCluster,
                                                       NtfsInformation->VolumeSize));

    PrintTableHeader("Allocation size");
    PrintRow("Bytes per sector", FormatNumber(NtfsInformation->BytesPerSector));
    PrintRow("Bytes per cluster", FormatNumber(NtfsInformation->BytesPerCluster));
    ULONG FileRecordSize = NtfsInformation->ClustersPerMftRecord < 0 ?
                           1 << (-(NtfsInformation->ClustersPerMftRecord))
                           : NtfsInformation->ClustersPerMftRecord * (NtfsInformation->SectorsPerCluster * NtfsInformation->BytesPerSector);
    PrintRow("Bytes per MFT record", FormatNumber(FileRecordSize));
    PrintRow("Clusters per MFT record", FormatNumberEx(NtfsInformation->ClustersPerMftRecord, "%ld"));

    PrintTableHeader("MFT information");
    PrintRow("MFT size", FormatSizeWithPercentVolume(NtfsInformation->MftSize, NtfsInformation->VolumeSize));
    PrintRow("MFT start cluster", FormatNumber(NtfsInformation->MftStartCluster));
    PrintRow("MFT zone clusters", FormatRange(NtfsInformation->MftZoneStartCluster,
                                              NtfsInformation->MftZoneEndCluster));
    PrintRow("MFT zone size", FormatSizeWithPercentVolume((NtfsInformation->MftZoneEndCluster - NtfsInformation->MftZoneStartCluster) * (NtfsInformation->BytesPerCluster),
                                                          NtfsInformation->VolumeSize));
    PrintRow("MFT mirror start", FormatNumber(NtfsInformation->MftMirrorStartCluster));

    PrintTableHeader("Metadata files");
    PrintRow("$MFT", FormatSize(NtfsInformation->_MftSize));
    PrintRow("$MFTMirr", FormatSize(NtfsInformation->_MftMirrSize));
    PrintRow("$LogFile", FormatSize(NtfsInformation->_LogFileSize));
    PrintRow("$Volume", FormatSize(NtfsInformation->_VolumeSize));
    PrintRow("$AttrDef", FormatSize(NtfsInformation->_AttrDefSize));
    PrintRow(".", FormatSize(NtfsInformation->_DotSize));
    PrintRow("$Bitmap", FormatSize(NtfsInformation->_BitmapSize));
    PrintRow("$Boot", FormatSize(NtfsInformation->_BootSize));
    PrintRow("$BadClus", FormatSize(NtfsInformation->_BadClusSize));
    PrintRow("$UpCase", FormatSize(NtfsInformation->_UpCaseSize));
}

void PrintLastError(const char* Prefix)
{
    DWORD Error = GetLastError();
    LPSTR MessageBuffer = NULL;
    FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM,
                   NULL,
                   Error,
                   MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                   (LPSTR)&MessageBuffer,
                   0,
                   NULL);
    printf("%s: %s\n", Prefix, MessageBuffer);
    LocalFree(MessageBuffer);
}

HANDLE OpenFromDriveLetter(const WCHAR *DriveLetter)
{
    WCHAR path[32];

    swprintf(path, ARRAYSIZE(path), L"\\\\.\\%wC:", DriveLetter[0]);
    return CreateFileW(path,
                       GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL,
                       OPEN_EXISTING,
                       FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN,
                       NULL);
}

HANDLE OpenFromNtNativePath(const WCHAR *NtPath)
{
    WCHAR path[MAX_PATH];

    swprintf(path, ARRAYSIZE(path), L"\\\\?\\GLOBALROOT%wS", NtPath);
    return CreateFileW(path,
                       GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL,
                       OPEN_EXISTING,
                       FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN,
                       NULL);
}

ULONGLONG NtfsInfoGetFileSize(PNtfsVolume Volume, ULONG Frn)
{
    NTSTATUS Status;
    PNtfsFileRecord FileRecord;
    PFileNameEx FileNameAttrib;
    ULONGLONG FileSize;

    Status = NtfsVolumeGetFileRecord(Volume, Frn, &FileRecord);
    if (!NT_SUCCESS(Status))
        return 0;

    Status = NtfsFileRecordGetResidentAttributeData(FileRecord,
                                                    TypeFileName,
                                                    NULL,
                                                    (PUCHAR*)(&FileNameAttrib));
    if (!NT_SUCCESS(Status))
    {
        NtfsFileRecordDestroy(FileRecord);
        return 0;
    }

    FileSize = FileNameAttrib->AllocatedSize;
    NtfsFileRecordDestroy(FileRecord);
    return FileSize;
}

void GetNtfsConfiguration(PNtfsConfiguration NtfsConfig)
{
    LSTATUS Status;
    DWORD MftZoneReservationValue, UseLegacyMftZoneScaling, RegSize;

    NtfsConfig->IsReadOnly = TRUE;
    NtfsConfig->ShowHiddenMetadataFiles = FALSE;

    Status = RegGetValueA(HKEY_LOCAL_MACHINE,
                          "SYSTEM\\CurrentControlSet\\Control\\FileSystem",
                          "NtfsMftZoneReservation",
                          RRF_RT_REG_DWORD,
                          NULL,
                          &MftZoneReservationValue,
                          &RegSize);
    if (Status == ERROR_SUCCESS)
        NtfsConfig->MftZoneReservation = MftZoneReservationValue;
    else
        NtfsConfig->MftZoneReservation = 1;

    Status = RegGetValueA(HKEY_LOCAL_MACHINE,
                          "SYSTEM\\CurrentControlSet\\Control\\FileSystem",
                          "NtfsUseLegacyMftZoneScaling",
                          RRF_RT_REG_DWORD,
                          NULL,
                          &UseLegacyMftZoneScaling,
                          &RegSize);
    if (Status == ERROR_SUCCESS)
        NtfsConfig->UseLegacyMftZoneScaling = !!(UseLegacyMftZoneScaling);
    else
        NtfsConfig->UseLegacyMftZoneScaling = FALSE;
}

int wmain(int argc, wchar_t* argv[])
{
    NTSTATUS Status;
    NTFS_INFORMATION NtfsInformation;
    HANDLE VolumeHandle;
    NtfsDevice Device;
    PNtfsVolume VolumeObject;
    NtfsMasterFileTableInfo MftInfo;
    BootSector PartitionBootSector;
    NtfsConfiguration NtfsConfiguration;
    const BOOLEAN NoBanner = (argc > 1) && (_wcsicmp(argv[1], L"-nobanner") == 0);

    if (!NoBanner)
        PrintBanner();

    // If no partition was specified, print usage and exit
    if (argc < (NoBanner ? 3 : 2))
    {
        PrintUsage();
        return 1;
    }

    if (iswalpha(argv[NoBanner ? 2 : 1][0]))
        VolumeHandle = OpenFromDriveLetter(argv[NoBanner ? 2 : 1]);
    else
        VolumeHandle = OpenFromNtNativePath(argv[NoBanner ? 2 : 1]);

    if (VolumeHandle == INVALID_HANDLE_VALUE)
    {
        PrintLastError("Error opening volume");
        return 1;
    }

    // We now have a file handle to the volume. Let's get the NTFS information.
    Status = NtfsDiskInitializeUm(VolumeHandle, &Device);
    if (!NT_SUCCESS(Status))
    {
        PrintLastError("Error initializing disk routines");
        return 1;
    }

    // Get NTFS Configuration
    GetNtfsConfiguration(&NtfsConfiguration);

    Status = NtfsProbePartition(&Device,
                                &NtfsConfiguration,
                                &VolumeObject,
                                &PartitionBootSector);
    if (!NT_SUCCESS(Status) && Status != STATUS_LOG_BLOCK_VERSION)
    {
        PrintLastError("Error obtaining NTFS information");
        return 1;
    }

    /* TODO: What we probably want is a couple calls to get this info
     * Maybe:
     *    NTSTATUS NtfsVolumeGetInfo(PNtfsVolume, &InfoStruct);
     *    NTSTATUS NtfsVolumeGetMftInformation(PNtfsVolume, &InfoStruct2);
     *
     */

    Status = NtfsVolumeGetMftInformation(VolumeObject, &MftInfo);
    if (!NT_SUCCESS(Status))
    {
        PrintLastError("Error obtaining MFT information");
        return 1;
    }
    LARGE_INTEGER FreeClustersInt;
    Status = NtfsVolumeGetFreeClusters(VolumeObject, &FreeClustersInt);
    if (!NT_SUCCESS(Status))
    {
        PrintLastError("Error obtaining free cluster count");
        return 1;
    }
    NtfsInformation.FreeClusters = FreeClustersInt.QuadPart;

    NtfsInformation.VolumeSize = PartitionBootSector.SectorsInVolume * Device.BytesPerSector;
    NtfsInformation.SectorsPerCluster = PartitionBootSector.SectorsPerCluster;
    NtfsInformation.TotalClusters = PartitionBootSector.SectorsInVolume / PartitionBootSector.SectorsPerCluster;
    NtfsInformation.BytesPerSector = Device.BytesPerSector;
    NtfsInformation.BytesPerCluster = Device.BytesPerSector * PartitionBootSector.SectorsPerCluster;
    NtfsInformation.ClustersPerMftRecord = PartitionBootSector.ClustersPerFileRecord;
    NtfsInformation.MftSize = NtfsInfoGetFileSize(VolumeObject, _MFT);
    NtfsInformation.MftStartCluster = MftInfo.MFTLCN;
    NtfsInformation.MftZoneStartCluster = MftInfo.MFTLCN;
    NtfsInformation.MftZoneEndCluster = MftInfo.MFTZoneEndLCN;
    NtfsInformation.MftMirrorStartCluster = MftInfo.MFTMirrLCN;
    NtfsInformation._MftSize =     NtfsInfoGetFileSize(VolumeObject, _MFT);
    NtfsInformation._MftMirrSize = NtfsInfoGetFileSize(VolumeObject, _MFTMirr);
    NtfsInformation._LogFileSize = NtfsInfoGetFileSize(VolumeObject, _LogFile);
    NtfsInformation._VolumeSize =  NtfsInfoGetFileSize(VolumeObject, _Volume);
    NtfsInformation._AttrDefSize = NtfsInfoGetFileSize(VolumeObject, _AttrDef);
    NtfsInformation._DotSize =     NtfsInfoGetFileSize(VolumeObject, _Root);
    NtfsInformation._BitmapSize =  NtfsInfoGetFileSize(VolumeObject, _Bitmap);
    NtfsInformation._BootSize =    NtfsInfoGetFileSize(VolumeObject, _Boot);
    NtfsInformation._BadClusSize = NtfsInfoGetFileSize(VolumeObject, _BadClus);
    NtfsInformation._UpCaseSize =  NtfsInfoGetFileSize(VolumeObject, _UpCase);
    PrintNtfsInformation(&NtfsInformation);

    return 0;
}
