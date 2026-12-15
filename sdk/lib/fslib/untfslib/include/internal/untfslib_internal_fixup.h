enum FixupAction
{
    Apply,
    Commit
};

#ifdef __cplusplus
class IFixupProtected
{
protected:
    static NTSTATUS FixupWorker(
        _In_ const ULONG RecordSize,
        _Inout_updates_bytes_(RecordSize) PNtfsRecordHeader Record,
        _In_ FixupAction Action,
        _In_reads_bytes_opt_(4) const char TypeId[4])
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

        if (TypeId)
        {
            BOOLEAN Result = RtlEqualMemory(Record->TypeID, TypeId, sizeof(Record->TypeID));
            if (!Result)
                return STATUS_FILE_CORRUPT_ERROR;
        }

        const ULONG UsaOffset = Record->UpdateSequenceOffset;
        const ULONG UsaCount = Record->SizeOfUpdateSequence;

        /* Check for corruption based on incompatible Usa data. */
        if (UsaCount == 0 ||
            UsaCount != ((RecordSize / SequenceNumberStride) + 1) ||
            UsaCount > ((RecordSize - UsaOffset) / sizeof(USHORT)) ||
            UsaOffset % sizeof(USHORT) != 0 ||
            UsaOffset > (RecordSize - sizeof(USHORT)))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        const PUSHORT UpdateSequenceArray = (PUSHORT)((PUCHAR)Record + UsaOffset);
        const USHORT UpdateSequenceNumber = UpdateSequenceArray[0];

// Hack: we aren't read for this yet. Requires LFS.
#if 0
        if (Action == Commit)
            IncrementUpdateSequenceNumber(Record);
#endif

        /* The end of a sector in a file record should always be the
         * Update Sequence Number (USN).
         */
        for (ULONG i = 1; i < UsaCount; i++)
        {
            PUSHORT SequenceNumber = (PUSHORT)((PUCHAR)Record + (i * SequenceNumberStride) - sizeof(USHORT));
            switch (Action)
            {
            case Apply:
                if (*SequenceNumber != UpdateSequenceNumber)
                    return STATUS_FILE_CORRUPT_ERROR;
                *SequenceNumber = UpdateSequenceArray[i];
                break;
            case Commit:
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
