// Formats an FmtStr with its codes for the mission log.
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp.

#include "FmtStrText.h"

#include "Common/Fonts/IDsStrings.h"
#include "Common/MiscUtil.h"

#include "DACOM/DACOM.h"
#include "Decomp/MsvcrtCompat.h"
#include "Resources/StringIDs.h"

#include <wchar.h>

// Retail: 0x004ba830
const FmtStr::Val* FmtStrFindValue(const FmtStr* fmt, unsigned char index, unsigned short tag)
{
    for (const FmtStr::Val* node = fmt->GetHead(); node != nullptr; node = node->Next)
    {
        if (node->TypeTag == tag && node->Flags == index)
            return node;
    }
    return nullptr;
}

namespace
{
    inline unsigned int PositiveOverride(int override)
    {
        return override > 0 ? (unsigned int)override : 0;
    }

    // The digits of an index after an escape code.
    constexpr int MAX_ESCAPE_DIGITS = 0x40;
    // A zone below this limit is a sector of the map grid: the row in the low three bits, the
    // column in the next three.
    constexpr unsigned int SECTOR_ZONE_LIMIT = 0x40;
    constexpr unsigned int SECTOR_INDEX_MASK = 7;
    constexpr unsigned int SECTOR_COLUMN_SHIFT = 3;

    // src moves behind the digits.
    unsigned char ReadEscapeIndex(const wchar_t*& src)
    {
        wchar_t digits[MAX_ESCAPE_DIGITS + 1];
        int digitCount = 0;
        while (*src >= L'0' && *src <= L'9' && digitCount < MAX_ESCAPE_DIGITS)
        {
            digits[digitCount] = *src;
            ++src;
            ++digitCount;
        }
        digits[digitCount] = L'\0';
        return (unsigned char)MsvcrtWtoi(digits);
    }

    // The digit of "v<digit>", which src then skips; -1 without one.
    int ReadEscapeOverride(const wchar_t*& src)
    {
        if (*src != L'v')
            return -1;
        const signed char next = (signed char)(src[1] & 0xff);
        if (next < '0' || next > '9')
            return -1;
        src += 2;
        return next - '0';
    }

    // A sector is a prefix with row and column, another zone its own name. An override of 0 or more
    // selects another form of the name.
    void AppendZoneName(wchar_t** cursor, const wchar_t* end, unsigned int zone, int override)
    {
        if (zone >= SECTOR_ZONE_LIMIT)
        {
            AppendIDsStringOrWarn(cursor, end, override < 0 ? zone : zone + override * 200 + 0x11349);
            return;
        }

        const unsigned int digitIDs = (zone & SECTOR_INDEX_MASK) + IDS_ZERO;
        const unsigned int letterIDs =
            ((zone >> SECTOR_COLUMN_SHIFT) & SECTOR_INDEX_MASK) + IDS_SECTOR_COLUMN_A;
        AppendIDsStringOrWarn(cursor, end,
                              override < 0 ? IDS_SECTOR_PREFIX : (unsigned)(override * 200 + 0x50fa0));
        AppendIDsStringOrWarn(cursor, end, IDS_BLANK);
        AppendIDsStringOrWarn(cursor, end, g_SectorLetterFirst ? letterIDs : digitIDs);
        AppendIDsStringOrWarn(cursor, end, g_SectorLetterFirst ? digitIDs : letterIDs);
    }
} // namespace

