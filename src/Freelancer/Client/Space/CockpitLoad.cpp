// Loads the cockpit ini of the player's ship and the HUD elements.
//
// Retail: freelancer.exe, Client\space\space.cpp (the in-flight init).

#include "CockpitLoad.h"

#include "Common/CliArch.h"
#include "PlayerSpawn.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Space/HUD/HUD.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"

#include <cstddef>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    const char DEFAULT_COCKPIT_INI_REL[] = "cockpits\\cockpit.ini";

    bool s_CockpitResourceStringLoading = false;


    // Null without a ship.
    // Retail: 0x00543350
    Archetype::CRootArchetype* ShipArchetypeOf(IObjRW* objRW)
    {
        if (objRW == nullptr)
            return nullptr;

        const CBase* const base = static_cast<IObjInspectImpl*>(objRW);
        const CEqObj* const eqObj = static_cast<CEqObj*>(base->Cobject());
        if (eqObj == nullptr || !IsObjectClass(eqObj, CObject::CLASS_SHIP))
            return nullptr;
        return eqObj->GetArchetype();
    }
} // namespace

bool InitPlayerCockpitSlice()
{
    IObjRW* const objRW = ObjRwFromWatchable(GetPlayerShipWatcher());

    // The ship can be missing when a packet of the local server removed it just after the spawn.
    // The default cockpit is loaded then.
    const Archetype::CRootArchetype* const arch = ShipArchetypeOf(objRW);
    const char* const cockpitPath =
        arch != nullptr ? static_cast<Archetype::CCliShipArchetype*>(arch->Companion)->CockpitINI.Value
                        : "";

    char fullPath[MAX_PATH];
    if (cockpitPath[0] == '\0')
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "ship has no cockpit definition");
        GetFileSysPath(fullPath, DEFAULT_COCKPIT_INI_REL, nullptr);
    }
    else
    {
        GetFileSysPath(fullPath, cockpitPath, nullptr);
    }

    // The first-person camera also loads the cockpit mesh.
    CSpaceApp::LoadCockpitCameras(fullPath);

    LoadHUDElementsFromINI();

    return true;
}

// Retail: 0x004c7290
void SetCockpitResourceStringLoading(bool loading)
{
    s_CockpitResourceStringLoading = loading;
}

bool IsCockpitResourceStringLoading()
{
    return s_CockpitResourceStringLoading;
}
