// The values of the client that a plugin reads and writes by name.
//
// Decomp-only: no retail counterpart.

#include "ClientValues.h"

#include "Core/GameOptions.h"
#include "Core/Player.h"
#include "Network/LoginMgr.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "Common/Constants.h"
#include "Common/PhySys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    enum ValueKind
    {
        VALUE_SWITCH,
        VALUE_FLOAT,
    };

    // A switch with a null Switch is the game option Option.
    struct ClientValue
    {
        const char* Name;
        ValueKind Kind;
        bool* Switch;
        float* Number;
        int Option;
    };

    const int NO_OPTION = -1;

    // no_damage takes effect at the next login. patrol_path_filter filters the zones of the nav map
    // by reputation.
    const ClientValue VALUES[] = {
        {"collisions_off", VALUE_SWITCH, nullptr, nullptr, GAME_OPT_DISABLE_COLLIDE},
        {"no_damage", VALUE_SWITCH, &g_NoPlayerDamage, nullptr, NO_OPTION},
        {"cruise_speed", VALUE_FLOAT, nullptr, &g_EngineEquipConsts.CruisingSpeed, NO_OPTION},
        {"cruise_accel_time", VALUE_FLOAT, nullptr, &g_EngineEquipConsts.CruiseAccelTime, NO_OPTION},
        {"anomaly_max_velocity", VALUE_FLOAT, nullptr, &g_PhySysConsts.AnomLimitsMaxVelocity, NO_OPTION},
        {"visit_all", VALUE_SWITCH, &g_PlayerVisitAll, nullptr, NO_OPTION},
        {"house_labels", VALUE_SWITCH, &g_NavMapPluginSwitches.HouseLabels, nullptr, NO_OPTION},
        {"patrol_path_filter", VALUE_SWITCH, &g_NavMapPluginSwitches.ZoneBandFilter, nullptr,
         NO_OPTION},
    };

    const ClientValue* FindValue(const char* name)
    {
        if (name == nullptr)
            return nullptr;
        for (const ClientValue& value : VALUES)
        {
            if (_stricmp(value.Name, name) == 0)
                return &value;
        }
        return nullptr;
    }

    bool ParseSwitch(const char* text, bool& out)
    {
        if (strcmp(text, "1") == 0 || _stricmp(text, "true") == 0 || _stricmp(text, "on") == 0)
        {
            out = true;
            return true;
        }
        if (strcmp(text, "0") == 0 || _stricmp(text, "false") == 0 || _stricmp(text, "off") == 0)
        {
            out = false;
            return true;
        }
        return false;
    }
} // namespace

int ClientValueGet(const char* name, char* buffer, unsigned int capacity)
{
    const ClientValue* const value = FindValue(name);
    if (value == nullptr)
        return -1;
    char text[64];
    if (value->Kind == VALUE_FLOAT)
    {
        sprintf_s(text, sizeof(text), "%.7g", *value->Number);
    }
    else
    {
        const bool on = value->Switch != nullptr ? *value->Switch : GetGameOption(value->Option) != 0;
        strcpy_s(text, sizeof(text), on ? "true" : "false");
    }
    if (buffer != nullptr && capacity > 0)
    {
        strncpy_s(buffer, capacity, text, _TRUNCATE);
    }
    return (int)strlen(text);
}

bool ClientValueSet(const char* name, const char* text)
{
    const ClientValue* const value = FindValue(name);
    if (value == nullptr || text == nullptr)
        return false;
    if (value->Kind == VALUE_FLOAT)
    {
        char* end = nullptr;
        const double number = strtod(text, &end);
        if (end == text || *end != '\0')
            return false;
        *value->Number = (float)number;
        return true;
    }
    bool on = false;
    if (!ParseSwitch(text, on))
        return false;
    if (value->Switch != nullptr)
        *value->Switch = on;
    else
        SetGameOption(value->Option, on ? 1 : 0);
    return true;
}

bool ClientValueExists(const char* name)
{
    return FindValue(name) != nullptr;
}
