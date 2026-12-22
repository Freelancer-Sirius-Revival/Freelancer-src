// The missions of bar characters and mission vendors declared in MissionVendorOffers.h.
//
// Retail: Content.dll.

#include "MissionVendorOffers.h"

#include "BaseDB.h"
#include "BaseSupport.h"
#include "NPCs/Cargo.h"
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"

#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

// Constants local to this file.
namespace
{
    constexpr int MAX_BAR_MISSION_ATTEMPTS = 5;
    // The vendor makes this many attempts per wanted offer, but at least
    // MIN_LAST_VENDOR_ATTEMPT + 1.
    constexpr unsigned int ATTEMPTS_PER_VENDOR_OFFER = 2;
    constexpr unsigned int MIN_LAST_VENDOR_ATTEMPT = 20;
} // namespace

// Retail: 0x06f041c0
bool __cdecl CreateBarMissionOffer(BaseNpcMission const* mission, CContentPlayerState* player,
                                   unsigned int baseID, unsigned int group,
                                   BarMissionOfferData* out)
{
    out->Type = mission->Type.Data;
    bool const loaderCreated = CreateRandomMissionLoader(mission->Type.Data, &out->Loader);

    RmMissionRequest request;
    request.PlayerID = player->GetPlayerID();
    request.OfferBase = baseID;
    request.OfferGroup = (int)group;

    // Only "no offer" is worth another attempt, which draws a new difficulty.
    int result = 0;
    for (int attempt = 0; attempt < MAX_BAR_MISSION_ATTEMPTS; ++attempt)
    {
        request.Difficulty = PickRmMissionDifficulty(player, mission->MinDifficulty,
                                                     mission->MaxDifficulty);
        if (0.0f == request.Difficulty)
            return false;
        result = out->Loader->CreateMission(&request, &out->Mission);
        if (result == RM_CREATE_OK || result == RM_CREATE_NO_ENEMY_GROUP || result == RM_CREATE_NO_OBJECTIVE)
            break;
    }

    if (!loaderCreated)
        return false;
    return result == RM_CREATE_OK;
}

// Types and helpers local to this file.
namespace
{
    // A reputation group and its weight.
    typedef std::pair<unsigned int, float> VendorFaction;

    // The factions with a mission_type that are not hostile to the player.
    // Retail: 0x06f042d0
    void __cdecl CollectVendorFactions(CContentBase* base, CContentPlayerState* state,
                                       WeightedVector<unsigned int>* factions)
    {
        std::vector<VendorFaction>& items = factions->Items;

        items.reserve(base->Factions.size());

        for (BaseFaction const& faction : base->Factions)
        {
            if (!faction.MissionTypes.empty())
                items.push_back(VendorFaction(faction.Group, faction.Weight));
        }

        std::vector<VendorFaction>::iterator faction = items.begin();
        while (faction != items.end())
        {
            FeelingMask const mask = GetVibeFeelingMask(faction->first, state->GetReputation());
            if (mask == FEELING_FRIENDLY || mask == FEELING_NEUTRAL)
                ++faction;
            else
                faction = items.erase(faction);
        }
    }

