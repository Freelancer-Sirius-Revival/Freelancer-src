// The encounters of a zone: reads them and spawns ships around a player.
//
// Retail: Content.dll.

#include "Bases/BaseSupport.h"
#include "Bases/BaseDB.h"
#include "Bases/GenericScripts.h"
#include "Comms/Voices.h"
#include "Bases/LootProps.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"
#include "NPCs/FactionProps.h"
#include "NPCs/PilotPersonalities.h"
#include "NPCs/NpcArchetypes.h"
#include "SpaceSupport/SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "DACOM/DACOM.h"
#include "Decomp/INIPlace.h"

#include <cstdlib>
#include <set>
#include <string>
#include <utility>
#include <vector>

// Helpers local to this file.
namespace
{
    // Decomp-only.
    bool s_RandomEncounters = true;

    const DecompExtended::Key ZONE_POPULATION_KEYS[] = {
        DecompExtended::Bool("SpacePop", "random_encounters", &s_RandomEncounters, true,
                           DecompExtended::SIDE_SERVER,
                           "Zones spawn the encounters that they draw by chance around a player. "
                           "Off: only formations whose count has a star in the encounter file spawn; "
                           "ships that exist stay."),
    };

    DecompExtended::Registration s_ZonePopulationKeysRegistration(ZONE_POPULATION_KEYS);

    // The reader stops before the first other line.
    void SkipFactionLines(INIReader* reader)
    {
        for (;;)
        {
            INIReader::State saved;
            reader->GetState(saved);
            if (!reader->ReadValue())
                return;
            if (!reader->IsValue("faction"))
            {
                reader->SetState(saved);
                return;
            }
        }
    }

    // True the first time for a name in a zone: a zone is read each time that its system is loaded.
    bool IsFirstReport(SpaceZoneID zoneID, char const* name)
    {
        static std::set<std::pair<SpaceZoneID, std::string>> s_ReportedNames;
        return s_ReportedNames.insert(std::make_pair(zoneID, std::string(name))).second;
    }
} // namespace

// Takes the faction lines that follow an encounter line, too.
// Retail: 0x06ef9000
bool ZonePopulation::ParseValue(INIReader* reader, CSystemInfo* system, SystemZone const* zone)
{
    System = system;
    if (reader->IsValue("encounter"))
    {
        unsigned int const encounterID = CreateID(reader->GetValueString(0));
        int const level = (int)reader->GetValueFloat(1);
        float const chance = reader->GetValueFloat(2);

        // Without an [EncounterParameters] section the encounter is left out.
        EncounterParameters parameters;
        if (!system->GetEncounterParameters(encounterID, &parameters))
        {
            if (IsFirstReport(zone->ZoneID, reader->GetValueString(0)))
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: [Zone] %s names encounter %s, which has no "
                        "[EncounterParameters] in the system; the encounter is left out\n",
                        __FILE__, __LINE__, GetINIPlace(*reader).c_str(),
                        FormatLogID((unsigned int)zone->ZoneID, true), reader->GetValueString(0));
            }
            SkipFactionLines(reader);
            PopulationKeysRead = true;
            return true;
        }
        if (reader->IsValueEmpty(2) && IsFirstReport(zone->ZoneID, reader->GetValueString(0)))
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [Zone] %s has no weight for encounter %s; only its "
                    "formations with a star spawn\n",
                    __FILE__, __LINE__, GetINIPlace(*reader).c_str(),
                    FormatLogID((unsigned int)zone->ZoneID, true), reader->GetValueString(0));
        }
        parameters.SetZoneID(zone->ZoneID);
        parameters.ApplyDifficulty(level);

        // The faction lines that follow belong to this encounter.
        if (parameters.Factions.Items.empty())
        {
            WeightedVector<ReputationGroupID> factions;
            for (;;)
            {
                INIReader::State saved;
                reader->GetState(saved);
                if (!reader->ReadValue())
                    break;
                if (!reader->IsValue("faction"))
                {
                    reader->SetState(saved);
                    break;
                }
                ReputationGroupID faction;
                if (pub::Reputation::GetReputationGroup(faction, reader->GetValueString(0)) != 0 &&
                    IsFirstReport(zone->ZoneID, reader->GetValueString(0)))
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s: [Zone] %s names faction %s, which does not "
                            "exist; the faction has no ships\n",
                            __FILE__, __LINE__, GetINIPlace(*reader).c_str(),
                            FormatLogID((unsigned int)zone->ZoneID, true), reader->GetValueString(0));
                }
                float const weight = reader->GetValueFloat(1);
                factions.Items.push_back(std::pair<ReputationGroupID, float>(faction, weight));
            }
            parameters.Factions = factions;
        }

        ZoneEncounter encounter(parameters, chance);
        Encounters.push_back(encounter);
    }
    else if (reader->IsValue("density_restriction"))
    {
        DensityRestriction restriction;
        restriction.Type.Clear();
        restriction.MaxCount = reader->GetValueInt(0);
        restriction.Type.ID = CreateID(reader->GetValueString(1));
        DensityRestrictions.push_back(restriction);
    }
    else if (reader->IsValue("population_additive"))
    {
        PopulationAdditive = reader->GetValueBool(0);
    }
    else if (reader->IsValue("tradelane_attack"))
    {
        TradelaneAttack = (float)((double)reader->GetValueFloat(0) * 0.01);
    }
    else if (reader->IsValue("max_battle_size"))
    {
        MaxBattleSize = reader->GetValueInt(0);
    }
    else if (reader->IsValue("relief_time"))
    {
        // A negative repop_time also sets relief_time to 0.
        ReliefTime = reader->GetValueFloat(0);
        if (RepopTime < 0.0f)
            ReliefTime = 0.0f;
    }
    else
    {
        return false;
    }
    PopulationKeysRead = true;
    return true;
}

