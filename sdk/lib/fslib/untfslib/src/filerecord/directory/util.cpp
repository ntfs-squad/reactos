/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "untfslib_internal.h"

BOOLEAN
FileRecord::Directory::IsLegalShortNameCharacterW(_In_ WCHAR Char)
{
    /* Legal characters include:
     * 0-9, A-Z, !, #, $, %, &, ', (, ), -, @, ^, _, `, {, }, ~
     */
    WCHAR AllowedCharacters[17] = L"!#$%&'()-@^_`{}~";

    if ((Char >= L'0' && Char <= L'9') || (Char >= L'A' && Char <= L'Z'))
        return TRUE;

    for (size_t i = 0; i < wcslen(AllowedCharacters); i++)
    {
        if (Char == AllowedCharacters[i])
            return TRUE;
    }

    return FALSE;
}

/* TODO:
 * Determine if this should be replaced with RtlIsNameLegalDOS8Dot3().
 *
 * RtlIsNameLegalDOS8Dot3() does not currently work for this purpose;
 * however our implementation may be incorrect. Write tests and experiment
 * on Windows.
 */
#define MAX_SHORTNAME_LENGTH 12
#define IsLowercaseCharacterW(wchar) ((wchar) >= L'a' && (wchar) <= L'z')
#define IsDotOrDotDotDirW(Buffer, Length) \
    Buffer[0] == L'.' \
    ? Length == sizeof(WCHAR) || (Buffer[1] == L'.' && Length == 2 * sizeof(WCHAR)) \
    : FALSE
BOOLEAN
FileRecord::Directory::IsNameLegalDOS8Dot3(
    _In_reads_(Length) PWSTR Buffer,
    _In_ USHORT Length)
{
    USHORT LengthBeforeDot, LengthAfterDot;
    BOOLEAN ReachedDot;

    // Fail if the length is too long.
    if (Length > MAX_SHORTNAME_LENGTH)
        return FALSE;

    // '.' and '..' are valid and special cases.
    if (IsDotOrDotDotDirW(Buffer, Length))
        return TRUE;

    ReachedDot = FALSE;
    LengthBeforeDot = 0;
    LengthAfterDot = 0;

    for (int i = 0; i < Length; i++)
    {
        // Handle dot character
        if (Buffer[i] == L'.')
        {
            if (ReachedDot)
            {
                return FALSE;
            }
            ReachedDot = TRUE;
            continue;
        }

        // Fail if this is an illegal character
        if (!(IsLegalShortNameCharacterW(Buffer[i]) ||
              IsLowercaseCharacterW(Buffer[i])))
        {
            return FALSE;
        }

        // Count this element
        if (!ReachedDot)
        {
            LengthBeforeDot++;
            if (LengthBeforeDot > 8)
            {
                return FALSE;
            }
        }

        else
        {
            LengthAfterDot++;
            if (LengthAfterDot > 3)
            {
                return FALSE;
            }
        }
    }

    // If a file name has an extension, it must at least be 1 character long.
    if (ReachedDot && !LengthAfterDot)
        return FALSE;

    // We passed all tests.
    return TRUE;
}
#undef MAX_SHORTNAME_LENGTH
#undef IsLowercaseCharacterW
#undef IsDotOrDotDotDirW
