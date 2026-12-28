// The script mission and its trigger engine declared in MissionScript.h: loading of the
// mission ini and [Trigger] sections, trigger dispatch, mission state changes, RTC scripts and
// the mission save and load.
//
// Retail: Content.dll.

#include "MissionScript.h"
#include "Core/StaticIDs.h"
#include "Core/DefaultID.h"
#include "Bases/BaseDB.h"
#include "Core/ContentFileNames.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "MissionAct.h"
#include "MissionCorrections.h"
#include "MissionNag.h"
#include "MissionCnd.h"
#include "MissionDialogs.h"
#include "MissionObjList.h"
#include "Core/ContentRef.h"
#include "NPCs/ContentShipBase.h"
#include "SpaceSupport/DockQueues.h"
#include "NPCs/NpcArchetypes.h"
#include "NPCs/PilotPersonalities.h"
#include "SpaceSupport/SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "RandomMissions/RandomMissionOffer.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"
#include "DACOM/DACOM.h"
#include "Common/DecompExtended.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <string.h>
#include <windows.h>

using pub::Controller::Message;
using pub::Controller::ReadMessage;

bool g_MissionScanClamp = false;

// Constants local to this file.
namespace
{
    constexpr unsigned int MISSION_SUCCESS_STRID = 0x4cf;            // "Mission result: success"
    constexpr unsigned int MISSION_FAILURE_STRID = 0x412;            // "Mission result: failure"
    constexpr unsigned int ATTACKED_FRIENDLY_STRID = 0x5460;         // "You have attacked a friendly object."
    constexpr unsigned int GUIDE_NOT_FOLLOWED_STRID = 0x5462;        // "You failed to follow your guide."
    constexpr unsigned int ATTACKED_NEUTRAL_STRID = 0x5463;          // "You have attacked a neutral object."
    constexpr unsigned int REP_CHANGE_TITLE_STRID = 0x54c4;          // "Change reputation?"
    constexpr unsigned int REP_CHANGE_TEXT_STRID = 0x54c5;           // "Your reputation will need to be changed ..."

    // CheckFriendlyFire fails the mission when the player attacks a friendly or neutral object.
    bool s_FailOnFriendlyFire = true;

    const DecompExtended::Key MISSION_SCRIPT_KEYS[] = {
        DecompExtended::Bool("Missions", "fail_on_friendly_fire", &s_FailOnFriendlyFire, true,
                           DecompExtended::SIDE_SERVER,
                           "A story mission fails when the player attacks a friendly or neutral "
                           "object the mission does not exempt."),
    };

    DecompExtended::Registration s_MissionScriptKeysRegistration(MISSION_SCRIPT_KEYS);
} // namespace

// Types and helpers local to this file.
namespace
{
    template <class T>
    std::unique_ptr<CCnd> NewTriggerCondition(CMissionScript* mission)
    {
        return std::make_unique<T>(mission);
    }

    template <class T>
    std::unique_ptr<CAct> NewTriggerAction(CMissionScript* mission)
    {
        return std::make_unique<T>(mission);
    }

    // One Cnd_* key: the class, and the messages the condition is tested on.
    struct CndFactoryEntry
    {
        char const* Name;
        std::unique_ptr<CCnd> (*Create)(CMissionScript* mission);
        int EventCount;
        Message EventIDs[3];
    };

    CndFactoryEntry const CND_FACTORY[] = {
        {"Cnd_BaseEnter", &NewTriggerCondition<CCndBaseEnter>, 1, {Message::BASE_ENTER}},
        {"Cnd_BaseExit", &NewTriggerCondition<CCndBaseExit>, 1, {Message::BASE_EXIT}},
        {"Cnd_CargoScanned", &NewTriggerCondition<CCndCargoScanned>, 1, {Message::CARGO_SCANNED}},
        {"Cnd_CharSelect", &NewTriggerCondition<CCndCharSelect>, 1, {Message::GF_OBJ_SELECT}},
        {"Cnd_CommComplete", &NewTriggerCondition<CCndCommComplete>, 1, {Message::COMM_COMPLETE}},
        {"Cnd_CmpToPlane", &NewTriggerCondition<CCndCmpToPlane>, 1, {Message::HEARTBEAT}},
        {"Cnd_Destroyed", &NewTriggerCondition<CCndDestroyed>, 1, {Message::OBJECT_DESTROYED}},
        {"Cnd_DistCircle", &NewTriggerCondition<CCndDistCircle>, 1, {Message::HEARTBEAT}},
        {"Cnd_DistShip", &NewTriggerCondition<CCndDistShip>, 1, {Message::HEARTBEAT}},
        {"Cnd_DistVec", &NewTriggerCondition<CCndDistVec>, 1, {Message::HEARTBEAT}},
        {"Cnd_DistVecLbl", &NewTriggerCondition<CCndDistVecLbl>, 1, {Message::HEARTBEAT}},
        {"Cnd_EncLaunched", &NewTriggerCondition<CCndEncLaunched>, 1, {Message::ENCOUNTER_LAUNCHED}},
        {"Cnd_HasMsn", &NewTriggerCondition<CCndHasMsn>, 1, {Message::HEARTBEAT}},
        {"Cnd_HealthDec", &NewTriggerCondition<CCndHealthDec>, 1, {Message::OBJECT_DAMAGED}},
        {"Cnd_InSpace", &NewTriggerCondition<CCndInSpace>, 1, {Message::HEARTBEAT}},
        {"Cnd_InTradelane", &NewTriggerCondition<CCndInTradelane>, 1, {Message::HEARTBEAT}},
        {"Cnd_InZone", &NewTriggerCondition<CCndInZone>, 1, {Message::HEARTBEAT}},
        {"Cnd_JumpgateAct", &NewTriggerCondition<CCndJumpgateAct>, 1, {Message::JUMPGATE_ACT}},
        {"Cnd_JumpInComplete", &NewTriggerCondition<CCndJumpInComplete>, 1, {Message::JUMP_IN_COMPLETE}},
        {"Cnd_LaunchComplete", &NewTriggerCondition<CCndLaunchComplete>, 1, {Message::LAUNCH_COMPLETE}},
        {"Cnd_LocEnter", &NewTriggerCondition<CCndLocEnter>, 1, {Message::LOCATION_ENTER}},
        {"Cnd_LocExit", &NewTriggerCondition<CCndLocExit>, 1, {Message::LOCATION_EXIT}},
        {"Cnd_LootAcquired", &NewTriggerCondition<CCndLootAcquired>, 1, {Message::LOOT_ACQUIRED}},
        {"Cnd_MsnResponse", &NewTriggerCondition<CCndMsnResponse>, 1, {Message::MISSION_RESPONSE}},
        {"Cnd_NPCSystemEnter", &NewTriggerCondition<CCndNpcSystemEnter>, 3,
         {Message::NPC_SYSTEM_ENTER, Message::HEARTBEAT, Message::NPC_SHIP_CREATED}},
        {"Cnd_NPCSystemExit", &NewTriggerCondition<CCndNpcSystemExit>, 1, {Message::NPC_SYSTEM_EXIT}},
        {"Cnd_PlayerLaunch", &NewTriggerCondition<CCndPlayerLaunch>, 1, {Message::PLAYER_LAUNCH}},
        {"Cnd_PlayerManeuver", &NewTriggerCondition<CCndPlayerManeuver>, 1, {Message::PLAYER_MANEUVER}},
        {"Cnd_PopUpDialog", &NewTriggerCondition<CCndPopUpDialog>, 1, {Message::POP_UP_DIALOG}},
        {"Cnd_ProjHit", &NewTriggerCondition<CCndProjHit>, 1, {Message::OBJECT_DAMAGED}},
        {"Cnd_ProjHitShipToLbl", &NewTriggerCondition<CCndProjHitShipToLbl>, 1, {Message::OBJECT_DAMAGED}},
        {"Cnd_RTCDone", &NewTriggerCondition<CCndRTCDone>, 1, {Message::RTC_DONE}},
        {"Cnd_RumorHeard", &NewTriggerCondition<CCndRumorHeard>, 1, {Message::RUMOR_HEARD}},
        {"Cnd_SpaceEnter", &NewTriggerCondition<CCndSpaceEnter>, 1, {Message::SPACE_ENTER}},
        {"Cnd_SpaceExit", &NewTriggerCondition<CCndSpaceExit>, 1, {Message::SPACE_EXIT}},
        {"Cnd_SystemEnter", &NewTriggerCondition<CCndSystemEnter>, 1, {Message::SYSTEM_ENTER}},
        {"Cnd_SystemExit", &NewTriggerCondition<CCndSystemExit>, 1, {Message::SYSTEM_EXIT}},
        {"Cnd_TetherBroke", &NewTriggerCondition<CCndTetherBroke>, 1, {Message::TETHER_OBJECT}},
        {"Cnd_Timer", &NewTriggerCondition<CCndTimer>, 1, {Message::HEARTBEAT}},
        {"Cnd_TLEntered", &NewTriggerCondition<CCndTlEntered>, 1, {Message::TRADELANE_ENTER}},
        {"Cnd_TLExited", &NewTriggerCondition<CCndTlExited>, 1, {Message::TRADELANE_EXIT}},
        {"Cnd_True", &NewTriggerCondition<CCndTrue>, 1, {Message::HEARTBEAT}},
        {"Cnd_WatchTrigger", &NewTriggerCondition<CCndWatchTrigger>, 1, {Message::HEARTBEAT}},
        {"Cnd_WatchVibe", &NewTriggerCondition<CCndWatchVibe>, 1, {Message::HEARTBEAT}},
    };

