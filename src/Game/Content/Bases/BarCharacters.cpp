// The bar characters, their offers and the bar scenes declared in BarCharacters.h, and the
// choice of an offer (BaseNpc::ChooseOffer).
//
// Retail: Content.dll.

#include "BarCharacters.h"

#include "BaseDB.h"
#include "BaseSupport.h"
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "NPCs/FactionProps.h"
#include "GenericScripts.h"
#include "MissionVendorOffers.h"
#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionGen.h"
#include "RTCScripts.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include "Server/Pub.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <utility>

int g_BarCharacterCount = 0;

// Types and helpers local to this file.
namespace
{
    int s_BarSceneNextID = 1;
    constexpr CostumeGender BAR_GENDER_UNSET = (CostumeGender)-1;

    // The chances of the offer kinds against each other; a rumor has its own weight.
    constexpr float MISSION_OFFER_WEIGHT = 30.0f;
    constexpr float BRIBE_OFFER_WEIGHT = 20.0f;
    constexpr float KNOW_OFFER_WEIGHT = 15.0f;

    // A bribe costs its cost times the missing reputation times this.
    constexpr double BRIBE_PRICE_FACTOR = 10.0;

    struct BarOfferChoice
    {
        BarOfferKind Kind;
        float Weight;
    };

    struct BarRumorChoice
    {
        BaseNpcRumor const* Rumor;
        float Weight;
    };

    // The end when the weights add up to 0.
    // Retail: 0x06eace60
    template <typename ChoiceType>
    typename std::vector<ChoiceType>::const_iterator PickWeighted(std::vector<ChoiceType> const& choices)
    {
        double sum = 0.0;
        for (ChoiceType const& choice : choices)
        {
            sum += choice.Weight;
        }
        float const sumF = (float)sum;
        if (sum == 0.0)
            return choices.end();

        float const pick = (float)((double)rand() *
                                              (double)(1.0f / 32768.0f) * sumF);
        double running = 0.0;
        for (typename std::vector<ChoiceType>::const_iterator it = choices.begin();
             it != choices.end(); ++it)
        {
            running += it->Weight;
            if (pick <= running)
                return it;
        }
        return choices.end();
    }

    // Does not call rand for a single value.
    template <typename T>
    typename std::vector<T>::const_iterator PickRandom(std::vector<T> const& values)
    {
        if (values.empty())
            return values.end();
        int count = (int)values.size();
        if (count - 1 == 0)
            return values.begin();
        return values.begin() + RandomIndex(count);
    }

    // base minus the feeling of reputation towards group. The feeling is 0 for an unknown
    // group.
    // Retail: 0x06f50ea0
    float GetFeelingShortfall(int reputation, unsigned int group, float base)
    {
        float feeling = 0.0f;
        pub::Reputation::GetReputation(reputation, group, feeling);
        return base - feeling;
    }
} // namespace

void BarOffer::ReleaseObject()
{
    if ((Kind == BAR_OFFER_MISSION || Kind == BAR_OFFER_BRIBE) && Object != nullptr)
        Object->Release();
}

BarOffer::BarOffer(BarOffer const& other)
    : Kind(other.Kind), Object(other.Object)
{
    if ((Kind == BAR_OFFER_MISSION || Kind == BAR_OFFER_BRIBE) && Object != nullptr)
        Object->AddRef();
}

// Retail: 0x06ea8cd0
BarOffer& BarOffer::operator=(BarOffer const& other)
{
    ReleaseObject();
    Object = nullptr;
    Kind = BAR_OFFER_NONE;
    Kind = other.Kind;
    Object = other.Object;
    if ((Kind == BAR_OFFER_MISSION || Kind == BAR_OFFER_BRIBE) && Object != nullptr)
        Object->AddRef();
    return *this;
}

CBarMissionOffer::CBarMissionOffer(BarMissionOfferData const* data)
{
    m_Data.Loader = data->Loader;
    m_Data.Mission = data->Mission;
    m_Data.Type = data->Type.Data;
}

