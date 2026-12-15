/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

#define InvalidMftZoneReservation(Num) (Num < 0 || Num > 100)
#define InvalidMftZoneReservationHDD(Num) (Num < 0 || Num > 4)
#define InvalidDisableLastAccessUpdate(Num) (Num < 0 || Num > 3)
#define ROUND_UP(N, S) ((((N) + (S) - 1) / (S)) * (S))
#define KEYVAL_BUFFER_SIZE ROUND_UP(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG), 0x10)
#define SetBooleanRegistryValue(_RegistryKey, _Name, _Data) \
    (SetDwordRegistryValue(_RegistryKey, _Name, _Data ? 1 : 0))
#define CloseRegistryKey(Key) ZwClose(Key)

BOOLEAN gAllowExtChar8dot3        = FALSE;
BOOLEAN gBugCheckOnCorrupt        = FALSE;
BOOLEAN gDisable8dot3NameCreation = FALSE;
INT gDisableLastAccessUpdate      = 2;
BOOLEAN gDisableLfsUpgrade        = FALSE;
BOOLEAN gDisableLfsDowngrade      = FALSE;
INT gMftZoneReservation           = 1;
BOOLEAN gUseLegacyMftZoneScaling  = FALSE;
BOOLEAN gShowHiddenMetadataFiles  = FALSE;
BOOLEAN gShowVersionInfo          = FALSE;