    // One Act_* key.
    struct ActFactoryEntry
    {
        char const* Name;
        std::unique_ptr<CAct> (*Create)(CMissionScript* mission);
    };

    ActFactoryEntry const ACT_FACTORY[] = {
        {"Act_ActTrig", &NewTriggerAction<CActActTrig>},
        {"Act_AddAmbient", &NewTriggerAction<CActAddAmbient>},
        {"Act_AddRTC", &NewTriggerAction<CActAddRTC>},
        {"Act_AdjAcct", &NewTriggerAction<CActAdjAcct>},
        {"Act_AdjHealth", &NewTriggerAction<CActAdjHealth>},
        {"Act_CallThorn", &NewTriggerAction<CActCallThorn>},
        {"Act_ChangeState", &NewTriggerAction<CActChangeState>},
        {"Act_Cloak", &NewTriggerAction<CActCloak>},
        {"Act_DeactTrig", &NewTriggerAction<CActDeactTrig>},
        {"Act_DebugMsg", &NewTriggerAction<CActDebugMsg>},
        {"Act_Destroy", &NewTriggerAction<CActDestroy>},
        {"Act_DisableEnc", &NewTriggerAction<CActDisableEnc>},
        {"Act_DisableFriendlyFire", &NewTriggerAction<CActDisableFriendlyFire>},
        {"Act_DisableTradelane", &NewTriggerAction<CActDisableTradelane>},
        {"Act_DockRequest", &NewTriggerAction<CActDockRequest>},
        {"Act_EnableEnc", &NewTriggerAction<CActEnableEnc>},
        {"Act_EnableManeuver", &NewTriggerAction<CActEnableManeuver>},
        {"Act_EtherComm", &NewTriggerAction<CActEtherComm>},
        {"Act_ForceLand", &NewTriggerAction<CActForceLand>},
        {"Act_GCSClamp", &NewTriggerAction<CActGcsClamp>},
        {"Act_GiveMB", &NewTriggerAction<CActGiveMb>},
        {"Act_GiveNNObjs", &NewTriggerAction<CActGiveNNObjs>},
        {"Act_GiveObjList", &NewTriggerAction<CActGiveObjList>},
        {"Act_HostileClamp", &NewTriggerAction<CActHostileClamp>},
        {"Act_Invulnerable", &NewTriggerAction<CActInvulnerable>},
        {"Act_Jumper", &NewTriggerAction<CActJumper>},
        {"Act_LightFuse", &NewTriggerAction<CActLightFuse>},
        {"Act_LockDock", &NewTriggerAction<CActLockDock>},
        {"Act_LockManeuvers", &NewTriggerAction<CActLockManeuvers>},
        {"Act_MarkObj", &NewTriggerAction<CActMarkObj>},
        {"Act_MovePlayer", &NewTriggerAction<CActMovePlayer>},
        {"Act_NagClamp", &NewTriggerAction<CActNagClamp>},
        {"Act_NagDistLeaving", &NewTriggerAction<CActNagDistLeaving>},
        {"Act_NagDistTowards", &NewTriggerAction<CActNagDistTowards>},
        {"Act_NagGreet", &NewTriggerAction<CActNagGreet>},
        {"Act_NagOff", &NewTriggerAction<CActNagOff>},
        {"Act_NNPath", &NewTriggerAction<CActNNPath>},
        {"Act_NNIds", &NewTriggerAction<CActNNIDs>},
        {"Act_PlayerCanDock", &NewTriggerAction<CActPlayerCanDock>},
        {"Act_PlayerCanTradelane", &NewTriggerAction<CActPlayerCanTradelane>},
        {"Act_PlayerEnemyClamp", &NewTriggerAction<CActPlayerEnemyClamp>},
        {"Act_PlayerForm", &NewTriggerAction<CActPlayerForm>},
        {"Act_PlayMusic", &NewTriggerAction<CActPlayMusic>},
        {"Act_PlayNN", &NewTriggerAction<CActPlayNN>},
        {"Act_PlaySoundEffect", &NewTriggerAction<CActPlaySoundEffect>},
        {"Act_PilotParams", &NewTriggerAction<CActPilotParams>},
        {"Act_PobjIdle", &NewTriggerAction<CActPobjIdle>},
        {"Act_PopUpDialog", &NewTriggerAction<CActPopUpDialog>},
        {"Act_SetPriority", &NewTriggerAction<CActSetPriority>},
        {"Act_RandomPop", &NewTriggerAction<CActRandomPop>},
        {"Act_RandomPopSphere", &NewTriggerAction<CActRandomPopSphere>},
        {"Act_RelocateForm", &NewTriggerAction<CActRelocateForm>},
        {"Act_RelocateShip", &NewTriggerAction<CActRelocateShip>},
        {"Act_RemoveAmbient", &NewTriggerAction<CActRemoveAmbient>},
        {"Act_RemoveCargo", &NewTriggerAction<CActRemoveCargo>},
        {"Act_RemoveRTC", &NewTriggerAction<CActRemoveRTC>},
        {"Act_RepChangeRequest", &NewTriggerAction<CActRepChangeRequest>},
        {"Act_RevertCam", &NewTriggerAction<CActRevertCam>},
        {"Act_RpopAttClamp", &NewTriggerAction<CActRpopAttClamp>},
        {"Act_RpopTLAttacksEnabled", &NewTriggerAction<CActRpopTlAttacksEnabled>},
        {"Act_Save", &NewTriggerAction<CActSave>},
        {"Act_SendComm", &NewTriggerAction<CActSendComm>},
        {"Act_SetFlee", &NewTriggerAction<CActSetFlee>},
        {"Act_SetInitialPlayerPos", &NewTriggerAction<CActSetInitialPlayerPos>},
        {"Act_SetLifeTime", &NewTriggerAction<CActSetLifeTime>},
        {"Act_SetNNHidden", &NewTriggerAction<CActSetNNHidden>},
        {"Act_SetNNObj", &NewTriggerAction<CActSetNNObj>},
        {"Act_SetNNState", &NewTriggerAction<CActSetNNState>},
        {"Act_SetOffer", &NewTriggerAction<CActSetOffer>},
        {"Act_SetOrient", &NewTriggerAction<CActSetOrient>},
        {"Act_SetRep", &NewTriggerAction<CActSetRep>},
        {"Act_SetShipAndLoadout", &NewTriggerAction<CActSetShipAndLoadout>},
        {"Act_SetTitle", &NewTriggerAction<CActSetTitle>},
        {"Act_SetVibe", &NewTriggerAction<CActSetVibe>},
        {"Act_SetVibeLbl", &NewTriggerAction<CActSetVibeLbl>},
        {"Act_SetVibeLblToShip", &NewTriggerAction<CActSetVibeLblToShip>},
        {"Act_SetVibeShipToLbl", &NewTriggerAction<CActSetVibeShipToLbl>},
        {"Act_SetVibeOfferBaseHack", &NewTriggerAction<CActSetVibeOfferBaseHack>},
        {"Act_SpawnFormation", &NewTriggerAction<CActSpawnFormation>},
        {"Act_SpawnLoot", &NewTriggerAction<CActSpawnLoot>},
        {"Act_SpawnShip", &NewTriggerAction<CActSpawnShip>},
        {"Act_SpawnShipRel", &NewTriggerAction<CActSpawnShipRel>},
        {"Act_SpawnSolar", &NewTriggerAction<CActSpawnSolar>},
        {"Act_StartDialog", &NewTriggerAction<CActStartDialog>},
        {"Act_StaticCam", &NewTriggerAction<CActStaticCam>},
    };
} // namespace

// The actions keep the order of the file. A second Cnd_* replaces the condition and its
// messages.
// Retail: 0x06ebb850
void Trigger::Load(INIReader* reader, UnknownCondition* outUnknown)
{
    while (reader->ReadValue())
    {
        bool matched = false;
        for (int index = 0; index < (int)(sizeof(CND_FACTORY) / sizeof(CND_FACTORY[0])); ++index)
        {
            CndFactoryEntry const& entry = CND_FACTORY[index];
            if (!reader->IsValue(entry.Name))
                continue;
            if (this->Condition != nullptr)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: %s: [Trigger] has a second condition %s; it replaces "
                      "the first\n",
                      __FILE__, __LINE__, reader->GetFileName(), entry.Name);
                EventIDs.clear();
            }
            Condition = entry.Create(Mission);
            Condition->Parse(*reader);
            for (int eventIndex = 0; eventIndex < entry.EventCount; ++eventIndex)
                EventIDs.push_back(entry.EventIDs[eventIndex]);
            matched = true;
            break;
        }
        if (matched)
            continue;
        for (int index = 0; index < (int)(sizeof(ACT_FACTORY) / sizeof(ACT_FACTORY[0])); ++index)
        {
            ActFactoryEntry const& entry = ACT_FACTORY[index];
            if (!reader->IsValue(entry.Name))
                continue;
            Actions.push_back(entry.Create(Mission));
            Actions.back()->Parse(*reader);
            matched = true;
            break;
        }
        if (matched)
            continue;
        if (reader->IsValue("InitState"))
        {
            char const* const stateName = reader->GetValueString(0);
            if (_stricmp("ACTIVE", stateName) == 0)
                State = TRIGGER_STATE_ACTIVE;
            else if (_stricmp("INACTIVE", stateName) == 0)
                State = TRIGGER_STATE_INACTIVE;
            else if (_stricmp("COMPLETE", stateName) == 0)
                State = TRIGGER_STATE_COMPLETE;
            continue;
        }
        if (reader->IsValue("repeatable"))
        {
            if (reader->GetValueBool(0))
                Repeatable = true;
            continue;
        }
        constexpr char CONDITION_PREFIX[] = "Cnd_";
        if (outUnknown->Name.empty() &&
            _strnicmp(reader->GetNamePtr(), CONDITION_PREFIX, sizeof(CONDITION_PREFIX) - 1) == 0)
        {
            outUnknown->Name = reader->GetNamePtr();
            outUnknown->Line = reader->GetLineNum();
            reader->AcceptName();
        }
    }
}

