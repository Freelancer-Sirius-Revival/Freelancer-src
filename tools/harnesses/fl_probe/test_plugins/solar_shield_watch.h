// The watch of the plugins solar_shield_server and solar_shield_client: the state of the shields of
// the three solars of scenarios/solar_shield/li01_objects.ini, as Common.dll of this process has it.

#pragma once

// As in the Release build of Common.dll: it changes the size of the containers in its classes. This
// header comes first in a plugin.
#define _ITERATOR_DEBUG_LEVEL 1

#include "test_plugin.h"
#include "Common/EqObj.h"
#include "Common/EShield.h"
#include "Common/Timing.h"

#include <windows.h>
#include <stdio.h>

// build/test_plugins is the working directory of the build.
#pragma comment(lib, "../../../../../bin/Common.lib")

namespace SolarShieldWatch
{
    // The rebuild time of the shields is 3 s, the repair of the hull comes after 20 s
    // (REPAIR_CLOCK_AHEAD in solar_shield_server.cpp).
    const double CHECK_TIME = 10.0;
    const double REPAIRED_CHECK_TIME = 25.0;

    struct Solar
    {
        const char* Name;
        const char* Nickname;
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

    inline unsigned int SolarID(const char* nickname)
    {
        return (unsigned int)CreateID(nickname);
    }

    inline void LogSolar(const char* pluginName, const Solar& solar, const char* when)
    {
        char text[0x80];
        sprintf_s(text, "%s, solar with %s: hull %s, shield %s", when, solar.Name,
                  solar.HullDown ? "0" : "not 0", solar.ShieldOn ? "on" : "off");
        TestPlugin::Log(pluginName, text);
    }

    // Logs each change, and all solars at both check times after the start.
    inline void Update(const char* pluginName)
    {
        const double now = Timing::GetGlobalTime();
        for (Solar& solar : s_Solars)
        {
            const unsigned int id = SolarID(solar.Nickname);
            CObject* const object = CObject::Find((WorldObjectID)id, CObject::CLASS_SOLAR);
            if (object == nullptr)
                continue;
            object->Release();
            const CEqObj* const equipped = static_cast<const CEqObj*>(object);
            const CEquip* const shield = equipped->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD);
            const bool hullDown = equipped->GetHitPts() <= 0.0f;
            const bool shieldOn = shield != nullptr && shield->IsFunctioning();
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
            LogSolar(pluginName, solar, when);
        }
        if (!s_Started || s_CheckCount == 2)
            return;
        if (now - s_StartTime < (s_CheckCount == 0 ? CHECK_TIME : REPAIRED_CHECK_TIME))
            return;
        s_CheckCount++;
        for (const Solar& solar : s_Solars)
            LogSolar(pluginName, solar, s_CheckCount == 1 ? "check" : "check after the repair");
    }
} // namespace SolarShieldWatch
