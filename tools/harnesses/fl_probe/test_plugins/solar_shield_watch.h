// The watch of the plugins solar_shield_server and solar_shield_client: the state of the shields of
// the three solars of scenarios/solar_shield/li01_objects.ini, as Common.dll of this process has it.

#pragma once

// As in the Release build of Common.dll: it changes the size of the containers in its classes. This
// header comes first in a plugin.
#define _ITERATOR_DEBUG_LEVEL 1

#include "Decomp/Plugin.h"
#include "Common/EqObj.h"
#include "Common/EShield.h"
#include "Common/Timing.h"

#include <windows.h>
#include <stdio.h>

// build/test_plugins is the working directory of the build.
#pragma comment(lib, "../../../../../bin/Common.lib")

namespace SolarShieldWatch
{
    // The rebuild time of the shields is 3 s, the repair of the hull comes after 20 s.
    double const CHECK_TIME = 10.0;
    double const REPAIRED_CHECK_TIME = 25.0;

    struct Solar
    {
        char const* Name;
        char const* Nickname;
        bool Found;
        bool HullDown;
        bool ShieldOn;
    };

    inline Solar s_Solars[] = {{"shield down", "fl_probe_solar_down", false, false, false},
                               {"shield up", "fl_probe_solar_up", false, false, false},
                               {"full hull", "fl_probe_solar_untouched", false, false, false}};
    // The time at which the hull of a solar was at 0 for the first time.
    inline double s_StartTime = 0.0;
    inline bool s_Started = false;
    inline int s_CheckCount = 0;

    inline unsigned int SolarID(char const* nickname)
    {
        return (unsigned int)CreateID(nickname);
    }

    inline void LogSolar(DecompPluginHost const* host, Solar const& solar, char const* when)
    {
        char text[0x80];
        sprintf_s(text, "%s, solar with %s: hull %s, shield %s", when, solar.Name,
                  solar.HullDown ? "0" : "not 0", solar.ShieldOn ? "on" : "off");
        host->Log(host->Plugin, DECOMP_LOG_NOTICE, text);
    }

    // Logs each change, and all solars at both check times after the start.
    inline void Update(DecompPluginHost const* host)
    {
        double const now = Timing::GetGlobalTime();
        for (Solar& solar : s_Solars)
        {
            unsigned int const id = SolarID(solar.Nickname);
            CObject* const object = CObject::Find((WorldObjectID)id, CObject::CLASS_SOLAR);
            if (object == nullptr)
                continue;
            object->Release();
            CEqObj const* const equipped = static_cast<CEqObj const*>(object);
            CEquip const* const shield = equipped->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD);
            bool const hullDown = equipped->GetHitPts() <= 0.0f;
            bool const shieldOn = shield != nullptr && shield->IsFunctioning();
            if (!s_Started && hullDown)
            {
                s_Started = true;
                s_StartTime = now;
            }
            if (solar.Found && solar.HullDown == hullDown && solar.ShieldOn == shieldOn)
                continue;
            solar.Found = true;
            solar.HullDown = hullDown;
            solar.ShieldOn = shieldOn;
            char when[0x20];
            sprintf_s(when, "%.1f s", s_Started ? now - s_StartTime : 0.0);
            LogSolar(host, solar, when);
        }
        if (!s_Started || s_CheckCount == 2)
            return;
        if (now - s_StartTime < (s_CheckCount == 0 ? CHECK_TIME : REPAIRED_CHECK_TIME))
            return;
        s_CheckCount++;
        for (Solar const& solar : s_Solars)
            LogSolar(host, solar, s_CheckCount == 1 ? "check" : "check after the repair");
    }
} // namespace SolarShieldWatch
