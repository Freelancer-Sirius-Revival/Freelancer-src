// Reads single values of dacom.ini: a whole number, a float or a text. Each reader takes the section, the key and
// the value to return when the key is missing or empty.
//
// The values come from the INI parser of DACOM's manager. A module that walks the lines of a section uses
// IProfileParser (LuaProfile/LuaProfile.h) itself.
//
// Exists only in the decomp.

#pragma once

#include "Decomp/MsvcrtCompat.h"
#include "LuaProfile/LuaProfile.h"

#include <cstdlib>
#include <cstring>
#include <string>

// Copies the key's text into the buffer. False when the key is missing or empty.
template <size_t BufferSize>
inline bool GetProfileText(const char* sectionName, const char* key, char (&outText)[BufferSize])
{
    IProfileParser* parser = nullptr;
    if (DACOM_Acquire()->QueryInterface(IID_IProfileParser, reinterpret_cast<void**>(&parser)) != GR_OK)
        return false;

    bool found = false;
    void* section = parser->OpenSection(sectionName, IProfileParser::OPEN_SECTION_FLAGS);
    if (section != nullptr)
    {
        found = parser->GetString(section, key, outText, BufferSize) != 0;
        parser->CloseSection(section);
    }
    parser->Release();
    return found;
}

// The longest value the readers below take, with its terminator.
constexpr size_t PROFILE_TEXT_CAPACITY = 0x400;

// Cuts the text behind its leading characters out of allowedCharacters. A text that starts with another character
// stays whole.
inline void CutProfileText(char* text, const char* allowedCharacters)
{
    const size_t length = strspn(text, allowedCharacters);
    if (length != 0)
        text[length] = '\0';
}

// true and yes are 1, false and no are 0, in upper or lower case. A text with an x is hexadecimal, any other
// decimal. A decimal number past 32 bits wraps.
inline unsigned long ParseProfileUnsigned(char* text)
{
    CutProfileText(text, "0123456789truefalsynoxTRUEFALSYNOX+-");
    if (_stricmp(text, "true") == 0 || _stricmp(text, "yes") == 0)
        return 1;
    if (_stricmp(text, "false") == 0 || _stricmp(text, "no") == 0)
        return 0;
    if (strpbrk(text, "xX") != nullptr)
        return strtoul(text, nullptr, 16);
    return (unsigned long)MsvcrtAtoi(text);
}

inline float ParseProfileFloat(char* text)
{
    CutProfileText(text, "0123456789eE.+-");
    return (float)atof(text);
}

inline unsigned long ReadProfileUnsigned(const char* section, const char* key, unsigned long defaultValue)
{
    char text[PROFILE_TEXT_CAPACITY];
    return GetProfileText(section, key, text) ? ParseProfileUnsigned(text) : defaultValue;
}

inline float ReadProfileFloat(const char* section, const char* key, float defaultValue)
{
    char text[PROFILE_TEXT_CAPACITY];
    return GetProfileText(section, key, text) ? ParseProfileFloat(text) : defaultValue;
}

inline std::string ReadProfileString(const char* section, const char* key, const char* defaultValue)
{
    char text[PROFILE_TEXT_CAPACITY];
    return GetProfileText(section, key, text) ? text : defaultValue;
}

// True when the section has the key and its value is not empty.
inline bool ProfileHasKey(const char* section, const char* key)
{
    char text[PROFILE_TEXT_CAPACITY];
    return GetProfileText(section, key, text);
}