// Retail: 0x06ea7b90
CBarMissionOffer::~CBarMissionOffer()
{
    if (m_Data.Loader != nullptr)
    {
        m_Data.Loader->ReleaseMission(m_Data.Mission);
        m_Data.Loader->Release();
        m_Data.Loader = nullptr;
    }
}

// Retail: 0x06ea7c30
BarOffer::~BarOffer()
{
    ReleaseObject();
}

// Retail: 0x06ea7bf0
BarCharacterDesc::BarCharacterDesc()
{
    PlayerID = 0;
    Appearance.PartIDs[COSTUME_HEAD] = 0;
    Appearance.PartIDs[COSTUME_BODY] = 0;
    Appearance.PartIDs[COSTUME_LEFT_HAND] = 0;
    Appearance.PartIDs[COSTUME_RIGHT_HAND] = 0;
    Appearance.AccessoryCount = 0;
    Placement = -1;
    Role.Clear();
    Fidget.Clear();
    Nickname.Clear();
}

BarCharacter::BarCharacter()
    : UseCount(1), Behavior(NO_BASE_DB_HANDLE), CharacterID(0), RoomID(0),
      Affiliation(NO_AFFILIATION), Placement(-1), PlayerID(0), Gender(BAR_GENDER_UNSET), Voice(0), TalkCount(0)
{
    Role.Clear();
    Nickname.Clear();
    ++g_BarCharacterCount;
}

// Retail: 0x06eb15b0
BarCharacter::BarCharacter(BarCharacter const& other)
    : UseCount(other.UseCount), Behavior(other.Behavior),
      CharacterID(other.CharacterID), RoomID(other.RoomID), Affiliation(other.Affiliation),
      Placement(other.Placement), Role(other.Role), PlayerID(other.PlayerID),
      Gender(other.Gender), Voice(other.Voice), Nickname(other.Nickname),
      TalkCount(other.TalkCount), Offer(other.Offer)
{
    ++g_BarCharacterCount;
}

// Retail: 0x06ea7c80
BarCharacter::~BarCharacter()
{
    --g_BarCharacterCount;
}

// Retail: 0x06ea7d20
void BarCharacter::Create(BarCharacterDesc const* desc)
{
    CharacterDescription character = {};
    character.RoomID = desc->RoomID;
    character.Cost.CopyFrom(&desc->Appearance);

    CostumeGender gender;
    pub::GF::GetCostumeSkeletonGender(character.Cost, gender);
    Gender = gender;

    character.NameIDs = (unsigned int)desc->IndividualName;
    character.FactionID = desc->Affiliation;

    if (desc->Fidget.Length == 0)
    {
        // Without a known posture the seated scripts are used.
        SetpointPosture posture = SETPOINT_POSTURE_UNSET;
        pub::GF::GetCharacterPlacementPosture(desc->RoomID, desc->Placement, posture);
        character.Script = PickFidgetScript(Gender, posture);
    }
    else
    {
        character.Script = desc->Fidget.Data;
    }

    character.BehaviorID = NO_BASE_DB_HANDLE;
    if (desc->Placement != -1)
        character.Location = pub::GF::GetCharacterPlacementName(desc->RoomID, desc->Placement);
    else
        character.Location = nullptr;
    character.VoiceID = desc->Voice;
    character.Filter = desc->PlayerID;
    CharacterID = pub::GF::CharacterCreate(character);

    PlayerID = desc->PlayerID;
    Affiliation = desc->Affiliation;
    RoomID = desc->RoomID;
    Placement = desc->Placement;
    Role = desc->Role.Data;
    Nickname = desc->Nickname;
    Voice = desc->Voice;
}

// Retail: 0x06ea7ce0
void BarCharacter::SetBehavior(unsigned long newBehavior)
{
    if (Behavior != NO_BASE_DB_HANDLE)
        pub::GF::CharacterBehaviorDestroy(&Behavior);
    pub::GF::CharacterSetBehavior(CharacterID, newBehavior);
    Behavior = newBehavior;
}

