// Text helpers of gundll.dll.
//
// New texts are made with GunAlloc and freed with GunFree. A failed conversion returns
// HRESULT_FROM_WIN32(GetLastError()), which is a success when the last error is 0.
//
// Retail: gundll.dll, the string helpers and GunStrICmp.

#pragma once

#include <windows.h>

// null for null or without memory.
char* GunStrDupA(const char* text);
// null for null or without memory.
wchar_t* GunStrDupW(const wchar_t* text);

// size and *length are in bytes, *length with the terminator; length can be null.
// GUN_E_UNCONVERTIBLE for a character without an ANSI form.
HRESULT GunWideToAnsi(const wchar_t* text, char* buffer, int size, int* length);
// The ANSI text overwrites the start of text. length is in characters and must be below 0x7f
// (GUN_E_STRINGTOOLONG); *narrowLength is in bytes, with the terminator. Nothing happens for
// null.
HRESULT GunNarrowInPlace(wchar_t* text, unsigned long length, unsigned long* narrowLength);

// size and *length are in bytes, *length with the terminator. GUN_E_BUFFERTOOSMALL when the text
// does not fit.
HRESULT GunWideToUTF8(const wchar_t* text, char* buffer, int size, int* length);
// *length is in bytes, with the terminator; length can be null. For null text nothing is written.
HRESULT GunWideToUTF8Alloc(const wchar_t* text, char** utf8, int* length);
// capacity is the size of the new block in characters. For null text nothing is written.
HRESULT GunUTF8ToWide(const char* text, int capacity, wchar_t** wide);

// "{...}". *text is null without memory.
HRESULT GunGUIDToAnsiAlloc(const GUID* guid, char** text);
// "{...}". *text is null without memory.
HRESULT GunGUIDToWideAlloc(const GUID* guid, wchar_t** text);

// GUN_E_UNCONVERTIBLE for anything but digits and one '-'.
HRESULT GunParseDecimalW(const wchar_t* text, int* value);
// GUN_E_UNCONVERTIBLE for anything but digits, a-f, A-F and 'x'. Only lower case gives the right
// value.
HRESULT GunParseHexW(const wchar_t* text, int* value);

// size and *length are in bytes. GUN_E_UNCONVERTIBLE for a character outside the alphabet or bits
// that are left over, GUN_E_BUFFERTOOSMALL when the data does not fit.
HRESULT GunDecodeText(const wchar_t* text, unsigned char* buffer, int size, int* length);
// size includes the terminator. GUN_E_BUFFERTOOSMALL when the text does not fit.
HRESULT GunEncodeText(char* buffer, int size, const unsigned char* data, unsigned long length);

// Ignores the case of A-Z. 0 for equal names.
int GunStrICmp(const char* left, const char* right);