// Helpers local to this file.
namespace
{
    // unknown: the name that stands in place of the condition, if there is one.
    void ReportMissingCondition(INIReader const* reader, std::string const& nickname,
                                UnknownCondition const& unknown)
    {
        if (unknown.Name.empty())
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Trigger] %s has no Cnd_ line; the trigger is left out\n",
                  __FILE__, __LINE__, reader->GetFileName(), nickname.c_str());
            return;
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: %s: line %d: [Trigger] %s: unknown condition %s; the trigger is "
              "left out\n",
              __FILE__, __LINE__, reader->GetFileName(), unknown.Line, nickname.c_str(),
              unknown.Name.c_str());
    }
} // namespace

// A trigger with a known nickname or without a condition is left out.
void CMissionScript::LoadTriggerSection(INIReader* reader)
{
    unsigned int triggerID = 0;
    bool known = false;
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            char const* const nickname = reader->GetValueString(0);
            triggerID = CreateID(nickname);
            known = m_TriggerMap.find(triggerID) != m_TriggerMap.end();
            if (known)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: %s: line %d: a second [Trigger] %s; it is left out\n",
                      __FILE__, __LINE__, reader->GetFileName(), reader->GetLineNum(), nickname);
                continue;
            }
            // Load reuses the reader's value buffer.
            std::string const nicknameText(nickname);
            Trigger trigger;
            trigger.Mission = this;
            trigger.ID = triggerID;
            UnknownCondition unknown;
            trigger.Load(reader, &unknown);
            if (trigger.Condition == nullptr)
            {
                ReportMissingCondition(reader, nicknameText, unknown);
                continue;
            }
            if (!unknown.Name.empty())
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: %s: line %d: [Trigger] %s: unknown condition %s; the "
                      "line is ignored\n",
                      __FILE__, __LINE__, reader->GetFileName(), unknown.Line,
                      nicknameText.c_str(), unknown.Name.c_str());
            }
            if (trigger.State == TRIGGER_STATE_ACTIVE)
                m_InitiallyActive.insert(triggerID);
            m_TriggerMap.insert(TriggerMap::value_type(triggerID, std::move(trigger)));
            continue;
        }
        if (reader->IsValue("State"))
            (void)MissionStateFromName(reader->GetValueString(0));
        // The rest of a second trigger with a known nickname has no wrong names.
        if (known)
            reader->AcceptName();
    }
}

// Retail: 0x06ebb830
void Trigger::Rearm()
{
    State = TRIGGER_STATE_ACTIVE;
    if (Condition != nullptr)
        Condition->OnActivate();
}

// Mark the trigger complete before an action can dispatch another message.
void Trigger::Fire()
{
    State = TRIGGER_STATE_COMPLETE;
    for (std::unique_ptr<CAct> const& action : Actions)
        action->Execute();
    if (Repeatable)
        Rearm();
}

// The condition is tested at once. When it matches, the actions run before the trigger enters
// the active list.
// Retail: 0x06eb82c0
void CMissionScript::ActivateTrigger(unsigned int triggerID)
{
    TriggerMap::iterator found = m_TriggerMap.find(triggerID);
    if (found == m_TriggerMap.end())
        return;

    for (TriggerMap::iterator active : m_ActiveTriggers)
    {
        if (active == found)
            return;
    }

    Trigger& trigger = found->second;
    trigger.Rearm();

    // A condition can change the state in OnActivate.
    if (trigger.State == TRIGGER_STATE_ACTIVE && trigger.Condition->Matches((Message)-1, nullptr))
        trigger.Fire();

    if (trigger.State != TRIGGER_STATE_COMPLETE)
        m_ActiveTriggers.push_back(found);
}

// Cancel queued activation even if the trigger is already inactive.
// Retail: 0x06eb83e0
void CMissionScript::DeactivateTrigger(unsigned int triggerID)
{
    std::list<TriggerMap::iterator>::iterator activeIt = m_ActiveTriggers.begin();
    for (; activeIt != m_ActiveTriggers.end(); ++activeIt)
    {
        Trigger& trigger = (*activeIt)->second;
        if ((*activeIt)->first == triggerID && trigger.State != TRIGGER_STATE_COMPLETE)
        {
            trigger.State = TRIGGER_STATE_INACTIVE;
            m_ActiveTriggers.erase(activeIt);
            break;
        }
    }

    m_PendingActivations.erase(triggerID);
}

// Queued activations run last.
// Retail: 0x06eb9af0
void CMissionScript::DispatchTriggerEvent(Message eventID, void const* eventParms)
{
    std::list<TriggerMap::iterator>::iterator active = m_ActiveTriggers.begin();
    while (active != m_ActiveTriggers.end())
    {
        Trigger& trigger = (*active)->second;
        if (trigger.State != TRIGGER_STATE_ACTIVE ||
            std::find(trigger.EventIDs.begin(), trigger.EventIDs.end(), eventID) == trigger.EventIDs.end())
        {
            ++active;
            continue;
        }

        if (trigger.Condition->Matches(eventID, eventParms))
            trigger.Fire();

        // A repeatable trigger may already be active again.
        if (trigger.State == TRIGGER_STATE_COMPLETE)
            active = m_ActiveTriggers.erase(active);
        else
            ++active;
    }

    // Act_ActTrig queues activations so new triggers do not see the event that created them.
    while (!m_PendingActivations.empty())
    {
        std::set<unsigned int>::iterator const first = m_PendingActivations.begin();
        unsigned int const targetID = *first;
        m_PendingActivations.erase(first);
        ActivateTrigger(targetID);
    }
}

// The timer is erased after its action, which can add timers.
// Retail: 0x06eb9c60
void CMissionScript::TickTimers(float deltaSeconds)
{
    std::list<MissionTimer>::iterator it = m_Timers.begin();
    while (it != m_Timers.end())
    {
        it->Remaining = it->Remaining - deltaSeconds;
        if (it->Remaining <= 0.0f)
        {
            if (it->Action != nullptr)
                it->Action->Execute();
            it = m_Timers.erase(it);
            continue;
        }
        ++it;
    }
}

// Retail: 0x06eb8260
MissionState CMissionScript::MissionStateFromName(char const* name)
{
    if (_stricmp(name, "FAIL") == 0)
        return MISSION_STATE_FAIL;
    if (_stricmp(name, "SUCCEED") == 0)
        return MISSION_STATE_SUCCEED;
    if (_stricmp(name, "NO_STATE") == 0)
        return MISSION_STATE_NO_STATE;
    return MISSION_STATE_UNKNOWN;
}

// Retail: 0x06eb9730
void CMissionScript::SetDesiredMissionState(MissionState state, unsigned int madLibID)
{
    if (m_IgnoreFail && state == MISSION_STATE_FAIL)
        return;
    m_MissionState = state;
    m_StateMessageID = madLibID;
}

void CMissionScript::ActivateInitialMissionTriggers()
{
    for (unsigned int triggerID : m_InitiallyActive)
        ActivateTrigger(triggerID);
}

// Helpers local to this file.
namespace
{
    // Finds the character of the first role of the script. False without a role.
    bool FindFirstRTCCharacter(BaseRoomState& room, CharacterEncounter const& script,
                               GameClientID playerID, BarCharacterList::iterator* outCharacter)
    {
        return !script.Roles.empty() &&
               room.FindCharacter(script.Roles.front().Role, playerID, outCharacter);
    }
} // namespace

// The character stays in the room without a behaviour until the scene is released.
// Retail: 0x06eba430
void CMissionScript::RemoveRTC(FixedString<0x80> const& path)
{
    for (MissionRTC& script : m_RTCScripts)
    {
        if (strcmp(script.Path.Data, path.Data) != 0)
            continue;
        CContentPlayerState const* const player = GetPlayerState();
        if (player == nullptr)
            continue;
        // The script is finished even when its character is not found.
        CContentBase* const base = player->GetBaseRecord();
        if (base != nullptr)
        {
            BaseRoomState* const room = base->FindRoomState(m_CurrentLocationID);
            if (room != nullptr && script.Encounter != nullptr)
            {
                BarCharacterList::iterator character;
                if (FindFirstRTCCharacter(*room, *script.Encounter, PlayerID, &character))
                {
                    character->SetBehavior((unsigned long)(-1));
                }
            }
        }
        script.Finished = true;
    }
}

