// TextOrEmpty: the text, or "" when the pointer is null.

#pragma once

inline char const* TextOrEmpty(char const* text)
{
    return text != nullptr ? text : "";
}

inline wchar_t const* TextOrEmpty(wchar_t const* text)
{
    return text != nullptr ? text : L"";
}
