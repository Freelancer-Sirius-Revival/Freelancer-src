// Which ship archetypes of a faction fit an encounter.
//
// Retail: Content.dll.

#include "FactionShips.h"

#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
#include "Core/StaticIDs.h"
#include "Encounters/EncounterParameters.h"
#include "FactionProps.h"
#include "NpcArchetypes.h"
#include "RandomMissions/RandomMissionDB.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>

namespace
{
    // True when one of the faction's ships passes the test. False for an unknown faction.
    template <typename Test>
    bool FactionHasShip(const CFactionProps* props, const Test& test)
    {
        if (props == nullptr)
            return false;
        return std::any_of(props->NpcShips.begin(), props->NpcShips.end(), [&test](unsigned int npcArchID)
                           {
                               const NpcShipArch* const arch = FindNpcShipArch(npcArchID);
                               return arch != nullptr && test(arch);
                           });
    }

    // True for an archetype of at least one of these classes.
    bool HasNpcClass(const NpcShipArch* arch, const std::vector<unsigned int>& classIDs)
    {
        return std::any_of(classIDs.begin(), classIDs.end(), [arch](unsigned int classID)
                           { return Contains(arch->NpcClasses, classID); });
    }
} // namespace

// Retail: 0x06f35310
void __cdecl GetNpcArchFactions(const std::vector<unsigned int>& npcArchs,
                                std::vector<ReputationGroupID>* out)
{
    const std::vector<ReputationGroupID>* const groups = GetFactionGroups();
    out->clear();
    for (ReputationGroupID group : *groups)
    {
        const CFactionProps* const props = GetFactionProps(group);
        if (props == nullptr)
            continue;
        const bool hasAll = std::all_of(npcArchs.begin(), npcArchs.end(), [props](unsigned int npcArchID)
                                        { return Contains(props->NpcShips, npcArchID); });
        if (hasAll)
            AppendUnique(out, group);
    }
}

// Retail: 0x06f35400
void __cdecl GetNpcClassFactions(const std::vector<unsigned int>& classIDs,
                                 std::vector<ReputationGroupID>* out)
{
    const std::vector<ReputationGroupID>* const groups = GetFactionGroups();
    out->clear();
    for (ReputationGroupID group : *groups)
    {
        const CFactionProps* const props = GetFactionProps(group);
        const auto hasClass = [&classIDs](const NpcShipArch* arch) { return HasNpcClass(arch, classIDs); };
        if (FactionHasShip(props, hasClass))
            AppendUnique(out, group);
    }
}

// Retail: 0x06f35540
void __cdecl GetShipLineFactions(const EncounterShip* ship, std::vector<ReputationGroupID>* out)
{
    const std::vector<ReputationGroupID>* const groups = GetFactionGroups();
    out->clear();
    for (ReputationGroupID group : *groups)
    {
        const CFactionProps* const props = GetFactionProps(group);
        const auto fits = [ship](const NpcShipArch* arch) { return NpcArchFitsShipLine(ship, arch); };
        if (FactionHasShip(props, fits))
            AppendUnique(out, group);
    }
}

// Retail: 0x06f35640
bool __cdecl NpcArchFitsShipLine(const EncounterShip* ship, const NpcShipArch* arch)
{
    for (unsigned int classID : ship->ShipClasses)
    {
        const std::vector<unsigned int>* const members = FindShipClass(classID);
        if (members == nullptr)
        {
            if (Contains(arch->NpcClasses, classID))
                continue;
            if (ShipHasMissionProperty(arch->ShipArchetype, classID))
                continue;
            return false;
        }
        if (!HasNpcClass(arch, *members))
            return false;
    }
    return true;
}

// Retail: 0x06f35740
bool __cdecl FactionHasNpcClass(ReputationGroupID group, const std::vector<unsigned int>& classIDs)
{
    const auto hasClass = [&classIDs](const NpcShipArch* arch) { return HasNpcClass(arch, classIDs); };
    return FactionHasShip(GetFactionProps(group), hasClass);
}

// Retail: 0x06f357d0
void __cdecl GetFactionShipLineArchs(ReputationGroupID group, const EncounterShip* ship,
                                     std::list<NpcShipArch*>* out)
{
    out->clear();
    const CFactionProps* const props = GetFactionProps(group);
    if (props == nullptr)
        return;
    for (unsigned int npcArchID : props->NpcShips)
    {
        NpcShipArch* const arch = FindNpcShipArch(npcArchID);
        if (NpcArchFitsShipLine(ship, arch))
            out->push_back(arch);
    }
}

namespace
{
    // Keeps the archetypes within one level of level, or else the first of the closest ones.
    void KeepClosestLevels(int level, std::list<NpcShipArch*>* archs)
    {
        const auto distance = [level](const NpcShipArch* arch) { return abs(level - arch->GetLevel()); };
        const std::list<NpcShipArch*>::iterator closest = std::min_element(
            archs->begin(), archs->end(), [&distance](const NpcShipArch* a, const NpcShipArch* b)
            { return distance(a) < distance(b); });
        if (closest == archs->end())
            return;
        if (distance(*closest) > 1)
        {
            *archs = {*closest};
            return;
        }
        archs->remove_if([&distance](const NpcShipArch* arch) { return distance(arch) > 1; });
    }
} // namespace

// Retail: 0x06f35890
NpcShipArch* __cdecl PickFactionShipLineArch(ReputationGroupID group, const EncounterShip* ship,
                                              int level)
{
    std::list<NpcShipArch*> candidates;
    GetFactionShipLineArchs(group, ship, &candidates);
    if (level > 0)
        KeepClosestLevels(level, &candidates);
    if (candidates.empty())
        return nullptr;
    return *std::next(candidates.begin(), PickIndex((int)candidates.size()));
}
