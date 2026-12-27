// Which NPC ships and factions fit an encounter, feelings between factions, and the goods in the
// hold of an NPC ship.
//
// Retail: Content.dll.

#pragma once

#include "Common/IDTypes.h"
#include "Common/WeightedVector.h"

#include <list>
#include <vector>

struct BaseCommodity;
struct ContentNpcShipParams;
struct EncounterShip;
struct NpcShipArch;
struct CSystemInfo;

// A good that a ship can carry.
struct CargoPick
{
    TradeGoodID GoodID;
    unsigned int Count;
    float Weight;           // its share of the hold

    CargoPick() = default;
    CargoPick(BaseCommodity const* entry, float weight);
    CargoPick(TradeGoodID goodID, unsigned int count, float weight)
        : GoodID(goodID)
        , Count(count)
        , Weight(weight)
    {
    }
};

// Divides 80 % of the hold among the goods by weight, minus the space their counts already take.
// Goods without space for one unit are removed.
void __cdecl FitCargoToHold(GameArchetypeID shipArchID, std::vector<CargoPick>* cargo);

// Appends the goods of the faction that the market has, with their counts as weights.
void __cdecl FilterCargoPicks(std::vector<TradeGoodID> const& goods,
                              std::vector<BaseCommodity> const& market,
                              std::vector<CargoPick>* out);

// Draws a good by its weight. picks must not be empty.
CargoPick const* __cdecl PickWeightedCargo(std::vector<CargoPick> const& picks);

// For ships with a CGuideDesc: draws the good the ship trades between its two bases, writes it to
// the guide and fills the hold of the ship with it.
void __cdecl GenerateCargo(ContentNpcShipParams* params, std::vector<CargoPick>* out);

enum FeelingMask : unsigned int
{
    FEELING_FRIENDLY = 1,   // 0.2 or more
    FEELING_NEUTRAL = 2,    // above -0.2
    FEELING_HOSTILE = 4     // -0.2 or less
};

// How fromGroup feels towards toGroup.
FeelingMask __cdecl GetFactionFeelingMask(ReputationGroupID fromGroup, ReputationGroupID toGroup);

// How the reputation vibeHandle feels towards group.
FeelingMask __cdecl GetVibeFeelingMask(ReputationGroupID group, int vibeHandle);

// Shares of the total weight. *outHostileFrom belongs to the factions that group is hostile to,
// *outHostileTo to those that are hostile to group. Both are 0 for an empty list.
void __cdecl GetHostileFactionShares(WeightedVector<ReputationGroupID> const* factions,
                                     ReputationGroupID group, float* outHostileFrom,
                                     float* outHostileTo);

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
