// TextOrEmpty: the text, or "" when the pointer is null.

#pragma once

inline const char* TextOrEmpty(const char* text)
{
    return text != nullptr ? text : "";
}

inline const wchar_t* TextOrEmpty(const wchar_t* text)
{
    return text != nullptr ? text : L"";
}
