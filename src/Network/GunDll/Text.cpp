// Text helpers: copies, conversions, GUIDs, numbers, the 64-character coding and the comparison
// of names.
//
// Retail: gundll.dll, the string helpers and GunStrICmp.

#include "Text.h"

#include "GunMemory.h"
#include "GunDll/Protocol.h"

#include <string.h>
#include <wchar.h>

// Constants local to this file.
namespace
{
    // With braces and terminator.
    constexpr int GUID_TEXT_CHARS = 40;
    // With the terminator.
    constexpr unsigned long NARROW_NAME_BYTES = 0x80;

    // The coding of blobs: six bits per character. The alphabet is a-z, A-Z, 0-9, '!', '.'.
    constexpr unsigned long TEXT_BITS_PER_CHARACTER = 6;
    constexpr unsigned long TEXT_CHARACTER_MASK = (1 << TEXT_BITS_PER_CHARACTER) - 1;
    constexpr unsigned long TEXT_FIRST_UPPER = 26;
    constexpr unsigned long TEXT_FIRST_DIGIT = 52;
    constexpr unsigned long TEXT_BANG = 62;
    constexpr unsigned long TEXT_DOT = 63;
} // namespace

// Retail: 0x10001d90
char* GunStrDupA(const char* text)
{
    if (text == nullptr)
        return nullptr;
    char* const copy = static_cast<char*>(GunAlloc(strlen(text) + 1));
    if (copy == nullptr)
        return nullptr;
    char* out = copy;
    char character;
    do
    {
        character = *text++;
        *out++ = character;
    } while (character != '\0');
    return copy;
}

// Retail: 0x10001dd0
wchar_t* GunStrDupW(const wchar_t* text)
{
    if (text == nullptr)
        return nullptr;
    wchar_t* const copy = static_cast<wchar_t*>(GunAlloc((wcslen(text) + 1) * sizeof(wchar_t)));
    if (copy == nullptr)
        return nullptr;
    wcscpy(copy, text);
    return copy;
}