static
CODE_SEG("INIT")
_Ret_maybenull_
HANDLE
OpenRegistryKey(VOID)
{
    NTSTATUS Status;
    HANDLE hRegistryKey;
    UNICODE_STRING RegistryPath;
    OBJECT_ATTRIBUTES Attributes;
    INIT_CODE();

    // Set up registry path
    RtlInitUnicodeString(&RegistryPath,
                         L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\FileSystem");

    InitializeObjectAttributes(&Attributes,
                               &RegistryPath,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ZwOpenKey(&hRegistryKey, KEY_READ, &Attributes);
    if (!NT_SUCCESS(Status))
        return NULL;

    // Caller must close this registry key.
    return hRegistryKey;
}

static
CODE_SEG("INIT")
VOID
QueryDwordRegistryValue(
    _In_ HANDLE RegistryKey,
    _In_z_ PWCHAR Name,
    _Inout_ INT* Value)
{
    NTSTATUS Status;
    UNICODE_STRING ValueName;
    UCHAR Buffer[KEYVAL_BUFFER_SIZE];
    PKEY_VALUE_PARTIAL_INFORMATION Information = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    ULONG DataLength;
    INIT_CODE();

    if (!RegistryKey)
        return;

    // Set up registry value
    RtlInitUnicodeString(&ValueName, Name);

    Status = ZwQueryValueKey(RegistryKey,
                             &ValueName,
                             KeyValuePartialInformation,
                             Information,
                             KEYVAL_BUFFER_SIZE,
                             &DataLength);

    if (!NT_SUCCESS(Status))
        return;

    if (Information->Type != REG_DWORD || Information->DataLength != sizeof(*Value))
        return;

    *Value = *(INT*)Information->Data;
}

static
CODE_SEG("INIT")
VOID
QueryBooleanRegistryValue(
    _In_ HANDLE RegistryKey,
    _In_ PWCHAR Name,
    _Inout_ PBOOLEAN Value)
{
    INT DwordValue = *Value;
    INIT_CODE();

    QueryDwordRegistryValue(RegistryKey, Name, &DwordValue);
    *Value = (DwordValue != 0);
}

static
CODE_SEG("INIT")
NTSTATUS
SetDwordRegistryValue(
    _In_ HANDLE RegistryKey,
    _In_z_ PWCHAR Name,
    _In_ INT Data)
{
    INIT_CODE();

    if (!RegistryKey)
        return STATUS_INVALID_PARAMETER;

    // Set up registry value
    UNICODE_STRING ValueName;
    RtlInitUnicodeString(&ValueName, Name);

    return ZwSetValueKey(RegistryKey,
                         &ValueName,
                         0,
                         REG_DWORD,
                         &Data,
                         sizeof(INT));
}

CODE_SEG("INIT")
VOID
GetGlobalSettingsFromRegistry(VOID)
{
    INIT_CODE();

    HANDLE RegistryKey = OpenRegistryKey();
    if (!RegistryKey)
        return;

    /* *** Inherited Options *** */

    /* Allows extended characters, including diacritics, for 8.3 compliant
     * file names. Default is OFF (0).
     */
    QueryBooleanRegistryValue(RegistryKey,
                              L"NtfsAllowExtendedCharacter8dot3Rename",
                              &gAllowExtChar8dot3);

    /* Initiates a Bug Check when file corruption is detected, instead of
     * trying to repair it. Default is OFF (0).
     */
    QueryBooleanRegistryValue(RegistryKey,
                              L"NtfsBugCheckOnCorrupt",
                              &gBugCheckOnCorrupt);

    /* Disables generating an 8.3 compliant name when a file has a
     * non-compliant name. This feature has a significant performance impact,
     * but allows older Windows programs to access these files.
     * Default is OFF (0).
     */
    QueryBooleanRegistryValue(RegistryKey,
                              L"NtfsDisable8dot3NameCreation",
                              &gDisable8dot3NameCreation);

    /* Enables or disables the last access time on all files and all volumes.
     * Options:
     *     0 - User Managed, Enabled
     *     1 - User Managed, Disabled
     *     2 - System Managed, Enabled (default)
     *     3 - System Managed, Disabled
     */
    QueryDwordRegistryValue(RegistryKey,
                            L"NtfsDisableLastAccessUpdate",
                            &gDisableLastAccessUpdate);

    if (InvalidDisableLastAccessUpdate(gDisableLastAccessUpdate))
    {
        // We don't care if this fails or not, just give it a try.
        SetDwordRegistryValue(RegistryKey, L"NtfsDisableLastAccessUpdate", 2);
        gDisableLastAccessUpdate = 2;
    }

    /* Disables LFS downgrade when a volume is cleanly unmounted. The LFS
     * downgrade is required for interoperability with older versions of
     * Windows. Default is OFF (0).
     *
     * Note: This option currently has no effect.
     */
    QueryBooleanRegistryValue(RegistryKey,
                              L"NtfsDisableLfsDowngrade",
                              &gDisableLfsDowngrade);

    /* Disables LFS upgrade when a volume is mounted. The LFS upgrade can cause
     * compatibility issues with older versions of Windows when the volume is
     * not cleanly shut down or dismounted. Default is OFF (0).
     *
     * Note: This option currently has no effect.
     */
    QueryBooleanRegistryValue(RegistryKey,
                              L"NtfsDisableLfsUpgrade",
                              &gDisableLfsUpgrade);

    /* Changes the amount of space reserved for the Master File Table (MFT)
     * by default.
     *
     * Options:
     *     For Windows 7 and earlier:
     *
     *     0 - 12.5% of the disk (same as 1)
     *     1 - 12.5% of the disk (default)
     *     2 - 25.0% of the disk
     *     3 - 37.5% of the disk
     *     4 - 50.0% of the disk
     *
     *     For Windows 8+:
     *     if (PartitionSize >= 2GB)
     *         MftZoneSize = 200MB * gMftZoneReservation;
     *     else
     *         MftZoneSize = min(MftZoneReservation * PartitionSize / 8, 2 * PartitionSize / 3);
     *
     */
    QueryDwordRegistryValue(RegistryKey,
                            L"NtfsMftZoneReservation",
                            &gMftZoneReservation);

    if (InvalidMftZoneReservation(gMftZoneReservation))
    {
        // We don't care if this fails or not, just give it a try.
        SetDwordRegistryValue(RegistryKey, L"NtfsMftZoneReservation", 1);
        gMftZoneReservation = 1;
    }

    /* *** ReactOS Extended Options *** */

    /* Use Windows 7 and older Mft Zone scaling */
    QueryBooleanRegistryValue(RegistryKey,
                              L"NtfsUseLegacyMftZoneScaling",
                              &gUseLegacyMftZoneScaling);

    /* Shows the super hidden NTFS metadata files, including $MFT and $LogFile.
     * Default is OFF (0).
     */
    QueryBooleanRegistryValue(RegistryKey,
                              L"NtfsShowHiddenMetadataFiles",
                              &gShowHiddenMetadataFiles);

    /* Shows the NTFS version information, including the LFS Client version,
     * in the properties window for each NTFS volume. Default is OFF (0).
     */
    QueryBooleanRegistryValue(RegistryKey,
                              L"NtfsShowVersionInfo",
                              &gShowVersionInfo);

    CloseRegistryKey(RegistryKey);
}