// The ship keeps its orientation. Skipped while the player is between two systems.
// Retail: 0x06ebb540
void CMissionScript::MovePlayer(Vector const& position, float radiusSq)
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return;
    CContentPlayerShip const* const ship = player->GetShipObject();
    CSystemInfo const* const system = player->GetSystemRecord();
    if (ship == nullptr || system == nullptr)
        return;
    Vector shipPosition;
    ship->GetPosition(&shipPosition);
    float const deltaX = shipPosition.x - position.x;
    float const deltaY = shipPosition.y - position.y;
    float const deltaZ = shipPosition.z - position.z;
    double const distanceSq = (double)deltaY * deltaY
                              + (double)deltaZ * deltaZ
                              + (double)deltaX * deltaX;
    if (distanceSq <= (double)radiusSq)
        return;
    Vector currentPosition;
    Matrix currentOrientation;
    pub::SpaceObj::GetLocation(ship->SpaceObjID, currentPosition, currentOrientation);
    StarSystemID const systemID = system->GetSystemID();
    RelocateShip(ship->SpaceObjID, systemID, position, currentOrientation);
}

// Retail: 0x06eb75a0
CMissionScript::CMissionScript(ContentControllerID controllerID, CStoryMissionCreateParms const* parms)
    : CMissionObject(controllerID, parms)
    , m_StoryEvents(parms->StoryEvents)
    , m_PreviousMissionState(MISSION_STATE_NO_STATE)
    , m_MissionState(MISSION_STATE_NO_STATE)
    , m_IgnoreFail(ContentMissionsCannotFail())
    , m_JoinedChapter(STORY_CHAPTER_BASE_RANK)
    , m_StoryCue(0)
    , m_JoinSaveStringID(0)
    , m_RepPopUpShown(false)
    , m_RepPopUpArmed(false)
    , m_RepPopUpSystemID(NO_SYSTEM_ID)
    , m_StateMessageID(DEFAULT_STATE_MESSAGE_ID)
    , m_NeedsObjectiveRenumber(false)
{
    CMissionObject::SetPlayer(parms->PlayerID);
    CMissionObject::GetOrCreatePlayer(PlayerID);
}

void StopAmbientScene(MissionAmbientScene const& scene)
{
    unsigned long handle = (unsigned long)scene.Handle;
    pub::GF::AmbientScriptDestroy(&handle);
}

// Retail: 0x06eb7d30
CMissionScript::~CMissionScript()
{
    m_ActiveTriggers.clear();
    m_TriggerMap.clear();
    ReleaseRTCScripts();
    Nags.clear();
    m_FriendlyFireOffLabels.clear();
    for (MissionAmbientScene const& scene : AmbientScenes)
    {
        if (scene.Handle != -1)
            StopAmbientScene(scene);
    }
    AmbientScenes.clear();
}

void CMissionScript::ReleaseRTCScene(MissionRTC* rtc, CContentBase* base,
                                     std::vector<RTCScriptRole> const* keepRoles)
{
    base->RemoveBarScene(rtc->BarSceneHandle, keepRoles);
    rtc->BarSceneHandle = -1;
    rtc->Encounter.reset();
}

// Retail: 0x06eb8b70
void CMissionScript::ReleaseRTCScripts()
{
    CContentBase* base = nullptr;
    CContentPlayerState const* const player = GetPlayerState();
    if (player != nullptr)
        base = player->GetBaseRecord();
    for (MissionRTC& script : m_RTCScripts)
    {
        if (base != nullptr && script.Encounter != nullptr && script.BarSceneHandle != -1)
            ReleaseRTCScene(&script, base, nullptr);
    }
    m_RTCScripts.clear();
}

// Retail: 0x06eb8a20
void CMissionScript::StartRTCScript(MissionRTC* rtc)
{
    std::unique_ptr<CharacterEncounter> script = std::make_unique<CharacterEncounter>();
    CContentPlayerState const* const player = GetPlayerState();
    if (player != nullptr)
    {
        CContentBase* base = player->GetBaseRecord();
        // The script's base must be the player's.
        if (base != nullptr && script->Load(rtc->Path.Data) && base->BaseID == script->BaseID)
        {
            // A mission text without a live mission takes the loaded text id.
            if (script->MissionTextID != 0 && !IsSetID(player->GetLiveMission()))
                script->MissionTextID = script->LoadedMissionTextID;
            // The scripts and the formations share one counter.
            script->SequenceID = (unsigned int)AllocateFormationID();
            rtc->BarSceneHandle = base->CreateBarScene(script.get(), PlayerID, ControllerID);
            rtc->Encounter = std::move(script);
        }
    }
}

void CMissionScript::BeginCutscene()
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return;
    WorldObjectID const shipID = player->GetShipID();
    if (IsSetID(shipID))
        pub::SpaceObj::SetInvincible(shipID, true, false, 0.0f);
    m_NagClamp = true;
    for (auto const& [npcID, npc] : NpcObjects)
        npc->SetCommMuted(true);
    ContentSetGcsClampEnabled(true);
}

// Retail: 0x06eb8d10
void CMissionScript::EndCutscene()
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return;
    pub::SpaceObj::SetInvincible(player->GetShipID(), false, true, 0.0f);
    m_NagClamp = false;
    for (auto const& [npcID, npc] : NpcObjects)
        npc->SetCommMuted(false);
    // The player's ship avoids collisions again.
    CContentPlayerShip* const ship = player->GetShipObject();
    if (ship != nullptr)
    {
        MissionDirectiveList directives;
        RefHandle<CObjListAvoidance> const avoidance = MakeRef<CObjListAvoidance>();
        avoidance->SetAvoidance(true);
        directives.emplace_back(avoidance);
        ship->SetDirectives(&directives, SCRIPT_PRIORITY_ALWAYS_EXECUTE);
    }
    ContentSetGcsClampEnabled(false);
}

void CMissionScript::SetChapter(StoryChapter joinedChapter, unsigned int joinSaveStringID)
{
    m_JoinedChapter = joinedChapter;
    m_JoinSaveStringID = joinSaveStringID;
}

void CMissionScript::LoadMissionINI(char const* iniPath)
{
    INIReader reader;
    OpenContentDataINI(iniPath, &reader);
    reader.WarnUnknownNames(MISSION_NAMES);
    LoadMission(&reader);
    reader.Close();
    CorrectMissionTriggers(iniPath, this, &m_TriggerMap);
}

// Retail: 0x06eba010
void CMissionScript::UpdateObjectiveTimer(Message messageID, void const* messageParms)
{
    if (m_NNPath.IsActive())
        return;
    CMissionObject::UpdateObjectiveTimer(messageID, messageParms);
}

// Retail: 0x06ebab90
void CMissionScript::OnNpcSystemEnter(pub::Controller::NpcSystemEnterMessage const& arrival)
{
    DispatchTriggerEvent<Message::NPC_SYSTEM_ENTER>(arrival);
}

// Record the transition before invoking handlers. Report success to the story afterwards.
// Retail: 0x06eb9aa0
void CMissionScript::ApplyDesiredMissionState()
{
    int desired = m_MissionState;
    if (desired == m_PreviousMissionState)
        return;
    m_PreviousMissionState = desired;
    if (desired == MISSION_STATE_FAIL)
    {
        OnMissionFail();
        return;
    }
    if (desired != MISSION_STATE_SUCCEED)
        return;
    OnMissionSucceed();
    if (m_StoryEvents != nullptr)
        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_SUCCEEDED, m_JoinedChapter, ControllerID);
}

// Retail: 0x06eb9760
void CMissionScript::OnMissionSucceed()
{
    if (m_StateMessageID != 0 && GetPlayerState() != nullptr)
    {
        if (m_StateMessageID == DEFAULT_STATE_MESSAGE_ID)
            m_StateMessageID = MISSION_SUCCESS_STRID;
        FmtStr missionMsg;
        missionMsg.BeginMadLib(m_StateMessageID);
        pub::Player::DisplayMissionMessage(PlayerID, missionMsg, MISSION_MSG_SUCCESS, true);
        PlayerState->CountRandomMissionCompleted(RM_MISSION_TYPE_SCRIPTED);
        DestroyMissionObjects();
    }
    CMissionObject::OnMissionSucceed();
}

// Retail: 0x06eb9870
void CMissionScript::OnMissionFail()
{
    if (m_StateMessageID == DEFAULT_STATE_MESSAGE_ID)
        m_StateMessageID = MISSION_FAILURE_STRID;
    FmtStr missionMsg;
    missionMsg.BeginMadLib(m_StateMessageID);
    pub::Player::DisplayMissionMessage(PlayerID, missionMsg, MISSION_MSG_FAILURE, true);
    for (auto const& [npcID, npc] : NpcObjects)
        npc->SetCommMuted(true);
    DestroyMissionObjects();
    CMissionObject::OnMissionFail();
}