// Retail: 0x004ba860
int FormatFmtStrMadLib(const FmtStr* fmt, wchar_t* dest, int destChars, bool includeMission)
{
    // The string is a template; its escape codes are replaced by the values of fmt.
    const wchar_t* const end = dest + destChars;
    *dest = L'\0';
    if (fmt->GetMadLibID() == 0)
        return 0;

    wchar_t templateText[0x1000];
    GetIDsStringWWithRawFallback(fmt->GetMadLibID(), templateText,
                                 (int)(sizeof(templateText) / sizeof(templateText[0])));

    wchar_t* cursor = dest;
    const wchar_t* src = templateText;
    bool escape = false;
    wchar_t ch = *src;
    while (ch != L'\0')
    {
        ++src;
        if (ch == L'%')
        {
            escape = true;
            ch = *src;
            continue;
        }
        if (!escape)
        {
            if (cursor + 1 < end)
            {
                *cursor = ch;
                ++cursor;
                *cursor = L'\0';
            }
            ch = *src;
            continue;
        }

        const unsigned char index = ReadEscapeIndex(src);
        const int override = ReadEscapeOverride(src);

        const FmtStr::Val* found = nullptr;
        switch (ch)
        {
        case L'!':
            found = FmtStrFindValue(fmt, index, FmtStr::TAG_FMT_STR);
            if (found != nullptr)
            {
                cursor += FormatFmtStrMadLib(found->Subtree, cursor,
                                             (int)(end - cursor), includeMission);
            }
            break;

        case L'M':
            if (!includeMission)
                break;
            // fall through
        case L'B':
        case L'G':
        case L'R':
        case L'S':
        case L's':
            // 2 stands for no text.
            found = FmtStrFindValue(fmt, index, (unsigned short)ch);
            if (found != nullptr && found->Value != 2)
                AppendIDsStringOrWarn(&cursor, end, found->Value);
            break;

        case L'F':
            found = FmtStrFindValue(fmt, index, FmtStr::TAG_REP_GROUP);
            if (found != nullptr)
            {
                if (override < 0)
                    AppendIDsStringOrWarn(&cursor, end, found->Value);
                else
                    AppendIDsStringOrWarn(&cursor, end,
                                          found->Value + override * 100 + 0x202fa);
            }
            break;

        case L'd':
            found = FmtStrFindValue(fmt, index, FmtStr::TAG_INT);
            if (found != nullptr)
            {
                wchar_t number[GROUPED_NUMBER_SIZE];
                FormatGroupedNumber(number, (int)found->Value, 0x1f);
                const size_t length = wcslen(number);
                if (cursor + length < end)
                {
                    wcscat(cursor, number);
                    cursor += length;
                }
            }
            break;

        case L'Z':
            found = FmtStrFindValue(fmt, index, FmtStr::TAG_ZONE_ID);
            if (found != nullptr)
                AppendZoneName(&cursor, end, found->Value, override);
            break;

        case L'I':
            found = FmtStrFindValue(fmt, index, FmtStr::TAG_INSTALLATION);
            if (found != nullptr)
            {
                AppendIDsStringOrWarn(&cursor, end,
                                      found->Value + PositiveOverride(override) * 100 +
                                          0x507d0);
            }
            break;

        case L'L':
            found = FmtStrFindValue(fmt, index, FmtStr::TAG_LOOT);
            if (found != nullptr)
            {
                AppendIDsStringOrWarn(&cursor, end,
                                      found->Value + PositiveOverride(override) * 100 +
                                          0x50bb8);
            }
            break;

        default:
            break;
        }

        escape = false;
        ch = *src;
    }
    if (cursor == end)
    {
        --cursor;
        *cursor = L'\0';
    }
    return (int)(cursor - dest);
}

// When the buffer is full, the cursor stays at end so that the caller notices it.
// Retail: 0x004bb140
void AppendIDsStringOrWarn(wchar_t** outCursor, const wchar_t* end, unsigned int ids)
{
    wchar_t* cursor = *outCursor;
    unsigned int remainingChars = (unsigned int)(end - cursor);
    unsigned int copied = GetIDsStringWWithRawFallback(ids, cursor, (int)remainingChars);
    if (copied == 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to load ids: %u",
              __FILE__, __LINE__, ids);
    }
    cursor += copied;
    if (cursor == end)
    {
        cursor -= 1;
        *cursor = L'\0';
        cursor += 1;
    }
    *outCursor = cursor;
}
