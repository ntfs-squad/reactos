/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new ea
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

_Function_class_(IRP_MJ_QUERY_EA)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
NTSTATUS
NTAPI
NtfsFsdQueryEa(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
    /* Overview:
     * Reads extended attributes of files.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-query-ea
     */
    PAGED_CODE();

    // TODO: Implement for real.
    DPRINT1("NtfsFsdQueryEa() called\n");
    return STATUS_EAS_NOT_SUPPORTED;
}

_Function_class_(IRP_MJ_SET_EA)
_Function_class_(DRIVER_DISPATCH)
CODE_SEG("PAGE")
NTSTATUS
NTAPI
NtfsFsdSetEa(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
    /* Overview:
     * Sets extended attributes of files.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-set-ea
     */
    PAGED_CODE();

    // TODO: Implement for real.
    DPRINT1("NtfsFsdSetEa() called\n");
    return STATUS_EAS_NOT_SUPPORTED;
}
