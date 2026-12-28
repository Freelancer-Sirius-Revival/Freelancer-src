// CopyToBuffer, AppendToBuffer and FormatToBuffer write a text into a char or wchar_t array. A text
// that is too long is cut at the end of the array. The array always ends with a terminator.

#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>

inline void CopyToBuffer(char* outText, std::size_t size, char const* text)
{
    strncpy_s(outText, size, text, _TRUNCATE);
}

inline void CopyToBuffer(wchar_t* outText, std::size_t size, wchar_t const* text)
{
    wcsncpy_s(outText, size, text, _TRUNCATE);
}

template <class CharType, std::size_t SIZE>
void CopyToBuffer(CharType (&outText)[SIZE], CharType const* text)
{
    CopyToBuffer(outText, SIZE, text);
}

// The array must hold a text already.
inline void AppendToBuffer(char* text, std::size_t size, char const* added)
{
    strncat_s(text, size, added, _TRUNCATE);
}

inline void AppendToBuffer(wchar_t* text, std::size_t size, wchar_t const* added)
{
    wcsncat_s(text, size, added, _TRUNCATE);
}

template <class CharType, std::size_t SIZE>
void AppendToBuffer(CharType (&text)[SIZE], CharType const* added)
{
    AppendToBuffer(text, SIZE, added);
}

// No argument may point into the array.
template <std::size_t SIZE>
void FormatToBuffer(_Post_z_ char (&outText)[SIZE], _Printf_format_string_ char const* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    _vsnprintf_s(outText, SIZE, _TRUNCATE, format, arguments);
    va_end(arguments);
}

template <std::size_t SIZE>
void FormatToBuffer(_Post_z_ wchar_t (&outText)[SIZE], _Printf_format_string_ wchar_t const* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    _vsnwprintf_s(outText, SIZE, _TRUNCATE, format, arguments);
    va_end(arguments);
}
