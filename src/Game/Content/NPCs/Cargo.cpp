// Which NPC ships and factions fit an encounter, feelings between factions, and the goods in the
// hold of an NPC ship.
//
// Retail: Content.dll.

#include "Cargo.h"

#include "Bases/BaseDB.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "Encounters/EncounterParameters.h"
#include "FactionProps.h"
#include "Guides/Guides.h"
#include "ContentNpcShip.h"
#include "NpcArchetypes.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"

#include <cstdlib>

// Helpers local to this file.
namespace
{
    // From this feeling on a faction is friendly. Below it, and above s_NeutralFeelingFloor, it
    // is neutral.
    float s_FriendlyFeeling = 0.2f;
    float s_NeutralFeelingFloor = -0.2f;

    const DecompExtended::Key FEELING_KEYS[] = {
        DecompExtended::Float("Reputation", "friendly_threshold", &s_FriendlyFeeling, 0.2f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation at or above which one faction counts as friendly to "
                            "another: job board offers, encounter factions, random encounter "
                            "and trade lane attack hostility.")
            .Range(-1.0, 1.0),
        DecompExtended::Float("Reputation", "hostile_threshold", &s_NeutralFeelingFloor, -0.2f,
                            DecompExtended::SIDE_SERVER, "reputation",
                            "Reputation at or below which one faction counts as hostile to "
                            "another for the same choices (between it and friendly_threshold: "
                            "neutral); keep it below friendly_threshold.")
            .Range(-1.0, 1.0),
    };

    DecompExtended::Registration s_FeelingKeysRegistration(FEELING_KEYS);

    FeelingMask GetFeelingMask(float feeling)
    {
        if (feeling >= s_FriendlyFeeling)
            return FEELING_FRIENDLY;
        if (feeling > s_NeutralFeelingFloor)
            return FEELING_NEUTRAL;
        return FEELING_HOSTILE;
    }
} // namespace

// Retail: 0x06f350f0
FeelingMask __cdecl GetFactionFeelingMask(ReputationGroupID fromGroup, ReputationGroupID toGroup)
{
    float feeling = 0.0f;
    pub::Reputation::GetReputation(fromGroup, toGroup, feeling);
    return GetFeelingMask(feeling);
}

// Retail: 0x06f35140
FeelingMask __cdecl GetVibeFeelingMask(ReputationGroupID group, int vibeHandle)
{
    float feeling = 0.0f;
    pub::Reputation::GetReputation(vibeHandle, group, feeling);
    return GetFeelingMask(feeling);
}

// Retail: 0x06f35190
void __cdecl GetHostileFactionShares(WeightedVector<ReputationGroupID> const* factions,
                                     ReputationGroupID group, float* outHostileFrom,
                                     float* outHostileTo)
{
    if (factions->Items.empty())
    {
        *outHostileFrom = 0.0f;
        *outHostileTo = 0.0f;
        return;
    }
    float hostileFrom = 0.0f;
    float hostileTo = 0.0f;
    float total = 0.0f;
    for (auto const& [factionID, weight] : factions->Items)
    {
        float feeling = 0.0f;
        pub::Reputation::GetReputation(group, factionID, feeling);
        if ((GetFeelingMask(feeling) & FEELING_HOSTILE) != 0)
            hostileFrom = hostileFrom + weight;
        float back = 0.0f;
        pub::Reputation::GetReputation(factionID, group, back);
        if ((GetFeelingMask(back) & FEELING_HOSTILE) != 0)
            hostileTo = hostileTo + weight;
        total = total + weight;
    }
    double const scale = 1.0 / (double)total;
    *outHostileFrom = (float)((double)hostileFrom * scale);
    *outHostileTo = (float)(scale * (double)hostileTo);
}

// Retail: 0x06f35310
void __cdecl GetNpcArchFactions(std::vector<unsigned int> const& npcArchs,
                                std::vector<ReputationGroupID>* out)
{
    std::vector<ReputationGroupID> const* const groups = GetFactionGroups();
    out->clear();
    for (ReputationGroupID group : *groups)
    {
        CFactionProps const* const props = GetFactionProps(group);
        if (props == nullptr)
            continue;
        bool all = true;
        for (unsigned int npcArchID : npcArchs)
        {
            if (!Contains(props->NpcShips, npcArchID))
            {
                all = false;
                break;
            }
        }
        if (all)
            AppendUnique(out, group);
    }
}

