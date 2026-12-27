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
    GameArchetypeID Archetype;
    int NumToDropMin;
    int NumToDropMax;
    float DifficultyMin;
    float DifficultyMax;
    float Weight;               // read as an int
};

extern std::map<ReputationGroupID, std::vector<RmBonusLootEntry>> g_RmBonusLoot;
extern float g_RmBonusLootDropChance;

void __cdecl LoadRmLootInfo(INIReader* reader);
void __cdecl LoadRmBonusLootSection(INIReader* reader);
float __cdecl GetRmBonusLootDropChance();
RmBonusLootEntry const* __cdecl PickRmBonusLoot(ReputationGroupID faction, float difficulty);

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
    IDString Nickname;
    RmSolarType SolarType;         // RM_SOLAR_NONE for an unknown name
    int StringID;
    bool AnyFaction;
    std::vector<ReputationGroupID> Factions;
    GameArchetypeID ArchetypeID;
    unsigned int LoadoutID;
    float HitpointsMin;
    float HitpointsMax;
    float DifficultyMin;
    float DifficultyMax;
    // The Universe::ZoneProperty bits that the position must have
    // ("only_allowed_in_zone_type").
    unsigned int ZoneTypeMask;
    int PilotChoices;               // number of pilots it can have, 1 to RM_SOLAR_PILOT_COUNT
};

extern std::map<unsigned int, RmKillableSolar> g_RmKillableSolars;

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
    int Name;
    GameArchetypeID ArchetypeID;
    std::vector<RmCriticalLootMode> Types;
    bool AnyFaction;
    std::vector<ReputationGroupID> Factions;
};

extern std::vector<RmCriticalLoot> g_RmCriticalLoot;

void __cdecl LoadVignetteCriticalLoot(INIReader* reader);
RmCriticalLoot* __cdecl PickCriticalLoot(ReputationGroupID faction, RmCriticalLootMode type);
