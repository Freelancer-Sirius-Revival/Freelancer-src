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

    // Retail: 0x0057d9c0
    bool LoadRawTextResource(HMODULE module, unsigned int id, wchar_t const** outData,
                              unsigned int* outWordCount)
    {
        *outData = nullptr;
        *outWordCount = 0;

        HRSRC resourceInfo = FindResourceExA(module, RT_HTML, MAKEINTRESOURCEA(id),
                                                IDS_RESOURCE_LANGUAGE);
        if (resourceInfo == nullptr)
            return false;

        DWORD sizeBytes = SizeofResource(module, resourceInfo);
        HGLOBAL resourceData = LoadResource(module, resourceInfo);
        if (resourceData == nullptr)
            return false;

        LPVOID data = LockResource(resourceData);
        if (data == nullptr)
            return false;

        *outWordCount = sizeBytes / sizeof(wchar_t);
        *outData = static_cast<wchar_t const*>(data);
        return true;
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

// Retail: 0x00434720
unsigned int GetIDsStringW(unsigned int ids, wchar_t* dest, int destChars)
{
    // A null module means the exe itself.
    HMODULE const module = TakeIDsModule(&ids);
    if (dest != nullptr && destChars < 1)
        return 0;

    unsigned short const block = (unsigned short)((ids >> STRING_TABLE_BLOCK_SHIFT) + 1);
    unsigned int entry = ids & STRING_TABLE_ENTRY_MASK;
    HRSRC const resourceInfo = FindResourceExA(module, RT_STRING, MAKEINTRESOURCEA(block),
                                               IDS_RESOURCE_LANGUAGE);
    unsigned short const* cursor = nullptr;
    if (resourceInfo != nullptr)
        cursor = static_cast<unsigned short const*>(
            LockResource(LoadResource(module, resourceInfo)));
    if (cursor == nullptr)
    {
        if (dest != nullptr)
            dest[0] = L'\0';
        return 0;
    }

    while (entry != 0)
    {
        --entry;
        cursor = cursor + cursor[0] + 1;
    }

    unsigned int const length = cursor[0];
    if (dest == nullptr)
        return length;

    unsigned int count = (unsigned int)(destChars - 1);
    if (count >= length)
        count = length;
    wcsncpy(dest, reinterpret_cast<wchar_t const*>(cursor + 1), count);
    dest[count] = L'\0';
    return count;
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
    wchar_t const* rawData = nullptr;
    unsigned int rawWordCount = 0;
    if (!LoadRawTextResource(module, ids & IDS_STRING_MASK, &rawData, &rawWordCount))
        return 0;

    // The text starts after the byte-order mark.
    unsigned int count = rawWordCount - 1;
    unsigned int const room = (unsigned int)(destChars - 1);
    if (count >= room)
        count = room;
    memcpy(dest, rawData + 1, count * sizeof(wchar_t));
    dest[count] = L'\0';
    return count;
}

std::wstring GetIDsText(unsigned int ids)
{
    wchar_t text[0x1000];
    GetIDsStringWWithRawFallback(ids, text, (int)_countof(text));
    return text;
}