// Release scenes and nags and reset population controls before removing mission players.
// Retail: 0x06eb8070
void CMissionScript::EndMission()
{
    Nags.clear();
    // The triggers own the actions of the timers.
    m_Timers.clear();
    if (m_ManeuversLocked)
        LockManeuvers(false);
    for (TriggerMap::iterator trigger : m_ActiveTriggers)
        trigger->second.Condition->OnMissionEnd();
    ReleaseRTCScripts();
    m_FriendlyFireOffLabels.clear();
    RandEncs.clear();
    SpacePopSetAttackClamp(false);
    g_MissionScanClamp = false;
    SpacePopSetEncounterEnabled(true);
    SpacePopSetPopulationEnabled(true);
    SpacePopClearExclusionSpheres();
    SpacePopSetHostileClamp(true);
    CContentPlayerState* const player = GetPlayerState();
    if (player != nullptr)
    {
        player->SetDockAccess(true, nullptr);
        player->SetTradelaneAccess(true, nullptr);
        pub::Audio::CancelMusic(PlayerID);
    }
    Invulnerables.clear();
    DecloakedNames.clear();
    MarkObjNames.clear();
    CMissionObject::EndMission();
}

// Decomp-only.
void CMissionScript::LockManeuvers(bool lock)
{
    m_ManeuversLocked = lock;
    pub::AI::LockManeuvers(PlayerState->GetShipID(), lock);
}

void CMissionScript::AddDialogCostume(Costume const* speakerCostume)
{
    for (Costume const& costume : m_DialogCostumes)
    {
        if (costume == *speakerCostume)
            return;
    }
    m_DialogCostumes.push_back(*speakerCostume);
}

// The objects are read first, then the triggers, the NPCs and the dialog costumes.
// Retail: 0x06eb84c0
void CMissionScript::LoadMission(INIReader* reader)
{
    CMissionObject::LoadMission(reader);
    reader->Reset();
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("Trigger"))
        {
            LoadTriggerSection(reader);
            continue;
        }
        if (reader->IsHeader("NPC"))
        {
            // Of two blocks with one id the first is kept.
            MsnNpc npc;
            IDString nickname;
            nickname.Clear();
            LoadMsnNpc(&nickname, &npc, reader);
            MissionNpcs.insert(std::map<unsigned int, MsnNpc>::value_type(nickname.ID, npc));
            continue;
        }
        if (!reader->IsHeader("Dialog"))
            continue;

        // The costumes of the speakers who talk to the player.
        while (reader->ReadValue())
        {
            if (!reader->IsValue("line"))
                continue;
            if (_stricmp(reader->GetValueString(1), "Player") != 0)
                continue;
            FixedString<0x30> speaker;
            speaker = reader->GetValueString(0);
            Costume const* const speakerCostume = GetMissionCostume(speaker);
            if (speakerCostume == nullptr)
                continue;
            AddDialogCostume(speakerCostume);
        }
    }
}

// The mission object writes its sections between the script state and the end marker.
void CMissionScript::OnPlayerSave(pub::Controller::PlayerSaveMessage const& save)
{
    if (save.PlayerID != PlayerID || !pub::SinglePlayer())
        return;

    FILE* file = save.File;
    fprintf(file, "\n[MissionState]\n");
    SaveMissionState(file);
    CMissionObject::HandleMissionMessage(Message::PLAYER_SAVE, &save);
    fprintf(file, "\n[BStoryMissionDone]\n");
    TriggerSavePending = false;
}

// Restore the reader position so the base handler can consume the same save.
void CMissionScript::OnPlayerLoad(pub::Controller::PlayerLoadMessage const& load)
{
    PlayerState = GetPlayerState();
    if (PlayerState == nullptr)
    {
        PendingDestroy = true;
        SetPlayer(NO_CLIENT_ID);
        return;
    }
    if (load.PlayerID != PlayerID)
        return;

    INIReader* reader = load.Reader;
    INIReader::State savedState;
    reader->GetState(savedState);
    reader->Reset();
    LoadMissionState(reader);
    reader->SetState(savedState);
}

// Accepting the reputation offer changes the listed factions before triggers see the answer.
void CMissionScript::OnPopUpDialog(pub::Controller::PopUpDialogMessage const& dialog)
{
    if (dialog.PlayerID != PlayerID)
        return;
    if (m_RepPopUpShown)
    {
        if ((dialog.Buttons & POP_UP_BUTTON_YES) != 0)
        {
            float const ACCEPTED_REPUTATION = 0.6f;
            int playerRep = -1;
            pub::Player::GetRep(PlayerID, playerRep);
            for (ReputationGroupID group : m_RepPopUpGroups)
                pub::Reputation::SetReputation(playerRep, group, ACCEPTED_REPUTATION);
            m_RepPopUpArmed = false;
        }
        m_RepPopUpShown = false;
    }
    DispatchTriggerEvent<Message::POP_UP_DIALOG>(dialog);
}

// Some events need the base handler first. Afterwards update the NN path and nags unless
// the mission is ending, then apply any requested state change.
// Retail: 0x06eb8f50
void CMissionScript::HandleMissionMessage(Message messageID, void const* messageParms)
{
    if (GetPlayerState() == nullptr)
        return;

    bool dispatchToBase = true;

    switch (messageID)
    {
    case Message::BASE_ENTER:
        OnBaseEnter(ReadMessage<Message::BASE_ENTER>(messageParms));
        break;
    case Message::BASE_EXIT:
        OnBaseExit(ReadMessage<Message::BASE_EXIT>(messageParms));
        break;
    case Message::CARGO_SCANNED:
    case Message::COMM_COMPLETE:
    case Message::OBJECT_DAMAGED:
    case Message::TRADELANE_ENTER:
    case Message::TRADELANE_EXIT:
    case Message::RTC_DONE:
    case Message::JUMP_IN_COMPLETE:
    case Message::LAUNCH_COMPLETE:
    case Message::PLAYER_MANEUVER:
    case Message::JUMPGATE_ACT:
    case Message::NPC_SYSTEM_EXIT:
    case Message::ENCOUNTER_LAUNCHED:
    case Message::RUMOR_HEARD:
    case Message::TETHER_OBJECT:
        DispatchTriggerEvent(messageID, messageParms);
        break;
    case Message::PLAYER_SAVE:
        OnPlayerSave(ReadMessage<Message::PLAYER_SAVE>(messageParms));
        dispatchToBase = false;
        break;
    case Message::PLAYER_LOAD:
        OnPlayerLoad(ReadMessage<Message::PLAYER_LOAD>(messageParms));
        dispatchToBase = GetPlayerState() != nullptr;
        break;
    case Message::PLAYER_LAUNCH:
        if (ReadMessage<Message::PLAYER_LAUNCH>(messageParms).PlayerID == PlayerID)
            DispatchTriggerEvent(messageID, messageParms);
        break;
    case Message::PLAYER_LOGIN:
    case Message::SYSTEM_LOADED:
    case Message::LOAD_GAME:
        dispatchToBase = false;
        break;
    case Message::PLAYER_LOGOUT:
        OnPlayerLogout();
        dispatchToBase = GetPlayerState() != nullptr;
        break;
    case Message::LOOT_ACQUIRED:
        OnLootAcquired(ReadMessage<Message::LOOT_ACQUIRED>(messageParms));
        break;
    case Message::GF_OBJ_SELECT:
        OnCharacterSelect(ReadMessage<Message::GF_OBJ_SELECT>(messageParms));
        break;
    case Message::HEARTBEAT:
        OnHeartbeat(ReadMessage<Message::HEARTBEAT>(messageParms));
        break;
    case Message::ABORT_MISSION:
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        OnAbortMission(ReadMessage<Message::ABORT_MISSION>(messageParms));
        dispatchToBase = false;
        break;
    case Message::LOCATION_ENTER:
        OnLocationEnter(ReadMessage<Message::LOCATION_ENTER>(messageParms));
        break;
    case Message::LOCATION_EXIT:
        OnLocationExit(ReadMessage<Message::LOCATION_EXIT>(messageParms));
        break;
    case Message::MISSION_RESPONSE:
        OnOfferResponse(ReadMessage<Message::MISSION_RESPONSE>(messageParms));
        break;
    case Message::POP_UP_DIALOG:
        OnPopUpDialog(ReadMessage<Message::POP_UP_DIALOG>(messageParms));
        break;
    case Message::SPACE_ENTER:
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        OnSpaceEnter(ReadMessage<Message::SPACE_ENTER>(messageParms));
        dispatchToBase = false;
        break;
    case Message::SPACE_EXIT:
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        if (ReadMessage<Message::SPACE_EXIT>(messageParms).PlayerID == PlayerID)
            DispatchTriggerEvent(messageID, messageParms);
        dispatchToBase = false;
        break;
    case Message::OBJECT_DESTROYED:
        OnObjectDestroyed(ReadMessage<Message::OBJECT_DESTROYED>(messageParms));
        break;
    case Message::SYSTEM_EXIT:
        if (ReadMessage<Message::SYSTEM_EXIT>(messageParms).PlayerID == PlayerID)
            DispatchTriggerEvent(messageID, messageParms);
        break;
    case Message::SYSTEM_ENTER:
    {
        CMissionObject::HandleMissionMessage(messageID, messageParms);
        pub::Controller::SystemEnterMessage const& systemEnter =
            ReadMessage<Message::SYSTEM_ENTER>(messageParms);
        OnSystemEnter(systemEnter);
        OnSystemEnterPopUp(systemEnter);
        dispatchToBase = false;
        break;
    }
    case Message::MISSION_START:
        ActivateInitialMissionTriggers();
        dispatchToBase = false;
        break;
    case Message::DAMAGE_REPUTATION:
        if (PlayerState->GetLiveMission() == ControllerID)
            CheckFriendlyFire(ReadMessage<Message::DAMAGE_REPUTATION>(messageParms));
        dispatchToBase = false;
        break;
    case Message::GUIDE_NOT_FOLLOWED:
        OnGuideNotFollowed(ReadMessage<Message::GUIDE_NOT_FOLLOWED>(messageParms));
        break;
    case Message::PLAYER_MISSION_CHANGED:
        OnPlayerMissionChanged(ReadMessage<Message::PLAYER_MISSION_CHANGED>(messageParms));
        break;
    case Message::NPC_SHIP_CREATED:
        OnNpcShipCreated(ReadMessage<Message::NPC_SHIP_CREATED>(messageParms));
        break;
    default:
        break;
    }

    if (dispatchToBase)
        CMissionObject::HandleMissionMessage(messageID, messageParms);

    if (!PendingDestroy)
    {
        if (!m_NeedsObjectiveRenumber && m_NNPath.IsActive()
            && (PlayerState->GetLiveMission() == ControllerID
                || !IsSetID(PlayerState->GetLiveMission())))
            m_NNPath.HandleMessage(messageID, messageParms);
        DispatchNagMessage(messageID, messageParms);
    }
    ApplyDesiredMissionState();
}

