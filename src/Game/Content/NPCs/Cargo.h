// The goods in the hold of an NPC ship.
//
// Retail: Content.dll.

#pragma once

#include "Common/IDTypes.h"

#include <vector>

struct BaseCommodity;
struct ContentNpcShipParams;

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
