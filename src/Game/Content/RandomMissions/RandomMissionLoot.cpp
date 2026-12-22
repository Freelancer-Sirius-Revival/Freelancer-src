// The loot and solar tables of the random missions, with their loaders and pickers.
//
// Retail: Content.dll.

#include "RandomMissionLoot.h"

#include "RandomMissionDB.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Server/Pub.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string.h>
#include <utility>
#include <vector>

std::map<unsigned int, std::vector<RmBonusLootEntry>> g_RmBonusLoot;

float g_RmBonusLootDropChance = 0.0f;

// Types and helpers local to this file.
namespace
{
    unsigned int const RM_BONUS_LOOT_ALL_FACTIONS = 0xffffffff;

    struct RmBonusLootCandidate
    {
        RmBonusLootEntry const* Record;
        float Weight;
    };

    void CollectBonusLootCandidates(std::map<unsigned int, std::vector<RmBonusLootEntry>>::iterator it,
                                    float difficulty,
                                    std::vector<RmBonusLootCandidate>* candidates)
    {
        if (it == g_RmBonusLoot.end())
            return;
        std::vector<RmBonusLootEntry> const& records = it->second;
        for (RmBonusLootEntry const& record : records)
        {
            if (!((record.DifficultyMin < difficulty || record.DifficultyMin == difficulty) &&
                (difficulty < record.DifficultyMax || difficulty == record.DifficultyMax)))
                continue;

            RmBonusLootCandidate candidate;
            candidate.Record = &record;
            candidate.Weight = record.Weight;
            candidates->push_back(candidate);
        }
    }
} // namespace

// Retail: 0x06f56150
float __cdecl GetRmBonusLootDropChance()
{
    return g_RmBonusLootDropChance;
}

// Each faction of the section gets a copy of the entry. "all" has a list of its own.
// Retail: 0x06f56160
void __cdecl LoadRmBonusLootSection(INIReader* reader)
{
    RmBonusLootEntry record;
    record.Archetype = 0;
    record.NumToDropMin = 0;
    record.NumToDropMax = 0;
    record.DifficultyMin = 0.0f;
    record.DifficultyMax = 0.0f;
    record.Weight = 0.0f;
    std::vector<unsigned int> factions;
    unsigned int groupID = 0;

    while (reader->ReadValue())
    {
        if (reader->IsValue("archetype"))
        {
            pub::GetEquipmentID(record.Archetype, reader->GetValueString(0));
        }
        else if (reader->IsValue("num_to_drop"))
        {
            record.NumToDropMin = reader->GetValueInt(0);
            if (reader->IsValueEmpty(1))
                record.NumToDropMax = record.NumToDropMin;
            else
                record.NumToDropMax = reader->GetValueInt(1);
        }
        else if (reader->IsValue("faction"))
        {
            if (_stricmp(reader->GetValueString(0), "all") == 0)
            {
                AppendUnique(&factions, RM_BONUS_LOOT_ALL_FACTIONS);
            }
            else
            {
                unsigned int valueIndex = 0;
                while (!reader->IsValueEmpty(valueIndex))
                {
                    pub::Reputation::GetReputationGroup(groupID,
                                                        reader->GetValueString(valueIndex));
                    AppendUnique(&factions, groupID);
                    ++valueIndex;
                }
            }
        }
        else if (reader->IsValue("difficulty_range"))
        {
            record.DifficultyMin = reader->GetValueFloat(0);
            record.DifficultyMax = reader->GetValueFloat(1);
        }
        else if (reader->IsValue("weight"))
        {
            record.Weight = (float)reader->GetValueInt(0);
        }
    }

    for (unsigned int faction : factions)
    {
        std::pair<std::map<unsigned int, std::vector<RmBonusLootEntry>>::iterator, bool> inserted =
            g_RmBonusLoot.insert(std::map<unsigned int, std::vector<RmBonusLootEntry>>::value_type(
                faction, std::vector<RmBonusLootEntry>()));
        inserted.first->second.push_back(record);
    }
}