// The first refresh picks factions and permutations.
// Retail: 0x06ef9dd0
bool ZonePopulation::Validate()
{
    for (ZoneEncounter& encounter : Encounters)
    {
        if (!encounter.Refresh(0.0f))
        {
            Valid = false;
            return false;
        }
    }
    Valid = true;
    return true;
}

// Constants local to this file.
namespace
{
    // In meters.
    constexpr float DEFAULT_DENSITY_RADIUS_SP = 3750.0f;
    constexpr unsigned int ZONE_OWN_DENSITY = 0xffffffff;
} // namespace

float g_EncounterDensityRadiusSP = DEFAULT_DENSITY_RADIUS_SP;
float g_EncounterDensityRadiusMP = (float)(850.0 + 850.0 + 7500.0);

// Types and helpers local to this file.
namespace
{
    const DecompExtended::Key ENCOUNTER_DENSITY_KEYS[] = {
        DecompExtended::Float("SpacePop", "density_radius_sp", &g_EncounterDensityRadiusSP, DEFAULT_DENSITY_RADIUS_SP,
                            DecompExtended::SIDE_SERVER, "m",
                            "Single player: distance from the spawn point within which NPC ships "
                            "count against a zone's density; also the reach of the "
                            "density_restriction counts in single player and multiplayer.")
            .AtLeast(0.0),
        DecompExtended::Float("SpacePop", "density_radius_mp", &g_EncounterDensityRadiusMP, 9200.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Multiplayer: distance from the spawn point within which NPC ships "
                            "count against a zone's density and the population budget.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_EncounterDensityKeysRegistration(ENCOUNTER_DENSITY_KEYS);

    typedef std::vector<std::pair<unsigned int, float>> EncounterPool;

    // The index and the chance of each encounter.
    void BuildEncounterPool(ZonePopulation const* population, EncounterPool* pool)
    {
        pool->reserve(population->Encounters.size());
        for (std::vector<ZoneEncounter>::size_type index = 0; index < population->Encounters.size(); ++index)
        {
            pool->push_back(std::pair<unsigned int, float>((unsigned int)index, population->Encounters[index].Chance));
        }
    }

    // Draws an encounter by its chance. The size of pool when none is drawn; *empty when all
    // chances are 0.
    EncounterPool::size_type PickFromPool(EncounterPool const* pool, bool* empty)
    {
        double sum = 0.0;
        for (EncounterPool::value_type const& entry : *pool)
            sum += (double)entry.second;
        float const sumStored = (float)sum;
        *empty = sum == 0.0;
        if (*empty)
            return pool->size();
        float const roll = (float)((double)rand() *
                                              (double)(1.0f / 32768.0f) *
                                              (double)sumStored);
        double running = 0.0;
        for (EncounterPool::size_type index = 0; index < pool->size(); ++index)
        {
            running += (double)(*pool)[index].second;
            if ((double)roll <= running)
                return index;
        }
        return pool->size();
    }
} // namespace

// An encounter that fails to refresh is removed.
int ZonePopulation::RefreshAndSpawnStarred(SpawnRequest const* request, float time)
{
    int created = 0;
    std::vector<ZoneEncounter>::iterator it = Encounters.begin();
    while (it != Encounters.end())
    {
        if (it->Refresh(time))
        {
            bool const starred = true;
            created += it->Spawn(request, starred, DensityRestrictions);
            ++it;
            continue;
        }
        it = Encounters.erase(it);
        if (Encounters.empty())
            Valid = false;
    }
    return created;
}

// Formations with a star spawn without a draw. Then encounters are drawn until one creates ships.
// Retail: 0x06ef95d0
int ZonePopulation::Populate(SpawnRequest const* request, float time,
                             float densityScale, unsigned int maxDensity)
{
    int const starredCount = RefreshAndSpawnStarred(request, time);
    if (!s_RandomEncounters)
        return starredCount;

    int drawnCount = 0;
    if (!RollSpawnChance(&request->Placement, densityScale, maxDensity))
        return starredCount + drawnCount;

    EncounterPool pool;
    BuildEncounterPool(this, &pool);
    for (;;)
    {
        bool empty;
        EncounterPool::size_type const picked = PickFromPool(&pool, &empty);
        if (empty || picked == pool.size() || drawnCount != 0)
            break;
        bool const starred = false;
        drawnCount = Encounters[pool[picked].first].Spawn(request, starred, DensityRestrictions);
        pool.erase(pool.begin() + picked);
    }
    return starredCount + drawnCount;
}

// The chance grows with the number of missing ships and falls with repop_time.
// Retail: 0x06ef9940
bool ZonePopulation::RollSpawnChance(SpaceObjPlacement const* placement,
                                      float densityScale, unsigned int maxDensity)
{
    unsigned int limit = maxDensity;
    if (limit == ZONE_OWN_DENSITY)
        limit = (unsigned int)Density;
    float const* radius = pub::SinglePlayer() ? &g_EncounterDensityRadiusSP : &g_EncounterDensityRadiusMP;
    int const ships = CountNpcShipsNear(System, placement, *radius, ENCOUNTER_RESTRICTION_CONE,
                                        nullptr);
    if ((unsigned int)ships >= limit)
        return false;

    double const third = (double)(1.0f / 3.0f);
    double const numerator = ((double)limit * (double)densityScale - (double)ships) * third;
    double const denominator = (double)RepopTime / (double)densityScale * third;
    float chance = (float)(numerator / denominator);
    if (chance > 0.0f)
    {
        if (chance >= 1.0f)
            chance = 1.0f;
    }
    else
    {
        chance = 0.0f;
    }
    return (double)rand() * (double)(1.0f / 32768.0f) <
           (double)chance;
}

// The last formation can exceed maxCount.
// Retail: 0x06ef9a60
int ZonePopulation::PopulateUpTo(SpawnRequest const* request, float time, unsigned int maxCount)
{
    int const starredCount = RefreshAndSpawnStarred(request, time);
    if (!s_RandomEncounters)
        return starredCount;

    int drawnCount = 0;
    EncounterPool pool;
    BuildEncounterPool(this, &pool);
    for (;;)
    {
        bool empty;
        EncounterPool::size_type const picked = PickFromPool(&pool, &empty);
        if (empty || picked == pool.size())
            break;
        if ((unsigned int)(drawnCount + starredCount) >= maxCount)
            break;
        ZoneEncounter& encounter = Encounters[pool[picked].first];
        encounter.Refresh(time);
        bool const starred = false;
        int const created = encounter.Spawn(request, starred, DensityRestrictions);
        if (created != 0)
        {
            // An encounter that created ships can be drawn again.
            drawnCount += created;
            continue;
        }
        pool.erase(pool.begin() + picked);
    }
    return starredCount + drawnCount;
}
