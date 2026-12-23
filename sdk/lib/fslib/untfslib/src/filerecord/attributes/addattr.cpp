/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

NTSTATUS
FileRecord::SetAttributeDataSize(
    _Inout_ PATTRIBUTE_RECORD_HEADER TargetAttribute,
    _In_ LONGLONG NewDataSize)
{
    /* TODO: Determine if the attribute needs to be made non-resident.
     *
     * Note: MS NTFS doesn't bother shrinking back down to resident once an
     * attribute is made non-resident. I want to try it though.
     */
    if (NewDataSize < 0)
        return STATUS_INVALID_PARAMETER;
    if (TargetAttribute->FormCode || NewDataSize > MAXULONG)
        return STATUS_NOT_IMPLEMENTED;

    const ULONG DataOffset = TargetAttribute->Form.Resident.ValueOffset;
    const ULONG OldAttributeSize = TargetAttribute->RecordLength;
    const ULONG OldDataSize = TargetAttribute->Form.Resident.ValueLength;
    const LONGLONG NewAttributeSize = ROUND_UP(DataOffset + NewDataSize, 8);
    const ULONG RemainingAttributeSize = Header->ActualSize - OldAttributeSize;
    const ULONG AvailableSize = Header->AllocatedSize - RemainingAttributeSize;
    if (NewDataSize == OldDataSize)
        return STATUS_SUCCESS;
    if (NewAttributeSize > AvailableSize)
        return STATUS_NOT_IMPLEMENTED;
        // TODO: Promote to nonresident or move to $ATTRIBUTE_LIST.

    PUCHAR AttributeStart = reinterpret_cast<PUCHAR>(TargetAttribute);
    if (NewAttributeSize != OldAttributeSize)
    {
        // Move the memory from after the old attribute to after the new attribute.
        PUCHAR OldAttributeEnd = AttributeStart + OldAttributeSize;
        RtlMoveMemory(AttributeStart + NewAttributeSize,
                      OldAttributeEnd,
                      Data + Header->ActualSize - OldAttributeEnd);
    }

    /* Zero out new bytes on an attribute grow. Windows doesn't zero out old
     * bytes on an attribute shrink, and neither do we.
     */
    if (NewDataSize > OldDataSize)
        RtlZeroMemory(AttributeStart + DataOffset + OldDataSize,
                      static_cast<SIZE_T>(NewDataSize - OldDataSize));

    TargetAttribute->RecordLength = NewAttributeSize;
    TargetAttribute->Form.Resident.ValueLength = static_cast<ULONG>(NewDataSize);
    Header->ActualSize = TargetAttribute->RecordLength + RemainingAttributeSize;
    return STATUS_SUCCESS;
}
