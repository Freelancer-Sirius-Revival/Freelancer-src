// Strings from the resource DLLs. The high word of an id is the index of the DLL, the low word the
// number of the string.
//
// Retail: freelancer.exe, the IDS string helpers.

#pragma once

#include <windows.h>

#include <string>

const unsigned int IDS_MODULE_SHIFT = 16;
const unsigned int IDS_STRING_MASK = 0xffff;

// String n is entry (n & STRING_TABLE_ENTRY_MASK) of block (n >> STRING_TABLE_BLOCK_SHIFT) + 1.
const unsigned int STRING_TABLE_BLOCK_SHIFT = 4;
const unsigned int STRING_TABLE_ENTRY_MASK = 0xf;

const WORD IDS_RESOURCE_LANGUAGE = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);

// Add a DLL; returns the high word of its ids.
unsigned int RegisterIDsResourceModule(HMODULE module);
// Null when there is no such DLL.
HMODULE GetIDsResourceModule(unsigned int ids);

// Returns the number of characters without the terminator, cut to destChars - 1. With a null dest
// it returns the full length.
unsigned int GetIDsStringW(unsigned int ids, wchar_t* dest, int destChars);

// The same. When the string is missing or empty, it takes the HTML resource with this id, which can
// hold longer texts. dest must not be null.
unsigned int GetIDsStringWWithRawFallback(unsigned int ids, wchar_t* dest, int destChars);

// The same text as a string, with at most 0xfff characters. Empty when there is none.
std::wstring GetIDsText(unsigned int ids);
