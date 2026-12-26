// The loot and solar tables of the random missions: bonus loot (RandomMissions\RMLootInfo.ini),
// killable solars (KillableSolars.ini) and critical loot (VignetteCriticalLoot.ini). The caller
// opens and closes the reader of each loader.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"

#include <map>
#include <utility>
#include <vector>

class INIReader;

struct RmBonusLootEntry
{
    GameArchetypeID Archetype = NO_ARCHETYPE_ID;
    int NumToDropMin = 0;
    int NumToDropMax = 0;
    float DifficultyMin = 0.0f;
    float DifficultyMax = 0.0f;
    float Weight = 0.0f;        // read as an int
};

void __cdecl LoadRmLootInfo(INIReader* reader);
void __cdecl LoadRmBonusLootSection(INIReader* reader);
float __cdecl GetRmBonusLootDropChance();
const RmBonusLootEntry* __cdecl PickRmBonusLoot(ReputationGroupID faction, float difficulty);

enum RmSolarType
{
    RM_SOLAR_NONE = -1,
    RM_SOLAR_BIG = 0,
    RM_SOLAR_DEFENSIVE = 1,
    RM_SOLAR_KILLABLE_NEUTRAL = 2,
    RM_SOLAR_BACKGROUND = 3
};

constexpr int RM_SOLAR_PILOT_COUNT = 4;

struct RmKillableSolar
{
    IDString Nickname{};
    RmSolarType SolarType = RM_SOLAR_NONE;      // RM_SOLAR_NONE for an unknown name
    int StringID = 0;
    bool AnyFaction = false;
    std::vector<ReputationGroupID> Factions;
    GameArchetypeID ArchetypeID = NO_ARCHETYPE_ID;
    unsigned int LoadoutID = 0;
    float HitpointsMin = 0.0f;
    float HitpointsMax = 0.0f;
    float DifficultyMin = 0.0f;
    float DifficultyMax = 0.0f;
    // The Universe::ZoneProperty bits that the position must have
    // ("only_allowed_in_zone_type").
    unsigned int ZoneTypeMask = 0;
    int PilotChoices = 1;           // number of pilots it can have, 1 to RM_SOLAR_PILOT_COUNT
};

void __cdecl LoadKillableSolars(INIReader* reader);
RmKillableSolar* __cdecl PickKillableSolar(ReputationGroupID faction, RmSolarType solarType,
                                            unsigned int zoneTypeMask, float difficulty);

// What the player has to do with the critical loot.
enum RmCriticalLootMode
{
    RM_CRITICAL_LOOT_NONE = 0,
    RM_CRITICAL_LOOT_DESTROY = 1,
    RM_CRITICAL_LOOT_TRACTOR = 2,
    RM_CRITICAL_LOOT_RETURN = 3,
};

struct RmCriticalLoot
{
    int Name = 0;
    GameArchetypeID ArchetypeID = NO_ARCHETYPE_ID;
    std::vector<RmCriticalLootMode> Types;
    bool AnyFaction = false;
    std::vector<ReputationGroupID> Factions;
};

void __cdecl LoadVignetteCriticalLoot(INIReader* reader);
RmCriticalLoot* __cdecl PickCriticalLoot(ReputationGroupID faction, RmCriticalLootMode type);