// Retail: 0x06f566a0
void __cdecl LoadRmLootInfo(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("Global"))
        {
            while (reader->ReadValue())
            {
                if (!reader->IsValue("BonusLootDropChance"))
                    continue;

                g_RmBonusLootDropChance = reader->GetValueFloat(0);
                if (!(g_RmBonusLootDropChance > 0.0f))
                    g_RmBonusLootDropChance = 0.0f;
                else if (!(g_RmBonusLootDropChance < 1.0f))
                    g_RmBonusLootDropChance = 1.0f;
            }
        }
        else if (reader->IsHeader("RMBonusLoot"))
        {
            LoadRmBonusLootSection(reader);
        }
    }
}

// The entries for "all" and those of the faction are drawn from together.
// Retail: 0x06f564d0
RmBonusLootEntry const* __cdecl PickRmBonusLoot(unsigned int faction, float difficulty)
{
    RmBonusLootEntry const* picked = nullptr;
    std::vector<RmBonusLootCandidate> candidates;

    std::map<unsigned int, std::vector<RmBonusLootEntry>>::iterator allIt =
        g_RmBonusLoot.find(RM_BONUS_LOOT_ALL_FACTIONS);
    std::map<unsigned int, std::vector<RmBonusLootEntry>>::iterator factionIt =
        g_RmBonusLoot.find(faction);
    CollectBonusLootCandidates(allIt, difficulty, &candidates);
    CollectBonusLootCandidates(factionIt, difficulty, &candidates);

    if (candidates.empty())
        return picked;

    double sum = 0.0;
    for (RmBonusLootCandidate const& candidate : candidates)
    {
        sum = sum + candidate.Weight;
    }
    float const total = (float)sum;

    // Null when all the weights are 0.
    if (sum == 0.0)
        return picked;

    float const target = (float)(
        (double)std::rand() * 3.0517578125e-05 * total);
    double accumulated = 0.0;
    for (RmBonusLootCandidate const& candidate : candidates)
    {
        accumulated = accumulated + candidate.Weight;
        if (target < accumulated || target == accumulated)
        {
            picked = candidate.Record;
            break;
        }
    }
    return picked;
}

std::map<unsigned int, RmKillableSolar> g_RmKillableSolars;
std::vector<RmCriticalLoot> g_RmCriticalLoot;