    // Adds up to count missions to out. Returns why out is empty: the last failure, or
    // MV_EMPTY_REASON_NONE when nothing was tried.
    // Retail: 0x06f04450
    MVEmptyReason __cdecl GenerateVendorMissions(std::vector<BarMissionOfferData>* out,
                                       CContentPlayerState* state, CContentBase* base,
                                       WeightedVector<unsigned int> const* factionList,
                                       int count)
    {
        std::vector<VendorFaction> const* factions = &factionList->Items;
        MVEmptyReason result = MV_EMPTY_REASON_NONE;

        out->reserve((size_t)(count >= 0 ? count : 0));

        if (!factions->empty())
        {
            // The last index is included.
            unsigned int lastAttempt = MIN_LAST_VENDOR_ATTEMPT;
            if ((unsigned int)(count * ATTEMPTS_PER_VENDOR_OFFER) >= MIN_LAST_VENDOR_ATTEMPT)
                lastAttempt = (unsigned int)(count * ATTEMPTS_PER_VENDOR_OFFER);
            unsigned int attempt = 0;

            RegisterRmDestSystem(state->GetSystemRecord()->GetSystemID());

            while (count != 0 && attempt <= lastAttempt)
            {
                VendorFaction const* const factionsEnd = factions->data() + factions->size();
                VendorFaction const* const picked = PickByWeight(
                    factions->data(), factionsEnd,
                    [](VendorFaction const& entry) { return entry.second; });
                if (picked == factionsEnd)
                {
                    ++attempt;
                    continue;
                }

                BaseFaction* faction = base->FindFaction(picked->first);
                BaseMissionType* const typesEnd =
                    faction->MissionTypes.data() + faction->MissionTypes.size();
                BaseMissionType* const pickedType = PickByWeight(
                    faction->MissionTypes.data(), typesEnd,
                    [](BaseMissionType const& entry) { return entry.Weight; });

                if (pickedType != typesEnd)
                {
                    BarMissionOfferData offer;
                    offer.Type = pickedType->Type.Data;

                    if (CreateRandomMissionLoader(offer.Type.Data, &offer.Loader))
                    {
                        RmMissionRequest request;
                        request.PlayerID = state->GetPlayerID();
                        request.OfferBase = base->BaseID;
                        request.OfferGroup = (int)picked->first;
                        request.Difficulty = PickRmMissionDifficulty(
                            state, pickedType->MinDifficulty, pickedType->MaxDifficulty);

                        bool kept = false;
                        if (0.0f == request.Difficulty)
                        {
                            if (result == MV_EMPTY_REASON_NONE)
                                result = MV_EMPTY_REASON_LEVEL;
                        }
                        else
                        {
                            int const code = offer.Loader->CreateMission(&request, &offer.Mission);
                            bool const created = code == RM_CREATE_OK;
                            if (code == RM_CREATE_NO_OBJECTIVE)
                                result = MV_EMPTY_REASON_TOO_MANY_PLAYERS;
                            else if (code != RM_CREATE_OK)
                                result = MV_EMPTY_REASON_CREATE_FAILED;
                            if (created)
                            {
                                // out takes over the loader.
                                out->insert(out->end(), 1, offer);
                                --count;
                                kept = true;
                            }
                        }

                        if (!kept)
                        {
                            offer.Loader->ReleaseMission(offer.Mission);
                            offer.Loader->Release();
                        }
                    }
                }

                ++attempt;
            }

            ReleaseRmDestSystems();
        }

        if (!out->empty())
            return MV_EMPTY_REASON_NONE;
        return result;
    }
} // namespace

// Retail: 0x06f04ab0
void MissionVendorOfferDescription::Init()
{
    BaseID = 0;
    OfferID = 0;
    OfferKind = 0;
    MissionClass = 0;
    Title.Reset();
    Description.Reset();
    Briefing.Reset();
    Reward = 0;
    Filter = 0;
}

// The reason is also reported when there are missions.
// Retail: 0x06f047e0
void __cdecl BuildMissionVendorOffers(CContentBase* base, BaseVisit* visit,
                                      CContentPlayerState* state)
{
    WeightedVector<unsigned int> factions;
    CollectVendorFactions(base, state, &factions);
    if (factions.Items.empty())
    {
        pub::GF::ReportWhyMissionVendorEmpty(state->GetPlayerID(), MV_EMPTY_REASON_REPUTATION);
        return;
    }

    std::vector<BarMissionOfferData> offers;
    int const range = base->VendorOffersMax - base->VendorOffersMin + 1;
    int const count = RandomIndex(range) + base->VendorOffersMin;
    MVEmptyReason const reason = GenerateVendorMissions(&offers, state, base, &factions, count);

    pub::GF::ReportWhyMissionVendorEmpty(state->GetPlayerID(), reason);

    for (BarMissionOfferData const& offer : offers)
    {
        MissionVendorOfferDescription desc;
        desc.Init();

        offer.Loader->GetOfferDescription(offer.Mission, &desc);
        desc.OfferKind = pub::Controller::MISSION_OFFER_VENDOR;
        desc.OfferID = state->AllocateVendorOfferID();

        // The record takes over the mission and the loader.
        BaseVendorOffer record;
        record.VendorHandle = pub::GF::MissionVendorOfferCreate(desc);
        record.OfferID = desc.OfferID;
        record.Data = offer;

        visit->VendorOffers.push_back(record);
    }
}

// Retail: 0x06f04a40
void __cdecl ClearMissionVendorOffers(BaseVisit* visit)
{
    for (BaseVendorOffer& offer : visit->VendorOffers)
    {
        pub::GF::MissionVendorOfferDestroy(&offer.VendorHandle);
        offer.Data.Loader->ReleaseMission(offer.Data.Mission);
        offer.Data.Loader->Release();
    }
    visit->VendorOffers.clear();
}