// Retail: 0x06ea7ef0
void BarCharacter::SetOffer(BarOffer const* newOffer)
{
    Offer = *newOffer;
}

// Retail: 0x06ea8d50
bool BarOffer::Accept(CContentPlayerState* state, BarCharacter* character)
{
    switch (Kind)
    {
    case BAR_OFFER_KNOW:
    {
        int cash = (int)reinterpret_cast<intptr_t>(state);
        pub::Player::InspectCash(state->GetPlayerID(), cash);
        if ((unsigned int)cash < (unsigned int)Know->Price)
            return false;
        pub::Player::AdjustCash(state->GetPlayerID(), -Know->Price);
        state->AddRumor((unsigned int)Know->InfoIDs);
        return true;
    }

    case BAR_OFFER_MISSION:
    {
        CBarMissionOffer* missionOffer = static_cast<CBarMissionOffer*>(Object);
        BarMissionOfferData const* data = &missionOffer->GetData();
        FmtStr unused;
        if (state->GetGroupLiveMission() == 0)
        {
            unsigned int controller = pub::Controller::Create(
                "content.dll", data->Type.Data, data->Mission, pub::Controller::ABOVE_NORMAL);
            state->JoinMissionAsGroup(controller, state->GetBaseRecord()->BaseID,
                                      &character->Nickname, false, 0);
            pub::Controller::MissionResponseMessage msg;
            msg.OfferID = controller;
            msg.Kind = pub::Controller::MISSION_OFFER_CONTROLLER;
            msg.Accepted = true;
            msg.PlayerID = state->GetPlayerID();
            pub::Controller::_SendMessage(controller, pub::Controller::Message::MISSION_RESPONSE, &msg);
        }
        return true;
    }

    case BAR_OFFER_BRIBE:
    {
        CBarBribeOffer* bribe = static_cast<CBarBribeOffer*>(Object);
        int cash = (int)reinterpret_cast<intptr_t>(character);
        pub::Player::InspectCash(state->GetPlayerID(), cash);
        if ((unsigned int)cash < (unsigned int)bribe->Price)
            return false;
        pub::Player::AdjustCash(state->GetPlayerID(), -bribe->Price);
        ApplyFactionReputationChange(state->GetReputation(), bribe->Discount, bribe->Group,
                                     true);
        RefreshMissionVendorOffers(state);
        return true;
    }

    default:
        return true;
    }
}

// Retail: 0x06eac160
bool BaseRoomState::HasLock(unsigned int playerID, int placement) const
{
    for (BarPlacementLock const& lock : Locks)
    {
        if (lock.PlayerID == playerID && lock.Placement == placement)
            return true;
    }
    return false;
}

// Retail: 0x06eac190
bool BaseRoomState::HasCharacter(unsigned int playerID, int placement) const
{
    for (BarCharacter const& character : Characters)
    {
        if (character.PlayerID == playerID && character.Placement == placement)
            return true;
    }
    return false;
}

// Retail: 0x06eac1c0
void BaseRoomState::AddLock(unsigned int playerID, int placement)
{
    for (BarPlacementLock& lock : Locks)
    {
        if (lock.PlayerID == playerID && lock.Placement == placement)
        {
            ++lock.Count;
            return;
        }
    }
    BarPlacementLock lock;
    lock.PlayerID = playerID;
    lock.Placement = placement;
    lock.Count = 1;
    Locks.push_back(lock);
}

// Retail: 0x06eac240
bool BaseRoomState::FindCharacter(FixedString<32> const* role, unsigned int playerID,
                                   BarCharacterList::iterator* outCharacter)
{
    for (BarCharacterList::iterator it = Characters.begin(); it != Characters.end(); ++it)
    {
        if (_stricmp(role->Data, it->Role.Data) == 0 && playerID == it->PlayerID)
        {
            *outCharacter = it;
            return true;
        }
    }
    return false;
}

