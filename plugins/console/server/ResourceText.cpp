// The texts of string resource ids for the server part of the console: the names of goods,
// ships, bases, systems and factions.
//
// An id's high word indexes the game's resource DLLs: 0 is resources.dll, 1 and up the DLL lines
// of [Resources] in freelancer.ini, in order. The game has them loaded already; a DLL it has not
// loaded is mapped as data here.
//
// Decomp-only: no retail counterpart.

#include "ConsoleServer.h"

#include "Common/INIReader.h"

#include <windows.h>

#include <cstring>
#include <string>
#include <vector>

// Types and helpers local to this file.
namespace
{
    struct ResourceModule
    {
        HMODULE Module;
        // Mapped here, so FreeResourceText unloads it.
        bool Owned;
    };

    std::vector<ResourceModule> s_Modules;

    void AddModule(const char* name)
    {
        ResourceModule entry = {GetModuleHandleA(name), false};
        if (entry.Module == nullptr)
        {
            entry.Module = LoadLibraryExA(name, nullptr,
                                          LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
            entry.Owned = entry.Module != nullptr;
        }
        // A missing DLL keeps its index.
        s_Modules.push_back(entry);
    }

    // freelancer.ini beside the EXE.
    std::string GameINIPath()
    {
        char path[MAX_PATH];
        const DWORD length = GetModuleFileNameA(nullptr, path, MAX_PATH);
        if (length == 0 || length >= MAX_PATH)
            return std::string();
        char* const lastSlash = strrchr(path, '\\');
        if (lastSlash == nullptr)
            return std::string();
        lastSlash[1] = '\0';
        return std::string(path) + "freelancer.ini";
    }
} // namespace

namespace ConsoleServer
{
    void LoadResourceText()
    {
        FreeResourceText();
        AddModule("resources.dll");
        const std::string iniPath = GameINIPath();
        INIReader reader;
        if (iniPath.empty() || !reader.Open(iniPath.c_str(), false))
            return;
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Resources"))
                continue;
            while (reader.ReadValue())
            {
                if (reader.IsValue("DLL"))
                    AddModule(reader.GetValueString());
            }
        }
        reader.Close();
    }

    void FreeResourceText()
    {
        for (const ResourceModule& entry : s_Modules)
        {
            if (entry.Owned)
                FreeLibrary(entry.Module);
        }
        s_Modules.clear();
    }

    bool GetResourceText(unsigned int ids, wchar_t* buffer, size_t capacity)
    {
        buffer[0] = L'\0';
        const unsigned int index = ids >> 16;
        if (ids == 0 || index >= s_Modules.size() || s_Modules[index].Module == nullptr)
            return false;
        return LoadStringW(s_Modules[index].Module, ids & 0xffff, buffer, (int)capacity) > 0;
    }
} // namespace ConsoleServer