// Retail: 0x06f95040
void __cdecl LoadKillableSolars(INIReader* reader)
{
    // When the hit points of an archetype are not found, those of the section before it are
    // used.
    int maxHitPoints = 0;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("KillableSolar"))
            continue;

        RmKillableSolar entry;
        entry.Nickname.Clear();
        entry.SolarType = RM_SOLAR_NONE;
        entry.StringID = 0;
        entry.AnyFaction = false;
        entry.ArchetypeID = 0;
        entry.LoadoutID = 0;
        entry.HitpointsMin = 0.0f;
        entry.HitpointsMax = 0.0f;
        entry.DifficultyMin = 0.0f;
        entry.DifficultyMax = 0.0f;
        entry.ZoneTypeMask = 0;
        entry.PilotChoices = 1;

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                entry.Nickname.ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("solar_type"))
            {
                // An unknown name leaves the type unset.
                char const* value = reader->GetValueString();
                for (unsigned int index = 0; index < _countof(RM_SOLAR_TYPES); ++index)
                {
                    if (RM_SOLAR_TYPES[index].Name != nullptr &&
                        _stricmp(value, RM_SOLAR_TYPES[index].Name) == 0)
                    {
                        entry.SolarType = (RmSolarType)RM_SOLAR_TYPES[index].Value;
                        break;
                    }
                }
            }
            else if (reader->IsValue("string_id"))
            {
                entry.StringID = reader->GetValueInt(0);
            }
            else if (reader->IsValue("faction"))
            {
                if (_stricmp(reader->GetValueString(), "all") == 0)
                {
                    entry.AnyFaction = true;
                }
                else
                {
                    entry.AnyFaction = false;
                    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                    {
                        unsigned int groupID;
                        pub::Reputation::GetReputationGroup(groupID, reader->GetValueString(index));
                        AppendUnique(&entry.Factions, groupID);
                    }
                }
            }
            else if (reader->IsValue("archetype"))
            {
                entry.ArchetypeID = pub::GetNicknameID(reader->GetValueString());
            }
            else if (reader->IsValue("loadout"))
            {
                pub::GetLoadoutID(entry.LoadoutID, reader->GetValueString());
            }
            else if (reader->IsValue("hitpoints"))
            {
                entry.HitpointsMin = (float)reader->GetValueInt(0);
                if (reader->IsValueEmpty(1))
                    entry.HitpointsMax = entry.HitpointsMin;
                else
                    entry.HitpointsMax = (float)reader->GetValueInt(1);
            }
            else if (reader->IsValue("difficulty"))
            {
                entry.DifficultyMin = reader->GetValueFloat(0);
                entry.DifficultyMax = reader->GetValueFloat(1);
            }
            else if (reader->IsValue("only_allowed_in_zone_type"))
            {
                entry.ZoneTypeMask = 0;
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    char const* value = reader->GetValueString(index);
                    if (_stricmp(value, "rock") == 0)
                        entry.ZoneTypeMask |= Universe::ZONE_PROP_ROCK;
                    else if (_stricmp(value, "debris") == 0)
                        entry.ZoneTypeMask |= Universe::ZONE_PROP_DEBRIS;
                    else if (_stricmp(value, "ice") == 0)
                        entry.ZoneTypeMask |= Universe::ZONE_PROP_ICE;
                    else if (_stricmp(value, "lava") == 0)
                        entry.ZoneTypeMask |= Universe::ZONE_PROP_LAVA;
                    else if (_stricmp(value, "crystal") == 0)
                        entry.ZoneTypeMask |= Universe::ZONE_PROP_CRYSTAL;
                }
            }
            else if (reader->IsValue("pilot_choices"))
            {
                int const choices = reader->GetValueInt(0);
                entry.PilotChoices = std::clamp(choices, 1, RM_SOLAR_PILOT_COUNT);
                if (entry.PilotChoices != choices)
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s line %d: pilot_choices is %d, but must be 1 to "
                            "%d; %d is used\n",
                            __FILE__, __LINE__, reader->GetFileName(), reader->GetLineNum(),
                            choices, RM_SOLAR_PILOT_COUNT, entry.PilotChoices);
                }
            }
        }

        // Skips a section that is incomplete or out of range.
        if (entry.Nickname.IsEmpty())
            continue;
        if (entry.SolarType == RM_SOLAR_NONE)
            continue;
        if (!entry.AnyFaction && entry.Factions.empty())
            continue;
        if (entry.ArchetypeID == 0 || entry.LoadoutID == 0)
            continue;
        if (!(entry.HitpointsMin > 0.0f))
            continue;
        if (!(entry.HitpointsMax >= entry.HitpointsMin))
            continue;
        if (!(entry.DifficultyMin >= 0.0f))
            continue;
        if (!(entry.DifficultyMin <= entry.DifficultyMax))
            continue;
        if (!(entry.DifficultyMax <= g_RmMaxDifficulty))
            continue;

        // The hit points must not exceed those of the archetype.
        pub::GetMaxHitPoints(entry.ArchetypeID, maxHitPoints);
        if ((double)entry.HitpointsMax > (double)maxHitPoints)
        {
            entry.HitpointsMin = (float)maxHitPoints;
            entry.HitpointsMax = (float)maxHitPoints;
        }

        // The first section of a nickname counts.
        g_RmKillableSolars.insert(std::make_pair(entry.Nickname.ID, entry));
    }
}

