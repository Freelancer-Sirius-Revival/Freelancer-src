// Formats an FmtStr with its codes for the mission log.
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp.

#include "FmtStrText.h"

#include "Common/Fonts/IDsStrings.h"
#include "Common/MiscUtil.h"

#include "Decomp/MsvcrtCompat.h"
#include "Decomp/TextBuffer.h"
#include "Resources/StringIDs.h"

#include <wchar.h>

namespace
{
    // Added to the id of a name for the names with an override, whose strings are elsewhere.
    constexpr int ZONE_OVERRIDE_OFFSET = 0x11349;
    constexpr int ZONE_OVERRIDE_STRIDE = 200;
    constexpr int FACTION_OVERRIDE_OFFSET = 0x202fa;
    constexpr int TYPE_OVERRIDE_STRIDE = 100;
    constexpr unsigned int SECTOR_OVERRIDE_IDS = 0x50fa0;
    // The names of installations and loot types.
    constexpr unsigned int INSTALLATION_NAME_IDS = 0x507d0;
    constexpr unsigned int LOOT_NAME_IDS = 0x50bb8;

    constexpr unsigned int NO_TEXT_IDS = 2;

    // The name of an installation or a loot type; type counts from firstIDs.
    void AppendTypeName(wchar_t** cursor, const wchar_t* end, unsigned int firstIDs,
                        unsigned int type, int override)
    {
        const int page = override > 0 ? override : 0;
        MiscUtilAppendIDs(cursor, end, firstIDs + type + page * TYPE_OVERRIDE_STRIDE);
    }

    // The digits of an index after an escape code.
    constexpr int MAX_ESCAPE_DIGITS = 0x40;
    // A zone below this limit is a sector of the map grid (GetSectorNameIDs).
    constexpr unsigned int SECTOR_ZONE_LIMIT = 0x40;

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
            MiscUtilAppendIDs(cursor, end,
                              override < 0 ? zone
                                           : zone + override * ZONE_OVERRIDE_STRIDE +
                                                 ZONE_OVERRIDE_OFFSET);
            return;
        }

        MiscUtilAppendIDs(cursor, end,
                          override < 0 ? IDS_SECTOR_PREFIX
                                       : SECTOR_OVERRIDE_IDS + override * ZONE_OVERRIDE_STRIDE);
        MiscUtilAppendIDs(cursor, end, IDS_BLANK);
        for (const unsigned int ids : GetSectorNameIDs(zone))
            MiscUtilAppendIDs(cursor, end, ids);
    }
} // namespace

// Retail: 0x004ba860
int FormatFmtStrMadLib(const FmtStr* fmt, wchar_t* dest, int destChars, bool includeMission)
{
    // A nested text gets the space that is left, which can be none.
    if (destChars <= 0)
        return 0;

    // The string is a template; its escape codes are replaced by the values of fmt.
    const wchar_t* const end = dest + destChars;
    *dest = L'\0';
    if (fmt->GetMadLibID() == 0)
        return 0;

    wchar_t templateText[0x1000];
    GetIDsStringWWithRawFallback(fmt->GetMadLibID(), templateText,
                                 (int)_countof(templateText));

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
            found = fmt->FindVal(index, FmtStr::TAG_FMT_STR);
            if (found != nullptr)
            {
                cursor += FormatFmtStrMadLib(found->Subtree, cursor,
                                             (int)(end - cursor), includeMission);
            }
            break;

        case L'M':
            if (!includeMission)
                break;
            [[fallthrough]];
        case L'B':
        case L'G':
        case L'R':
        case L'S':
        case L's':
            found = fmt->FindVal(index, (unsigned short)ch);
            if (found != nullptr && found->Value != NO_TEXT_IDS)
                MiscUtilAppendIDs(&cursor, end, found->Value);
            break;

        case L'F':
            found = fmt->FindVal(index, FmtStr::TAG_REP_GROUP);
            if (found != nullptr)
            {
                const unsigned int offset =
                    override < 0 ? 0 : override * TYPE_OVERRIDE_STRIDE + FACTION_OVERRIDE_OFFSET;
                MiscUtilAppendIDs(&cursor, end, found->Value + offset);
            }
            break;

        case L'd':
            found = fmt->FindVal(index, FmtStr::TAG_INT);
            if (found != nullptr)
            {
                wchar_t number[GROUPED_NUMBER_SIZE];
                FormatGroupedNumber(number, (int)found->Value, 0x1f);
                const size_t length = wcslen(number);
                if (cursor + length < end)
                {
                    CopyToBuffer(cursor, (size_t)(end - cursor), number);
                    cursor += length;
                }
            }
            break;

        case L'Z':
            found = fmt->FindVal(index, FmtStr::TAG_ZONE_ID);
            if (found != nullptr)
                AppendZoneName(&cursor, end, found->Value, override);
            break;

        case L'I':
            found = fmt->FindVal(index, FmtStr::TAG_INSTALLATION);
            if (found != nullptr)
                AppendTypeName(&cursor, end, INSTALLATION_NAME_IDS, found->Value, override);
            break;

        case L'L':
            found = fmt->FindVal(index, FmtStr::TAG_LOOT);
            if (found != nullptr)
                AppendTypeName(&cursor, end, LOOT_NAME_IDS, found->Value, override);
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

std::wstring FmtStrLogText(const FmtStr& fmt, bool includeMission)
{
    wchar_t text[0x1000];
    FormatFmtStrMadLib(&fmt, text, (int)_countof(text), includeMission);
    return text;
}
