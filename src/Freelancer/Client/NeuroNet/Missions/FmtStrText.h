// Formats an FmtStr with its codes for the mission log.
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp.

#pragma once

#include "Common/FmtStr.h"

#include <string>

// Formats fmt for the log. Escape codes are "%<code>[index][v<digit>]" with the codes ! B F G I L M
// R S Z d s; M only counts with includeMission. Returns the length. The text is empty when the
// template is missing.
int FormatFmtStrMadLib(const FmtStr* fmt, wchar_t* dest, int destChars, bool includeMission);

// The same text as a string, with at most 0xfff characters.
std::wstring FmtStrLogText(const FmtStr& fmt, bool includeMission);