void CMissionScript::OnPlayerLogout()
{
    m_ActiveTriggers.clear();
    // The triggers own the actions of the timers.
    m_Timers.clear();
    m_TriggerMap.clear();
    PlayerState = GetPlayerState();
    if (PlayerState == nullptr)
    {
        PendingDestroy = true;
        SetPlayer(NO_CLIENT_ID);
    }
}

void CMissionScript::OnLootAcquired(LootAcquiredMessage const& acquired)
{
    DispatchTriggerEvent<Message::LOOT_ACQUIRED>(acquired);
    MissionLoot* found = FindLootByID(acquired.LootID);
    if (found != nullptr)
        found->SubObjID = acquired.SubObjID;
}

// Without parms the tether conditions only check the distance.
void CMissionScript::OnHeartbeat(float deltaSeconds)
{
    m_ElapsedTime = deltaSeconds + m_ElapsedTime;
    TickTimers(deltaSeconds);
    DispatchTriggerEvent<Message::HEARTBEAT>(deltaSeconds);
    DispatchTriggerEvent(Message::TETHER_OBJECT, nullptr);
}

void CMissionScript::OnLocationEnter(pub::Controller::LocationMessage const& location)
{
    if (location.PlayerID != PlayerID)
        return;
    if (PlayerState->GetBaseRecord() != nullptr)
        m_CurrentLocationID = location.LocationID;
    DispatchTriggerEvent<Message::LOCATION_ENTER>(location);
}

void CMissionScript::OnGuideNotFollowed(
    pub::Controller::GuideNotFollowedMessage const& notFollowed)
{
    if (notFollowed.FailTextID == DEFAULT_FAIL_TEXT_ID)
        m_StateMessageID = GUIDE_NOT_FOLLOWED_STRID;
    else
        m_StateMessageID = notFollowed.FailTextID;
}

void CMissionScript::OnNpcShipCreated(CContentNpcShip* npc)
{
    if (npc->GetControllerID() != ControllerID)
        return;
    RegisterNpc(npc);
    SubmitNpcPersonality(npc, PILOT_NO_FLEE);
    DispatchTriggerEvent<Message::NPC_SHIP_CREATED>(npc);
}

// Start scenes and refresh objectives before notifying base-entry triggers.
// Retail: 0x06eb9dc0
void CMissionScript::OnBaseEnter(pub::Controller::BaseMessage const& baseEnter)
{
    if (baseEnter.PlayerID != PlayerID)
        return;
    for (MissionRTC& script : m_RTCScripts)
    {
        if (script.BarSceneHandle == -1)
            StartRTCScript(&script);
    }
    for (MissionAmbientScene& scene : AmbientScenes)
    {
        if (scene.BaseID != baseEnter.BaseID)
            continue;
        AmbientScriptDescription desc;
        desc.RoomID = scene.RoomID;
        desc.ScriptID = 1;
        desc.Flags = 0;
        desc.Name = scene.Path.Data;
        desc.Filter = PlayerID;
        scene.Handle = (int)pub::GF::AmbientScriptCreate(desc);
    }
    if (m_NeedsObjectiveRenumber)
    {
        RenumberAllObjectives();
        m_NeedsObjectiveRenumber = false;
    }
    else if (m_NNPath.IsActive())
    {
        m_NNPath.Rebuild();
        m_NNPath.SendObjectives(false, false);
    }
    DispatchTriggerEvent<Message::BASE_ENTER>(baseEnter);
}

// Stop scenes and keep unfinished scripts for the next visit.
// Retail: 0x06eb9ef0
void CMissionScript::OnBaseExit(pub::Controller::BaseMessage const& baseExit)
{
    if (baseExit.PlayerID != PlayerID)
        return;
    CContentBase* base = FindContentBaseInfo(baseExit.BaseID);
    if (base != nullptr)
    {
        std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
        while (it != m_RTCScripts.end())
        {
            if (it->Encounter != nullptr)
                ReleaseRTCScene(&*it, base, nullptr);
            // An offer without an answer starts again on the next visit.
            it->OfferOpen = false;
            if (it->Finished)
                it = m_RTCScripts.erase(it);
            else
                ++it;
        }
    }
    for (MissionAmbientScene& scene : AmbientScenes)
    {
        if (scene.Handle != -1)
        {
            StopAmbientScene(scene);
            scene.Handle = -1;
        }
    }
    DispatchTriggerEvent<Message::BASE_EXIT>(baseExit);
}

// Finish non-repeatable scenes for the selected character, or mark their offer as open, before
// notifying triggers.
// Retail: 0x06eba350
void CMissionScript::OnCharacterSelect(pub::Controller::BarCharacterSelectMessage const& select)
{
    if (select.PlayerID != PlayerID)
        return;
    for (MissionRTC& script : m_RTCScripts)
    {
        if (script.Finished || script.Repeatable)
            continue;
        CContentPlayerState const* const player = GetPlayerState();
        if (player == nullptr)
            continue;
        if (script.Encounter == nullptr)
            continue;
        CContentBase* const base = player->GetBaseRecord();
        if (base == nullptr)
            continue;
        BaseRoomState* const room = base->FindRoomState(m_CurrentLocationID);
        if (room == nullptr)
            continue;
        BarCharacterList::iterator character;
        if (!FindFirstRTCCharacter(*room, *script.Encounter, PlayerID, &character))
            continue;
        if (character->CharacterID != select.CharacterID)
            continue;
        character->SetBehavior((unsigned long)(-1));
        // An offer is finished by the answer of the player, so a save before it keeps the scene.
        if (script.Encounter->FindActionText(ENCOUNTER_ACTION_DECISION) != nullptr)
            script.OfferOpen = true;
        else
            script.Finished = true;
    }
    DispatchTriggerEvent<Message::GF_OBJ_SELECT>(select);
}

// Release finished scenes while preserving roles shared with unfinished scenes in this room.
// Retail: 0x06eba530
void CMissionScript::OnLocationExit(pub::Controller::LocationMessage const& location)
{
    if (location.PlayerID != PlayerID)
        return;
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return;
    CContentBase* base = player->GetBaseRecord();
    if (base != nullptr)
    {
        BaseRoomID const locationID = location.LocationID;
        std::vector<RTCScriptRole> keepRoles;
        for (MissionRTC const& script : m_RTCScripts)
        {
            if (script.Finished || script.Encounter == nullptr)
                continue;
            if (script.Encounter->LocationID != locationID)
                continue;
            for (RTCScriptRole const& role : script.Encounter->Roles)
                keepRoles.push_back(role);
        }
        std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
        while (it != m_RTCScripts.end())
        {
            if (!it->Finished || it->Encounter == nullptr)
            {
                ++it;
                continue;
            }
            ReleaseRTCScene(&*it, base, &keepRoles);
            it = m_RTCScripts.erase(it);
        }
    }
    DispatchTriggerEvent<Message::LOCATION_EXIT>(location);
}

// Finish the open offer and fire response triggers before replacing the previous mission and joining
// as a group.
// Retail: 0x06eba030
void CMissionScript::OnOfferResponse(pub::Controller::MissionResponseMessage const& response)
{
    if (response.PlayerID != PlayerID || response.OfferID != (unsigned int)ControllerID)
        return;
    for (MissionRTC& script : m_RTCScripts)
    {
        if (script.OfferOpen)
        {
            script.OfferOpen = false;
            script.Finished = true;
        }
    }
    if (!response.Accepted || GetPlayerState() == nullptr)
    {
        DispatchTriggerEvent<Message::MISSION_RESPONSE>(response);
        return;
    }
    // Only the message type counts; the text is empty.
    {
        FmtStr emptyMsg;
        pub::Player::DisplayMissionMessage(PlayerID, emptyMsg,
                                           MISSION_MSG_PRUNE_HISTORY, true);
    }
    DispatchTriggerEvent<Message::MISSION_RESPONSE>(response);
    if (m_StoryEvents != nullptr)
        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_JOINED, m_JoinedChapter, ControllerID);
    ContentControllerID const liveMission = PlayerState->GetLiveMission();
    if (IsSetID(liveMission) && liveMission != ControllerID)
    {
        pub::Controller::Destroy(liveMission);
        PlayerState->EndLiveMission(VNPC_MISSION_ABORTED, true);
    }
    m_RepPopUpShown = false;
    m_RepPopUpArmed = false;
    m_RepPopUpSystemID = NO_SYSTEM_ID;
    m_RepPopUpGroups.clear();
    SpacePopSetAttackClamp(true);
    SpacePopSetEncounterEnabled(false);
    g_MissionScanClamp = true;
    IDString noVnpc;
    noVnpc.Clear();
    PlayerState->JoinMissionAsGroup(ControllerID, NO_BASE_ID, &noVnpc, true, m_JoinSaveStringID);
}

