// The runtime values of the client by name (ClientValues.h).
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

// Helpers local to this file.
namespace
{
    enum ValueKind
    {
        VALUE_SWITCH,
        VALUE_FLOAT,
    };

    // One value: a switch reads and writes Switch (or the game option Option when Switch is
    // null), a number Number.
    struct ClientValue
    {
        char const* Name;
        ValueKind Kind;
        bool* Switch;
        float* Number;
        int Option;
    };

    const int NO_OPTION = -1;

    // The ship's collisions are off (the developer option DISABLE_COLLIDE).
    // The difficulty scale of the next login is 0, so the player takes no damage (as "+G").
    // The cruise speed and the time to reach it; the anomaly limit of the physics.
    // The nav map counts everything as seen; shows house labels; filters zones by reputation.
    ClientValue const VALUES[] = {
        {"collisions_off", VALUE_SWITCH, nullptr, nullptr, GAME_OPT_DISABLE_COLLIDE},
        {"no_damage", VALUE_SWITCH, &g_CommandLineG, nullptr, NO_OPTION},
        {"cruise_speed", VALUE_FLOAT, nullptr, &EngineEquipConsts::g_CruisingSpeed, NO_OPTION},
        {"cruise_accel_time", VALUE_FLOAT, nullptr, &EngineEquipConsts::g_CruiseAccelTime, NO_OPTION},
        {"anomaly_max_velocity", VALUE_FLOAT, nullptr, &PhySys::g_AnomLimitsMaxVelocity, NO_OPTION},
        {"visit_all", VALUE_SWITCH, &g_PlayerVisitAll, nullptr, NO_OPTION},
        {"house_labels", VALUE_SWITCH, &g_NavMapHouseLabels, nullptr, NO_OPTION},
        {"patrol_path_filter", VALUE_SWITCH, &g_NavMapZoneBandFilter, nullptr, NO_OPTION},
    };

    ClientValue const* FindValue(char const* name)
    {
        if (name == nullptr)
            return nullptr;
        for (ClientValue const& value : VALUES)
        {
            if (_stricmp(value.Name, name) == 0)
                return &value;
        }
        return nullptr;
    }

    bool ParseSwitch(char const* text, bool& out)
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

int ClientValueGet(char const* name, char* buffer, unsigned int capacity)
{
    ClientValue const* const value = FindValue(name);
    if (value == nullptr)
        return -1;
    char text[64];
    if (value->Kind == VALUE_FLOAT)
    {
        sprintf_s(text, sizeof(text), "%.7g", (double)*value->Number);
    }
    else
    {
        bool const on = value->Switch != nullptr ? *value->Switch : GetGameOption(value->Option) != 0;
        strcpy_s(text, sizeof(text), on ? "true" : "false");
    }
    if (buffer != nullptr && capacity > 0)
    {
        strncpy_s(buffer, capacity, text, _TRUNCATE);
    }
    return (int)strlen(text);
}

bool ClientValueSet(char const* name, char const* text)
{
    ClientValue const* const value = FindValue(name);
    if (value == nullptr || text == nullptr)
        return false;
    if (value->Kind == VALUE_FLOAT)
    {
        char* end = nullptr;
        double const number = strtod(text, &end);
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

bool ClientValueExists(char const* name)
{
    return FindValue(name) != nullptr;
}
