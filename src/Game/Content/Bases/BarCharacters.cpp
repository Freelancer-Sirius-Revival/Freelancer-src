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

#include <algorithm>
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

    // Draws again until a value fits. At least one must.
    template <typename T, typename FitsType>
    T const& PickFitting(std::vector<T> const& values, FitsType fits)
    {
        std::vector<T const*> candidates;
        candidates.reserve(values.size());
        for (T const& value : values)
            candidates.push_back(&value);

        typename std::vector<T const*>::const_iterator pick = PickRandom(candidates);
        while (!fits(**pick))
        {
            candidates.erase(pick);
            pick = PickRandom(candidates);
        }
        return **pick;
    }

    // False when the player has less than price.
    bool TakeCash(unsigned int playerID, int price)
    {
        int cash = 0;
        pub::Player::InspectCash(playerID, cash);
        if ((unsigned int)cash < (unsigned int)price)
            return false;
        pub::Player::AdjustCash(playerID, -price);
        return true;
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

    // Case-sensitive. False without a list.
    bool HasRole(std::vector<RTCScriptRole> const* roles, FixedString<32> const& name)
    {
        if (roles == nullptr)
            return false;
        for (RTCScriptRole const& role : *roles)
        {
            if (strcmp(role.Role.Data, name.Data) == 0)
                return true;
        }
        return false;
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

BarCharacterDesc::BarCharacterDesc(NpcCharacterDesc const& npc, unsigned int playerID,
                                   unsigned int roomID, int placement)
    : BarCharacterDesc()
{
    PlayerID = playerID;
    Affiliation = npc.Affiliation;
    IndividualName = npc.IndividualName;
    Appearance.CopyFrom(&npc.Appearance);
    Voice = npc.Voice;
    RoomID = roomID;
    Placement = placement;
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
        if (!TakeCash(state->GetPlayerID(), Know->Price))
            return false;
        state->AddRumor((unsigned int)Know->InfoIDs);
        return true;

    case BAR_OFFER_MISSION:
    {
        CBarMissionOffer* missionOffer = static_cast<CBarMissionOffer*>(Object);
        BarMissionOfferData const* data = &missionOffer->GetData();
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
        if (!TakeCash(state->GetPlayerID(), bribe->Price))
            return false;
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
bool BaseRoomState::FindCharacter(FixedString<32> const& role, unsigned int playerID,
                                  BarCharacterList::iterator* outCharacter)
{
    for (BarCharacterList::iterator it = Characters.begin(); it != Characters.end(); ++it)
    {
        if (_stricmp(role.Data, it->Role.Data) == 0 && playerID == it->PlayerID)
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
    BarCharacterList& characters = RoomStates[desc->RoomID].Characters;
    characters.push_front(character);
    return characters.begin();
}

// Retail: 0x06ea94c0
void CContentBase::RemoveBarCharacter(int /*sceneID*/, BarCharacterList::iterator character,
                                      std::vector<RTCScriptRole> const* keepRoles)
{
    if (--character->UseCount != 0)
        return;

    if (HasRole(keepRoles, character->Role))
        return;

    BaseRoomState& state = RoomStates.find(character->RoomID)->second;
    if (character->Offer.Kind != BAR_OFFER_NONE)
        character->SetBehavior(NO_BASE_DB_HANDLE);
    unsigned int characterID = character->CharacterID;
    pub::GF::CharacterDestroy(&characterID);
    state.Characters.erase(character);
}

// Retail: 0x06eac2f0
void BarScene::Release(std::vector<RTCScriptRole> const* keepRoles)
{
    if (!Characters.empty() && !HasRole(keepRoles, Characters.front()->Role))
        Characters.front()->SetBehavior(NO_BASE_DB_HANDLE);

    for (BarCharacterList::iterator character : Characters)
        Base->RemoveBarCharacter(SceneID, character, keepRoles);
    Characters.clear();

    // The room state is gone when the base was unloaded before the scene ended.
    BaseRoomState* state = Base->FindRoomState(RoomID);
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

// Helpers local to this file.
namespace
{
    // The description of the scene without its characters.
    void DescribeBarScene(CharacterEncounter const& script, unsigned int playerID,
                          unsigned int controllerID, CharacterBehaviorDescription* behavior)
    {
        behavior->Autoplay = (unsigned char)script.Autoplay;
        behavior->LocationID = (int)script.LocationID;
        behavior->RtcID = script.SequenceID;
        behavior->GenericScript = 0;
        behavior->BindSingleCharacter = 0;
        behavior->ApplySpatial = 1;

        behavior->AppendText(script.FindActionText(ENCOUNTER_ACTION_WALKUP), SCRIPT_ENTRY_PLAIN);
        behavior->AppendText(script.FindActionText(ENCOUNTER_ACTION_GREET), SCRIPT_ENTRY_PLAIN);
        behavior->AppendText(script.FindActionText(ENCOUNTER_ACTION_ACTION), SCRIPT_ENTRY_PLAIN);
        behavior->AppendText(script.FindActionText(ENCOUNTER_ACTION_OFFER), SCRIPT_ENTRY_PLAIN);
        behavior->AppendText(script.FindActionText(ENCOUNTER_ACTION_DECISION), SCRIPT_ENTRY_OFFER);
        behavior->AppendText(script.FindActionText(ENCOUNTER_ACTION_ACCEPT), SCRIPT_ENTRY_ACCEPT);
        behavior->AppendText(script.FindActionText(ENCOUNTER_ACTION_DECLINE), SCRIPT_ENTRY_DECLINE);

        bool const hasOffer = script.FindActionText(ENCOUNTER_ACTION_OFFER) != nullptr;
        behavior->StartRoomLocationID = script.StartRoomLocationID;
        behavior->IDArrayCount = 0;
        behavior->RelocateLocationID = script.RelocateLocationID;
        behavior->NameFmtStr.BeginMadLib((unsigned int)script.MissionTextID);
        behavior->DialogType = hasOffer ? DIALOG_MISSION : DIALOG_STORY;
        behavior->Filter = playerID;
        behavior->OfferID = controllerID;
        behavior->OfferKind = pub::Controller::MISSION_OFFER_CONTROLLER;
    }

    // A role without its own character must already be in the room.
    std::vector<RTCScriptRole const*> CollectSceneRoles(CharacterEncounter const& script,
                                                        BaseRoomState& roomState,
                                                        unsigned int playerID)
    {
        std::vector<RTCScriptRole const*> roles;
        roles.reserve(script.Roles.size());
        for (RTCScriptRole const& role : script.Roles)
        {
            BarCharacterList::iterator present;
            if (role.Character == nullptr &&
                (role.Role.Length == 0 || !roomState.FindCharacter(role.Role, playerID, &present)))
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: [Char] %s of a scene in room 0x%08x is not in "
                        "specific_npc.ini and not in the room; the character is left out\n",
                        __FILE__, __LINE__, role.Role.Data, script.LocationID);
                continue;
            }
            roles.push_back(&role);
        }
        return roles;
    }
} // namespace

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
    DescribeBarScene(*script, playerID, controllerID, &behavior);

    BaseRoomState& roomState = RoomStates[script->LocationID];
    for (int spot : script->ReservedSpots)
        roomState.AddLock(playerID, spot);
    scene.Placements.assign(script->ReservedSpots.begin(), script->ReservedSpots.end());

    std::vector<RTCScriptRole const*> const roles =
        CollectSceneRoles(*script, roomState, playerID);
    for (int index = (int)roles.size() - 1; index >= 0; --index)
    {
        RTCScriptRole const& role = *roles[index];
        BarCharacterList::iterator character;
        if (role.Role.Length != 0 && roomState.FindCharacter(role.Role, playerID, &character))
        {
            ++character->UseCount;
        }
        else
        {
            BarCharacterDesc desc(*role.Character, playerID, script->LocationID, role.Spot);
            desc.Role = role.Role.Data;
            desc.Fidget = role.Fidget.c_str();
            character = AddBarCharacter(&desc);
        }
        behavior.StringArray[index] = character->Role.Data;
        behavior.IDArray[index] = character->CharacterID;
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

// Helpers local to this file.
namespace
{
    // The offer stays empty when the player has no ship or no mission can be created.
    void MakeMissionOffer(BaseNpc const& npc, CContentPlayerState* player, BarOffer* out)
    {
        std::vector<BaseNpcMission>::const_iterator mission = PickRandom(npc.Missions);
        unsigned int shipID = 0;
        pub::Player::GetShipID(player->GetPlayerID(), shipID);
        if (mission == npc.Missions.end() || shipID == 0)
            return;

        BarMissionOfferData offerData;
        if (CreateBarMissionOffer(&*mission, player, player->GetBaseRecord()->BaseID,
                                  npc.Desc.Affiliation, &offerData))
        {
            out->Kind = BAR_OFFER_MISSION;
            out->Object = new CBarMissionOffer(&offerData);
        }
        else
        {
            offerData.Loader->ReleaseMission(offerData.Mission);
            offerData.Loader->Release();
        }
    }

    void MakeBribeOffer(BaseNpc const& npc, CContentPlayerState* player, BarOffer* out)
    {
        BaseNpcBribe const& pick = PickFitting(
            npc.Bribes, [player](BaseNpcBribe const& bribe) { return bribe.IsOffered(player); });

        CBarBribeOffer* bribe = new CBarBribeOffer;
        bribe->Discount = GetFeelingShortfall(player->GetReputation(), pick.Group,
                                              g_BarBribeTargetReputation);
        double const cost = (double)(unsigned int)pick.Cost;
        int const price = (int)(cost * bribe->Discount * BRIBE_PRICE_FACTOR);
        bribe->Price = (int)RoundRmMoney((unsigned int)price);
        bribe->Group = pick.Group;
        bribe->TextIDs = pick.TextIDs;
        GetFactionHostileGroups(bribe->Group, bribe->IDs, CBarBribeOffer::HOSTILE_GROUP_COUNT);
        out->Object = bribe;
        out->Kind = BAR_OFFER_BRIBE;
    }

    // The offer has no rumor when the weights add up to 0.
    void MakeRumorOffer(BaseNpc const& npc, CContentPlayerState* player, float feeling,
                        BarOffer* out)
    {
        std::vector<BarRumorChoice> choices;
        choices.reserve(npc.Rumors.size());
        for (BaseNpcRumor const& rumor : npc.Rumors)
        {
            unsigned int const weight = (unsigned int)rumor.GetWeight(player, feeling);
            if (weight != 0)
                choices.push_back({&rumor, (float)(double)weight});
        }
        std::vector<BarRumorChoice>::iterator const picked =
            PickByWeight(choices, &BarRumorChoice::Weight);
        out->Rumor = picked != choices.end() ? picked->Rumor : nullptr;
        out->Kind = BAR_OFFER_RUMOR;
    }
} // namespace

// The kind is drawn first, with only the strongest rumor counted; a rumor is then drawn among
// all that fit.
// Retail: 0x06ea8370
void BaseNpc::ChooseOffer(BarOffer* out, CContentPlayerState* player) const
{
    out->Kind = BAR_OFFER_NONE;

    float feeling = 0.0f;
    pub::Reputation::GetReputation(player->GetReputation(), Desc.Affiliation, feeling);
    auto const bribeFits = [player](BaseNpcBribe const& bribe) { return bribe.IsOffered(player); };
    auto const knowFits = [player, feeling](BaseNpcKnow const& know)
    {
        return know.IsOffered(player, feeling);
    };

    std::vector<BarOfferChoice> choices;
    bool const missionsEnabled = pub::SinglePlayer() ? g_BaseMissionTypesInSinglePlayer
                                                     : g_BaseMissionTypesInMultiplayer;
    if (missionsEnabled && !Missions.empty())
        choices.push_back({BAR_OFFER_MISSION, MISSION_OFFER_WEIGHT});
    if (std::any_of(Bribes.begin(), Bribes.end(), bribeFits))
        choices.push_back({BAR_OFFER_BRIBE, BRIBE_OFFER_WEIGHT});
    if (std::any_of(Knows.begin(), Knows.end(), knowFits))
        choices.push_back({BAR_OFFER_KNOW, KNOW_OFFER_WEIGHT});

    unsigned int bestRumor = 0;
    for (BaseNpcRumor const& rumor : Rumors)
        bestRumor = (std::max)(bestRumor, (unsigned int)rumor.GetWeight(player, feeling));
    if (bestRumor != 0)
        choices.push_back({BAR_OFFER_RUMOR, (float)(int)bestRumor});

    std::vector<BarOfferChoice>::iterator const chosen =
        PickByWeight(choices, &BarOfferChoice::Weight);
    if (chosen == choices.end())
        return;

    switch (chosen->Kind)
    {
    case BAR_OFFER_MISSION:
        MakeMissionOffer(*this, player, out);
        break;
    case BAR_OFFER_BRIBE:
        MakeBribeOffer(*this, player, out);
        break;
    case BAR_OFFER_KNOW:
        out->Know = &PickFitting(Knows, knowFits);
        out->Kind = BAR_OFFER_KNOW;
        break;
    case BAR_OFFER_RUMOR:
        MakeRumorOffer(*this, player, feeling, out);
        break;
    default:
        break;
    }
}