// Send costume hints before the triggers run and refresh objectives afterwards.
// Retail: 0x06eba720
void CMissionScript::OnSpaceEnter(pub::Controller::SpaceEnterMessage const& spaceEnter)
{
    if (spaceEnter.PlayerID != PlayerID)
        return;
    for (Costume const& costume : m_DialogCostumes)
    {
        CCostumeHint hint;
        hint.AssignCost(costume);
        pub::Player::LoadHint(PlayerID, &hint);
    }
    DispatchTriggerEvent<Message::SPACE_ENTER>(spaceEnter);
    if (!m_NNPath.IsActive())
    {
        RenumberAllObjectives();
    }
    else
    {
        m_NNPath.Rebuild();
        HideAllObjectives();
        m_NNPath.SendObjectives(false, false);
    }
    m_NeedsObjectiveRenumber = false;
}

// Notify triggers before the base class removes the destroyed object's labels.
// Retail: 0x06ebaae0
void CMissionScript::OnObjectDestroyed(ObjectDestroyedMessage const& destroyed)
{
    DispatchTriggerEvent<Message::OBJECT_DESTROYED>(destroyed);
    std::list<FixedString<0x30>>::iterator it = m_FriendlyFireOffLabels.begin();
    for (; it != m_FriendlyFireOffLabels.end(); ++it)
    {
        if (GetLabelObjectID(*it) == destroyed.ObjID)
        {
            m_FriendlyFireOffLabels.erase(it);
            break;
        }
    }
    if (!IsPlayerDocked(PlayerID) && GetPlayerState() != nullptr
        && PlayerState->GetShipObject() == nullptr)
        PendingDestroy = true;
}

// The player's ship also generates an NPC_SYSTEM_ENTER event for script conditions.
// Retail: 0x06eba860
void CMissionScript::OnSystemEnter(pub::Controller::SystemEnterMessage const& systemEnter)
{
    if (systemEnter.PlayerID != PlayerID || GetPlayerState() == nullptr)
        return;
    DispatchTriggerEvent<Message::SYSTEM_ENTER>(systemEnter);
    CContentPlayerShip const* const ship = PlayerState->GetShipObject();
    if (ship == nullptr)
        return;
    // The arrival object is set only after a change of system.
    pub::Controller::NpcSystemEnterMessage npcEnter;
    npcEnter.ShipID = ship->SpaceObjID;
    npcEnter.SystemID = systemEnter.SystemID;
    npcEnter.ArrivalObjID = IsSetID(systemEnter.OtherSystemID) ? systemEnter.ArrivalObjID : NO_OBJECT_ID;
    DispatchTriggerEvent<Message::NPC_SYSTEM_ENTER>(npcEnter);
}

// Retail: 0x06eba1f0
void CMissionScript::OnSystemEnterPopUp(pub::Controller::SystemEnterMessage const& systemEnter)
{
    if (!m_RepPopUpArmed || systemEnter.SystemID != m_RepPopUpSystemID ||
        systemEnter.PlayerID != PlayerID)
        return;
    FmtStr title;
    title.BeginMadLib(REP_CHANGE_TITLE_STRID);
    FmtStr text;
    text.BeginMadLib(REP_CHANGE_TEXT_STRID);
    pub::Player::PopUpDialog(PlayerID, title, text, POP_UP_BUTTON_YES | POP_UP_BUTTON_LATER);
    m_RepPopUpShown = true;
}

// Retail: 0x06eb9cd0
void CMissionScript::OnAbortMission(pub::Controller::AbortMissionMessage const& abort)
{
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return;
    if (abort.PlayerID != PlayerID)
        return;
    if (player->GetLiveMission() != ControllerID)
        return;
    FmtStr missionMsg;
    missionMsg.BeginMadLib(m_StateMessageID);
    pub::Player::DisplayMissionMessage(PlayerID, missionMsg, MISSION_MSG_FAILURE, true);
    PendingDestroy = true;
}

// Use the victim's attitude towards the attacker to select the failure message.
// Retail: 0x06eb99a0
void CMissionScript::CheckFriendlyFire(pub::Controller::DamageReputationMessage const& reputation)
{
    if (!s_FailOnFriendlyFire)
        return;
    CContentPlayerState const* const player = GetPlayerState();
    if (player == nullptr)
        return;
    CContentPlayerShip const* const ship = player->GetShipObject();
    if (ship == nullptr)
        return;
    if (reputation.AttackerID != ship->SpaceObjID || !reputation.Provoked)
        return;
    for (FixedString<0x30> const& label : m_FriendlyFireOffLabels)
    {
        if (GetLabelObjectID(label) == reputation.VictimID)
            return;
    }
    int victimRep = 0;
    int shipRep;
    float attitude = 0.0f;
    pub::SpaceObj::GetRep(reputation.VictimID, victimRep);
    pub::SpaceObj::GetRep(reputation.AttackerID, shipRep);
    pub::Reputation::GetAttitude(victimRep, shipRep, attitude);
    if (attitude > REP_NEUTRAL_FRIENDLY)
    {
        SetDesiredMissionState(MISSION_STATE_FAIL, ATTACKED_FRIENDLY_STRID);
        return;
    }
    if (attitude >= REP_NEUTRAL_HOSTILE)
        SetDesiredMissionState(MISSION_STATE_FAIL, ATTACKED_NEUTRAL_STRID);
}

// Restarts the first eligible bar scene, for which the player needs a ship and a base record at
// once. When a mission ends, a fresh objective update is forced.
// Retail: 0x06eba8f0
void CMissionScript::OnPlayerMissionChanged(pub::Controller::PlayerMissionChangedMessage const& changed)
{
    if (GetPlayerState() != nullptr && PlayerState->GetShipObject() != nullptr
        && changed.MissionControllerID != ControllerID)
    {
        MissionRTC restart;
        // The first unfinished script with a mission text, while the player is on a base.
        std::list<MissionRTC>::iterator it = m_RTCScripts.begin();
        for (; it != m_RTCScripts.end(); ++it)
        {
            if (it->Encounter == nullptr || it->Encounter->MissionTextID == 0 ||
                it->Finished || it->OfferOpen)
            {
                continue;
            }
            CContentBase* const base = PlayerState->GetBaseRecord();
            if (base == nullptr)
                continue;
            restart.Path = it->Path.Data;
            restart.Repeatable = it->Repeatable;
            ReleaseRTCScene(&*it, base, nullptr);
            m_RTCScripts.erase(it);
            break;
        }
        if (restart.Path.Length != 0)
        {
            StartRTCScript(&restart);
            m_RTCScripts.push_back(std::move(restart));
        }
    }
    // Without a live mission the first objective is sent again.
    if (changed.MissionControllerID != NO_CONTROLLER_ID)
        return;
    CMissionPlayer* player = FindPlayer(PlayerID);
    if (player == nullptr)
        return;
    CMissionObjective* first = player->GetObjectives().GetFront();
    if (first == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: Mission controller 0x%08x: player %u has no objective "
                "when the player's mission ends; no objective is resent\n",
                __FILE__, __LINE__, (unsigned int)ControllerID, (unsigned int)PlayerID);
        return;
    }
    unsigned int const savedType = first->Objective.Type;
    first->Objective.Type = savedType | OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_REQUEST_PENDING;
    player->SetForceResendObjectives(true);
    player->SendObjectives();
    player->SetForceResendObjectives(false);
    first->Objective.Type = savedType;
}

// A pending Act_Save writes just its trigger after the common mission fields and NN path.
// Retail: 0x06ebabb0
void CMissionScript::SaveMissionState(FILE* file)
{
    fprintf(file, "mission_accepted = %d\n", PlayerState->GetLiveMission() == ControllerID ? 1 : 0);
    fprintf(file, SpacePopGetAttackClamp() ? "att_clamp = true\n" : "att_clamp = false\n");
    fprintf(file, SpacePopGetEncounterEnabled() ? "tradelane_attacks = true\n"
                                                      : "tradelane_attacks = false\n");
    fprintf(file, g_MissionScanClamp ? "scan_clamp = true\n" : "scan_clamp = false\n");
    fprintf(file, ContentIsGcsClampEnabled() ? "gcs_clamp = true\n" : "gcs_clamp = false\n");
    fprintf(file, SpacePopGetHostileClamp() ? "hostile_clamp = true\n"
                                                  : "hostile_clamp = false \n");
    fprintf(file, SpacePopGetPopulationEnabled() ? "random_pop = true\n"
                                                       : "random_pop = false\n");
    fprintf(file, "msn_offer = %d\n", MissionOffer.GetMadLibID());
    fprintf(file, "msn_title = %d\n", MissionTitle.GetMadLibID());
    if (m_NNPath.IsActive())
        m_NNPath.Save(file);
    if (TriggerSavePending)
    {
        fprintf(file, "\n[TriggerSave]\n");
        fprintf(file, "trigger = %u\n", m_SaveTriggerID);
        return;
    }
    for (MissionRTC const& script : m_RTCScripts)
    {
        if (script.Finished)
            continue;
        fprintf(file, "rtc = %s, %s\n", script.Path.Data, script.Repeatable ? "true" : "false");
    }
    for (MissionAmbientScene const& scene : AmbientScenes)
        fprintf(file, "ambi_scene = %s, %u, %u\n", scene.Path.Data, (unsigned int)scene.RoomID,
                (unsigned int)scene.BaseID);
    for (FixedString<0x30> const& label : m_FriendlyFireOffLabels)
        fprintf(file, "friendly_fire_excused = %s\n", label.Data);
    fprintf(file, "story_cue = %d\n", m_StoryCue);
    for (TriggerMap::iterator trigger : m_ActiveTriggers)
    {
        fprintf(file, "\n[TriggerSave]\n");
        fprintf(file, "trigger = %u\n", trigger->first);
        trigger->second.Condition->Save(file);
    }
}

