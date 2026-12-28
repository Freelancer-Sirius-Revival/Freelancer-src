// The goods in the hold of an NPC ship.
//
// Retail: Content.dll.

#include "Cargo.h"

#include "Bases/BaseDB.h"
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "FactionProps.h"
#include "Guides/Guides.h"
#include "ContentNpcShip.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"

#include <vector>

// Retail: 0x06f36cf0
CargoPick::CargoPick(BaseCommodity const* entry, float weight)
    : GoodID(entry->GoodID)
    , Count(entry->Count)
    , Weight(weight)
{
}

// Constants and helpers local to this file.
namespace
{
    // The part of the hold that NPC ships fill.
    constexpr double CARGO_HOLD_FILL_FRACTION = 0.8;

    // 0 counts as 1.
    float CargoWeightOf(unsigned int count)
    {
        unsigned int const weight = count == 0 ? 1 : count;
        return (float)(double)weight;
    }

    // The picks whose good is in market.
    std::vector<CargoPick> KeepPicksInMarket(std::vector<CargoPick> const& picks,
                                             std::vector<BaseCommodity> const& market)
    {
        std::vector<CargoPick> kept;
        for (BaseCommodity const& entry : market)
        {
            for (CargoPick const& pick : picks)
            {
                if (entry.GoodID == pick.GoodID)
                    kept.push_back(pick);
            }
        }
        return kept;
    }
} // namespace

// Retail: 0x06f35bf0
void __cdecl FitCargoToHold(GameArchetypeID shipArchID, std::vector<CargoPick>* cargo)
{
    unsigned int holdSize = 0;
    pub::GetCargoHoldSize(shipArchID, holdSize);
    unsigned int freeSpace = (unsigned int)(long long)((double)holdSize * CARGO_HOLD_FILL_FRACTION);

    unsigned int totalWeight = 0;
    for (CargoPick const& pick : *cargo)
    {
        totalWeight = (unsigned int)(long long)((double)totalWeight + pick.Weight);
        if (pick.Count == 0)
            continue;
        float volume = 0.0f;
        float mass;
        pub::GetGoodProperties(pick.GoodID, volume, mass);
        unsigned int const used = (unsigned int)(long long)((double)pick.Count * volume);
        if (used < freeSpace)
            freeSpace -= used;
        else
            freeSpace = 0;
    }

    // The free space is divided by weight. A pick with weight 0 keeps its count.
    std::vector<CargoPick>::iterator it = cargo->begin();
    while (it != cargo->end())
    {
        if (it->Weight > 0.0f && totalWeight != 0)
        {
            float const share = (float)((double)it->Weight
                                                   / (double)totalWeight
                                                   * (int)freeSpace);
            float volume = 0.0f;
            float mass;
            pub::GetGoodProperties(it->GoodID, volume, mass);
            if (volume > 0.0f && volume <= share)
                it->Count = (unsigned int)(long long)((double)share / volume);
            else
                it->Count = 0;
        }
        if (it->Count != 0)
            ++it;
        else
            it = cargo->erase(it);
    }
}

// Retail: 0x06f35db0
void __cdecl FilterCargoPicks(std::vector<TradeGoodID> const& goods,
                              std::vector<BaseCommodity> const& market,
                              std::vector<CargoPick>* out)
{
    for (TradeGoodID good : goods)
    {
        for (BaseCommodity const& entry : market)
        {
            if (entry.GoodID != good)
                continue;
            CargoPick const pick(&entry, CargoWeightOf(entry.Count));
            out->insert(out->end(), 1, pick);
        }
    }
}

// The last pick when the weights add up to 0. picks must not be empty.
// Retail: 0x06f36c60
CargoPick const* __cdecl PickWeightedCargo(std::vector<CargoPick> const& picks)
{
    std::vector<CargoPick>::const_iterator const picked = PickByWeight(picks, &CargoPick::Weight);
    return picked != picks.end() ? &*picked : &picks.back();
}

// Helpers local to this file.
namespace
{
    // False, without a draw, when there are no picks.
    bool DrawGood(std::vector<CargoPick> const& picks, TradeGoodID* outGood)
    {
        if (picks.empty())
            return false;
        *outGood = PickWeightedCargo(picks)->GoodID;
        return true;
    }

