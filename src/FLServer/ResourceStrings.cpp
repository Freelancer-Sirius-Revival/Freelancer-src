// String-table access through FLServer's list of resource DLLs. This file does not use MFC.
//
// Retail: FLServer.exe.

#include "ResourceStrings.h"

#include <cwchar>
#include <vector>

// Variables local to this file.
namespace
{
    // In load order.
    std::vector<HMODULE> s_ResourceDlls;
} // namespace

// Constants local to this file.
namespace
{
    constexpr unsigned int IDS_DLL_SHIFT = 16;
    constexpr unsigned int IDS_STRING_MASK = 0xffff;
    // A string table block holds 16 strings: the id's low four bits pick the string, the rest the
    // block (numbered from 1).
    constexpr unsigned int STRING_BLOCK_SHIFT = 4;
    constexpr unsigned int STRING_IN_BLOCK_MASK = 0xf;
} // namespace

// Retail: 0x00417480
unsigned int AddResourceDll(HMODULE module)
{
    const unsigned int idsBase = (unsigned int)s_ResourceDlls.size() << IDS_DLL_SHIFT;
    s_ResourceDlls.push_back(module);
    return idsBase;
}

// Retail: 0x00417600
int LoadResourceString(HMODULE module, unsigned int id, wchar_t* buf, int bufChars)
{
    if (buf != nullptr && bufChars < 1)
    {
        return 0;
    }

    const WORD block = (WORD)((id >> STRING_BLOCK_SHIFT) + 1);
    unsigned int skip = id & STRING_IN_BLOCK_MASK;
    const wchar_t* entry = nullptr;
    HRSRC resource = FindResourceExA(module, RT_STRING, MAKEINTRESOURCEA(block), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL));
    if (resource != nullptr)
    {
        HGLOBAL loaded = LoadResource(module, resource);
        if (loaded != nullptr)
        {
            entry = static_cast<const wchar_t*>(LockResource(loaded));
        }
    }
    if (entry == nullptr)
    {
        if (buf != nullptr)
        {
            buf[0] = 0;
        }
        return 0;
    }

    // Each entry is a length word followed by that many UTF-16 units.
    while (skip != 0)
    {
        --skip;
        entry += *entry + 1;
    }

    const unsigned int length = *entry;
    if (buf == nullptr)
    {
        return (int)length;
    }
    unsigned int count = (unsigned int)(bufChars - 1);
    if (count >= length)
    {
        count = length;
    }
    wcsncpy(buf, entry + 1, count);
    buf[count] = 0;
    return (int)count;
}

// Retail: 0x004176b0
int LoadIDsString(unsigned int ids, wchar_t* buf, int bufChars)
{
    const unsigned int dllIndex = ids >> IDS_DLL_SHIFT;
    HMODULE module;
    unsigned int id;
    if (dllIndex < s_ResourceDlls.size())
    {
        module = s_ResourceDlls[dllIndex];
        id = ids & IDS_STRING_MASK;
    }
    else
    {
        module = nullptr;
        id = ids;
    }
    return LoadResourceString(module, id, buf, bufChars);
}
