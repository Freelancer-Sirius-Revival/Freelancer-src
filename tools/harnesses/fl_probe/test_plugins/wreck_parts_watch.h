// The watch of the plugins wreck_destroy_server and wreck_parts_client: how many parts two stock wrecks
// in the Badlands of New York have in this process, or that they are gone.

#pragma once

// As in the Release build of Common.dll: it changes the size of the containers in its classes. This
// header comes first in a plugin.
#define _ITERATOR_DEBUG_LEVEL 1

#include "Decomp/Plugin.h"
#include "Common/ArchGroupManager.h"
#include "Common/EqObj.h"

#include <windows.h>
#include <stdio.h>

// build/test_plugins is the working directory of the build.
#pragma comment(lib, "../../../../../bin/Common.lib")

namespace WreckPartsWatch
{
    char const* const PLANET = "Li01_01";

    constexpr int COUNT_NOT_LOADED = -1;
    constexpr int COUNT_GONE = -2;

    struct Wreck
    {
        char const* Nickname;
        char const* Label;
        int LivingCount;
    };

    // The server plugin leaves the first and destroys the second.
    inline Wreck s_LeftWreck = {"Li01_suprise_li_elite_badlands_01", "wreck", COUNT_NOT_LOADED};
    inline Wreck s_DestroyedWreck = {"Li01_suprise_li_elite_badlands_02", "destroyed wreck", COUNT_NOT_LOADED};

    // null while the system is not loaded.
    inline CObject* FindSolar(char const* nickname)
    {
        CObject* const object = CObject::Find((WorldObjectID)CreateID(nickname), CObject::CLASS_SOLAR);
        if (object != nullptr)
            object->Release();
        return object;
    }

    // Logs each change. Returns the number of parts or one of the COUNT_ values.
    inline int Update(DecompPluginHost const* host, Wreck* wreck)
    {
        int livingCount = COUNT_NOT_LOADED;
        char text[0x40] = "";
        CObject const* const object = FindSolar(wreck->Nickname);
        if (object != nullptr)
        {
            ArchGroupManager const& groups = static_cast<CEqObj const*>(object)->GetArchGroups();
            livingCount = groups.NumLiving();
            sprintf_s(text, "%s: %d of %d parts", wreck->Label, livingCount, groups.Size());
        }
        else if (FindSolar(PLANET) != nullptr)
        {
            livingCount = COUNT_GONE;
            sprintf_s(text, "%s: gone", wreck->Label);
        }
        if (livingCount != wreck->LivingCount && livingCount != COUNT_NOT_LOADED)
        {
            wreck->LivingCount = livingCount;
            host->Log(host->Plugin, DECOMP_LOG_NOTICE, text);
        }
        return livingCount;
    }
} // namespace WreckPartsWatch
