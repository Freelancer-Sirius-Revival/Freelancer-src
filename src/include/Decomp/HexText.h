// HexFromText and TextFromHex: WideToHex and HexToWide of Common with the result as a string.

#pragma once

#include "Common/CmnMisc.h"

#include <cstddef>
#include <cstring>
#include <cwchar>
#include <string>

inline std::string HexFromText(wchar_t const* text)
{
    std::size_t const HEX_DIGITS_PER_CHAR = 4;
    std::string hex(std::wcslen(text) * HEX_DIGITS_PER_CHAR, '\0');
    WideToHex(text, hex.data());
    return hex;
}

inline std::wstring TextFromHex(char const* hex)
{
    // Text that is not hexadecimal gives at most one character per byte.
    std::wstring text(std::strlen(hex), L'\0');
    HexToWide(hex, text.data());
    text.resize(std::wcslen(text.c_str()));
    return text;
}