// Retail: 0x06eac2a0
int BaseRoomState::CountCharacters(unsigned int playerID) const
{
    int count = 0;
    for (BarCharacter const& character : Characters)
    {
        if (character.PlayerID == playerID)
            ++count;
    }
    return count;
}

// Retail: 0x06ea9340
BarCharacterList::iterator CContentBase::AddBarCharacter(BarCharacterDesc const* desc)
{
    BarCharacter character;
    character.Create(desc);
    std::map<unsigned int, BaseRoomState>::iterator state =
        RoomStates.insert(std::pair<unsigned int const, BaseRoomState>(desc->RoomID,
                                                                        BaseRoomState())).first;
    state->second.Characters.push_front(character);
    return state->second.Characters.begin();
}

// Retail: 0x06ea94c0
void CContentBase::RemoveBarCharacter(int /*sceneID*/, BarCharacterList::iterator character,
                                      std::vector<RTCScriptRole> const* keepRoles)
{
    if (--character->UseCount != 0)
        return;

    if (keepRoles != nullptr)
    {
        for (RTCScriptRole const& keptRole : *keepRoles)
        {
            if (strcmp(keptRole.Role.Data, character->Role.Data) == 0)
                return;
        }
    }

    BaseRoomState& state = RoomStates.find(character->RoomID)->second;
    if (character->Offer.Kind != BAR_OFFER_NONE)
    {
        if (character->Behavior != NO_BASE_DB_HANDLE)
            pub::GF::CharacterBehaviorDestroy(&character->Behavior);
        pub::GF::CharacterSetBehavior(character->CharacterID, NO_BASE_DB_HANDLE);
        character->Behavior = NO_BASE_DB_HANDLE;
    }
    unsigned int characterID = character->CharacterID;
    pub::GF::CharacterDestroy(&characterID);
    state.Characters.erase(character);
}

// Retail: 0x06eac2f0
void BarScene::Release(std::vector<RTCScriptRole> const* keepRoles)
{
    bool keepFirst = false;
    // Case-sensitive.
    if (keepRoles != nullptr && keepRoles->begin() != keepRoles->end() &&
        Characters.begin() != Characters.end())
    {
        BarCharacterList::iterator first = *Characters.begin();
        for (RTCScriptRole const& keptRole : *keepRoles)
        {
            if (strcmp(first->Role.Data, keptRole.Role.Data) == 0)
            {
                keepFirst = true;
                break;
            }
        }
    }

    if (Characters.begin() != Characters.end() && !keepFirst)
    {
        BarCharacter& first = **Characters.begin();
        if (first.Behavior != NO_BASE_DB_HANDLE)
            pub::GF::CharacterBehaviorDestroy(&first.Behavior);
        pub::GF::CharacterSetBehavior(first.CharacterID, NO_BASE_DB_HANDLE);
        first.Behavior = NO_BASE_DB_HANDLE;
    }

    for (BarCharacterList::iterator character : Characters)
        Base->RemoveBarCharacter(SceneID, character, keepRoles);
    Characters.clear();

    // The room state is gone when the base was unloaded before the scene ended.
    BaseRoomState* state = Base->FindRoomState(&RoomID);
    if (state == nullptr)
    {
        Placements.clear();
        return;
    }

    for (int placement : Placements)
    {
        for (std::list<BarPlacementLock>::iterator lock = state->Locks.begin();
             lock != state->Locks.end(); ++lock)
        {
            if (lock->PlayerID == PlayerID && lock->Placement == placement)
            {
                if (--lock->Count == 0)
                    state->Locks.erase(lock);
                break;
            }
        }
    }
    Placements.clear();
}