// Retail: 0x06f35400
void __cdecl GetNpcClassFactions(std::vector<unsigned int> const& classIDs,
                                 std::vector<ReputationGroupID>* out)
{
    std::vector<ReputationGroupID> const* const groups = GetFactionGroups();
    out->clear();
    for (ReputationGroupID group : *groups)
    {
        CFactionProps const* const props = GetFactionProps(group);
        for (unsigned int npcArchID : props->NpcShips)
        {
            NpcShipArch const* const arch = FindNpcShipArch(npcArchID, &g_NpcShipArchs);
            bool const shared = !IntersectIDs(classIDs, arch->NpcClasses).empty();
            if (shared)
            {
                AppendUnique(out, group);
                break;
            }
        }
    }
}

// Retail: 0x06f35540
void __cdecl GetShipLineFactions(EncounterShip const* ship, std::vector<ReputationGroupID>* out)
{
    std::vector<ReputationGroupID> const* const groups = GetFactionGroups();
    out->clear();
    for (ReputationGroupID group : *groups)
    {
        CFactionProps const* const props = GetFactionProps(group);
        for (unsigned int npcArchID : props->NpcShips)
        {
            NpcShipArch const* const arch = FindNpcShipArch(npcArchID, &g_NpcShipArchs);
            if (NpcArchFitsShipLine(ship, arch))
            {
                AppendUnique(out, group);
                break;
            }
        }
    }
}

// Retail: 0x06f35640
bool __cdecl NpcArchFitsShipLine(EncounterShip const* ship, NpcShipArch const* arch)
{
    for (unsigned int classID : ship->ShipClasses)
    {
        std::vector<unsigned int> const* const members = FindShipClass(classID);
        if (members == nullptr)
        {
            if (Contains(arch->NpcClasses, classID))
                continue;
            std::map<GameArchetypeID, std::vector<unsigned int>>::const_iterator properties =
                g_RmShipMissionProperties.find(arch->ShipArchetype);
            if (properties != g_RmShipMissionProperties.end() &&
                Contains(properties->second, classID))
                continue;
            return false;
        }
        bool hasMember = false;
        for (unsigned int member : *members)
        {
            if (Contains(arch->NpcClasses, member))
            {
                hasMember = true;
                break;
            }
        }
        if (!hasMember)
            return false;
    }
    return true;
}

// Retail: 0x06f35740
bool __cdecl FactionHasNpcClass(ReputationGroupID group, std::vector<unsigned int> const& classIDs)
{
    bool result = false;
    CFactionProps const* const props = GetFactionProps(group);
    if (props == nullptr)
        return result;
    for (unsigned int npcArchID : props->NpcShips)
    {
        for (unsigned int classID : classIDs)
        {
            NpcShipArch const* const arch = FindNpcShipArch(npcArchID, &g_NpcShipArchs);
            if (arch != nullptr && Contains(arch->NpcClasses, classID))
            {
                result = true;
                break;
            }
        }
    }
    return result;
}

// Retail: 0x06f357d0
void __cdecl GetFactionShipLineArchs(ReputationGroupID group, EncounterShip const* ship,
                                     std::list<NpcShipArch*>* out)
{
    out->clear();
    CFactionProps const* const props = GetFactionProps(group);
    for (unsigned int npcArchID : props->NpcShips)
    {
        NpcShipArch* const arch = FindNpcShipArch(npcArchID, &g_NpcShipArchs);
        if (NpcArchFitsShipLine(ship, arch))
            out->push_back(arch);
    }
}

