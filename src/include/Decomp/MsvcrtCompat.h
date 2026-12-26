// MsvcrtAtoi and MsvcrtWtoi: atoi and _wtoi with the overflow of the system's msvcrt.dll, which
// wraps around at 32 bits. The C runtime of the decomp stops at the largest number instead. Data
// files hold 32-bit hash IDs in decimal (ShipArchetype = 2806013121), which are read correctly
// only with the wrap.

#pragma once

// "2806013121" gives -1488954175 and "4294967296" gives 0. White space is 0x09-0x0d and 0x20, for
// wide characters also the other spaces of Unicode. Digits are '0' to '9', for wide characters
// also the digits of 17 other scripts. The result does not depend on the locale.

inline int MsvcrtAtoi(const char* text)
{
    unsigned char c = (unsigned char)(*text);
    while (c == ' ' || (c >= 0x09 && c <= 0x0d))
        c = (unsigned char)(*++text);

    const unsigned char sign = c;
    if (c == '-' || c == '+')
        c = (unsigned char)(*++text);

    // Unsigned, because a signed overflow is undefined in C++.
    unsigned int total = 0;
    while (c >= '0' && c <= '9')
    {
        total = 10 * total + (unsigned int)(c - '0');
        c = (unsigned char)(*++text);
    }

    if (sign == '-')
        total = 0 - total;
    return (int)total;
}

// -1 when c is not a digit.
inline int MsvcrtWideCharToDigit(wchar_t c)
{
    static const unsigned short digitZeros[] = {
        0x0030, 0x0660, 0x06f0, 0x0966, 0x09e6, 0x0a66, 0x0ae6, 0x0b66, 0x0c66,
        0x0ce6, 0x0d66, 0x0e50, 0x0ed0, 0x0f20, 0x1040, 0x17e0, 0x1810, 0xff10,
    };
    const unsigned int code = (unsigned int)c;
    for (unsigned int index = 0; index < sizeof(digitZeros) / sizeof(digitZeros[0]); ++index)
    {
        if (code < digitZeros[index])
            return -1;
        if (code < digitZeros[index] + 10u)
            return (int)(code - digitZeros[index]);
    }
    return -1;
}

inline bool MsvcrtIsWideSpace(wchar_t c)
{
    const unsigned int code = (unsigned int)c;
    return (code >= 0x09 && code <= 0x0d) || code == 0x20 || code == 0xa0 || code == 0x1680 ||
           code == 0x180e || (code >= 0x2000 && code <= 0x200a) || code == 0x2028 ||
           code == 0x2029 || code == 0x202f || code == 0x205f || code == 0x3000;
}

inline int MsvcrtWtoi(const wchar_t* text)
{
    wchar_t c = *text;
    while (MsvcrtIsWideSpace(c))
        c = *++text;

    const wchar_t sign = c;
    if (c == L'-' || c == L'+')
        c = *++text;

    unsigned int total = 0;
    int digit = MsvcrtWideCharToDigit(c);
    while (digit != -1)
    {
        total = 10 * total + (unsigned int)digit;
        c = *++text;
        digit = MsvcrtWideCharToDigit(c);
    }

    if (sign == L'-')
        total = 0 - total;
    return (int)total;
}
