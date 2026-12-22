// The keys of a [Zone] about its encounters, and how encounters are spawned.
//
// Retail: Content.dll.

#pragma once

#include "NPCs/ContentSpaceObj.h"

#include "Common/FLIDMaker.h"
#include "EncounterParameters.h"

#include <list>
#include <vector>

class INIReader;
struct CSystemInfo;
struct SystemZone;
struct SpawnRequest;

// density_restriction = count, class
struct DensityRestriction
{
    int MaxCount;
    IDString Type;
};

// Which ships appear in a zone and how many.
struct ZonePopulation
{
    int Density = 0;
    float RepopTime = 10.0f;                            // seconds
    bool Valid = false;
    bool PopulationKeysRead = false;                    // the zone has at least one of these keys
    float TradelaneAttack = 0.0f;                       // the chance, 0 to 1
    std::list<DensityRestriction> DensityRestrictions;
    std::vector<ZoneEncounter> Encounters;
    bool PopulationAdditive = true;
    int MaxBattleSize = 0;
    float ReliefTime = 15.0f;                           // seconds
    CSystemInfo* System = nullptr;

    // False for a key that is not about the population.
    bool ParseValue(INIReader* reader, CSystemInfo* system, SystemZone* zone);
    // False when an encounter finds no faction. Sets Valid.
    bool Validate();

    // Returns the number of ships the encounters asked for.
    int Populate(SpawnRequest const* request, float const* time, float const* densityScale,
                 unsigned int const* maxDensity);
    // Draws whether ships are created. *maxDensity 0xffffffff stands for the density of the zone.
    bool RollSpawnChance(SpaceObjPlacement const* placement, float const* densityScale,
                         unsigned int const* maxDensity);
    // Without the draw whether ships are created, and until there are *maxCount ships or no
    // encounter is left.
    int PopulateUpTo(SpawnRequest const* request, float const* time, unsigned int const* maxCount);
    unsigned int GetDensity() const
    {
        return (unsigned int)Density;
    }


private:
    int RefreshAndSpawnStarred(SpawnRequest const* request, float const* time);
};

extern float g_EncounterDensityRadiusSP;     // meters, single player
extern float g_EncounterDensityRadiusMP;     // meters, multiplayer
extern float g_EncounterRestrictionCone;     // meters, for density_restriction
// Range for the search of a place for new ships, in meters.
extern float g_EncounterPlacementRange;
