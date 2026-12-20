// IDS lookup from the resource DLLs: the high word of an id selects the registered module and
// the low word is the STRINGTABLE id.
//
// The module list is filled by WinMain (resources.dll) and the [Resources] entries of
// freelancer.ini. A raw UTF-16 resource of the same id is the fallback for text too long for
// a string table.
//
// Retail: freelancer.exe, the IDS string helpers.

#pragma once

#include <windows.h>

// An ids value: the high word indexes the registered module, the low word is the string number.
const unsigned int IDS_MODULE_SHIFT = 16;
const unsigned int IDS_STRING_MASK = 0xffff;

// A STRINGTABLE holds 16 strings per block: string n is entry n & STRING_TABLE_ENTRY_MASK of
// block (n >> STRING_TABLE_BLOCK_SHIFT) + 1.
const unsigned int STRING_TABLE_BLOCK_SHIFT = 4;
const unsigned int STRING_TABLE_ENTRY_MASK = 0xf;

// The language every resource lookup asks for.
const WORD IDS_RESOURCE_LANGUAGE = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);

// Push the module (null included) onto the ids module list; returns the old element count
// << 16.
unsigned int RegisterIDsResourceModule(HMODULE module);
// The module the high word of ids names, null when the index is past the list.
HMODULE GetIDsResourceModule(unsigned int ids);

// Returns wchar count excluding NUL. dest may be null to query length.
unsigned int GetIDsStringW(unsigned int ids, wchar_t* dest, int destChars);

// When GetIDsStringW returns zero, including for an empty string, fall back to
// a raw UTF-16 resource (RT_HTML, type 0x17) with the same numeric id, copied from its second word on.
unsigned int GetIDsStringWWithRawFallback(unsigned int ids, wchar_t* dest, int destChars);
