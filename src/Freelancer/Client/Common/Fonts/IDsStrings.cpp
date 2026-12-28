// Strings from the resource DLLs.
//
// Retail: freelancer.exe, the IDS string helpers.

#include "IDsStrings.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtWtoi, whose overflow differs from _wtoi

#include "DACOM/DACOM.h"
#include "Common/MiscUtil.h"
#include "Resources/StringIDs.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <vector>

namespace
{
    // The high word of an id is the index.
    std::vector<HMODULE> s_IDsModules;

    // The DLL of the id, whose high word is then cleared. Null for an unknown DLL.
    // Retail: 0x0057d980
    HMODULE TakeIDsModule(unsigned int* ids)
    {
        unsigned int const index = *ids >> IDS_MODULE_SHIFT;
        if (index >= s_IDsModules.size())
            return nullptr;
        *ids &= IDS_STRING_MASK;
        return s_IDsModules[index];
    }

    // String n is entry (n & STRING_TABLE_ENTRY_MASK) of block (n >> STRING_TABLE_BLOCK_SHIFT) + 1.
    unsigned int const STRING_TABLE_BLOCK_SHIFT = 4;
    unsigned int const STRING_TABLE_ENTRY_MASK = 0xf;

    // Can stand at the start of an HTML resource.
    wchar_t const UTF16_BOM = 0xfeff;

    // Null when the resource is missing.
    void const* LockIDsResource(HMODULE module, char const* type, unsigned int id,
                                unsigned int* outBytes)
    {
        HRSRC const info = FindResourceExA(module, type, MAKEINTRESOURCEA(id),
                                           MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL));
        if (info == nullptr)
            return nullptr;
        HGLOBAL const data = LoadResource(module, info);
        if (data == nullptr)
            return nullptr;
        *outBytes = SizeofResource(module, info);
        return LockResource(data);
    }

    // destChars is at least 1. Returns the number of characters without the terminator.
    unsigned int CopyIDsText(std::wstring_view text, wchar_t* dest, int destChars)
    {
        size_t const count = text.copy(dest, (size_t)(destChars - 1));
        dest[count] = L'\0';
        return (unsigned int)count;
    }
} // namespace

// Retail: 0x0057d800
unsigned int RegisterIDsResourceModule(HMODULE module)
{
    unsigned int const base = (unsigned int)s_IDsModules.size() << IDS_MODULE_SHIFT;
    s_IDsModules.push_back(module);
    return base;
}

HMODULE GetIDsResourceModule(unsigned int ids)
{
    return TakeIDsModule(&ids);
}

std::wstring_view FindIDsTableText(HMODULE module, unsigned int id)
{
    unsigned int bytes = 0;
    unsigned short const* cursor = static_cast<unsigned short const*>(
        LockIDsResource(module, RT_STRING, (id >> STRING_TABLE_BLOCK_SHIFT) + 1, &bytes));
    if (cursor == nullptr)
        return {};

    // Each entry is its length and then its text.
    for (unsigned int skip = id & STRING_TABLE_ENTRY_MASK; skip != 0; --skip)
        cursor += cursor[0] + 1;
    return {reinterpret_cast<wchar_t const*>(cursor + 1), cursor[0]};
}

// Retail: 0x0057d9c0
std::wstring_view FindIDsHtmlText(HMODULE module, unsigned int id)
{
    unsigned int bytes = 0;
    wchar_t const* const data =
        static_cast<wchar_t const*>(LockIDsResource(module, RT_HTML, id, &bytes));
    if (data == nullptr)
        return {};

    std::wstring_view text(data, bytes / sizeof(wchar_t));
    if (!text.empty() && text.front() == UTF16_BOM)
        text.remove_prefix(1);
    return text;
}

// Retail: 0x00434720
unsigned int GetIDsStringW(unsigned int ids, wchar_t* dest, int destChars)
{
    // A null module means the exe itself.
    HMODULE const module = TakeIDsModule(&ids);
    if (dest != nullptr && destChars < 1)
        return 0;

    std::wstring_view const text = FindIDsTableText(module, ids & IDS_STRING_MASK);
    if (dest == nullptr)
        return (unsigned int)text.length();
    return CopyIDsText(text, dest, destChars);
}

// Retail: 0x004347e0
unsigned int GetIDsStringWWithRawFallback(unsigned int ids, wchar_t* dest, int destChars)
{
    unsigned int const copied = GetIDsStringW(ids, dest, destChars);
    if (copied != 0)
        return copied;

    if (destChars < 1)
        return 0;

    HMODULE const module = TakeIDsModule(&ids);
    return CopyIDsText(FindIDsHtmlText(module, ids & IDS_STRING_MASK), dest, destChars);
}

std::wstring GetIDsText(unsigned int ids)
{
    wchar_t text[0x1000];
    GetIDsStringWWithRawFallback(ids, text, (int)_countof(text));
    return text;
}