// With a positive level only archetypes within one level of it are drawn. If there is none, the
// closest one is used.
// Retail: 0x06f35890
NpcShipArch* __cdecl PickFactionShipLineArch(ReputationGroupID group, EncounterShip const* ship,
                                              int level)
{
    std::list<NpcShipArch*> candidates;
    NpcShipArch* closest = nullptr;
    if (GetFactionProps(group) != nullptr)
    {
        candidates.clear();
        CFactionProps const* const props = GetFactionProps(group);
        for (unsigned int npcArchID : props->NpcShips)
        {
            NpcShipArch* const arch = FindNpcShipArch(npcArchID, &g_NpcShipArchs);
            if (NpcArchFitsShipLine(ship, arch))
                candidates.push_back(arch);
        }

        std::list<NpcShipArch*>::iterator it = candidates.begin();
        while (it != candidates.end())
        {
            if (level <= 0)
            {
                ++it;
                continue;
            }
            int const archLevel = (*it)->GetLevel();
            bool const keep = archLevel >= level - 1 && archLevel <= level + 1;
            if (closest == nullptr || abs(level - archLevel) < abs(level - closest->GetLevel()))
                closest = *it;
            if (keep)
                ++it;
            else
                it = candidates.erase(it);
        }

        if (closest != nullptr && candidates.empty())
            candidates.push_back(closest);
    }

    int const count = (int)candidates.size();
    if (count == 0)
        return closest;
    int index = 0;
    if (count - 1 != 0)
        index = RandomIndex(count);
    std::list<NpcShipArch*>::iterator picked = candidates.begin();
    for (int step = index; step != 0; --step)
        ++picked;
    if (picked == candidates.end())
        return closest;
    return *picked;
}

// Retail: 0x06f36cf0
CargoPick::CargoPick(BaseCommodity const* entry, float weight)
    : GoodID(entry->GoodID)
    , Count(entry->Count)
    , Weight(weight)
{
}

// Constants local to this file.
namespace
{
    // The part of the hold that NPC ships fill.
    constexpr double CARGO_HOLD_FILL_FRACTION = 0.8;
} // namespace

// Helpers local to this file.
namespace
{
    unsigned int FtolLow(double value)
    {
        return (unsigned int)(long long)value;
    }

    // 0 counts as 1.
    float CargoWeightOf(unsigned int count)
    {
        unsigned int const weight = count == 0 ? 1 : count;
        return (float)(double)weight;
    }

    // The picks whose good is in market.
    void MatchCargoPicks(std::vector<BaseCommodity> const& market,
                         std::vector<CargoPick> const& picks, std::vector<CargoPick>* out)
    {
        std::vector<CargoPick> const picksCopy(picks);
        std::vector<BaseCommodity> const marketCopy(market);
        for (BaseCommodity const& entry : marketCopy)
        {
            for (CargoPick const& pick : picksCopy)
            {
                if (entry.GoodID == pick.GoodID)
                    out->insert(out->end(), pick);
            }
        }
    }
} // namespace