// The roles are handled in reverse order, so the behavior of the first one knows all
// characters.
// Retail: 0x06ea9640
int CContentBase::CreateBarScene(CharacterEncounter const* script, unsigned int playerID,
                                 unsigned int controllerID)
{
    int const sceneID = s_BarSceneNextID++;

    BarScene scene;
    scene.Base = this;
    scene.SceneID = sceneID;
    scene.PlayerID = playerID;
    scene.RoomID = script->LocationID;
    g_BarSceneBases.insert(std::pair<int const, CContentBase*>(sceneID, this));

    CharacterBehaviorDescription behavior;
    behavior.Autoplay = (unsigned char)script->Autoplay;
    behavior.LocationID = (int)script->LocationID;
    behavior.RtcID = script->SequenceID;
    behavior.GenericScript = 0;
    behavior.BindSingleCharacter = 0;
    behavior.ApplySpatial = 1;

    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_WALKUP), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_GREET), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_ACTION), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_OFFER), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_DECISION), SCRIPT_ENTRY_OFFER);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_ACCEPT), SCRIPT_ENTRY_ACCEPT);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_DECLINE), SCRIPT_ENTRY_DECLINE);

    behavior.StartRoomLocationID = script->StartRoomLocationID;
    behavior.IDArrayCount = 0;
    behavior.RelocateLocationID = script->RelocateLocationID;
    behavior.NameFmtStr.BeginMadLib((unsigned int)script->MissionTextID);
    behavior.DialogType = script->FindActionText(ENCOUNTER_ACTION_OFFER) != nullptr ? DIALOG_MISSION : DIALOG_STORY;
    behavior.Filter = playerID;
    behavior.OfferID = controllerID;
    behavior.OfferKind = pub::Controller::MISSION_OFFER_CONTROLLER;

    BaseRoomState* roomState =
        &RoomStates.insert(std::pair<unsigned int const, BaseRoomState>(script->LocationID,
                                                                         BaseRoomState()))
             .first->second;

    scene.Placements.reserve(script->ReservedSpots.size());
    for (int spot : script->ReservedSpots)
    {
        roomState->AddLock(playerID, spot);
        scene.Placements.push_back(spot);
    }

    // A role without its own character must already be in the room.
    std::vector<RTCScriptRole const*> roles;
    roles.reserve(script->Roles.size());
    for (RTCScriptRole const& role : script->Roles)
    {
        BarCharacterList::iterator present;
        if (role.Character == nullptr &&
            (role.Role.Length == 0 || !roomState->FindCharacter(&role.Role, playerID, &present)))
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: [Char] %s of a scene in room 0x%08x is not in "
                    "specific_npc.ini and not in the room; the character is left out\n",
                    __FILE__, __LINE__, role.Role.Data, script->LocationID);
            continue;
        }
        roles.push_back(&role);
    }

    for (int index = (int)roles.size() - 1; index >= 0; --index)
    {
        RTCScriptRole const* role = roles[index];
        BarCharacterList::iterator character;
        bool found = false;
        if (role->Role.Length != 0)
            found = roomState->FindCharacter(&role->Role, playerID, &character);

        if (found)
        {
            ++character->UseCount;
            behavior.StringArray[index] = character->Role.Data;
            behavior.IDArray[index] = character->CharacterID;
        }
        else
        {
            BarCharacterDesc desc;
            NpcCharacterDesc const* npc = role->Character;
            desc.PlayerID = playerID;
            desc.IndividualName = npc->IndividualName;
            desc.Affiliation = npc->Affiliation;
            desc.Appearance.CopyFrom(&npc->Appearance);
            desc.RoomID = script->LocationID;
            desc.Voice = npc->Voice;
            desc.Placement = role->Spot;
            desc.Role = role->Role.Data;
            desc.Fidget = role->Fidget.c_str();

            BarCharacter newCharacter;
            newCharacter.Create(&desc);
            behavior.StringArray[index] = role->Role.Data;
            behavior.IDArray[index] = newCharacter.CharacterID;
            BaseRoomState& state = RoomStates[script->LocationID];
            state.Characters.push_front(newCharacter);
            character = state.Characters.begin();
        }

        ++behavior.IDArrayCount;
        if (index == 0)
        {
            // The first character plays the scene and loses its offer.
            unsigned long const handle = pub::GF::CharacterBehaviorCreate(behavior);
            character->Offer = BarOffer();
            character->SetBehavior(handle);
        }
        else if (character->Offer.Kind == BAR_OFFER_NONE)
        {
            character->SetBehavior(NO_BASE_DB_HANDLE);
        }
        scene.Characters.insert(scene.Characters.begin(), character);
    }

    BarScenes.push_back(scene);
    return sceneID;
}

