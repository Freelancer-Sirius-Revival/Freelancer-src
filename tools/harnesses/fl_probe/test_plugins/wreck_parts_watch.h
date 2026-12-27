// The watch of the plugins wreck_parts_server and wreck_parts_client: how many parts a stock wreck in the
// Badlands of New York has in this process.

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
    char const* const WRECK = "Li01_suprise_li_elite_badlands_01";

    inline int s_LivingCount = -1;

    // Logs each change. Nothing happens while the system is not loaded.
    inline void Update(DecompPluginHost const* host)
    {
        CObject* const object = CObject::Find((unsigned int)CreateID(WRECK), CObject::CLASS_SOLAR);
        if (object == nullptr)
            return;
        object->Release();
        ArchGroupManager const& groups = static_cast<CEqObj const*>(object)->GetArchGroups();
        int const livingCount = groups.NumLiving();
        if (livingCount == s_LivingCount)
            return;
        s_LivingCount = livingCount;
        char text[0x40];
        sprintf_s(text, "wreck: %d of %d parts", livingCount, groups.Size());
        host->Log(host->Plugin, DECOMP_LOG_NOTICE, text);
    }
} // namespace WreckPartsWatch