    // The goods of the faction that the base sells.
    std::vector<CargoPick> PicksForSale(CContentBase* base, std::vector<TradeGoodID> const& goods)
    {
        std::vector<BaseCommodity> sale;
        base->GetCommoditiesForSale(&sale);
        std::vector<CargoPick> picks;
        FilterCargoPicks(goods, sale, &picks);
        return picks;
    }

    // The goods of the faction that the base wants.
    std::vector<CargoPick> PicksInDemand(CContentBase* base, std::vector<TradeGoodID> const& goods)
    {
        std::vector<BaseCommodity> demand;
        base->GetCommoditiesInDemand(&demand);
        std::vector<CargoPick> picks;
        FilterCargoPicks(goods, demand, &picks);
        return picks;
    }

    // The first of these that has a good of the faction: what one base sells or wants and the
    // other wants, what the destination sells (for the way back), what the origin sells, what
    // the origin wants. toBase can be null. False when no good is found.
    bool DrawGoodsFromOrigin(std::vector<TradeGoodID> const& marketGoods, CContentBase* fromBase,
                             CContentBase* toBase, TradeGoodID* outGood,
                             TradeGoodID* outReturnGood)
    {
        std::vector<CargoPick> const fromSale = PicksForSale(fromBase, marketGoods);
        std::vector<BaseCommodity> toDemand;
        if (toBase != nullptr)
            toBase->GetCommoditiesInDemand(&toDemand);
        if (DrawGood(KeepPicksInMarket(fromSale, toDemand), outGood))
            return true;

        std::vector<CargoPick> const fromDemand = PicksInDemand(fromBase, marketGoods);
        if (DrawGood(KeepPicksInMarket(fromDemand, toDemand), outGood))
            return true;

        if (toBase != nullptr && DrawGood(PicksForSale(toBase, marketGoods), outReturnGood))
            return true;
        return DrawGood(fromSale, outGood) || DrawGood(fromDemand, outGood);
    }

    // Without an origin: what the destination sells (for the way back), else what it wants.
    bool DrawGoodsFromDestination(std::vector<TradeGoodID> const& marketGoods,
                                  CContentBase* toBase, TradeGoodID* outGood,
                                  TradeGoodID* outReturnGood)
    {
        return DrawGood(PicksForSale(toBase, marketGoods), outReturnGood) ||
               DrawGood(PicksInDemand(toBase, marketGoods), outGood);
    }
} // namespace

// Only the good for the outbound trip fills the hold; the guide keeps the one for the way back.
// When the markets of the two bases give nothing, any good of the faction is taken.
// Retail: 0x06f36050
void __cdecl GenerateCargo(ContentNpcShipParams* params, std::vector<CargoPick>* out)
{
    out->clear();
    CGuideDesc* const desc = static_cast<CGuideDesc*>(params->GuideDesc.Get());
    WorldObjectID fromTargetID;
    WorldObjectID toTargetID;
    CContentBase* fromBase = nullptr;
    CContentBase* toBase = nullptr;
    desc->GetTargets(&fromTargetID, &toTargetID, &fromBase, &toBase);

    ReputationGroupID const faction = params->ReputationHandle->GetAffiliation();
    CFactionProps const* const props = GetFactionProps(faction);
    // A ship without a reputation belongs to no faction.
    if (props == nullptr)
        return;

    std::vector<TradeGoodID> const& marketGoods = props->MarketGoods;
    TradeGoodID good = NO_GOOD_ID;
    TradeGoodID returnGood = NO_GOOD_ID;
    bool found = false;
    if (fromBase != nullptr)
        found = DrawGoodsFromOrigin(marketGoods, fromBase, toBase, &good, &returnGood);
    else if (toBase != nullptr)
        found = DrawGoodsFromDestination(marketGoods, toBase, &good, &returnGood);
    if (!found)
    {
        if (marketGoods.empty())
            return;
        good = marketGoods[RandomIndex((int)marketGoods.size())];
    }

    desc->TradeGood = good;
    desc->ReturnGood = returnGood;
    if (good == NO_GOOD_ID)
        return;

    out->push_back(CargoPick(good, 1, 1.0f));
    FitCargoToHold(params->ShipArchID, out);
    for (CargoPick const& cargo : *out)
    {
        pub::SpaceObj::CargoDesc const entry = {cargo.GoodID, cargo.Count};
        params->Cargo.push_back(entry);
    }
}
