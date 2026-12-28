// The ship archetypes of the factions, and which of them fit an encounter.
//
// Retail: Content.dll.

#pragma once

#include "Common/IDTypes.h"

#include <list>
#include <vector>

struct EncounterShip;
struct NpcShipArch;

// The factions that have all of these archetypes.
void __cdecl GetNpcArchFactions(std::vector<unsigned int> const& npcArchs,
                                std::vector<ReputationGroupID>* out);

// The factions with an archetype of at least one of these classes.
void __cdecl GetNpcClassFactions(std::vector<unsigned int> const& classIDs,
                                 std::vector<ReputationGroupID>* out);

// The factions with an archetype that fits ship.
void __cdecl GetShipLineFactions(EncounterShip const* ship, std::vector<ReputationGroupID>* out);

// True when the archetype matches every class of the line. A ship class matches through one of
// its members, another id through the NPC classes of the archetype or the mission properties of
// its ship.
bool __cdecl NpcArchFitsShipLine(EncounterShip const* ship, NpcShipArch const* arch);

bool __cdecl FactionHasNpcClass(ReputationGroupID group, std::vector<unsigned int> const& classIDs);

// In the order of the npc_ship lines.
void __cdecl GetFactionShipLineArchs(ReputationGroupID group, EncounterShip const* ship,
                                     std::list<NpcShipArch*>* out);

// Draws an archetype that fits ship. With level > 0 only those within one level of it are drawn,
// or the closest one is used. Null when none fits.
NpcShipArch* __cdecl PickFactionShipLineArch(ReputationGroupID group, EncounterShip const* ship,
                                              int level);
