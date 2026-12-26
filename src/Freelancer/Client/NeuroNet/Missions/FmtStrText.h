// Formats an FmtStr with its codes for the mission log.
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp.

#pragma once

#include "Common/FmtStr.h"

// Appends a string and moves *cursor behind it. A string that is too long is cut off and *cursor is
// then end.
void AppendIDsStringOrWarn(wchar_t** cursor, const wchar_t* end, unsigned int ids);

// The value with this tag and index, null for none. The index counts the values of one tag.
const FmtStr::Val* FmtStrFindValue(const FmtStr* fmt, unsigned char index, unsigned short tag);

// Formats fmt for the log. Escape codes are "%<code>[index][v<digit>]" with the codes ! B F G I L M
// R S Z d s; M only counts with includeMission. Returns the length. dest stays as it was when the
// template is empty.
int FormatFmtStrMadLib(const FmtStr* fmt, wchar_t* dest, int destChars, bool includeMission);
