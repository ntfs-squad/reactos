#ifdef __cplusplus
class IUsaProtected
{
protected:
    static NTSTATUS VerifyAndRevertUsaBlock(
        _In_ const ULONG RecordSize,
        _Inout_updates_bytes_(RecordSize) PMULTI_SECTOR_HEADER Record,
        _In_reads_bytes_opt_(4) const char Signature[4])
    {
        return UsaWorker(RecordSize, Record, VerifyAndRevert, Signature);
    }

    static NTSTATUS TransformUsaBlock(
        _In_ const ULONG RecordSize,
        _Inout_updates_bytes_(RecordSize) PMULTI_SECTOR_HEADER Record,
        _In_reads_bytes_opt_(4) const char Signature[4])
    {
        return UsaWorker(RecordSize, Record, Transform, Signature);
    }

private:
    enum UsaAction
    {
        VerifyAndRevert,
        Transform
    };

    static NTSTATUS UsaWorker(
        _In_ const ULONG RecordSize,
        _Inout_updates_bytes_(RecordSize) PMULTI_SECTOR_HEADER Record,
        _In_ UsaAction Action,
        _In_reads_bytes_opt_(4) const char Signature[4])
    {
        /* Note: NTFS supports sector sizes of 512 and 4096.
         * However, NTFS places a USN on byte 512 regardless of sector size.
         * To represent this value, we use SequenceNumberStride.
         *
         * See: https://learn.microsoft.com/en-us/windows/win32/devnotes/multi-sector-header
         */
#define SequenceNumberStride  512
        ASSERT(RecordSize);
        ASSERT(Record);

        if (Signature)
        {
            BOOLEAN Result = RtlEqualMemory(Record->Signature, Signature, sizeof(Record->Signature));
            if (!Result)
                return STATUS_FILE_CORRUPT_ERROR;
        }

        const ULONG UsaOffset = Record->UpdateSequenceArrayOffset;
        const ULONG UsaCount = Record->UpdateSequenceArraySize;

        /* Check for corruption based on incompatible Usa data. */
        if (UsaCount == 0 ||
            UsaCount != ((RecordSize / SequenceNumberStride) + 1) ||
            UsaCount > ((RecordSize - UsaOffset) / sizeof(USHORT)) ||
            UsaOffset % sizeof(USHORT) != 0 ||
            UsaOffset > (RecordSize - sizeof(USHORT)))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        PUCHAR RecordBytes = reinterpret_cast<PUCHAR>(Record);
        const PUSHORT UpdateSequenceArray = reinterpret_cast<PUSHORT>(RecordBytes + UsaOffset);
        const USHORT UpdateSequenceNumber = UpdateSequenceArray[0];

// Hack: we aren't read for this yet. Requires LFS.
#if 0
        if (Action == Transform)
            IncrementUpdateSequenceNumber(Record);
#endif

        /* The end of a sector in a file record should always be the
         * Update Sequence Number (USN).
         */
        for (ULONG i = 1; i < UsaCount; i++)
        {
            PUSHORT SequenceNumber = reinterpret_cast<PUSHORT>(RecordBytes + (i * SequenceNumberStride) - sizeof(USHORT));
            switch (Action)
            {
            case VerifyAndRevert:
                if (*SequenceNumber != UpdateSequenceNumber)
                    return STATUS_FILE_CORRUPT_ERROR;
                *SequenceNumber = UpdateSequenceArray[i];
                break;
            case Transform:
                UpdateSequenceArray[i] = *SequenceNumber;
                *SequenceNumber = UpdateSequenceNumber;
                break;
            }
        }
        return STATUS_SUCCESS;
#undef SequenceNumberStride
    }
};
#endif // __cplusplus