// A character without an ANSI form gives GUN_E_UNCONVERTIBLE.
// Retail: 0x10001e10
HRESULT GunWideToAnsi(const wchar_t* text, char* buffer, int size, int* length)
{
    char defaultValue = 'X';
    BOOL usedDefault = FALSE;
    const int written = WideCharToMultiByte(CP_ACP, 0, text, -1, buffer, size, &defaultValue, &usedDefault);
    if (written == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    if (usedDefault != FALSE)
        return GUN_E_UNCONVERTIBLE;
    if (length != nullptr)
        *length = written;
    return S_OK;
}

// Retail: 0x10001f90
HRESULT GunNarrowInPlace(wchar_t* text, unsigned long length, unsigned long* narrowLength)
{
    int written = 0;
    char narrow[NARROW_NAME_BYTES];
    if (text == nullptr)
        return S_OK;
    if (length + 1 >= sizeof(narrow))
        return GUN_E_STRINGTOOLONG;
    const HRESULT result = GunWideToAnsi(text, narrow, sizeof(narrow), &written);
    if (result >= 0)
    {
        memcpy(text, narrow, written);
        *narrowLength = (unsigned long)written;
    }
    return result;
}

// Retail: 0x10002020
HRESULT GunWideToUTF8(const wchar_t* text, char* buffer, int size, int* length)
{
    const int written = WideCharToMultiByte(CP_UTF8, 0, text, -1, buffer, size, nullptr, nullptr);
    if (written == 0)
    {
        DWORD const error = GetLastError();
        if (error == ERROR_INSUFFICIENT_BUFFER)
            return GUN_E_BUFFERTOOSMALL;
        if (error == 0)
            return E_FAIL;
        return HRESULT_FROM_WIN32(error);
    }
    *length = written;
    return S_OK;
}

// Retail: 0x10002080
HRESULT GunWideToUTF8Alloc(const wchar_t* text, char** utf8, int* length)
{
    int written = 0;
    if (text == nullptr)
        return S_OK;
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    char* const buffer = static_cast<char*>(GunAlloc(size));
    if (buffer == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT result = GunWideToUTF8(text, buffer, size, &written);
    if (result < 0)
    {
        GunFree(buffer);
        return result;
    }
    *utf8 = buffer;
    if (length != nullptr)
        *length = written;
    return result;
}

// Retail: 0x100021d0
HRESULT GunUTF8ToWide(const char* text, int capacity, wchar_t** wide)
{
    if (text == nullptr)
        return S_OK;
    wchar_t* const buffer = static_cast<wchar_t*>(GunAlloc(capacity * sizeof(wchar_t)));
    if (buffer == nullptr)
        return E_OUTOFMEMORY;
    if (MultiByteToWideChar(CP_UTF8, 0, text, -1, buffer, capacity) != 0)
    {
        *wide = buffer;
        return S_OK;
    }
    const HRESULT result = HRESULT_FROM_WIN32(GetLastError());
    GunFree(buffer);
    return result;
}

// Retail: 0x10002260
HRESULT GunGUIDToAnsiAlloc(const GUID* guid, char** text)
{
    char ansi[GUID_TEXT_CHARS];
    wchar_t wide[GUID_TEXT_CHARS];
    if (StringFromGUID2(*guid, wide, GUID_TEXT_CHARS) == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    if (WideCharToMultiByte(CP_ACP, 0, wide, -1, ansi, GUID_TEXT_CHARS, nullptr, nullptr) == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    char* const copy = GunStrDupA(ansi);
    *text = copy;
    return copy != nullptr ? S_OK : E_OUTOFMEMORY;
}

// Retail: 0x10002300
HRESULT GunGUIDToWideAlloc(const GUID* guid, wchar_t** text)
{
    wchar_t wide[GUID_TEXT_CHARS];
    if (StringFromGUID2(*guid, wide, GUID_TEXT_CHARS) == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    wchar_t* const copy = GunStrDupW(wide);
    *text = copy;
    return copy != nullptr ? S_OK : E_OUTOFMEMORY;
}

// The '-' can stand anywhere, but only once. Like every character it multiplies the value by ten
// and adds the last digit again: "1-2" is -112. Large values wrap.
// Retail: 0x10002480
HRESULT GunParseDecimalW(const wchar_t* text, int* value)
{
    wchar_t character = *text;
    unsigned long accumulated = 0;
    unsigned long digit = 0;
    bool negative = false;
    if (character != 0)
    {
        do
        {
            ++text;
            if (character == L'-')
            {
                if (negative)
                    return GUN_E_UNCONVERTIBLE;
                negative = true;
            }
            else
            {
                if (character < L'0' || character > L'9')
                    return GUN_E_UNCONVERTIBLE;
                digit = character - L'0';
            }
            accumulated = digit + accumulated * 10;
            character = *text;
        } while (character != 0);
        if (negative)
        {
            *value = -(int)accumulated;
            return S_OK;
        }
    }
    *value = (int)accumulated;
    return S_OK;
}

// Wrong for A-F: 'A' counts as -22. The protocol uses lower case. An 'x' multiplies by sixteen
// and adds the last digit again: "1x" is 0x11. Large values wrap.
// Retail: 0x100025a0
HRESULT GunParseHexW(const wchar_t* text, int* value)
{
    unsigned long accumulated = 0;
    unsigned long digit = 0;
    wchar_t character = *text;
    while (character != 0)
    {
        ++text;
        if (character >= L'0' && character <= L'9')
            digit = character - L'0';
        else if ((character >= L'A' && character <= L'F') || (character >= L'a' && character <= L'f'))
            digit = character - L'a' + 10;
        else if (character != L'x')
            return GUN_E_UNCONVERTIBLE;
        accumulated = accumulated * 16 + digit;
        character = *text;
    }
    *value = (int)accumulated;
    return S_OK;
}

// The bits of each character are put above the bits that are still waiting; full bytes are
// written from the low end.
// Retail: 0x10002660
HRESULT GunDecodeText(const wchar_t* text, unsigned char* buffer, int size, int* length)
{
    wchar_t character = *text;
    unsigned long bits = 0;
    unsigned char* out = buffer;
    if (character != 0)
    {
        int written = 0;
        unsigned long bitCount = 0;
        do
        {
            ++text;
            unsigned long value;
            if (character >= L'a' && character <= L'z')
                value = character - L'a';
            else if (character >= L'A' && character <= L'Z')
                value = character - L'A' + TEXT_FIRST_UPPER;
            else if (character >= L'0' && character <= L'9')
                value = character - L'0' + TEXT_FIRST_DIGIT;
            else if (character == L'!')
                value = TEXT_BANG;
            else if (character == L'.')
                value = TEXT_DOT;
            else
                return GUN_E_UNCONVERTIBLE;
            bits |= value << bitCount;
            bitCount += TEXT_BITS_PER_CHARACTER;
            if (bitCount >= 8)
            {
                if (written >= size)
                    return GUN_E_BUFFERTOOSMALL;
                *out++ = (unsigned char)bits;
                ++written;
                bits >>= 8;
                bitCount -= 8;
            }
            character = *text;
        } while (character != 0);
        if (bitCount != 0 && bits != 0)
            return GUN_E_UNCONVERTIBLE;
    }
    *length = (int)(out - buffer);
    return S_OK;
}

// Three bytes give four characters. The terminator is written for length 0 too, whatever size is.
// Retail: 0x10002790
HRESULT GunEncodeText(char* buffer, int size, const unsigned char* data, unsigned long length)
{
    char* out = buffer;
    for (unsigned long index = 0; index < length; index += 3)
    {
        unsigned long count = length - index;
        unsigned long bits;
        if (count >= 3)
        {
            count = 3;
            bits = data[index] | (data[index + 1] << 8) | (data[index + 2] << 16);
        }
        else if (count == 2)
        {
            bits = data[index] | (data[index + 1] << 8);
        }
        else
        {
            bits = data[index];
        }
        const unsigned char digits[4] = {
            (unsigned char)(bits & TEXT_CHARACTER_MASK),
            (unsigned char)((bits >> TEXT_BITS_PER_CHARACTER) & TEXT_CHARACTER_MASK),
            (unsigned char)((bits >> (2 * TEXT_BITS_PER_CHARACTER)) & TEXT_CHARACTER_MASK),
            (unsigned char)((bits >> (3 * TEXT_BITS_PER_CHARACTER)) & TEXT_CHARACTER_MASK),
        };
        if ((int)((out - buffer) + count + 1) >= size)
            return GUN_E_BUFFERTOOSMALL;
        for (unsigned long digit = 0; digit < count + 1; ++digit)
            *out++ = GUN_TEXT_ALPHABET[digits[digit]];
    }
    *out = '\0';
    return S_OK;
}

// Retail: 0x10037bf0
int GunStrICmp(const char* left, const char* right)
{
    int leftChar;
    int rightChar;
    do
    {
        leftChar = (unsigned char)(*left++);
        rightChar = (unsigned char)(*right++);
        if (leftChar >= 'A' && leftChar <= 'Z')
            leftChar += 'a' - 'A';
        if (rightChar >= 'A' && rightChar <= 'Z')
            rightChar += 'a' - 'A';
    } while (leftChar != 0 && leftChar == rightChar);
    return leftChar - rightChar;
}
