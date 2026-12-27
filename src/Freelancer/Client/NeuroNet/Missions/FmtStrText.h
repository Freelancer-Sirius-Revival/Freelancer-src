// Formats an FmtStr with its codes for the mission log.
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp.

#pragma once

#include "Common/FmtStr.h"

#include <string>

// Appends a string and moves *cursor behind it. A string that is too long is cut off and *cursor is
// then end.
void AppendIDsStringOrWarn(wchar_t** cursor, wchar_t const* end, unsigned int ids);

// The value with this tag and index, null for none. The index counts the values of one tag.
FmtStr::Val const* FmtStrFindValue(FmtStr const* fmt, unsigned char index, unsigned short tag);

// Formats fmt for the log. Escape codes are "%<code>[index][v<digit>]" with the codes ! B F G I L M
// R S Z d s; M only counts with includeMission. Returns the length. The text is empty when the
// template is missing.
int FormatFmtStrMadLib(FmtStr const* fmt, wchar_t* dest, int destChars, bool includeMission);

// The same text as a string, with at most 0xfff characters.
std::wstring FmtStrLogText(FmtStr const& fmt, bool includeMission);
