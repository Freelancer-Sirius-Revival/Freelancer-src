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
        const unsigned int index = *ids >> IDS_MODULE_SHIFT;
        if (index >= s_IDsModules.size())
            return nullptr;
        *ids &= IDS_STRING_MASK;
        return s_IDsModules[index];
    }

    // String n is entry (n & STRING_TABLE_ENTRY_MASK) of block (n >> STRING_TABLE_BLOCK_SHIFT) + 1.
    const unsigned int STRING_TABLE_BLOCK_SHIFT = 4;
    const unsigned int STRING_TABLE_ENTRY_MASK = 0xf;

    // Can stand at the start of an HTML resource.
    const wchar_t UTF16_BOM = 0xfeff;

    // Null when the resource is missing.
    const void* LockIDsResource(HMODULE module, const char* type, unsigned int id,
                                unsigned int* outBytes)
    {
        const HRSRC info = FindResourceExA(module, type, MAKEINTRESOURCEA(id),
                                           MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL));
        if (info == nullptr)
            return nullptr;
        const HGLOBAL data = LoadResource(module, info);
        if (data == nullptr)
            return nullptr;
        *outBytes = SizeofResource(module, info);
        return LockResource(data);
    }

    // destChars is at least 1. Returns the number of characters without the terminator.
    unsigned int CopyIDsText(std::wstring_view text, wchar_t* dest, int destChars)
    {
        const size_t count = text.copy(dest, (size_t)(destChars - 1));
        dest[count] = L'\0';
        return (unsigned int)count;
    }
} // namespace

// Retail: 0x0057d800
unsigned int RegisterIDsResourceModule(HMODULE module)
{
    const unsigned int base = (unsigned int)s_IDsModules.size() << IDS_MODULE_SHIFT;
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
    const unsigned short* cursor = static_cast<const unsigned short*>(
        LockIDsResource(module, RT_STRING, (id >> STRING_TABLE_BLOCK_SHIFT) + 1, &bytes));
    if (cursor == nullptr)
        return {};

    // Each entry is its length and then its text.
    for (unsigned int skip = id & STRING_TABLE_ENTRY_MASK; skip != 0; --skip)
        cursor += cursor[0] + 1;
    return {reinterpret_cast<const wchar_t*>(cursor + 1), cursor[0]};
}

// Retail: 0x0057d9c0
std::wstring_view FindIDsHtmlText(HMODULE module, unsigned int id)
{
    unsigned int bytes = 0;
    const wchar_t* const data =
        static_cast<const wchar_t*>(LockIDsResource(module, RT_HTML, id, &bytes));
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
    const HMODULE module = TakeIDsModule(&ids);
    if (dest != nullptr && destChars < 1)
        return 0;

    const std::wstring_view text = FindIDsTableText(module, ids & IDS_STRING_MASK);
    if (dest == nullptr)
        return (unsigned int)text.length();
    return CopyIDsText(text, dest, destChars);
}

// Retail: 0x004347e0
unsigned int GetIDsStringWWithRawFallback(unsigned int ids, wchar_t* dest, int destChars)
{
    const unsigned int copied = GetIDsStringW(ids, dest, destChars);
    if (copied != 0)
        return copied;

    if (destChars < 1)
        return 0;

    const HMODULE module = TakeIDsModule(&ids);
    return CopyIDsText(FindIDsHtmlText(module, ids & IDS_STRING_MASK), dest, destChars);
}

std::wstring GetIDsText(unsigned int ids)
{
    wchar_t text[0x1000];
    GetIDsStringWWithRawFallback(ids, text, (int)_countof(text));
    return text;
}