// Helpers local to this file.
namespace
{
    // 0 keeps the text of the ini.
    void LoadSavedMadLib(INIReader const* reader, FmtStr* text)
    {
        unsigned int const madLibID = (unsigned int)reader->GetValueInt(0);
        if (madLibID == 0)
            return;
        text->Reset();
        text->BeginMadLib(madLibID);
    }
} // namespace

void CMissionScript::RejoinSavedMission()
{
    CContentPlayerState* const player = GetPlayerState();
    if (player == nullptr)
        return;
    IDString objectiveIDs;
    objectiveIDs.Clear();
    player->JoinMissionAsGroup(ControllerID, NO_BASE_ID, &objectiveIDs, false, 0);
    if (m_StoryEvents != nullptr)
        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_JOINED, m_JoinedChapter, ControllerID);
}

void CMissionScript::LoadMissionStateSection(INIReader* reader, bool* rtcReleased)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("rtc"))
        {
            // The first "rtc" releases the started scripts.
            if (!*rtcReleased)
                ReleaseRTCScripts();
            MissionRTC script;
            script.Path = reader->GetValueString(0);
            script.Repeatable = reader->GetValueBool(1);
            m_RTCScripts.push_back(std::move(script));
            *rtcReleased = true;
            continue;
        }
        if (reader->IsValue("ambi_scene"))
        {
            MissionAmbientScene scene;
            scene.Handle = -1;
            scene.Path = reader->GetValueString(0);
            scene.RoomID = (BaseRoomID)reader->GetValueInt(1);
            scene.BaseID = (UniverseBaseID)reader->GetValueInt(2);
            AmbientScenes.push_back(scene);
            continue;
        }
        if (reader->IsValue("friendly_fire_excused"))
        {
            FixedString<0x30> label;
            label = reader->GetValueString(0);
            m_FriendlyFireOffLabels.push_back(label);
            continue;
        }
        if (reader->IsValue("mission_accepted"))
        {
            if (reader->GetValueBool(0))
                RejoinSavedMission();
            continue;
        }
        if (reader->IsValue("att_clamp"))
        {
            SpacePopSetAttackClamp(reader->GetValueBool(0));
            continue;
        }
        if (reader->IsValue("tradelane_attacks"))
        {
            SpacePopSetEncounterEnabled(reader->GetValueBool(0));
            continue;
        }
        if (reader->IsValue("scan_clamp"))
        {
            g_MissionScanClamp = reader->GetValueBool(0);
            continue;
        }
        if (reader->IsValue("gcs_clamp"))
        {
            ContentSetGcsClampEnabled(reader->GetValueBool(0));
            continue;
        }
        if (reader->IsValue("random_pop"))
        {
            SpacePopSetPopulationEnabled(reader->GetValueBool(0));
            continue;
        }
        if (reader->IsValue("hostile_clamp"))
        {
            SpacePopSetHostileClamp(reader->GetValueBool(0));
            continue;
        }
        if (reader->IsValue("msn_offer"))
        {
            LoadSavedMadLib(reader, &MissionOffer);
            continue;
        }
        if (reader->IsValue("msn_title"))
        {
            LoadSavedMadLib(reader, &MissionTitle);
            continue;
        }
        if (reader->IsValue("nnpath"))
        {
            HideAllObjectives();
            m_NNPath.Load(reader, this);
        }
    }
}

void CMissionScript::LoadTriggerSave(INIReader* reader, bool* triggersDropped)
{
    while (reader->ReadValue())
    {
        if (!reader->IsValue("trigger"))
            continue;
        // The first "trigger" of the save replaces the active and pending triggers of
        // the ini. The states of the triggers stay.
        if (!*triggersDropped)
        {
            m_ActiveTriggers.clear();
            m_InitiallyActive.clear();
            m_PendingActivations.clear();
        }
        // MISSION_START activates the trigger.
        unsigned int const triggerID = (unsigned int)reader->GetValueInt(0);
        m_InitiallyActive.insert(triggerID);
        TriggerMap::const_iterator const trigger = m_TriggerMap.find(triggerID);
        if (trigger != m_TriggerMap.end())
            trigger->second.Condition->Load(reader);
        *triggersDropped = true;
    }
}

// The loop ends at [BStoryMissionDone]. [NNObjective] is read only after [MissionState].
// Retail: 0x06ebae10
void CMissionScript::LoadMissionState(INIReader* reader)
{
    bool missionStateSeen = false;
    bool rtcReleased = false;
    bool triggersDropped = false;
    bool objectivesCleared = false;
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("MissionState"))
        {
            m_NeedsObjectiveRenumber = true;
            missionStateSeen = true;
            LoadMissionStateSection(reader, &rtcReleased);
            continue;
        }
        if (reader->IsHeader("TriggerSave"))
        {
            LoadTriggerSave(reader, &triggersDropped);
            continue;
        }
        if (reader->IsHeader("NNObjective") && missionStateSeen)
        {
            // The first objective of the save replaces those of the ini.
            if (!objectivesCleared)
            {
                ClearObjectives();
                objectivesCleared = true;
            }
            LoadNNObjective(reader, this, &GetFirstPlayer()->GetObjectives());
            continue;
        }
        if (reader->IsHeader("BStoryMissionDone"))
            return;
    }
}

// Apply mission job settings for no_flee or restore the pilot's values for normal_flee.
// Retail: 0x06ebb620
void CMissionScript::SubmitNpcPersonality(CContentNpcShip* npc, PilotFleeMode mode)
{
    if (npc == nullptr)
        return;
    WorldObjectID const shipID = npc->SpaceObjID;
    pub::AI::Personality localPersonality;
    if (!pub::AI::GetPersonality(shipID, localPersonality))
        return;
    if (mode == PILOT_NO_FLEE)
    {
        localPersonality.JobParams.RangeThreshold = 0;
        localPersonality.JobParams.SceneToughnessThreshold = pub::AI::Personality::TOUGHNESS_HARDEST;
        localPersonality.JobParams.LootPreferenceMask = 0;
        localPersonality.JobParams.FleeSceneThreatStyle = pub::AI::Personality::TOUGHNESS_HARDEST;
        localPersonality.JobParams.FleeWhenHullDamagedPercent = 0;
        localPersonality.JobParams.FleeWhenLeaderFleesStyle = 0;
        localPersonality.JobParams.FleeNoWeaponsStyle = 0;
    }
    else if (mode == PILOT_NORMAL_FLEE)
    {
        // The job values come from the ship's own pilot, or without one from its npcships
        // entry.
        pub::AI::Personality pilotPersonality;
        IDString pilotID = npc->GetPilotID();
        bool loaded = false;
        if (pilotID.IsEmpty())
        {
            NpcShipArch const* const arch = FindNpcShipArchByShip(npc->GetShipArchID());
            if (arch != nullptr)
                loaded = GetPilotPersonality(arch->Pilot.ID, &pilotPersonality);
        }
        else
        {
            loaded = GetPilotPersonality(pilotID.ID, &pilotPersonality);
        }
        if (loaded)
        {
            localPersonality.JobParams.FleeSceneThreatStyle = pilotPersonality.JobParams.FleeSceneThreatStyle;
            localPersonality.JobParams.FleeWhenHullDamagedPercent = pilotPersonality.JobParams.FleeWhenHullDamagedPercent;
            localPersonality.JobParams.FleeWhenLeaderFleesStyle = pilotPersonality.JobParams.FleeWhenLeaderFleesStyle;
            localPersonality.JobParams.FleeNoWeaponsStyle = pilotPersonality.JobParams.FleeNoWeaponsStyle;
            localPersonality.JobParams.SceneToughnessThreshold = pilotPersonality.JobParams.SceneToughnessThreshold;
            localPersonality.JobParams.RangeThreshold = pilotPersonality.JobParams.RangeThreshold;
            localPersonality.JobParams.LootPreferenceMask = pilotPersonality.JobParams.LootPreferenceMask;
        }
    }
    pub::AI::CSetPersonalityParams params;
    params.ValueSet = 1;
    params.Value = localPersonality;
    params.StateGraphID = pub::AI::GetStateGraphID(shipID);
    params.ContentCallbackObject = static_cast<pub::AI::CContentCallback*>(npc);
    params.DirectiveCallbackObject = static_cast<pub::AI::CDirectiveCallback*>(npc);
    pub::AI::SubmitState(shipID, &params);
}