// Retail: 0x06f35bf0
void __cdecl FitCargoToHold(GameArchetypeID shipArchID, std::vector<CargoPick>* cargo)
{
    unsigned int holdSize = 0;
    pub::GetCargoHoldSize(shipArchID, holdSize);
    unsigned int freeSpace = FtolLow((double)holdSize * CARGO_HOLD_FILL_FRACTION);

    unsigned int totalWeight = 0;
    for (CargoPick const& pick : *cargo)
    {
        totalWeight = FtolLow((double)totalWeight + pick.Weight);
        if (pick.Count == 0)
            continue;
        float volume = 0.0f;
        float mass;
        pub::GetGoodProperties(pick.GoodID, volume, mass);
        unsigned int const used = FtolLow((double)pick.Count * volume);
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
                it->Count = FtolLow((double)share / volume);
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
    double sum = 0.0;
    for (CargoPick const& pick : picks)
        sum += pick.Weight;
    float const total = (float)sum;
    if (picks.empty() || total == 0.0f)
        return &picks.back();

    float const roll = (float)((double)rand() * 3.0517578125e-05f * total);
    double running = 0.0;
    for (CargoPick const& pick : picks)
    {
        running += pick.Weight;
        if (roll <= running)
            return &pick;
    }
    return &picks.back();
}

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

    int attempt = 0;
    do
    {
        ++attempt;
        ReputationGroupID faction = params->ReputationHandle->GetAffiliation();
        CFactionProps const* const props = GetFactionProps(faction);
        // A ship without a reputation belongs to no faction.
        if (props == nullptr)
            return;
        bool picked = false;
        TradeGoodID good = NO_GOOD_ID;
        TradeGoodID returnGood = NO_GOOD_ID;

        if (fromBase != nullptr)
        {
            std::vector<BaseCommodity> fromSale;
            fromBase->GetCommoditiesForSale(&fromSale);
            std::vector<CargoPick> fromSalePicks;
            FilterCargoPicks(props->MarketGoods, fromSale, &fromSalePicks);
            std::vector<BaseCommodity> toDemand;
            if (toBase != nullptr)
                toBase->GetCommoditiesInDemand(&toDemand);
            std::vector<CargoPick> trade;
            MatchCargoPicks(toDemand, fromSalePicks, &trade);
            if (!trade.empty())
            {
                picked = true;
                good = PickWeightedCargo(trade)->GoodID;
            }
            else
            {
                std::vector<BaseCommodity> fromDemand;
                fromBase->GetCommoditiesInDemand(&fromDemand);
                std::vector<CargoPick> fromDemandPicks;
                FilterCargoPicks(props->MarketGoods, fromDemand, &fromDemandPicks);
                std::vector<CargoPick> resale;
                MatchCargoPicks(toDemand, fromDemandPicks, &resale);
                if (!resale.empty())
                {
                    picked = true;
                    good = PickWeightedCargo(resale)->GoodID;
                }
                else
                {
                    std::vector<BaseCommodity> toSale;
                    std::vector<CargoPick> toSalePicks;
                    bool returnPicked = false;
                    if (toBase != nullptr)
                    {
                        toBase->GetCommoditiesForSale(&toSale);
                        FilterCargoPicks(props->MarketGoods, toSale, &toSalePicks);
                        if (!toSalePicks.empty())
                        {
                            picked = true;
                            returnGood = PickWeightedCargo(toSalePicks)->GoodID;
                            returnPicked = true;
                        }
                    }
                    if (!returnPicked)
                    {
                        if (!fromSalePicks.empty())
                        {
                            picked = true;
                            good = PickWeightedCargo(fromSalePicks)->GoodID;
                        }
                        else if (!fromDemandPicks.empty())
                        {
                            picked = true;
                            good = PickWeightedCargo(fromDemandPicks)->GoodID;
                        }
                    }
                }
            }
        }
        else if (toBase != nullptr)
        {
            std::vector<BaseCommodity> toSale;
            toBase->GetCommoditiesForSale(&toSale);
            std::vector<CargoPick> toSalePicks;
            FilterCargoPicks(props->MarketGoods, toSale, &toSalePicks);
            if (!toSalePicks.empty())
            {
                picked = true;
                returnGood = PickWeightedCargo(toSalePicks)->GoodID;
            }
            else
            {
                std::vector<BaseCommodity> toDemand;
                toBase->GetCommoditiesInDemand(&toDemand);
                std::vector<CargoPick> toDemandPicks;
                FilterCargoPicks(props->MarketGoods, toDemand, &toDemandPicks);
                if (!toDemandPicks.empty())
                {
                    picked = true;
                    good = PickWeightedCargo(toDemandPicks)->GoodID;
                }
            }
        }

        if (!picked)
        {
            if (props->MarketGoods.empty())
                continue;
            int const count = (int)props->MarketGoods.size();
            good = props->MarketGoods[RandomIndex(count)];
        }

        desc->TradeGood = good;
        desc->ReturnGood = returnGood;
        if (good == NO_GOOD_ID)
            continue;

        CargoPick const pick(good, 1, 1.0f);
        out->insert(out->end(), pick);
        FitCargoToHold(params->ShipArchID, out);
        for (CargoPick const& cargo : *out)
        {
            pub::SpaceObj::CargoDesc const entry = {cargo.GoodID, cargo.Count};
            params->Cargo.insert(params->Cargo.end(), entry);
        }
    } while (attempt < 1);
}