// Retail: 0x06ea9fc0
void CContentBase::RemoveBarScene(int sceneID, std::vector<RTCScriptRole> const* keepRoles)
{
    for (std::list<BarScene>::iterator scene = BarScenes.begin(); scene != BarScenes.end();
         ++scene)
    {
        if (scene->SceneID == sceneID)
        {
            scene->Release(keepRoles);
            BarScenes.erase(scene);
            break;
        }
    }
    g_BarSceneBases.erase(sceneID);
}

// Retail: 0x06ea95e0
bool CContentBase::FindBarCharacter(BarCharacterList::iterator* outCharacter,
                                    BaseRoomState** outRoomState, unsigned int characterID)
{
    for (auto& [roomID, state] : RoomStates)
    {
        for (BarCharacterList::iterator it = state.Characters.begin();
             it != state.Characters.end(); ++it)
        {
            if (it->CharacterID == characterID)
            {
                *outCharacter = it;
                *outRoomState = &state;
                return true;
            }
        }
    }
    return false;
}

// The kind is drawn first, with only the strongest rumor counted; a rumor is then drawn among
// all that fit.
// Retail: 0x06ea8370
void BaseNpc::ChooseOffer(BarOffer* out, CContentPlayerState* player) const
{
    out->Kind = BAR_OFFER_NONE;
    std::vector<BarOfferChoice> choices;
    choices.reserve(5);

    bool missionsEnabled;
    if (!pub::SinglePlayer() && g_BaseMissionTypesInMultiplayer)
        missionsEnabled = true;
    else
        missionsEnabled = pub::SinglePlayer() && g_BaseMissionTypesInSinglePlayer;
    if (missionsEnabled && !Missions.empty())
    {
        BarOfferChoice choice;
        choice.Kind = BAR_OFFER_MISSION;
        choice.Weight = MISSION_OFFER_WEIGHT;
        choices.push_back(choice);
    }

    float feeling = 0.0f;
    int reputation = player->GetReputation();
    pub::Reputation::GetReputation(reputation, Desc.Affiliation, feeling);

    for (BaseNpcBribe const& bribe : Bribes)
    {
        if (!bribe.IsOffered(player))
            continue;

        BarOfferChoice choice;
        choice.Kind = BAR_OFFER_BRIBE;
        choice.Weight = BRIBE_OFFER_WEIGHT;
        choices.push_back(choice);
        break;
    }

    for (BaseNpcKnow const& know : Knows)
    {
        if (!know.IsOffered(player, feeling))
            continue;

        BarOfferChoice choice;
        choice.Kind = BAR_OFFER_KNOW;
        choice.Weight = KNOW_OFFER_WEIGHT;
        choices.push_back(choice);
        break;
    }

    unsigned int bestRumor = 0;
    for (BaseNpcRumor const& rumor : Rumors)
    {
        unsigned int weight = (unsigned int)rumor.GetWeight(player, feeling);
        if (weight > bestRumor)
            bestRumor = weight;
    }
    if (bestRumor != 0)
    {
        BarOfferChoice choice;
        choice.Kind = BAR_OFFER_RUMOR;
        choice.Weight = (float)(int)bestRumor;
        choices.insert(choices.end(), 1, choice);
    }

    if (choices.empty())
        return;

    std::vector<BarOfferChoice>::const_iterator chosen = PickWeighted(choices);
    if (chosen == choices.end())
        return;

    switch (chosen->Kind)
    {
    case BAR_OFFER_MISSION:
    {
        std::vector<BaseNpcMission>::const_iterator mission = PickRandom(Missions);
        unsigned int playerID = player->GetPlayerID();
        unsigned int shipID = 0;
        pub::Player::GetShipID(playerID, shipID);
        if (mission == Missions.end() || shipID == 0)
            break;

        BarMissionOfferData offerData;
        if (CreateBarMissionOffer(&*mission, player, player->GetBaseRecord()->BaseID,
                                  Desc.Affiliation, &offerData))
        {
            out->Kind = BAR_OFFER_MISSION;
            out->Object = new CBarMissionOffer(&offerData);
        }
        else
        {
            offerData.Loader->ReleaseMission(offerData.Mission);
            offerData.Loader->Release();
        }
        break;
    }
    case BAR_OFFER_BRIBE:
    {
        // Draws again until a bribe fits. At least one does, else the kind could not be drawn.
        std::vector<BaseNpcBribe> candidates(Bribes);
        std::vector<BaseNpcBribe>::const_iterator pick = PickRandom(candidates);
        while (!pick->IsOffered(player))
        {
            candidates.erase(candidates.begin() + (pick - candidates.cbegin()));
            pick = PickRandom(candidates);
        }

        CBarBribeOffer* bribe = new CBarBribeOffer;
        out->Object = bribe;
        bribe->Discount = GetFeelingShortfall(player->GetReputation(), pick->Group,
                                              g_BarBribeTargetReputation);
        double const cost = (double)(unsigned int)pick->Cost;
        bribe->Price = (int)(cost * bribe->Discount * BRIBE_PRICE_FACTOR);
        bribe->Price = (int)RoundRmMoney((unsigned int)bribe->Price);
        bribe->Group = pick->Group;
        bribe->TextIDs = pick->TextIDs;
        GetFactionHostileGroups(bribe->Group, bribe->IDs, CBarBribeOffer::HOSTILE_GROUP_COUNT);
        out->Kind = BAR_OFFER_BRIBE;
        break;
    }
    case BAR_OFFER_KNOW:
    {
        // As for bribes. Of equal entries the first one in Knows is used.
        std::vector<BaseNpcKnow> candidates(Knows);
        std::vector<BaseNpcKnow>::const_iterator pick = PickRandom(candidates);
        while (!pick->IsOffered(player, feeling))
        {
            candidates.erase(candidates.begin() + (pick - candidates.cbegin()));
            pick = PickRandom(candidates);
        }
        std::vector<BaseNpcKnow>::const_iterator match = Knows.begin();
        for (; match != Knows.end(); ++match)
        {
            if (match->Price == pick->Price && match->InfoIDs == pick->InfoIDs &&
                match->OfferIDs == pick->OfferIDs && match->RepLevel == pick->RepLevel)
                break;
        }
        out->Know = Knows.data() + (match - Knows.begin());
        out->Kind = BAR_OFFER_KNOW;
        break;
    }
    case BAR_OFFER_RUMOR:
    {
        std::vector<BarRumorChoice> rumorChoices;
        rumorChoices.reserve(Rumors.size());
        for (BaseNpcRumor const& rumor : Rumors)
        {
            int weight = rumor.GetWeight(player, feeling);
            if (weight == 0)
                continue;

            BarRumorChoice choice;
            choice.Rumor = &rumor;
            choice.Weight = (float)(double)(unsigned int)weight;
            rumorChoices.insert(rumorChoices.end(), choice);
        }
        std::vector<BarRumorChoice>::const_iterator rumor = PickWeighted(rumorChoices);
        out->Rumor = (rumor != rumorChoices.end()) ? rumor->Rumor : nullptr;
        out->Kind = BAR_OFFER_RUMOR;
        break;
    }
    default:
        break;
    }
}
