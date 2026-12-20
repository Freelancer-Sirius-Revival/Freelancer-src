// IDS string lookup: the list of registered resource DLLs and the STRINGTABLE and raw-resource
// string loading.
//
// The functions are declared and described in IDsStrings.h.
//
// Retail: freelancer.exe, the IDS string helpers.

#include "IDsStrings.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtWtoi: MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "DACOM/DACOM.h"
#include "Common/MiscUtil.h"
#include "Resources/StringIDs.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <vector>

// Helpers local to this file.
namespace
{
    // The ids resource DLLs. An ids value's high word indexes it.
    std::vector<HMODULE> s_IDsModules;

    // The module the high word of *ids names. In range the high word is cleared and the element
    // returned -- a registered null handle included; otherwise null and *ids untouched.
    // Retail: 0x0057d980
    HMODULE TakeIDsModule(unsigned int* ids)
    {
        unsigned int const index = *ids >> IDS_MODULE_SHIFT;
        if (index >= s_IDsModules.size())
            return nullptr;
        *ids &= IDS_STRING_MASK;
        return s_IDsModules[index];
    }

    // The RT_HTML resource (type 0x17) named by the numeric id.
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
    // Returns the ids base of this DLL. A module already in the list is added again.
    unsigned int const base = (unsigned int)s_IDsModules.size() << IDS_MODULE_SHIFT;
    s_IDsModules.push_back(module);
    return base;
}

HMODULE GetIDsResourceModule(unsigned int ids)
{
    return TakeIDsModule(&ids);
}

// A null destination queries the full length. Otherwise return the number of wide
// characters copied, excluding the terminator.
// Retail: 0x00434720
unsigned int GetIDsStringW(unsigned int ids, wchar_t* dest, int destChars)
{
    // TakeIDsModule runs on the ids copy first, so the block and entry below come from the low
    // word only when the high word named a registered module; a null module (out of range, or
    // a registered null handle) goes to FindResourceExA as is, which searches the process
    // image.
    HMODULE const module = TakeIDsModule(&ids);
    if (dest != nullptr && destChars < 1)
        return 0;

    // The block is a WORD.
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

    // Unsigned min.
    unsigned int count = (unsigned int)(destChars - 1);
    if (!(count < length))
        count = length;
    wcsncpy(dest, reinterpret_cast<wchar_t const*>(cursor + 1), count);
    dest[count] = L'\0';
    return count;
}

// A zero result triggers the fallback, even for an empty string table entry.
// Always skip the first word of the raw resource.
// Retail: 0x004347e0
unsigned int GetIDsStringWWithRawFallback(unsigned int ids, wchar_t* dest, int destChars)
{
    // Only a zero STRINGTABLE result falls back to the raw resource.
    unsigned int const copied = GetIDsStringW(ids, dest, destChars);
    if (copied != 0)
        return copied;

    // A destination of no characters receives nothing, as with GetIDsStringW (the original
    // copied the whole raw resource).
    if (destChars < 1)
        return 0;

    // A null module searches the process image.
    HMODULE const module = TakeIDsModule(&ids);
    wchar_t const* rawData = nullptr;
    unsigned int rawWordCount = 0;
    if (!LoadRawTextResource(module, ids & IDS_STRING_MASK, &rawData, &rawWordCount))
        return 0;

    // Unsigned min; the text starts one word into the resource. dest is written without a null
    // test.
    unsigned int count = rawWordCount - 1;
    unsigned int const room = (unsigned int)(destChars - 1);
    if (!(count < room))
        count = room;
    memcpy(dest, rawData + 1, count * sizeof(wchar_t));
    dest[count] = L'\0';
    return count;
}