// The position must have every property in the solar's ZoneTypeMask.
// Retail: 0x06f956c0
RmKillableSolar* __cdecl PickKillableSolar(unsigned int faction, RmSolarType solarType,
                                            unsigned int zoneTypeMask, float difficulty)
{
    struct Candidate
    {
        RmKillableSolar* Entry;
    };
    std::vector<Candidate> candidates;

    for (auto& [entryID, entry] : g_RmKillableSolars)
    {
        if (!entry.AnyFaction &&
            std::find(entry.Factions.begin(), entry.Factions.end(), faction) == entry.Factions.end())
            continue;
        if (entry.SolarType != solarType)
            continue;
        if (!(entry.DifficultyMin <= difficulty))
            continue;
        if (!(difficulty <= entry.DifficultyMax))
            continue;
        if ((entry.ZoneTypeMask | zoneTypeMask) != zoneTypeMask)
            continue;
        Candidate candidate;
        candidate.Entry = &entry;
        candidates.insert(candidates.end(), candidate);
    }

    if (candidates.empty())
        return nullptr;
    // Does not call rand for a single value.
    int count = (int)candidates.size();
    int index = 0;
    if (count - 1 != 0)
        index = RandomIndex(count);
    return candidates[index].Entry;
}

// Retail: 0x06f95890
void __cdecl LoadVignetteCriticalLoot(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("critical_loot"))
            continue;

        {
            RmCriticalLoot fresh;
            fresh.Name = 0;
            fresh.ArchetypeID = 0;
            fresh.AnyFaction = false;
            g_RmCriticalLoot.insert(g_RmCriticalLoot.end(), fresh);
        }
        RmCriticalLoot* record = &g_RmCriticalLoot.back();

        while (reader->ReadValue())
        {
            if (reader->IsValue("faction"))
            {
                if (_stricmp(reader->GetValueString(), "all") == 0)
                {
                    record->AnyFaction = true;
                }
                else
                {
                    record->AnyFaction = false;
                    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                    {
                        unsigned int groupID;
                        pub::Reputation::GetReputationGroup(groupID, reader->GetValueString(index));
                        AppendUnique(&record->Factions, groupID);
                    }
                }
            }
            else if (reader->IsValue("archetype"))
            {
                pub::GetEquipmentID(record->ArchetypeID, reader->GetValueString(0));
            }
            else if (reader->IsValue("name"))
            {
                record->Name = reader->GetValueInt(0);
            }
            else if (reader->IsValue("type"))
            {
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    if (_stricmp(reader->GetValueString(index), "destroy") == 0)
                        AppendUnique(&record->Types, RM_CRITICAL_LOOT_DESTROY);
                    else if (_stricmp(reader->GetValueString(index), "tractor") == 0)
                        AppendUnique(&record->Types, RM_CRITICAL_LOOT_TRACTOR);
                    else if (_stricmp(reader->GetValueString(index), "return") == 0)
                        AppendUnique(&record->Types, RM_CRITICAL_LOOT_RETURN);
                }
            }
        }
    }
}

// Does not call rand for a single value.
// Retail: 0x06f95cd0
RmCriticalLoot* __cdecl PickCriticalLoot(unsigned int faction, RmCriticalLootMode type)
{
    std::vector<RmCriticalLoot*> candidates;
    for (RmCriticalLoot& loot : g_RmCriticalLoot)
    {
        if (!loot.AnyFaction &&
            std::find(loot.Factions.begin(), loot.Factions.end(), faction) == loot.Factions.end())
            continue;
        if (std::find(loot.Types.begin(), loot.Types.end(), type) == loot.Types.end())
            continue;
        candidates.insert(candidates.end(), &loot);
    }

    if (candidates.empty())
        return nullptr;
    int count = (int)candidates.size();
    int index = 0;
    if (count - 1 != 0)
        index = RandomIndex(count);
    return candidates[index];
}
