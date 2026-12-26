// The .ale files in use. Each file is loaded once.
//
// Retail: freelancer.exe, Client\cmn\ALELib.cpp.

#include "ALELib.h"

#include "Alchemy/Alchemy.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "ReadFile/ReadFile.h"

#include <map>
#include <string>
#include <string.h>

namespace
{
    const int ALE_RELEASE_UNKNOWN = -1;

    const int ALE_FIRST_HANDLE = 1;

    struct ALENameLess
    {
        bool operator()(const std::string& a, const std::string& b) const
        {
            return _stricmp(a.c_str(), b.c_str()) < 0;
        }
    };

    struct ALELibEntry
    {
        int RefCount;
        int Handle;
    };

    std::map<std::string, ALELibEntry, ALENameLess> s_ALELib;
    int s_ALELibNextHandle = ALE_FIRST_HANDLE;
} // namespace

// A file that was loaded before is not loaded again, even when nothing uses it now.
// Retail: 0x00401160
int ALELibLoad(const char* aleName)
{
    if (aleName[0] == '\0')
        return ALE_NO_HANDLE;

    int handle = ALE_NO_HANDLE;
    std::map<std::string, ALELibEntry, ALENameLess>::iterator found =
        s_ALELib.find(std::string(aleName));
    if (found != s_ALELib.end())
    {
        found->second.RefCount += 1;
        handle = found->second.Handle;
    }
    if (handle != ALE_NO_HANDLE)
        return handle;

    if (DALib::g_Alchemy == nullptr)
        return handle;

    FileSystemDesc desc;
    desc.Init(aleName, "FileSystem");

    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&fsOut)) == GR_OK)
    {
        IFileSystem* const filesys = fsOut;
        DALib::g_Alchemy->LoadNodeLibrary(filesys);
        DALib::g_FxEffectLibrary->LoadALE(filesys);

        handle = s_ALELibNextHandle;
        s_ALELibNextHandle += 1;
        ALELibEntry entry;
        entry.RefCount = 1;
        entry.Handle = handle;
        s_ALELib.insert(std::make_pair(std::string(aleName), entry));
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to load %s.",
              __FILE__, __LINE__, aleName);
    }

    if (fsOut != nullptr)
        fsOut->Release();
    return handle;
}

// Retail: 0x00401300
int ALELibRelease(int handle)
{
    if (handle == ALE_NO_HANDLE)
        return ALE_RELEASE_UNKNOWN;

    std::map<std::string, ALELibEntry, ALENameLess>::iterator it = s_ALELib.begin();
    while (it != s_ALELib.end())
    {
        if (it->second.Handle == handle)
            break;
        ++it;
    }
    if (it == s_ALELib.end())
        return ALE_RELEASE_UNKNOWN;

    it->second.RefCount -= 1;
    const int count = it->second.RefCount;
    if (count < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s ref count < 0!",
              __FILE__, __LINE__, it->first.c_str());
    }
    return count;
}

// The handle counter goes on, so old handles stay unknown.
// Retail: 0x00401380
int ALELibShutdown()
{
    int dangling = 0;
    for (auto& [name, entry] : s_ALELib)
    {
        if (entry.RefCount <= 0)
            continue;

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ALELib::Shutdown(): %s has %d dangling refs.",
              __FILE__, __LINE__, name.c_str(),
              entry.RefCount);
        ++dangling;
    }

    s_ALELib.clear();
    return dangling;
}
