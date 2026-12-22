// Parse and Execute of the mission trigger actions (Act_*) declared in MissionAct.h; the nag
// actions and the nag objects are in MissionNag.cpp.
//
// Retail: Content.dll.

#include "MissionAct.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "SpaceSupport/DockQueues.h"
#include "Encounters/Formations.h"
#include "Guides/Guides.h"
#include "NPCs/ContentNpcShip.h"
#include "MissionDialogs.h"
#include "MissionScript.h"
#include "SpaceSupport/SpacePop.h"
#include "Encounters/RandomEncounters.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Decomp/BitCast.h"
#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The mission message Act_Save shows before it saves.
    constexpr unsigned int SAVE_MESSAGE_STRID = 0x762;

    // The longest comm duration in seconds; a longer one, 0 or one below -1 becomes -1.
    constexpr int MAX_COMM_DURATION_SECONDS = 10;
} // namespace

// Retail: 0x06ec9530
float GetRepValueFromName(FixedString<0x40> name)
{
    if (_stricmp(name.Data, "REP_HOSTILE_MAXIMUM") == 0)
        return REP_HOSTILE_MAXIMUM;
    if (_stricmp(name.Data, "REP_HOSTILE_THRESHOLD") == 0)
        return REP_HOSTILE_THRESHOLD;
    if (_stricmp(name.Data, "REP_NEUTRAL_HOSTILE") == 0)
        return REP_NEUTRAL_HOSTILE;
    if (_stricmp(name.Data, "REP_NEUTRAL") == 0)
        return REP_NEUTRAL;
    if (_stricmp(name.Data, "REP_NEUTRAL_FRIENDLY") == 0)
        return REP_NEUTRAL_FRIENDLY;
    if (_stricmp(name.Data, "REP_FRIEND_THRESHOLD") == 0)
        return REP_FRIEND_THRESHOLD;
    if (_stricmp(name.Data, "REP_FRIEND_MAXIMUM") == 0)
        return REP_FRIEND_MAXIMUM;
    return NO_ATTITUDE;
}

CAct::CAct(CMissionScript* mission)
    : m_Mission(mission)
    , m_TriggerID(0)
{
}

// Retail: 0x06ec47c0
CAct::~CAct()
{
}

// Retail: 0x06ebf700
void CAct::SetTriggerID(unsigned int id)
{
    m_TriggerID = id;
}

// Retail: 0x06ec7880
CActActTrig::CActActTrig(CMissionScript* mission)
    : CAct(mission)
    , m_TargetTriggerID(0)
{
    m_TargetTriggerID = CreateID("");
}

// Retail: 0x06ec7900
void CActActTrig::Parse(INIReader& reader)
{
    m_TargetTriggerID = CreateID(reader.GetValueString(0));
}

// The mission activates the trigger after all triggers have seen the current message.
// Retail: 0x06ec7920
void CActActTrig::Execute()
{
    if (m_Mission != nullptr)
    {
        m_Mission->AddPendingActivation(m_TargetTriggerID, m_TriggerID);
    }
}

// Retail: 0x06ec55c0
CActChangeState::CActChangeState(CMissionScript* mission)
    : CAct(mission)
    , m_State(MISSION_STATE_UNKNOWN)
    , m_MadLibID(DEFAULT_STATE_MESSAGE_ID)
{
}

// Retail: 0x06ec55f0
void CActChangeState::Parse(INIReader& reader)
{
    m_State = m_Mission->MissionStateFromName(reader.GetValueString(0));
    if (!reader.IsValueEmpty(1))
        m_MadLibID = (unsigned int)reader.GetValueInt(1);
}

// The mission applies the requested state after dispatching this message.
// Retail: 0x06ec5640
void CActChangeState::Execute()
{
    m_Mission->SetDesiredMissionState(m_State, m_MadLibID);
}

// Retail: 0x06ec79e0
CActDeactTrig::CActDeactTrig(CMissionScript* mission)
    : CAct(mission)
    , m_TargetTriggerID(0)
{
    m_TargetTriggerID = CreateID("");
}

// Retail: 0x06ec7900
void CActDeactTrig::Parse(INIReader& reader)
{
    m_TargetTriggerID = CreateID(reader.GetValueString(0));
}

// Retail: 0x06ec7a60
void CActDeactTrig::Execute()
{
    if (m_Mission != nullptr)
        m_Mission->DeactivateTrigger(m_TargetTriggerID);
}

// Retail: 0x06ec8b00
CActGcsClamp::CActGcsClamp(CMissionScript* mission)
    : CAct(mission)
    , m_Clamp(false)
{
}

// Retail: 0x06ecdb30
void CActGcsClamp::Parse(INIReader& reader)
{
    m_Clamp = reader.GetValueBool(0);
}

// Retail: 0x06ec8b30
void CActGcsClamp::Execute()
{
    SpacePopSetGcsClampEnabled(m_Clamp);
}

// Retail: 0x06ecdb10
CActRandomPop::CActRandomPop(CMissionScript* mission)
    : CAct(mission)
    , m_Enabled(false)
{
}

// Retail: 0x06ecdb30
void CActRandomPop::Parse(INIReader& reader)
{
    m_Enabled = reader.GetValueBool(0);
}

// Retail: 0x06ecdb50
void CActRandomPop::Execute()
{
    SpacePopSetPopulationEnabled(m_Enabled);
}

// Retail: 0x06ecdb70
CActRandomPopSphere::CActRandomPopSphere(CMissionScript* mission)
    : CAct(mission)
    , m_Center{0.0f, 0.0f, 0.0f}
    , m_Radius(0.0f)
    , m_Mode(RANDOM_POP_SPHERE_ON)
{
}

// Retail: 0x06ecdb90
void CActRandomPopSphere::Parse(INIReader& reader)
{
    m_Center = reader.GetVector();
    m_Radius = reader.GetValueFloat(3);
    FixedString<0x40> modeName;
    modeName = reader.GetValueString(4);
    if (_stricmp(modeName.Data, "on") == 0)
    {
        m_Mode = RANDOM_POP_SPHERE_ON;
        return;
    }
    if (_stricmp(modeName.Data, "off") == 0)
        m_Mode = RANDOM_POP_SPHERE_OFF;
}

// Retail: 0x06ecdc80
void CActRandomPopSphere::Execute()
{
    if (m_Mode == RANDOM_POP_SPHERE_ON)
        SpacePopRemoveExclusionSphere(EXCLUSION_SPHERE_ALL_SYSTEMS, m_Center.x, m_Center.y,
                                      m_Center.z, m_Radius);
    else if (m_Mode == RANDOM_POP_SPHERE_OFF)
        SpacePopAddExclusionSphere(EXCLUSION_SPHERE_ALL_SYSTEMS, m_Center.x, m_Center.y,
                                   m_Center.z, m_Radius);
}

// Retail: 0x06ece780
CActRpopAttClamp::CActRpopAttClamp(CMissionScript* mission)
    : CAct(mission)
    , m_Clamp(false)
{
}

// Retail: 0x06ecdb30
void CActRpopAttClamp::Parse(INIReader& reader)
{
    m_Clamp = reader.GetValueBool(0);
}

// Retail: 0x06ece7a0
void CActRpopAttClamp::Execute()
{
    SpacePopSetAttackClamp(m_Clamp);
}

// Retail: 0x06ece7b0
CActRpopTlAttacksEnabled::CActRpopTlAttacksEnabled(CMissionScript* mission)
    : CAct(mission)
    , m_Enabled(false)
{
}

// Retail: 0x06ecdb30
void CActRpopTlAttacksEnabled::Parse(INIReader& reader)
{
    m_Enabled = reader.GetValueBool(0);
}

// Retail: 0x06ece7d0
void CActRpopTlAttacksEnabled::Execute()
{
    SpacePopSetEncounterEnabled(m_Enabled);
}

// Retail: 0x06ec4750
CActSave::CActSave(CMissionScript* mission)
    : CAct(mission)
    , m_SaveTriggerID(0)
    , m_SaveType(1)
{
}

// Retail: 0x06ec47e0
void CActSave::Parse(INIReader& reader)
{
    m_SaveTriggerID = CreateID(reader.GetValueString(0));
    if (!reader.IsValueEmpty(1))
        m_SaveType = (unsigned int)reader.GetValueInt(1);
}

// The checkpoint skips the usual object snapshot.
// Retail: 0x06ec4820
void CActSave::Execute()
{
    m_Mission->TriggerSavePending = true;
    m_Mission->SetSaveTriggerID(m_SaveTriggerID);
    FmtStr text;
    text.BeginMadLib(SAVE_MESSAGE_STRID);
    pub::Player::DisplayMissionMessage(m_Mission->PlayerID, text,
                                       MISSION_MSG_OBJECTIVE, true);
    pub::Save(m_Mission->PlayerID, m_SaveType);
}

// Retail: 0x06ecab80
CActSetVibeOfferBaseHack::CActSetVibeOfferBaseHack(CMissionScript* mission)
    : CAct(mission)
    , m_BaseID(0)
{
}

// Retail: 0x06ecabc0
void CActSetVibeOfferBaseHack::Parse(INIReader& reader)
{
    m_BaseID = pub::GetNicknameID(reader.GetValueString(0));
}

// Retail: 0x06ecabe0
void CActSetVibeOfferBaseHack::Execute()
{
    if (m_Mission->PlayerState == nullptr)
        return;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return;
    int baseRep = -1;
    int playerRep = -1;
    if (pub::SpaceObj::GetSolarRep(m_BaseID, baseRep) != 0)
        return;
    if (pub::Player::GetRep(m_Mission->PlayerID, playerRep) != 0)
        return;
    pub::Reputation::SetAttitude(baseRep, playerRep, REP_FRIEND_MAXIMUM);
}

// Helpers local to this file.
namespace
{
    void ResetMadLib(FmtStr& text, unsigned int madLibID)
    {
        text.Reset();
        text.BeginMadLib(madLibID);
    }
} // namespace

// Retail: 0x06ec7ec0
CActAdjAcct::CActAdjAcct(CMissionScript* mission)
    : CAct(mission)
    , m_Amount(0)
{
}

// Retail: 0x06ec9ac0
void CActAdjAcct::Parse(INIReader& reader)
{
    m_Amount = reader.GetValueInt(0);
}

// Retail: 0x06ec7ef0
void CActAdjAcct::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) != nullptr)
    {
        unsigned int const playerID = m_Mission->PlayerState->GetPlayerID();
        pub::Player::AdjustCash(playerID, m_Amount);
    }
}

// Retail: 0x06ec8a30
CActForceLand::CActForceLand(CMissionScript* mission)
    : CAct(mission)
    , m_BaseID(0)
{
}

// Retail: 0x06ec8a60
void CActForceLand::Parse(INIReader& reader)
{
    FixedString<0x20> name;
    name = reader.GetValueString(0);
    pub::GetBaseID(m_BaseID, name.Data);
}

// Retail: 0x06ec8ae0
void CActForceLand::Execute()
{
    pub::Player::ForceLand(m_Mission->PlayerID, m_BaseID);
}

// Retail: 0x06ecad60
CActGiveNNObjs::CActGiveNNObjs(CMissionScript* mission)
    : CAct(mission)
{
}

// Retail: 0x06ebf6f0
void CActGiveNNObjs::Parse(INIReader& /*Reader*/)
{
}

// Retail: 0x06ecad80
void CActGiveNNObjs::Execute()
{
    m_Mission->RenumberAllObjectives();
}

// Retail: 0x06ecd340
CActPlayNN::CActPlayNN(CMissionScript* mission)
    : CAct(mission)
    , m_MessageID(0)
{
}

// Retail: 0x06ecabc0
void CActPlayNN::Parse(INIReader& reader)
{
    m_MessageID = pub::GetNicknameID(reader.GetValueString(0));
}

// Retail: 0x06ecd370
void CActPlayNN::Execute()
{
    pub::Player::SendNNMessage(m_Mission->PlayerID, m_MessageID);
}

// Retail: 0x06ecd390
CActPlaySoundEffect::CActPlaySoundEffect(CMissionScript* mission)
    : CAct(mission)
    , m_SoundID(0)
{
}

// Retail: 0x06ecabc0
void CActPlaySoundEffect::Parse(INIReader& reader)
{
    m_SoundID = pub::GetNicknameID(reader.GetValueString(0));
}

// Retail: 0x06ecd3c0
void CActPlaySoundEffect::Execute()
{
    pub::Audio::PlaySoundEffect(m_Mission->PlayerID, m_SoundID);
}

// Retail: 0x06ecd4f0
CActPobjIdle::CActPobjIdle(CMissionScript* mission)
    : CAct(mission)
{
}

// Retail: 0x06ebf6f0
void CActPobjIdle::Parse(INIReader& /*Reader*/)
{
}

// Retail: 0x06ecd510
void CActPobjIdle::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    CContentPlayerShip* const ship = m_Mission->PlayerState->GetShipObject();
    if (ship == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: Act_PobjIdle: player %u has no ship in space; the act "
                "does nothing\n",
                __FILE__, __LINE__, m_Mission->PlayerID);
        return;
    }
    pub::AI::CDirectiveIdleOp op;
    pub::AI::SubmitDirective(ship->SpaceObjID, &op);
}

// Retail: 0x06ec9300
CActSetOffer::CActSetOffer(CMissionScript* mission)
    : CAct(mission)
    , m_OfferID(0)
{
}

// Retail: 0x06ec9ac0
void CActSetOffer::Parse(INIReader& reader)
{
    m_OfferID = (unsigned int)reader.GetValueInt(0);
}

// Retail: 0x06ec9330
void CActSetOffer::Execute()
{
    ResetMadLib(m_Mission->MissionOffer, m_OfferID);
    if (m_Mission->MissionOffer.GetMadLibID() != IDS_BLANK && m_Mission->MissionOffer.GetMadLibID() != 0)
        pub::Player::DisplayMissionMessage(m_Mission->PlayerID, m_Mission->MissionOffer,
                                           MISSION_MSG_HISTORY, true);
    m_Mission->RenumberAllObjectives();
}

// Retail: 0x06ec9a90
CActSetTitle::CActSetTitle(CMissionScript* mission)
    : CAct(mission)
    , m_TitleID(0)
{
}

// Retail: 0x06ec9ac0
void CActSetTitle::Parse(INIReader& reader)
{
    m_TitleID = (unsigned int)reader.GetValueInt(0);
}

// Retail: 0x06ec9ae0
void CActSetTitle::Execute()
{
    ResetMadLib(m_Mission->MissionTitle, m_TitleID);
    m_Mission->RenumberAllObjectives();
}

// Retail: 0x06ece730
CActRevertCam::CActRevertCam(CMissionScript* mission)
    : CAct(mission)
{
}

// Retail: 0x06ebf6f0
void CActRevertCam::Parse(INIReader& /*Reader*/)
{
}

// Retail: 0x06ece750
void CActRevertCam::Execute()
{
    if (pub::Player::RevertCamera(m_Mission->PlayerID) == 0)
        m_Mission->RevertStaticCam();
}

// Retail: 0x06ec7a80
CActDebugMsg::CActDebugMsg(CMissionScript* mission)
    : CAct(mission)
{
    m_Text.Clear();
}

// Retail: 0x06ec7af0
void CActDebugMsg::Parse(INIReader& reader)
{
    m_Text = reader.GetValueString(0);
}

// Retail: 0x06ea1460
void CActDebugMsg::Execute()
{
}

// Retail: 0x06ec8370
CActDisableEnc::CActDisableEnc(CMissionScript* mission)
    : CAct(mission)
{
    m_Encounter.Clear();
}

// Retail: 0x06ec83e0
void CActDisableEnc::Parse(INIReader& reader)
{
    m_Encounter = reader.GetValueString(0);
}

// Retail: 0x06ec8440
void CActDisableEnc::Execute()
{
    for (MissionRandEnc& encounter : m_Mission->RandEncs)
    {
        if (strcmp(encounter.Nickname.Data, m_Encounter.Data) == 0)
            encounter.Enabled = false;
    }
}

// Retail: 0x06ec85b0
CActEnableEnc::CActEnableEnc(CMissionScript* mission)
    : CAct(mission)
{
    m_Encounter.Clear();
}

// Retail: 0x06ec83e0
void CActEnableEnc::Parse(INIReader& reader)
{
    m_Encounter = reader.GetValueString(0);
}

// Retail: 0x06ec8620
void CActEnableEnc::Execute()
{
    for (MissionRandEnc& encounter : m_Mission->RandEncs)
    {
        if (strcmp(encounter.Nickname.Data, m_Encounter.Data) == 0)
        {
            encounter.Populator->Reset(encounter.Params);
            encounter.Enabled = true;
        }
    }
}

// Retail: 0x06ec84c0
CActDisableTradelane::CActDisableTradelane(CMissionScript* mission)
    : CAct(mission)
    , m_RingID(0)
{
}

// Retail: 0x06ecabc0
void CActDisableTradelane::Parse(INIReader& reader)
{
    m_RingID = pub::GetNicknameID(reader.GetValueString(0));
}

// Retail: 0x06ec84f0
void CActDisableTradelane::Execute()
{
    pub::SpaceObj::DrainShields(m_RingID);
}

// Retail: 0x06ec8500
CActDockRequest::CActDockRequest(CMissionScript* mission)
    : CAct(mission)
    , m_TargetID(0)
{
}

// Retail: 0x06ecabc0
void CActDockRequest::Parse(INIReader& reader)
{
    m_TargetID = pub::GetNicknameID(reader.GetValueString(0));
}

// Retail: 0x06ec8570
void CActDockRequest::Execute()
{
    CContentPlayerState* const player = GetFirstContentPlayerState();
    if (player == nullptr)
        return;
    CContentPlayerShip* const ship = player->GetShipObject();
    if (ship == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: Act_DockRequest: player %u has no ship in space; the act "
                "does nothing\n",
                __FILE__, __LINE__, player->GetPlayerID());
        return;
    }
    unsigned int const shipID = ship->SpaceObjID;
    pub::SpaceObj::DockRequest(shipID, m_TargetID);
}

// Retail: 0x06ec86a0
CActEnableManeuver::CActEnableManeuver(CMissionScript* mission)
    : CAct(mission)
    , m_ManeuverID(-1)
    , m_Enable(true)
{
}

// Retail: 0x06ec86d0
void CActEnableManeuver::Parse(INIReader& reader)
{
    m_ManeuverID = BehaviorTypes::GetBehaviorID(reader.GetValueString(0));
    m_Enable = reader.GetValueBool(1);
}

// Retail: 0x06ec8710
void CActEnableManeuver::Execute()
{
    pub::AI::EnableManeuver(m_Mission->PlayerState->GetShipID(), m_ManeuverID, m_Enable);
}

// Retail: 0x06ec5f70
CActLockManeuvers::CActLockManeuvers(CMissionScript* mission)
    : CAct(mission)
    , m_Lock(false)
{
}

// Retail: 0x06ecdb30
void CActLockManeuvers::Parse(INIReader& reader)
{
    m_Lock = reader.GetValueBool(0);
}

// Retail: 0x06ec5fa0
void CActLockManeuvers::Execute()
{
    pub::AI::LockManeuvers(m_Mission->PlayerState->GetShipID(), m_Lock);
}

// Retail: 0x06ecaf90
CActHostileClamp::CActHostileClamp(CMissionScript* mission)
    : CAct(mission)
    , m_Clamp(true)
{
}

// Retail: 0x06ecafc0
void CActHostileClamp::Parse(INIReader& reader)
{
    m_Clamp = !reader.GetValueBool(0);
}

// Retail: 0x06ecafe0
void CActHostileClamp::Execute()
{
    SpacePopSetHostileClamp(m_Clamp);
}

// Retail: 0x06ecb3f0
CActNagClamp::CActNagClamp(CMissionScript* mission)
    : CAct(mission)
    , m_Clamp(false)
{
}

// Retail: 0x06ecdb30
void CActNagClamp::Parse(INIReader& reader)
{
    m_Clamp = reader.GetValueBool(0);
}

// Retail: 0x06ecb420
void CActNagClamp::Execute()
{
    for (auto const& [npcID, npc] : m_Mission->NpcObjects)
        npc->SetCommMuted(m_Clamp);
    m_Mission->SetNagClamp(m_Clamp);
}

// Retail: 0x06eccb30
CActPlayerEnemyClamp::CActPlayerEnemyClamp(CMissionScript* mission)
    : CAct(mission)
    , m_MinClamp(2)
    , m_MaxClamp(2)
{
}

// Retail: 0x06eccb60
void CActPlayerEnemyClamp::Parse(INIReader& reader)
{
    m_MinClamp = reader.GetValueInt(0);
    m_MaxClamp = reader.GetValueInt(1);
}

// Retail: 0x06eccb90
void CActPlayerEnemyClamp::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    if (!IsSetID(m_Mission->PlayerState->GetShipID()))
        return;
    pub::AI::SetPlayerEnemyClamp(m_Mission->PlayerState->GetShipObject()->SpaceObjID, m_MinClamp,
                                    m_MaxClamp);
}

// Retail: 0x06ecb350
CActMovePlayer::CActMovePlayer(CMissionScript* mission)
    : CAct(mission)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_RadiusSq(0.0f)
{
}

// Retail: 0x06ecb370
void CActMovePlayer::Parse(INIReader& reader)
{
    m_Position = reader.GetVector();
    float const radius = reader.GetValueFloat(3);
    m_RadiusSq = reader.GetValueFloat(3) * radius;
}

// Retail: 0x06ecb3d0
void CActMovePlayer::Execute()
{
    m_Mission->MovePlayer(&m_Position, m_RadiusSq);
}

// Retail: 0x06ece170
CActRemoveRTC::CActRemoveRTC(CMissionScript* mission)
    : CAct(mission)
{
    m_RTCFile.Clear();
}

// Retail: 0x06ec1be0
void CActRemoveRTC::Parse(INIReader& reader)
{
    m_RTCFile = reader.GetValueString(0);
}

// Retail: 0x06ece1e0
void CActRemoveRTC::Execute()
{
    m_Mission->RemoveRTC(&m_RTCFile);
}

// Retail: 0x06ec8f20
CActSetNNHidden::CActSetNNHidden(CMissionScript* mission)
    : CAct(mission)
    , m_Visible(false)
    , m_ObjectiveID(0)
{
    m_ObjectiveID = CreateID("");
}

// Retail: 0x06ec8fa0
void CActSetNNHidden::Parse(INIReader& reader)
{
    m_ObjectiveID = CreateID(reader.GetValueString(0));
    m_Visible = !reader.GetValueBool(1);
}

// "all" hides every objective whatever value 1 says, and keeps the path.
// Retail: 0x06ec8fe0
void CActSetNNHidden::Execute()
{
    if (m_ObjectiveID == CreateID("all"))
    {
        m_Mission->HideAllObjectives();
        return;
    }
    m_Mission->GetNNPath().Reset();
    m_Mission->SetObjectiveVisible(&m_ObjectiveID, m_Visible);
}

// Retail: 0x06ec9030
CActSetNNObj::CActSetNNObj(CMissionScript* mission)
    : CAct(mission)
    , m_ObjectiveID(0)
    , m_State(OBJECTIVE_REQUEST_HISTORY | OBJECTIVE_REQUEST_PENDING | OBJECTIVE_STATE_NUMBERED)
{
    m_ObjectiveID = CreateID("");
}

// Retail: 0x06ec90b0
void CActSetNNObj::Parse(INIReader& reader)
{
    m_ObjectiveID = CreateID(reader.GetValueString(0));
    if (reader.IsValueEmpty(1))
        return;
    if (_stricmp(reader.GetValueString(1), "HISTORY") == 0)
        m_State = NN_OBJ_STATE_HISTORY;
    if (_stricmp(reader.GetValueString(1), "OBJECTIVE") == 0)
        m_State = NN_OBJ_STATE_OBJECTIVE;
    if (_stricmp(reader.GetValueString(1), "OBJECTIVE_HISTORY") == 0)
        m_State = NN_OBJ_STATE_OBJECTIVE_HISTORY;
}

// Retail: 0x06ec9150
void CActSetNNObj::Execute()
{
    m_Mission->GetNNPath().Reset();
    m_Mission->HideAllObjectives();
    m_Mission->SetObjectiveState(&m_ObjectiveID, m_State);
    m_Mission->SetObjectiveVisible(&m_ObjectiveID, true);
    m_Mission->RenumberAllObjectives();
}

// Retail: 0x06ec91a0
CActSetNNState::CActSetNNState(CMissionScript* mission)
    : CAct(mission)
    , m_ObjectiveID(0)
    , m_State(NN_OBJECTIVE_INACTIVE)
{
    m_ObjectiveID = CreateID("");
}

// Retail: 0x06ec9220
void CActSetNNState::Parse(INIReader& reader)
{
    m_ObjectiveID = CreateID(reader.GetValueString(0));
    if (_stricmp("ACTIVE", reader.GetValueString(1)) == 0)
    {
        m_State = NN_OBJECTIVE_ACTIVE;
        return;
    }
    if (_stricmp("INACTIVE", reader.GetValueString(1)) == 0)
    {
        m_State = NN_OBJECTIVE_INACTIVE;
        return;
    }
    if (_stricmp("COMPLETE", reader.GetValueString(1)) == 0)
    {
        m_State = NN_OBJECTIVE_COMPLETE;
        return;
    }
    if (_stricmp("FAILED", reader.GetValueString(1)) == 0)
        m_State = NN_OBJECTIVE_FAILED;
}

// Retail: 0x06ec92e0
void CActSetNNState::Execute()
{
    m_Mission->SetObjectiveState(&m_ObjectiveID, m_State);
}

// Retail: 0x06ecc720
CActNNIDs::CActNNIDs(CMissionScript* mission)
    : CAct(mission)
    , m_TextID(IDS_BLANK)
    , m_MessageType(MISSION_MSG_OBJECTIVE_HISTORY)
{
}

// Retail: 0x06ecc750
void CActNNIDs::Parse(INIReader& reader)
{
    m_TextID = reader.GetValueInt(0);
    if (reader.IsValueEmpty(1))
        return;
    if (_stricmp(reader.GetValueString(1), "OBJECTIVE") == 0)
    {
        m_MessageType = MISSION_MSG_OBJECTIVE;
        return;
    }
    if (_stricmp(reader.GetValueString(1), "HISTORY") == 0)
    {
        m_MessageType = MISSION_MSG_HISTORY;
        return;
    }
    if (_stricmp(reader.GetValueString(1), "OBJECTIVE_HISTORY") == 0)
        m_MessageType = MISSION_MSG_OBJECTIVE_HISTORY;
}

// Retail: 0x06ecc7f0
void CActNNIDs::Execute()
{
    FmtStr text;
    text.BeginMadLib((unsigned int)m_TextID);
    pub::Player::DisplayMissionMessage(m_Mission->PlayerID, text,
                                       m_MessageType, true);
}

// Retail: 0x06ecd120
CActPlayMusic::CActPlayMusic(CMissionScript* mission)
    : CAct(mission)
    , m_Cancel(false)
{
    m_Music.SpaceMusic = 0;
    m_Music.DangerMusic = 0;
    m_Music.BattleMusic = 0;
    m_Music.OverrideMusic = 0;
    m_Music.PlayOnce = false;
    float const noFade = -1.0f;
    m_Music.FadeBits = BitCast<unsigned int>(noFade);
}

// Retail: 0x06ecd160
void CActPlayMusic::Parse(INIReader& reader)
{
    if (reader.IsValueEmpty(0) || _stricmp(reader.GetValueString(0), "no_params") == 0)
    {
        m_Cancel = true;
        return;
    }
    unsigned int* const ids[4] = {&m_Music.SpaceMusic, &m_Music.DangerMusic, &m_Music.BattleMusic, &m_Music.OverrideMusic};
    for (unsigned int slot = 0; slot < 4; ++slot)
    {
        if (!reader.IsValueEmpty(slot) && _stricmp(reader.GetValueString(slot), "none") != 0)
            *ids[slot] = pub::GetNicknameID(reader.GetValueString(slot));
    }
    if (!reader.IsValueEmpty(4) && _stricmp(reader.GetValueString(4), "none") != 0)
    {
        float const fade = reader.GetValueFloat(4);
        m_Music.FadeBits = BitCast<unsigned int>(fade);
    }
    if (!reader.IsValueEmpty(5) && _stricmp(reader.GetValueString(5), "none") != 0)
        m_Music.PlayOnce = reader.GetValueBool(5);
}

// Retail: 0x06ecd310
void CActPlayMusic::Execute()
{
    if (m_Cancel)
    {
        pub::Audio::CancelMusic(m_Mission->PlayerID);
        return;
    }
    pub::Audio::SetMusic(m_Mission->PlayerID, m_Music);
}

// Retail: 0x06ecc8b0
CActPlayerCanDock::CActPlayerCanDock(CMissionScript* mission)
    : CAct(mission)
    , m_CanDock(false)
{
}

// Retail: 0x06ecc910
void CActPlayerCanDock::Parse(INIReader& reader)
{
    m_CanDock = reader.GetValueBool(0);
    for (unsigned int slot = 1; !reader.IsValueEmpty(slot); ++slot)
        m_Exceptions.push_back(pub::GetNicknameID(reader.GetValueString(slot)));
}

// Retail: 0x06eccb00
void CActPlayerCanDock::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) != nullptr)
        m_Mission->PlayerState->SetDockAccess(m_CanDock, &m_Exceptions);
}

// Retail: 0x06eccbe0
CActPlayerCanTradelane::CActPlayerCanTradelane(CMissionScript* mission)
    : CAct(mission)
    , m_CanTradelane(true)
{
}

// Retail: 0x06eccc50
void CActPlayerCanTradelane::Parse(INIReader& reader)
{
    m_CanTradelane = reader.GetValueBool(0);
    for (unsigned int slot = 1; !reader.IsValueEmpty(slot); slot += 2)
    {
        TlrException pair;
        pair.FirstRingID = pub::GetNicknameID(reader.GetValueString(slot));
        pair.SecondRingID = pub::GetNicknameID(reader.GetValueString(slot + 1));
        m_Exceptions.push_back(pair);
    }
}

// Retail: 0x06ecce90
void CActPlayerCanTradelane::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) != nullptr)
        m_Mission->PlayerState->SetTradelaneAccess(m_CanTradelane, &m_Exceptions);
}

// Retail: 0x06ec8080
CActDisableFriendlyFire::CActDisableFriendlyFire(CMissionScript* mission)
    : CAct(mission)
{
}

// Retail: 0x06ec81a0
void CActDisableFriendlyFire::Parse(INIReader& reader)
{
    for (unsigned int slot = 0; !reader.IsValueEmpty(slot); ++slot)
    {
        FixedString<0x30> label;
        label = reader.GetValueString(slot);
        m_Labels.push_back(label);
    }
}

// Retail: 0x06ec8270
void CActDisableFriendlyFire::Execute()
{
    for (FixedString<0x30> const& label : m_Labels)
    {
        bool listed = false;
        for (FixedString<0x30> const& knownLabel : m_Mission->GetFriendlyFireOffLabels())
        {
            if (strcmp(knownLabel.Data, label.Data) == 0)
            {
                listed = true;
                break;
            }
        }
        if (!listed)
            m_Mission->AddFriendlyFireOffLabel(label);
    }
}

// Retail: 0x06ecd990
CActSetInitialPlayerPos::CActSetInitialPlayerPos(CMissionScript* mission)
    : CAct(mission)
    , m_Orientation(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f)
    , m_Position{0.0f, 0.0f, 0.0f}
{
}

// Retail: 0x06ecd9e0
void CActSetInitialPlayerPos::Parse(INIReader& reader)
{
    m_Position = reader.GetVector();
    Quaternion rotation;
    rotation.z = reader.GetValueFloat(6);
    rotation.y = reader.GetValueFloat(5);
    rotation.x = reader.GetValueFloat(4);
    rotation.w = reader.GetValueFloat(3);
    m_Orientation = QuaternionToMatrix(rotation);
}

// Retail: 0x06ecdad0
void CActSetInitialPlayerPos::Execute()
{
    if (pub::Player::SetInitialPos(m_Mission->PlayerID, m_Position) == 0)
        pub::Player::SetInitialOrnt(m_Mission->PlayerID, m_Orientation);
}

// Retail: 0x06ec4e50
CActAdjHealth::CActAdjHealth(CMissionScript* mission)
    : CAct(mission)
    , m_LabelID(0)
    , m_Delta(0.0f)
{
}

// Retail: 0x06ec4ec0
void CActAdjHealth::Parse(INIReader& reader)
{
    m_LabelID = CreateID(reader.GetValueString(0));
    m_Delta = reader.GetValueFloat(1);
}

// Every new health is calculated before the first one is set.
// Retail: 0x06ec4f00
void CActAdjHealth::Execute()
{
    std::map<unsigned int, float> healthByObject;
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(m_LabelID);
    while (member != m_Mission->LabelObjects.upper_bound(m_LabelID))
    {
        float health = 0.0f;
        pub::SpaceObj::GetRelativeHealth(member->second, health);
        health = health + m_Delta;
        if (health < 0.0f)
            health = 0.0f;
        else if (health > 1.0f)
            health = 1.0f;
        healthByObject.insert(std::map<unsigned int, float>::value_type(member->second, health));
        ++member;
    }
    for (auto const& [objectID, health] : healthByObject)
        pub::SpaceObj::SetRelativeHealth(objectID, health);
}

// Retail: 0x06ec51f0
CActCallThorn::CActCallThorn(CMissionScript* mission)
    : CAct(mission)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_Mode(REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM)
{
    m_Target.Clear();
    m_Script.Clear();
}

// Values 1 to 3, the position, are read as integers.
// Retail: 0x06ec52e0
void CActCallThorn::Parse(INIReader& reader)
{
    m_Script = reader.GetValueString(0);
    if (reader.IsValueEmpty(2))
    {
        if (reader.IsValueEmpty(1))
            m_Target = "Player";
        else
            m_Target = reader.GetValueString(1);
        m_Mode = REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
        return;
    }
    m_Target = "Player";
    float const z = (float)reader.GetValueInt(3);
    float const y = (float)reader.GetValueInt(2);
    float const x = (float)reader.GetValueInt(1);
    m_Position = {x, y, z};
    m_Mode = REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY;
}

// The cutscene makes the player's ship invincible and mutes the nags, the NPCs and GCS.
// Retail: 0x06ec54b0
void CActCallThorn::Execute()
{
    unsigned int const targetID = m_Mission->GetLabelObjectID(&m_Target);
    if (!IsSetID(targetID))
        return;
    pub::SpaceObj::RequestSpaceScript(targetID, m_Position, m_Mode, m_Mission->PlayerID,
                                      m_Script.Data);
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    unsigned int const shipID = m_Mission->PlayerState->GetShipID();
    if (IsSetID(shipID))
        pub::SpaceObj::SetInvincible(shipID, true, false, 0.0f);
    m_Mission->SetNagClamp(true);
    for (auto const& [npcID, npc] : m_Mission->NpcObjects)
        npc->SetCommMuted(true);
    SpacePopSetGcsClampEnabled(true);
}

// Retail: 0x06ec5660
CActCloak::CActCloak(CMissionScript* mission)
    : CAct(mission)
    , m_Cloak(false)
{
    m_Formation.Clear();
}

// Retail: 0x06ec5690
void CActCloak::Parse(INIReader& reader)
{
    m_Formation = reader.GetValueString(0);
    m_Cloak = reader.GetValueBool(1);
}

// Retail: 0x06ec5700
void CActCloak::Execute()
{
    unsigned int const key = CreateID(m_Formation.Data);
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(key);
    while (member != m_Mission->LabelObjects.upper_bound(key))
    {
        FixedString<0x30> const name = m_Mission->GetMissionObjectName(&member->second);
        std::list<FixedString<0x30>>::iterator listed = m_Mission->DecloakedNames.begin();
        bool listedFlag = false;
        while (listed != m_Mission->DecloakedNames.end())
        {
            if (strcmp(listed->Data, name.Data) == 0)
            {
                listedFlag = true;
                break;
            }
            ++listed;
        }
        if (m_Cloak)
        {
            if (listedFlag)
                m_Mission->DecloakedNames.erase(listed);
        }
        else if (!listedFlag)
        {
            m_Mission->DecloakedNames.push_back(name);
        }

        pub::SpaceObj::EQInfo info;
        info.Type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        info.On = m_Cloak;
        pub::SpaceObj::ActivateEquipment(member->second, &info);
        ++member;
    }
}

// Retail: 0x06ec5cb0
CActLockDock::CActLockDock(CMissionScript* mission)
    : CAct(mission)
    , m_Mode(LOCK_DOCK_UNSPECIFIED)
{
    m_Target.Clear();
    m_Gate.Clear();
}

// Retail: 0x06ec5d60
void CActLockDock::Parse(INIReader& reader)
{
    m_Target = reader.GetValueString(0);
    m_Gate = reader.GetValueString(1);
    if (_stricmp(reader.GetValueString(2), "lock") == 0)
    {
        m_Mode = LOCK_DOCK_LOCK;
        return;
    }
    if (_stricmp(reader.GetValueString(2), "unlock") == 0)
        m_Mode = LOCK_DOCK_UNLOCK;
}

// "Everyone" locks the gate for the mission player and for the NPCs.
// Retail: 0x06ec5e60
void CActLockDock::Execute()
{
    unsigned int const gateID = pub::GetNicknameID(m_Gate.Data);
    unsigned int const noPlayer = 0;
    if (strcmp(m_Target.Data, "Player") == 0)
    {
        unsigned int const playerID = m_Mission->PlayerID;
        if (m_Mode == LOCK_DOCK_LOCK)
        {
            RegisterContentGateLock(playerID, gateID);
            return;
        }
        if (m_Mode == LOCK_DOCK_UNLOCK)
        {
            UnregisterContentGateLock(&playerID, &gateID);
            UnregisterContentGateLock(&noPlayer, &gateID);
        }
        return;
    }
    if (strcmp(m_Target.Data, "Everyone") != 0)
        return;

    unsigned int const playerID = m_Mission->PlayerID;
    if (m_Mode == LOCK_DOCK_LOCK)
    {
        RegisterContentGateLock(playerID, gateID);
        RegisterContentNpcGateLock(&gateID);
        return;
    }
    if (m_Mode == LOCK_DOCK_UNLOCK)
    {
        RemoveContentNpcGateLock(&gateID);
        UnregisterContentGateLock(&playerID, &gateID);
        UnregisterContentGateLock(&noPlayer, &gateID);
    }
}

// Retail: 0x06ec7f20
CActDestroy::CActDestroy(CMissionScript* mission)
    : CAct(mission)
    , m_DestroyMode(DESTROY_FUSE)
{
    m_Label.Clear();
}

// Retail: 0x06ec7f90
void CActDestroy::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    if (reader.IsValueEmpty(1))
        return;
    if (_stricmp(reader.GetValueString(1), "EXPLODE") == 0)
    {
        m_DestroyMode = DESTROY_FUSE;
        return;
    }
    if (_stricmp(reader.GetValueString(1), "SILENT") == 0)
        m_DestroyMode = DESTROY_VANISH;
}

// Retail: 0x06ec8050
void CActDestroy::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if (IsSetID(objectID))
        pub::SpaceObj::Destroy(objectID, m_DestroyMode);
}

// Retail: 0x06ec58a0
CActLightFuse::CActLightFuse(CMissionScript* mission)
    : CAct(mission)
    , m_Delay(0.0f)
{
    m_Label.Clear();
    m_Fuse.Clear();
}

// Retail: 0x06ec5960
void CActLightFuse::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Fuse = reader.GetValueString(1);
    if (!reader.IsValueEmpty(2))
        m_Delay = reader.GetValueFloat(2);
}

// Retail: 0x06ec5a40
void CActLightFuse::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if (!IsSetID(objectID))
        return;
    pub::SpaceObj::LightFuse(objectID, m_Fuse.Data, m_Delay);
}

// Retail: 0x06ec7b50
CActAddAmbient::CActAddAmbient(CMissionScript* mission)
    : CAct(mission)
    , m_Handle(-1)
    , m_RoomID(0)
    , m_BaseID(0)
{
    m_Path.Clear();
}

// Retail: 0x06ec7b90
void CActAddAmbient::Parse(INIReader& reader)
{
    m_Path = reader.GetValueString(0);
    pub::GetBaseID(m_BaseID, reader.GetValueString(2));
    m_RoomID = pub::GF::FindLocation(m_BaseID, reader.GetValueString(1));
}

// Retail: 0x06ec7c30
void CActAddAmbient::Execute()
{
    AmbientScriptDescription desc;
    desc.RoomID = m_RoomID;
    desc.ScriptID = 1;
    desc.Flags = 0;
    desc.Name = m_Path.Data;
    desc.Filter = m_Mission->PlayerID;
    m_Handle = (int)pub::GF::AmbientScriptCreate(desc);
    MissionAmbientScene scene;
    scene.Path = m_Path;
    scene.Handle = m_Handle;
    scene.RoomID = m_RoomID;
    scene.BaseID = m_BaseID;
    m_Mission->AmbientScenes.push_back(scene);
}

// Retail: 0x06ece1f0
CActRemoveAmbient::CActRemoveAmbient(CMissionScript* mission)
    : CAct(mission)
{
    m_Path.Clear();
}

// Retail: 0x06ec1be0
void CActRemoveAmbient::Parse(INIReader& reader)
{
    m_Path = reader.GetValueString(0);
}

// Retail: 0x06ece220
void CActRemoveAmbient::Execute()
{
    std::list<MissionAmbientScene>::iterator it = m_Mission->AmbientScenes.begin();
    for (; it != m_Mission->AmbientScenes.end(); ++it)
    {
        if (_stricmp(it->Path.Data, m_Path.Data) != 0)
            continue;
        unsigned long sceneHandle = (unsigned long)it->Handle;
        pub::GF::AmbientScriptDestroy(&sceneHandle);
        m_Mission->AmbientScenes.erase(it);
        return;
    }
}

// Retail: 0x06ec7cd0
CActAddRTC::CActAddRTC(CMissionScript* mission)
    : CAct(mission)
    , m_Repeatable(false)
{
    m_Path.Clear();
}

// Retail: 0x06ec7d40
void CActAddRTC::Parse(INIReader& reader)
{
    m_Path = reader.GetValueString(0);
    if (!reader.IsValueEmpty(1) && _stricmp(reader.GetValueString(1), "repeatable") == 0)
        m_Repeatable = true;
}

// Retail: 0x06ec7de0
void CActAddRTC::Execute()
{
    MissionRTC record;
    record.Path = m_Path;
    record.Repeatable = m_Repeatable;
    m_Mission->StartRTCScript(&record);
    m_Mission->AddRTCScript(record);
}

// Types and helpers local to this file.
namespace
{
    struct FleeModeName
    {
        char const* Name;
        PilotFleeMode Value;
    };
    int const FLEE_MODE_NAME_COUNT = 10;
    FleeModeName const FLEE_MODE_NAMES[FLEE_MODE_NAME_COUNT] = {
        {"no_flee", PILOT_NO_FLEE}, {"normal_flee", PILOT_NORMAL_FLEE},
    };
} // namespace

// Retail: 0x06ecd3e0
CActPilotParams::CActPilotParams(CMissionScript* mission)
    : CAct(mission)
    , m_FleeMode(PILOT_NO_FLEE)
{
    m_Label.Clear();
}

// Retail: 0x06ecd410
void CActPilotParams::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    char const* const mode = reader.GetValueString(1);
    for (int index = 0; index < FLEE_MODE_NAME_COUNT; ++index)
    {
        if (FLEE_MODE_NAMES[index].Name == nullptr)
            continue;
        if (_stricmp(mode, FLEE_MODE_NAMES[index].Name) == 0)
        {
            m_FleeMode = FLEE_MODE_NAMES[index].Value;
            return;
        }
    }
}

// Retail: 0x06ecd4c0
void CActPilotParams::Execute()
{
    CContentNpcShip* const npc = m_Mission->FindNpcByName(&m_Label);
    if (npc != nullptr)
        CMissionScript::SubmitNpcPersonality(npc, m_FleeMode);
}

// Retail: 0x06ecd560
CActPopUpDialog::CActPopUpDialog(CMissionScript* mission)
    : CAct(mission)
    , m_TitleID(IDS_BLANK)
    , m_TextID(IDS_BLANK)
    , m_Buttons(0)
{
}

// Retail: 0x06ecd5a0
void CActPopUpDialog::Parse(INIReader& reader)
{
    m_TitleID = (unsigned int)reader.GetValueInt(0);
    m_TextID = (unsigned int)reader.GetValueInt(1);
    if (reader.IsValueEmpty(2))
        return;
    FixedString<0x40> kind;
    kind = reader.GetValueString(2);
    if (_stricmp(kind.Data, "YES_NO") == 0)
    {
        m_Buttons = POP_UP_BUTTON_YES | POP_UP_BUTTON_NO;
        return;
    }
    if (_stricmp(kind.Data, "YES_NO_LATER") == 0)
    {
        m_Buttons = POP_UP_BUTTON_YES | POP_UP_BUTTON_NO | POP_UP_BUTTON_LATER;
        return;
    }
    if (_stricmp(kind.Data, "CLOSE") == 0)
        m_Buttons = POP_UP_BUTTON_CLOSE;
}

// Retail: 0x06ecd6a0
void CActPopUpDialog::Execute()
{
    FmtStr title;
    title.BeginMadLib(m_TitleID);
    FmtStr text;
    text.BeginMadLib(m_TextID);
    pub::Player::PopUpDialog(m_Mission->PlayerID, title, text, m_Buttons);
}

// Retail: 0x06ecd7d0
CActSetPriority::CActSetPriority(CMissionScript* mission)
    : CAct(mission)
    , m_LabelID(0)
    , m_Priority(SCRIPT_PRIORITY_ALWAYS_EXECUTE)
{
}

// Retail: 0x06ecd840
void CActSetPriority::Parse(INIReader& reader)
{
    m_LabelID = CreateID(reader.GetValueString(0));
    if (_stricmp(reader.GetValueString(1), "NORMAL") == 0)
    {
        m_Priority = SCRIPT_PRIORITY_NORMAL;
        return;
    }
    if (_stricmp(reader.GetValueString(1), "ALWAYS_EXECUTE") == 0)
        m_Priority = SCRIPT_PRIORITY_ALWAYS_EXECUTE;
}

// Retail: 0x06ecd8b0
void CActSetPriority::Execute()
{
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(m_LabelID);
    while (member != m_Mission->LabelObjects.upper_bound(m_LabelID))
    {
        CContentNpcShip* const npc = m_Mission->FindNpcByID(&member->second);
        if (npc != nullptr)
        {
            int const newPriority = m_Priority;
            npc->SetPriority(&newPriority);
        }
        ++member;
    }
}

// Retail: 0x06ec8b50
CActSetFlee::CActSetFlee(CMissionScript* mission)
    : CAct(mission)
    , m_Mode(SET_FLEE_CLEAR)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_Distance(0.0f)
    , m_Dock(false)
{
    m_Npc.Clear();
    m_Target.Clear();
}

// Retail: 0x06ec8b90
void CActSetFlee::Parse(INIReader& reader)
{
    if (_stricmp(reader.GetValueString(0), "CLEAR") == 0)
        m_Mode = SET_FLEE_CLEAR;
    else if (_stricmp(reader.GetValueString(0), "SET_POS") == 0)
        m_Mode = SET_FLEE_POSITION;
    else if (_stricmp(reader.GetValueString(0), "SET_OBJ") == 0)
        m_Mode = SET_FLEE_OBJECT;
    m_Npc = reader.GetValueString(1);
    if (m_Mode == SET_FLEE_POSITION)
    {
        m_Position = reader.GetVector(2);
        m_Distance = reader.GetValueFloat(5);
        m_Dock = reader.GetValueBool(6);
        return;
    }
    if (m_Mode == SET_FLEE_OBJECT)
    {
        m_Target = reader.GetValueString(2);
        m_Distance = reader.GetValueFloat(3);
        m_Dock = reader.GetValueBool(4);
    }
}

// Retail: 0x06ec8d40
void CActSetFlee::Execute()
{
    CContentNpcShip* const ship = m_Mission->FindNpcByName(&m_Npc);
    if (ship == nullptr)
        return;
    if (m_Mode == SET_FLEE_POSITION)
    {
        ship->SetFleePosition(&m_Position, &m_Distance);
        return;
    }
    if (m_Mode == SET_FLEE_OBJECT)
    {
        unsigned int const targetID = m_Mission->GetLabelObjectID(&m_Target);
        if (IsSetID(targetID))
            ship->SetFleeObject(&targetID, &m_Distance, m_Dock);
        return;
    }
    if (m_Mode == SET_FLEE_CLEAR)
        ship->ClearFlee();
}

// Retail: 0x06ec8dd0
CActSetLifeTime::CActSetLifeTime(CMissionScript* mission)
    : CAct(mission)
    , m_LifeTime(1.0f)
{
    m_Label.Clear();
}

// Retail: 0x06ec8e00
void CActSetLifeTime::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_LifeTime = reader.GetValueFloat(1);
}

// Retail: 0x06ec8e70
void CActSetLifeTime::Execute()
{
    CContentNpcShip* const named = m_Mission->FindNpcByName(&m_Label);
    if (named != nullptr)
    {
        named->Longevity = m_LifeTime;
        named->LifeTime = m_LifeTime;
        return;
    }
    unsigned int const labelID = CreateID(m_Label.Data);
    for (auto const& [npcID, ship] : m_Mission->NpcObjects)
    {
        if (ship->HasLabel(labelID))
        {
            ship->Longevity = m_LifeTime;
            ship->LifeTime = m_LifeTime;
        }
    }
}

// Retail: 0x06ecac70
CActGiveMb::CActGiveMb(CMissionScript* mission)
    : CAct(mission)
    , m_ListID(0)
{
    m_Npc.Clear();
}

// Retail: 0x06ecae40
void CActGiveMb::Parse(INIReader& reader)
{
    m_Npc = reader.GetValueString(0);
    m_ListID = CreateID(reader.GetValueString(1));
}

// Retail: 0x06ecace0
void CActGiveMb::Execute()
{
    CContentNpcShip* const ship = m_Mission->FindNpcByName(&m_Npc);
    if (ship == nullptr)
        return;
    std::map<unsigned int, MissionMetaBehaviorList>::const_iterator meta =
        m_Mission->MetaBehaviors.find(m_ListID);
    if (meta == m_Mission->MetaBehaviors.end())
        return;
    ship->CancelDirectives();
    std::list<CMetaBehavior*> const& items = meta->second.Items;
    if (items.empty())
        return;
    CMetaBehavior* const first = items.front();
    first->Ship = ship;
    ship->SetGuideFromDesc(first, true);
    first->Ship = nullptr;
}

// Retail: 0x06ecad90
CActGiveObjList::CActGiveObjList(CMissionScript* mission)
    : CAct(mission)
    , m_ListID(0)
{
    m_Npc.Clear();
}

// Retail: 0x06ecae40
void CActGiveObjList::Parse(INIReader& reader)
{
    m_Npc = reader.GetValueString(0);
    m_ListID = CreateID(reader.GetValueString(1));
}

// Retail: 0x06ecaec0
void CActGiveObjList::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    CContentNpcShip* const named = m_Mission->FindNpcByName(&m_Npc);
    CContentShipBase* ship = named;
    if (ship == nullptr)
    {
        if (_stricmp("Player", m_Npc.Data) != 0)
            return;
        ship = m_Mission->PlayerState->GetShipObject();
        if (ship == nullptr)
            return;
    }
    std::map<unsigned int, MissionDirectiveList>::const_iterator it = m_Mission->ObjLists.find(m_ListID);
    if (it == m_Mission->ObjLists.end())
        return;
    if (ship->SpaceObjID != m_Mission->PlayerState->GetShipID())
        static_cast<CContentNpcShip*>(ship)->SetGuide(nullptr, true, false);
    ship->SetDirectives(&it->second.Items, SCRIPT_PRIORITY_ALWAYS_EXECUTE);
}

// Constants local to this file.
namespace
{
    unsigned int const PLAYER_LABEL_ID = CreateID("Player");
} // namespace

// Retail: 0x06ecb000
CActInvulnerable::CActInvulnerable(CMissionScript* mission)
    : CAct(mission)
    , m_Invulnerable(false)
    , m_PlayerCanDamage(false)
    , m_MaxHPLoss(0.0f)
{
    m_Label.Clear();
}

// Retail: 0x06ecb030
void CActInvulnerable::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Invulnerable = reader.GetValueBool(1);
    if (!reader.IsValueEmpty(2))
        m_PlayerCanDamage = reader.GetValueBool(2);
    if (!reader.IsValueEmpty(3))
        m_MaxHPLoss = reader.GetValueFloat(3);
}

// A label without objects is taken as the name of a system object. The labelled objects are
// remembered by mission name and are invulnerable again after a respawn.
// Retail: 0x06ecb0d0
void CActInvulnerable::Execute()
{
    unsigned int const key = CreateID(m_Label.Data);
    if (key == PLAYER_LABEL_ID)
    {
        if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
            return;
        pub::SpaceObj::SetInvincible(m_Mission->PlayerState->GetShipID(), m_Invulnerable,
                                     m_PlayerCanDamage, m_MaxHPLoss);
        return;
    }

    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(key);
    if (member == m_Mission->LabelObjects.upper_bound(key))
    {
        if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
            return;
        CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
        if (system == nullptr)
            return;
        unsigned int const objectID = system->FindObjectIDByName(&m_Label, m_Mission->ControllerID);
        if (IsSetID(objectID))
            pub::SpaceObj::SetInvincible(objectID, m_Invulnerable, m_PlayerCanDamage, m_MaxHPLoss);
        return;
    }

    do
    {
        pub::SpaceObj::SetInvincible(member->second, m_Invulnerable, m_PlayerCanDamage,
                                     m_MaxHPLoss);
        FixedString<0x30> const name = m_Mission->GetMissionObjectName(&member->second);
        bool listedFlag = false;
        std::list<MissionInvulnerable>::iterator listed = m_Mission->Invulnerables.begin();
        for (; listed != m_Mission->Invulnerables.end(); ++listed)
        {
            if (strcmp(listed->Nickname.Data, name.Data) == 0)
            {
                listedFlag = true;
                break;
            }
        }
        if (m_Invulnerable)
        {
            if (!listedFlag)
            {
                MissionInvulnerable record;
                record.Nickname = name;
                record.MaxHPLoss = m_MaxHPLoss;
                record.PlayerCanDamage = m_PlayerCanDamage;
                m_Mission->Invulnerables.push_back(record);
            }
        }
        else if (listedFlag)
        {
            m_Mission->Invulnerables.erase(listed);
        }
        ++member;
    } while (member != m_Mission->LabelObjects.upper_bound(key));
}

// Retail: 0x06ec5fc0
CActMarkObj::CActMarkObj(CMissionScript* mission)
    : CAct(mission)
    , m_Mode(MARK_OBJ_UNMARK)
{
    m_Label.Clear();
}

// Retail: 0x06ec6050
void CActMarkObj::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Mode = (MarkObjMode)reader.GetValueInt(1);
}

// A label without objects goes to MarkObjNames, and the object is marked when it spawns. This
// happens only when LabelObjects holds no larger label id; otherwise the action does nothing.
// Retail: 0x06ec60c0
void CActMarkObj::Execute()
{
    unsigned int const key = CreateID(m_Label.Data);
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(key);
    if (member == m_Mission->LabelObjects.end())
    {
        unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
        m_Mission->MarkMissionObject(objectID, m_Mode, m_Label);
        return;
    }
    if (member == m_Mission->LabelObjects.upper_bound(key))
        return;

    do
    {
        FixedString<0x30> name;
        name.Clear();
        CContentNpcShip* const npc = m_Mission->FindNpcByID(&member->second);
        if (npc != nullptr)
        {
            name = npc->Nickname.Data;
        }
        else
        {
            MissionSolar* const solar = m_Mission->FindSolarByID(&member->second);
            if (solar != nullptr)
            {
                name = solar->Nickname.Data;
            }
            else
            {
                MissionLoot* const loot = m_Mission->FindLootByID(&member->second);
                if (loot != nullptr)
                    name = loot->Nickname.Data;
            }
        }
        if (IsSetID(member->second))
            m_Mission->MarkMissionObject(member->second, m_Mode, name);
        ++member;
    } while (member != m_Mission->LabelObjects.upper_bound(key));
}

// Retail: 0x06ec5a90
CActJumper::CActJumper(CMissionScript* mission)
    : CAct(mission)
    , m_LabelID(0)
    , m_Jumper(false)
{
}

// Retail: 0x06ec5b00
void CActJumper::Parse(INIReader& reader)
{
    m_LabelID = CreateID(reader.GetValueString(0));
    m_Jumper = reader.GetValueBool(1);
}

// Retail: 0x06ec5b40
void CActJumper::Execute()
{
    for (auto const& [npcID, npc] : m_Mission->NpcObjects)
    {
        if (!npc->HasLabel(m_LabelID))
            continue;
        CMissionShip* const ship = m_Mission->FindMissionShip(&npc->Nickname);
        if (ship == nullptr)
            continue;
        ship->Jumper = m_Jumper;
        if (m_Jumper)
        {
            FixedString<0x30> name;
            name = npc->Nickname.Data;
            if (m_Mission->FindJumperNpc(&name) == nullptr)
            {
                MissionJumper jumper;
                jumper.Npc = npc;
                jumper.State = JUMPER_IN_SYSTEM;
                m_Mission->Jumpers.push_back(jumper);
            }
        }
        else
        {
            unsigned int const objectID = npc->SpaceObjID;
            m_Mission->RemoveJumperNpc(&objectID);
        }
    }
}

// Retail: 0x06ec4910
CActSendComm::CActSendComm(CMissionScript* mission)
    : CAct(mission)
    , m_TextID(0)
    , m_VoiceID(0)
    , m_CaptionIDs(0)
    , m_Duration(-1)
{
    m_Sender.Clear();
    m_Receiver.Clear();
    memset(&m_SpeakerCostume, 0, sizeof(m_SpeakerCostume));
}

// A comm to "Player" adds the speaker's costume to the mission's dialog costumes; without value
// 6 it adds the sender's.
// Retail: 0x06ec49f0
void CActSendComm::Parse(INIReader& reader)
{
    m_Sender = reader.GetValueString(0);
    m_Receiver = reader.GetValueString(1);
    m_TextID = pub::GetNicknameID(reader.GetValueString(2));
    if (!reader.IsValueEmpty(3))
    {
        int const value = reader.GetValueInt(3);
        m_Duration = value;
        if (value < -1 || value == 0 || value > MAX_COMM_DURATION_SECONDS)
            m_Duration = -1;
    }
    if (!reader.IsValueEmpty(4))
    {
        pub::GetVoiceID(m_VoiceID, reader.GetValueString(4));
        if (!reader.IsValueEmpty(5))
            m_CaptionIDs = (unsigned int)reader.GetValueInt(5);
        if (!reader.IsValueEmpty(6))
        {
            if (_stricmp(reader.GetValueString(6), "NO_HEAD") != 0)
                m_SpeakerCostume.PartIDs[COSTUME_HEAD] =
                    (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(6), BODYPART_HEAD);
            else
                m_SpeakerCostume.PartIDs[COSTUME_HEAD] = 0;
            m_SpeakerCostume.PartIDs[COSTUME_BODY] =
                (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(7), BODYPART_BODY);
            int index = 8;
            while (!reader.IsValueEmpty(index) && m_SpeakerCostume.AccessoryCount < COSTUME_ACCESSORY_CAPACITY)
            {
                m_SpeakerCostume.AccessoryIDs[m_SpeakerCostume.AccessoryCount] =
                    (unsigned int)pub::GF::GetAccessory(reader.GetValueString(index));
                ++m_SpeakerCostume.AccessoryCount;
                ++index;
            }
            if (_stricmp(m_Receiver.Data, "Player") == 0)
                m_Mission->AddDialogCostume(&m_SpeakerCostume);
        }
    }
    if (reader.IsValueEmpty(6) && _stricmp(m_Receiver.Data, "Player") == 0)
    {
        Costume* const npcCostume = m_Mission->GetMissionCostume(&m_Sender);
        if (npcCostume != nullptr)
            m_Mission->AddDialogCostume(npcCostume);
    }
}

// PLAYER_TARGET_COMM_DURATION applies only when the receiver is the player and has no ship.
// Retail: 0x06ec4cf0
void CActSendComm::Execute()
{
    unsigned int const senderID = m_Mission->GetLabelObjectID(&m_Sender);
    bool anyone = false;
    if (_stricmp(m_Receiver.Data, "anyone") == 0)
        anyone = true;
    unsigned int const receiverID = m_Mission->GetLabelObjectID(&m_Receiver);
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    if (!IsSetID(senderID))
        return;
    if (!IsSetID(receiverID) && !anyone)
        return;
    CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
    if (system == nullptr)
        return;

    float commDuration = 0.5f;
    if (m_Duration != -1)
        commDuration = (float)m_Duration;
    else if (receiverID == m_Mission->PlayerState->GetShipID() && !IsSetID(receiverID))
        commDuration = PLAYER_TARGET_COMM_DURATION;

    if (m_SpeakerCostume.PartIDs[COSTUME_HEAD] != 0)
        system->SendComm(senderID, receiverID, m_TextID, m_VoiceID, m_CaptionIDs, &m_SpeakerCostume,
                         commDuration);
    else
        system->SendComm(senderID, receiverID, m_TextID, 0, 0, nullptr, commDuration);
}

// Retail: 0x06ec8730
CActEtherComm::CActEtherComm(CMissionScript* mission)
    : CAct(mission)
    , m_VoiceID(0)
    , m_CaptionIDs(0)
    , m_TextID(0)
    , m_Duration(-1)
{
    m_Receiver.Clear();
    memset(&m_SpeakerCostume, 0, sizeof(m_SpeakerCostume));
}

// Retail: 0x06ec87c0
void CActEtherComm::Parse(INIReader& reader)
{
    pub::GetVoiceID(m_VoiceID, reader.GetValueString(0));
    m_CaptionIDs = (unsigned int)reader.GetValueInt(1);
    m_Receiver = reader.GetValueString(2);
    m_TextID = pub::GetNicknameID(reader.GetValueString(3));
    int const value = reader.GetValueInt(4);
    m_Duration = value;
    if (value < -1 || value == 0 || value > MAX_COMM_DURATION_SECONDS)
        m_Duration = -1;
    if (_stricmp(reader.GetValueString(5), "NO_HEAD") != 0)
        m_SpeakerCostume.PartIDs[COSTUME_HEAD] =
            (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(5), BODYPART_HEAD);
    else
        m_SpeakerCostume.PartIDs[COSTUME_HEAD] = 0;
    m_SpeakerCostume.PartIDs[COSTUME_BODY] =
        (unsigned int)pub::GF::GetBodyPart(reader.GetValueString(6), BODYPART_BODY);
    int index = 7;
    while (!reader.IsValueEmpty(index) && m_SpeakerCostume.AccessoryCount < COSTUME_ACCESSORY_CAPACITY)
    {
        m_SpeakerCostume.AccessoryIDs[m_SpeakerCostume.AccessoryCount] =
            (unsigned int)pub::GF::GetAccessory(reader.GetValueString(index));
        ++m_SpeakerCostume.AccessoryCount;
        ++index;
    }
    m_Mission->AddDialogCostume(&m_SpeakerCostume);
}

// The comm has no sender object and is sent even when the receiver does not exist.
// Retail: 0x06ec8990
void CActEtherComm::Execute()
{
    unsigned int const receiverID = m_Mission->GetLabelShipID(&m_Receiver);
    float commDuration = 0.5f;
    if (m_Duration != -1)
    {
        commDuration = (float)m_Duration;
    }
    else if (FindContentPlayerState(m_Mission->PlayerID) != nullptr &&
             receiverID == m_Mission->PlayerState->GetShipID() && !IsSetID(receiverID))
    {
        commDuration = PLAYER_TARGET_COMM_DURATION;
    }
    pub::SpaceObj::SendComm(0, receiverID, m_VoiceID, &m_SpeakerCostume, m_CaptionIDs, &m_TextID, 1, 0,
                            commDuration, true);
}

// Retail: 0x06ec93a0
CActSetOrient::CActSetOrient(CMissionScript* mission)
    : CAct(mission)
{
    m_Label.Clear();
    m_Orientation.w = 0.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// Retail: 0x06ec93d0
void CActSetOrient::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Orientation.w = reader.GetValueFloat(1);
    m_Orientation.x = reader.GetValueFloat(2);
    m_Orientation.y = reader.GetValueFloat(3);
    m_Orientation.z = reader.GetValueFloat(4);
}

// Retail: 0x06ec9470
void CActSetOrient::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if (!IsSetID(objectID))
        return;
    Vector position;
    Matrix currentOrientation;
    pub::SpaceObj::GetLocation(objectID, position, currentOrientation);
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
    if (system == nullptr)
        return;
    Matrix newOrientation = QuaternionToMatrix(m_Orientation);
    unsigned int const systemID = system->GetSystemID();
    RelocateShip(&objectID, &systemID, &position, &newOrientation);
}

// Helpers local to this file.
namespace
{
    Quaternion NormalizeQuaternion(float w, float x, float y, float z)
    {
        double const scale = 1.0 / std::sqrt((double)w * w +
                                              (double)x * x +
                                              (double)y * y +
                                              (double)z * z);
        Quaternion result;
        result.w = (float)(scale * w);
        result.x = (float)(scale * x);
        result.y = (float)(scale * y);
        result.z = (float)(scale * z);
        return result;
    }

    void ParseRelocation(INIReader& reader, FixedString<0x30>* label, Transform* placement)
    {
        *label = reader.GetValueString(0);
        placement->translation = reader.GetVector(1);
        if (reader.IsValueEmpty(4))
            return;
        float const quatZ = reader.GetValueFloat(7);
        float const quatY = reader.GetValueFloat(6);
        float const quatX = reader.GetValueFloat(5);
        float const quatW = reader.GetValueFloat(4);
        Quaternion const rotation = NormalizeQuaternion(quatW, quatX, quatY, quatZ);
        placement->rotation = QuaternionToMatrix(rotation);
    }
} // namespace

// Retail: 0x06ecdce0
CActRelocateForm::CActRelocateForm(CMissionScript* mission)
    : CAct(mission)
{
    m_Label.Clear();
    TransformSetIdentity(m_Placement);
}

// Retail: 0x06ecdd30
void CActRelocateForm::Parse(INIReader& reader)
{
    ParseRelocation(reader, &m_Label, &m_Placement);
}

// Skipped while the player is between two systems.
// Retail: 0x06ecdea0
void CActRelocateForm::Execute()
{
    CContentNpcShip* const npc = m_Mission->FindNpcByName(&m_Label);
    if (npc == nullptr)
        return;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
    if (system == nullptr)
        return;
    unsigned int const systemID = system->GetSystemID();
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, npc->GetFormationID());
    Formation const* const formation = npc->GetFormation();
    for (CContentShipBase* member : members)
    {
        Vector slotPosition = {0.0f, 0.0f, 0.0f};
        Matrix slotOrientation;
        memset(&slotOrientation, 0, sizeof(slotOrientation));
        formation->GetSlotTransform(member->GetFormationSlot(), &slotPosition, &slotOrientation);
        Vector const worldPosition = TransformPoint(m_Placement, slotPosition);
        Matrix const worldRotation = MultiplyMatrices(m_Placement.rotation, slotOrientation);
        Vector position = worldPosition;
        Matrix orientation = worldRotation;
        unsigned int const shipID = member->SpaceObjID;
        RelocateShip(&shipID, &systemID, &position, &orientation);
    }
}

// Retail: 0x06ece060
CActRelocateShip::CActRelocateShip(CMissionScript* mission)
    : CAct(mission)
{
    TransformSetIdentity(m_Placement);
    m_Label.Clear();
}

// Retail: 0x06ecdd30
void CActRelocateShip::Parse(INIReader& reader)
{
    ParseRelocation(reader, &m_Label, &m_Placement);
}

// Skipped while the player is between two systems.
// Retail: 0x06ece100
void CActRelocateShip::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    if (!IsSetID(objectID))
        return;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
    if (system == nullptr)
        return;
    unsigned int const systemID = system->GetSystemID();
    Vector position = m_Placement.translation;
    Matrix orientation = m_Placement.rotation;
    RelocateShip(&objectID, &systemID, &position, &orientation);
}

// Types and helpers local to this file.
namespace
{
    struct CCargoGoodFinder : public pub::CCargoEnumerator
    {
        void NotifyCargo(unsigned int const& goodID, int count, unsigned short id) override
        {
            (void)count;
            if (GoodID != goodID || Found)
                return;
            SubObjID = id;
            Found = true;
        }

        unsigned int GoodID = 0;
        bool Found = false;
        unsigned short SubObjID = 0;
    };
} // namespace

// Retail: 0x06ece2a0
CActRemoveCargo::CActRemoveCargo(CMissionScript* mission)
    : CAct(mission)
    , m_Count(1)
{
    m_Loot.Clear();
}

// Retail: 0x06ece2d0
void CActRemoveCargo::Parse(INIReader& reader)
{
    m_Loot = reader.GetValueString(0);
    if (!reader.IsValueEmpty(1))
        m_Count = reader.GetValueInt(1);
}

// Retail: 0x06ece350
void CActRemoveCargo::Execute()
{
    unsigned int lootID = m_Mission->GetLootID(&m_Loot);
    MissionLoot* const record = m_Mission->FindLootByID(&lootID);
    if (record == nullptr)
        return;
    unsigned int goodID = 0;
    pub::TranslateArchToGood(record->Info.EquipArchID, goodID);
    CCargoGoodFinder finder;
    finder.GoodID = goodID;
    finder.SubObjID = SUBOBJ_ID_NONE;
    pub::Player::EnumerateCargo(m_Mission->PlayerID, finder);
    if (!IsSetID(finder.SubObjID))
        return;
    pub::Player::RemoveCargo(m_Mission->PlayerID, finder.SubObjID,
                             (unsigned int)m_Count);
}

// Retail: 0x06ece430
CActRepChangeRequest::CActRepChangeRequest(CMissionScript* mission)
    : CAct(mission)
    , m_Shown(false)
    , m_Armed(false)
    , m_SystemID(0)
{
}

// The group list ends before this value; value 0 is the system.
constexpr int REP_CHANGE_VALUE_LIMIT = 50;

// Retail: 0x06ece4c0
void CActRepChangeRequest::Parse(INIReader& reader)
{
    pub::GetSystemID(m_SystemID, reader.GetValueString(0));
    int index = 1;
    if (!reader.IsValueEmpty(index))
    {
        while (index < REP_CHANGE_VALUE_LIMIT)
        {
            unsigned int group = NO_AFFILIATION;
            pub::Reputation::GetReputationGroup(group, reader.GetValueString(index));
            std::vector<unsigned int>::iterator it = m_Groups.begin();
            while (it != m_Groups.end() && *it != group)
                ++it;
            if (it == m_Groups.end())
                m_Groups.push_back(group);
            ++index;
            if (reader.IsValueEmpty(index))
                break;
        }
    }
    m_Armed = true;
}

// Retail: 0x06ece590
void CActRepChangeRequest::Execute()
{
    m_Mission->SetRepPopUp(m_Shown, m_Armed, m_SystemID, m_Groups);
}

// Retail: 0x06ece960
CActStaticCam::CActStaticCam(CMissionScript* mission)
    : CAct(mission)
    , m_Fov(0.0f)
    , m_Aspect(0.0f)
{
    TransformSetIdentity(m_Camera);
}

// Retail: 0x06ece9b0
void CActStaticCam::Parse(INIReader& reader)
{
    m_Camera.translation = reader.GetVector();
    float const quatZ = reader.GetValueFloat(6);
    float const quatY = reader.GetValueFloat(5);
    float const quatX = reader.GetValueFloat(4);
    float const quatW = reader.GetValueFloat(3);
    Quaternion const rotation = NormalizeQuaternion(quatW, quatX, quatY, quatZ);
    m_Camera.rotation = QuaternionToMatrix(rotation);
    if (!reader.IsValueEmpty(7))
        m_Fov = reader.GetValueFloat(7);
    if (!reader.IsValueEmpty(8))
        m_Aspect = reader.GetValueFloat(8);
}

// The same cutscene clamps as Act_CallThorn.
// Retail: 0x06eceae0
void CActStaticCam::Execute()
{
    if (pub::Player::SetCamera(m_Mission->PlayerID, m_Camera, m_Fov, m_Aspect) != 0)
        return;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    unsigned int const shipID = m_Mission->PlayerState->GetShipID();
    if (IsSetID(shipID))
        pub::SpaceObj::SetInvincible(shipID, true, false, 0.0f);
    m_Mission->SetNagClamp(true);
    for (auto const& [npcID, npc] : m_Mission->NpcObjects)
        npc->SetCommMuted(true);
    SpacePopSetGcsClampEnabled(true);
}

// Types and helpers local to this file.
namespace
{
    // Finds the position of the first system object with the label.
    struct CNNPathObjectFinder : public pub::System::CSysObjEnumerator
    {
        bool OnObject(pub::System::SysObj const* object) override
        {
            if (m_Found)
                return true;
            if (_stricmp(object->Nickname, m_Label.Data) != 0)
                return true;
            m_Position = object->Pos;
            m_Found = true;
            return false;
        }

        void SetLabel(FixedString<0x30> const& value) { m_Label = value; }
        Vector const& GetPosition() const { return m_Position; }
        bool IsFound() const { return m_Found; }

    private:
        FixedString<0x30> m_Label;
        Vector m_Position;
        bool m_Found = false;
    };
} // namespace

// Retail: 0x06ecc3f0
CActNNPath::CActNNPath(CMissionScript* mission)
    : CAct(mission)
    , m_Position{0.0f, 0.0f, 0.0f}
    , m_SystemID(0)
    , m_TravelIDs(0)
    , m_TargetIDs(0)
{
    m_Label.Clear();
}

// Values 2 to 5 give a position and a system, or values 2 and 3 a label and a system.
// Retail: 0x06ecc420
void CActNNPath::Parse(INIReader& reader)
{
    m_TravelIDs = reader.GetValueInt(0);
    m_TargetIDs = reader.GetValueInt(1);
    if (!reader.IsValueEmpty(4))
    {
        m_Position = reader.GetVector(2);
        if (!reader.IsValueEmpty(5))
            pub::GetSystemID(m_SystemID, reader.GetValueString(5));
        return;
    }
    if (reader.IsValueEmpty(2))
        return;
    m_Label = reader.GetValueString(2);
    if (reader.IsValueEmpty(3))
        return;
    pub::GetSystemID(m_SystemID, reader.GetValueString(3));
    CNNPathObjectFinder finder;
    finder.SetLabel(m_Label);
    if (pub::System::EnumerateObjects(m_SystemID, finder) != 0)
        return;
    if (finder.IsFound())
    {
        m_Position = finder.GetPosition();
        return;
    }
    m_Position = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06ecc610
void CActNNPath::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    CSystemInfo* const system = m_Mission->PlayerState->GetSystemRecord();
    if (system == nullptr)
        return;
    MissionNNPath& path = m_Mission->GetNNPath();
    path.Reset();
    path.m_Position = m_Position;
    path.m_Mission = m_Mission;
    path.m_TravelIDs = m_TravelIDs;
    path.m_TargetIDs = m_TargetIDs;
    path.m_SystemID = IsSetID(m_SystemID) ? m_SystemID : system->GetSystemID();
    if (m_Label.Length != 0)
        path.m_Label = m_Label.Data;
    path.m_State = NN_PATH_STARTED;
    path.m_Active = 1;
}

// Retail: 0x06eccec0
CActPlayerForm::CActPlayerForm(CMissionScript* mission)
    : CAct(mission)
    , m_Formation(nullptr)
{
    m_Npc.Clear();
}

// Retail: 0x06eccf30
void CActPlayerForm::Parse(INIReader& reader)
{
    unsigned int const formationID = CreateID(reader.GetValueString(0));
    m_Formation = FindFormation(&formationID);
    m_Npc = reader.GetValueString(1);
}

// Retail: 0x06eccfc0
void CActPlayerForm::Execute()
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    CContentPlayerShip* const playerShip = m_Mission->PlayerState->GetShipObject();
    CContentNpcShip* const npc = m_Mission->FindNpcByName(&m_Npc);
    if (playerShip == nullptr || npc == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: Act_PlayerForm with %s: %s has no ship in space; the act "
                "does nothing\n",
                __FILE__, __LINE__, m_Npc.Data,
                playerShip == nullptr ? "the player" : "the NPC");
        return;
    }
    std::list<CContentShipBase*> ships;
    ships.push_back(playerShip);
    ships.push_back(npc);
    FormFormation(&ships, m_Formation, false);
}

// Retail: 0x06ec9620
CActSetRep::CActSetRep(CMissionScript* mission)
    : CAct(mission)
    , m_GroupID(0)
    , m_Value(0.0f)
{
    m_Label.Clear();
    m_Faction.Clear();
}

// Retail: 0x06ec96a0
void CActSetRep::Parse(INIReader& reader)
{
    m_Label = reader.GetValueString(0);
    m_Faction = reader.GetValueString(1);
    pub::Reputation::GetReputationGroup(m_GroupID, reader.GetValueString(1));
    if (reader.IsNumber(reader.GetValueString(2)))
    {
        m_Value = reader.GetValueFloat(2);
        return;
    }
    FixedString<0x40> name;
    name = reader.GetIndexedValue(2);
    m_Value = GetRepValueFromName(name);
}

// Retail: 0x06ec97e0
void CActSetRep::Execute()
{
    unsigned int const objectID = m_Mission->GetLabelObjectID(&m_Label);
    bool const player = strcmp(m_Label.Data, "Player") == 0;
    if (!IsSetID(objectID) && !player)
        return;
    if (!IsSetID(m_GroupID))
        return;
    int rep = 0;
    int result;
    if (player && FindContentPlayerState(m_Mission->PlayerID) != nullptr)
    {
        result = pub::Player::GetRep(m_Mission->PlayerID, rep);
    }
    else
    {
        result = pub::SpaceObj::GetRep(objectID, rep);
    }
    if (result == 0)
        pub::Reputation::SetReputation(rep, m_GroupID, m_Value);
}

// Retail: 0x06ec98b0
CActSetShipAndLoadout::CActSetShipAndLoadout(CMissionScript* mission)
    : CAct(mission)
    , m_ShipArchID(0)
{
    m_LoadoutName.Clear();
    m_ShipName.Clear();
}

// m_LoadoutName takes the ship's name, value 0, not the loadout's.
// Retail: 0x06ec9940
void CActSetShipAndLoadout::Parse(INIReader& reader)
{
    if (!reader.IsValueEmpty(0))
    {
        m_ShipName = reader.GetValueString(0);
        if (_stricmp(reader.GetValueString(0), "none") != 0)
            pub::GetShipID(m_ShipArchID, reader.GetValueString(0));
    }
    unsigned int loadoutID = 0;
    if (reader.IsValueEmpty(1))
        return;
    m_LoadoutName = reader.GetValueString(0);
    if (_stricmp(reader.GetValueString(1), "none") == 0)
        return;
    if (pub::GetLoadoutID(loadoutID, reader.GetValueString(1)) != 0)
        return;
    pub::GetLoadout(m_Loadout, loadoutID);
}

// Retail: 0x06ec9a70
void CActSetShipAndLoadout::Execute()
{
    pub::Player::SetShipAndLoadout(m_Mission->PlayerID, m_ShipArchID, m_Loadout);
}

// Helpers local to this file.
namespace
{
    // Adds the reputation of a solar that does not belong to the mission to SolarReps.
    void RecordVibeSolar(CMissionScript* script, unsigned int objID)
    {
        if (!IsSetID(objID))
            return;
        unsigned int type = 0;
        pub::SpaceObj::GetType(objID, type);
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            return;
        if (script->FindSolarByID(&objID) != nullptr)
            return;
        int rep = -1;
        pub::SpaceObj::GetSolarRep(objID, rep);
        std::vector<int>::iterator it = script->SolarReps.begin();
        while (it != script->SolarReps.end() && *it != rep)
            ++it;
        if (it == script->SolarReps.end())
            script->SolarReps.push_back(rep);
    }

    // A number or a REP_* name.
    float ParseVibeValue(INIReader& reader, int index)
    {
        if (IsNumberText(reader.GetValueString(index)))
            return reader.GetValueFloat(index);
        FixedString<0x40> name;
        name = reader.GetIndexedValue(index);
        return GetRepValueFromName(name);
    }

    // Value 3 is optional and defaults to value 2.
    void ParseVibeRange(INIReader& reader, float* lo, float* hi)
    {
        float const first = ParseVibeValue(reader, 2);
        *lo = first;
        *hi = first;
        if (reader.IsValueEmpty(3))
            return;
        *hi = ParseVibeValue(reader, 3);
    }
} // namespace

// The result of a formation's leader applies to every ship of the formation.
// Retail: 0x06ec9b30
float CMissionScript::SetObjectVibe(unsigned int objA, unsigned int objB, float lo, float hi)
{
    float const result = SetObjectAttitude(objA, objB, lo, hi);
    CContentNpcShip* const npc = FindNpcByID(&objA);
    if (npc != nullptr &&
        (npc->GetFormationSlot() == 0 || npc->GetFormationID() == NO_FORMATION_ID))
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, npc->GetFormationID());
        for (CContentShipBase* member : members)
            SetObjectAttitude(member->SpaceObjID, objB, result, result);
    }
    RecordVibeSolar(this, objA);
    RecordVibeSolar(this, objB);
    return result;
}

// Retail: 0x06ec9df0
CActSetVibe::CActSetVibe(CMissionScript* mission)
    : CAct(mission)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    m_LabelA.Clear();
    m_LabelB.Clear();
}

// Retail: 0x06ec9ea0
void CActSetVibe::Parse(INIReader& reader)
{
    m_LabelA = reader.GetValueString(0);
    m_LabelB = reader.GetValueString(1);
    ParseVibeRange(reader, &m_Lo, &m_Hi);
}

// Retail: 0x06eca050
void CActSetVibe::Execute()
{
    unsigned int const objA = m_Mission->GetLabelObjectID(&m_LabelA);
    unsigned int const objB = m_Mission->GetLabelObjectID(&m_LabelB);
    if (IsSetID(objA) && IsSetID(objB))
        m_Mission->SetObjectVibe(objA, objB, m_Lo, m_Hi);
}

// Retail: 0x06eca0a0
CActSetVibeLbl::CActSetVibeLbl(CMissionScript* mission)
    : CAct(mission)
    , m_LabelA(0)
    , m_LabelB(0)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    m_LabelA = CreateID(nullptr);
    m_LabelB = CreateID(nullptr);
}

// Retail: 0x06eca130
void CActSetVibeLbl::Parse(INIReader& reader)
{
    m_LabelA = CreateID(reader.GetValueString(0));
    m_LabelB = CreateID(reader.GetValueString(1));
    ParseVibeRange(reader, &m_Lo, &m_Hi);
}

// Retail: 0x06eca2b0
void CActSetVibeLbl::Execute()
{
    for (auto const& [idA, npcA] : m_Mission->NpcObjects)
    {
        if (!npcA->HasLabel(m_LabelA))
            continue;
        for (auto const& [idB, npcB] : m_Mission->NpcObjects)
        {
            if (npcB == nullptr || !npcB->HasLabel(m_LabelB))
                continue;
            if (IsSetID(npcA->SpaceObjID) && IsSetID(npcB->SpaceObjID))
                m_Mission->SetObjectVibe(npcA->SpaceObjID, npcB->SpaceObjID, m_Lo, m_Hi);
        }
        for (MissionSolar const& solar : m_Mission->MissionSolars)
        {
            if (!solar.HasLabel(&m_LabelB))
                continue;
            if (IsSetID(npcA->SpaceObjID) && IsSetID(solar.SpaceObjID))
                m_Mission->SetObjectVibe(npcA->SpaceObjID, solar.SpaceObjID, m_Lo, m_Hi);
        }
    }
    for (MissionSolar const& solar : m_Mission->MissionSolars)
    {
        if (!solar.HasLabel(&m_LabelA))
            continue;
        for (auto const& [idB, npcB] : m_Mission->NpcObjects)
        {
            if (!npcB->HasLabel(m_LabelB))
                continue;
            if (IsSetID(solar.SpaceObjID) && IsSetID(npcB->SpaceObjID))
                m_Mission->SetObjectVibe(solar.SpaceObjID, npcB->SpaceObjID, m_Lo, m_Hi);
        }
    }
}

// Retail: 0x06eca550
CActSetVibeLblToShip::CActSetVibeLblToShip(CMissionScript* mission)
    : CAct(mission)
    , m_LabelID(0)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    m_LabelID = CreateID(nullptr);
    m_Ship.Clear();
}

// Retail: 0x06eca610
void CActSetVibeLblToShip::Parse(INIReader& reader)
{
    m_LabelID = CreateID(reader.GetValueString(0));
    m_Ship = reader.GetValueString(1);
    ParseVibeRange(reader, &m_Lo, &m_Hi);
}

// Retail: 0x06eca7a0
void CActSetVibeLblToShip::Execute()
{
    unsigned int const shipID = m_Mission->GetLabelObjectID(&m_Ship);
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(m_LabelID);
    while (member != m_Mission->LabelObjects.upper_bound(m_LabelID))
    {
        if (IsSetID(member->second) && IsSetID(shipID))
            m_Mission->SetObjectVibe(member->second, shipID, m_Lo, m_Hi);
        ++member;
    }
}

// Retail: 0x06eca860
CActSetVibeShipToLbl::CActSetVibeShipToLbl(CMissionScript* mission)
    : CAct(mission)
    , m_LabelID(0)
    , m_Lo(0.0f)
    , m_Hi(0.0f)
{
    m_Ship.Clear();
    m_LabelID = CreateID(nullptr);
}

// Retail: 0x06eca920
void CActSetVibeShipToLbl::Parse(INIReader& reader)
{
    m_Ship = reader.GetValueString(0);
    m_LabelID = CreateID(reader.GetValueString(1));
    ParseVibeRange(reader, &m_Lo, &m_Hi);
}

// Retail: 0x06ecaab0
void CActSetVibeShipToLbl::Execute()
{
    unsigned int const shipID = m_Mission->GetLabelObjectID(&m_Ship);
    std::multimap<unsigned int, unsigned int>::const_iterator member =
        m_Mission->LabelObjects.lower_bound(m_LabelID);
    while (member != m_Mission->LabelObjects.upper_bound(m_LabelID))
    {
        if (IsSetID(shipID) && IsSetID(member->second))
            m_Mission->SetObjectVibe(shipID, member->second, m_Lo, m_Hi);
        ++member;
    }
}

// Helpers local to this file.
namespace
{
    void ParseSpawnRotation(INIReader& reader, int first, Matrix* out)
    {
        float const z = reader.GetValueFloat(first + 3);
        float const y = reader.GetValueFloat(first + 2);
        float const x = reader.GetValueFloat(first + 1);
        float const w = reader.GetValueFloat(first);
        Quaternion const rotation = NormalizeQuaternion(w, x, y, z);
        *out = QuaternionToMatrix(rotation);
    }

    std::list<MissionShipGroup>::iterator FindShipGroup(CMissionScript* script,
                                                         FixedString<0x30> const* name)
    {
        std::list<MissionShipGroup>::iterator it = script->MissionShips.begin();
        for (; it != script->MissionShips.end(); ++it)
        {
            if (strcmp(name->Data, it->Nickname.Data) == 0)
                break;
        }
        return it;
    }

    // A negative or NaN heading means none. The placement modes are described at SpawnRelMode.
    // Retail: 0x06ecebc0
    void ComputeSpawnPlacement(SpawnRelMode const* mode, unsigned int const* relObjID,
                               Transform const* offset, float heading, Matrix* outOrientation,
                               Vector* outPosition)
    {
        Vector objectPosition = {0.0f, 0.0f, 0.0f};
        Matrix objectOrientation;
        memset(&objectOrientation, 0, sizeof(objectOrientation));
        pub::SpaceObj::GetLocation(*relObjID, objectPosition, objectOrientation);
        Matrix objectRotation = objectOrientation;

        Matrix headingRotation;
        MatrixSetIdentity(headingRotation);
        if (!(heading < 0.0f) && !std::isnan(heading))
        {
            float const angle = heading * DEGREES_TO_RADIANS_FLOAT;
            double const cosValue = std::cos((double)angle);
            double const sinValue = std::sin((double)angle);
            headingRotation.e[0][0] = (float)cosValue;
            headingRotation.e[0][2] = (float)sinValue;
            headingRotation.e[2][0] = (float)(-sinValue);
            headingRotation.e[2][2] = (float)cosValue;
        }
        Matrix const rotation = MultiplyMatrices(headingRotation, objectRotation);

        SpawnRelMode const placementMode = *mode;
        if (placementMode == SPAWN_REL_RELATIVE)
        {
            Vector const turned = RotateVector(objectRotation, offset->translation);
            outPosition->x = turned.x + objectPosition.x;
            outPosition->y = turned.y + objectPosition.y;
            outPosition->z = turned.z + objectPosition.z;
        }
        else if (placementMode == SPAWN_REL_DIRECTIONAL)
        {
            outPosition->x = objectPosition.x + offset->translation.x;
            outPosition->y = objectPosition.y + offset->translation.y;
            outPosition->z = objectPosition.z + offset->translation.z;
        }
        else if (placementMode == SPAWN_REL_POINT)
        {
            constexpr double SPAWN_REL_POINT_DISTANCE = 2500.0;
            float const deltaX = objectPosition.x - offset->translation.x;
            float const deltaY = objectPosition.y - offset->translation.y;
            float const deltaZ = objectPosition.z - offset->translation.z;
            float const lengthSq = (float)((double)deltaX * deltaX +
                                          (double)deltaY * deltaY +
                                          (double)deltaZ * deltaZ);
            int const bits = 0x5f3759df - (BitCast<int>(lengthSq) >> 1);
            float const guess = BitCast<float>(bits);
            double const inverse = (1.5 - (double)guess * guess * lengthSq * 0.5) *
                                   guess;
            double const normalX = deltaX * inverse;
            double const normalY = deltaY * inverse;
            double const normalZ = deltaZ * inverse;
            float const scale = (float)std::sqrt(SPAWN_REL_POINT_DISTANCE * SPAWN_REL_POINT_DISTANCE /
                (normalZ * normalZ + normalY * normalY + normalX * normalX));
            float const offsetX = (float)(normalX * scale);
            float const offsetY = (float)(normalY * scale);
            float const offsetZ = (float)(normalZ * scale);
            outPosition->x = objectPosition.x - offsetX;
            outPosition->y = objectPosition.y - offsetY;
            outPosition->z = objectPosition.z - offsetZ;
        }
        *outOrientation = rotation;
    }
} // namespace

// Retail: 0x06ec62b0
CActSpawnShip::CActSpawnShip(CMissionScript* mission)
    : CAct(mission)
    , m_Position(false)
    , m_Orientation(false)
    , m_ObjList(0)
{
    m_Name.Clear();
    TransformSetIdentity(m_Placement);
}

// Retail: 0x06ec63f0
void CActSpawnShip::Parse(INIReader& reader)
{
    m_Name = reader.GetValueString(0);
    if (reader.IsValueEmpty(1))
        return;
    m_ObjList = CreateID(reader.GetValueString(1));
    if (reader.IsValueEmpty(2))
        return;
    m_Position = true;
    m_Placement.translation = reader.GetVector(2);
    if (reader.IsValueEmpty(5))
        return;
    m_Orientation = true;
    ParseSpawnRotation(reader, 5, &m_Placement.rotation);
}

// "no_ol" keeps the record's objectives; an empty name also keeps its placement.
// Retail: 0x06ec6580
void CActSpawnShip::Execute()
{
    std::list<MissionShipGroup>::iterator it = FindShipGroup(m_Mission, &m_Name);
    if (it == m_Mission->MissionShips.end())
        return;
    MissionShipGroup group = *it;
    for (CMissionShip& ship : group.Ships)
        ship.HitPoints = ship.OriginalHitPoints;
    if (m_ObjList != 0)
    {
        if (m_ObjList != CreateID("no_ol"))
            group.Ships.front().InitObjectives.ID = m_ObjList;
        if (m_Position)
        {
            group.RelPos = false;
            group.Position = m_Placement.translation;
        }
        if (m_Orientation)
            group.Orientation = m_Placement.rotation;
    }
    m_Mission->SpawnMissionShipGroup(&group);
}

// Retail: 0x06ec69c0
CActSpawnShipRel::CActSpawnShipRel(CMissionScript* mission)
    : CAct(mission)
    , m_Mode(SPAWN_REL_UNSPECIFIED)
    , m_Rename(false)
    , m_ObjList(0)
    , m_Heading(-1.0f)
{
    m_Name.Clear();
    m_RelObj.Clear();
    m_NewNickname.Clear();
    TransformSetIdentity(m_Offset);
}

// Retail: 0x06ec6aa0
void CActSpawnShipRel::Parse(INIReader& reader)
{
    m_Name = reader.GetValueString(0);
    m_ObjList = CreateID(reader.GetValueString(1));
    m_RelObj = reader.GetValueString(2);
    if (_stricmp(reader.GetValueString(3), "DIRECTIONAL") == 0)
        m_Mode = SPAWN_REL_DIRECTIONAL;
    else if (_stricmp(reader.GetValueString(3), "POINT") == 0)
        m_Mode = SPAWN_REL_POINT;
    else if (_stricmp(reader.GetValueString(3), "RELATIVE") == 0)
        m_Mode = SPAWN_REL_RELATIVE;
    m_Offset.translation = reader.GetVector(4);
    if (reader.IsValueEmpty(7))
        return;
    m_Heading = reader.GetValueFloat(7);
    if (reader.IsValueEmpty(8))
        return;
    m_Rename = true;
    m_NewNickname = reader.GetValueString(8);
}

// Every record that has the name, or holds a ship of the name, spawns a copy with one ship: the
// named one, or the record's first.
// Retail: 0x06ec6c40
void CActSpawnShipRel::Execute()
{
    for (MissionShipGroup& shipGroup : m_Mission->MissionShips)
    {
        std::vector<CMissionShip>::iterator slot = shipGroup.Ships.begin();
        for (; slot != shipGroup.Ships.end(); ++slot)
        {
            if (strcmp(m_Name.Data, slot->Nickname.Data) == 0)
                break;
            if (strcmp(m_Name.Data, shipGroup.Nickname.Data) == 0)
                break;
        }
        if (slot == shipGroup.Ships.end())
            continue;
        MissionShipGroup group = shipGroup;
        group.Ships.clear();
        group.Ships.push_back(*slot);
        if (m_ObjList != 0)
        {
            if (m_ObjList != CreateID("no_ol"))
                group.Ships.front().InitObjectives.ID = m_ObjList;
            unsigned int const relObjID = m_Mission->GetLabelObjectID(&m_RelObj);
            ComputeSpawnPlacement(&m_Mode, &relObjID, &m_Offset, m_Heading, &group.Orientation,
                                  &group.Position);
            if (m_Rename)
                group.Ships.front().Nickname = m_NewNickname.Data;
        }
        m_Mission->SpawnMissionShipGroup(&group);
    }
}

// Helpers local to this file.
namespace
{
    void ParseSpawnRecord(INIReader& reader, FixedString<0x30>* name, Transform* placement,
                          bool* position, bool* orientation)
    {
        *name = reader.GetValueString(0);
        if (reader.IsValueEmpty(1))
            return;
        *position = true;
        placement->translation = reader.GetVector(1);
        if (reader.IsValueEmpty(4))
            return;
        *orientation = true;
        ParseSpawnRotation(reader, 4, &placement->rotation);
    }
} // namespace

// Retail: 0x06ec6fc0
CActSpawnSolar::CActSpawnSolar(CMissionScript* mission)
    : CAct(mission)
    , m_Position(false)
    , m_Orientation(false)
{
    TransformSetIdentity(m_Placement);
    m_Name.Clear();
}

// Retail: 0x06ec7450
void CActSpawnSolar::Parse(INIReader& reader)
{
    ParseSpawnRecord(reader, &m_Name, &m_Placement, &m_Position, &m_Orientation);
}

// Retail: 0x06ec7060
void CActSpawnSolar::Execute()
{
    std::list<MissionSolar>::iterator it = m_Mission->MissionSolars.begin();
    for (; it != m_Mission->MissionSolars.end(); ++it)
    {
        if (strcmp(it->Nickname.Data, m_Name.Data) == 0)
            break;
    }
    if (it == m_Mission->MissionSolars.end())
        return;
    if (m_Position)
    {
        if (!m_Orientation)
            m_Placement.rotation = it->Orientation;
        m_Mission->SpawnMissionSolar(&m_Name, &m_Placement);
        return;
    }
    m_Mission->SpawnMissionSolar(&m_Name, nullptr);
}

// Retail: 0x06ec7130
CActSpawnFormation::CActSpawnFormation(CMissionScript* mission)
    : CAct(mission)
    , m_Position(false)
    , m_Orientation(false)
{
    TransformSetIdentity(m_Placement);
    m_Name.Clear();
}

// Retail: 0x06ec7450
void CActSpawnFormation::Parse(INIReader& reader)
{
    ParseSpawnRecord(reader, &m_Name, &m_Placement, &m_Position, &m_Orientation);
}

// Retail: 0x06ec71d0
void CActSpawnFormation::Execute()
{
    std::list<MissionShipGroup>::iterator it = FindShipGroup(m_Mission, &m_Name);
    if (it == m_Mission->MissionShips.end())
        return;
    for (CMissionShip& ship : it->Ships)
        ship.HitPoints = ship.OriginalHitPoints;
    if (!m_Position)
    {
        m_Mission->SpawnMissionShipGroup(&*it);
        return;
    }
    MissionShipGroup group = *it;
    group.Position = m_Placement.translation;
    if (m_Orientation)
        group.Orientation = m_Placement.rotation;
    m_Mission->SpawnMissionShipGroup(&group);
}

// Retail: 0x06ec73f0
CActSpawnLoot::CActSpawnLoot(CMissionScript* mission)
    : CAct(mission)
    , m_Position(false)
    , m_Orientation(false)
{
    m_Name.Clear();
    TransformSetIdentity(m_Placement);
}

// Retail: 0x06ec7450
void CActSpawnLoot::Parse(INIReader& reader)
{
    ParseSpawnRecord(reader, &m_Name, &m_Placement, &m_Position, &m_Orientation);
}

// Only a spawn in place stores the loot's id in the record.
// Retail: 0x06ec75d0
void CActSpawnLoot::Execute()
{
    std::list<MissionLoot>::iterator it = m_Mission->MissionLoots.begin();
    for (; it != m_Mission->MissionLoots.end(); ++it)
    {
        if (strcmp(m_Name.Data, it->Nickname.Data) == 0)
            break;
    }
    if (it == m_Mission->MissionLoots.end())
        return;
    if (!m_Position)
    {
        m_Mission->SpawnMissionLoot(&*it);
        return;
    }
    MissionLoot loot = *it;
    loot.Info.Position = m_Placement.translation;
    if (m_Orientation)
        loot.Info.Orientation = m_Placement.rotation;
    m_Mission->SpawnMissionLoot(&loot);
}

// Retail: 0x06ece7f0
CActStartDialog::CActStartDialog(CMissionScript* mission)
    : CAct(mission)
    , m_DialogID(0)
    , m_DelaySeconds(-1)
    , m_DelayPending(false)
{
}

// Retail: 0x06ece860
void CActStartDialog::Parse(INIReader& reader)
{
    m_DialogID = CreateID(reader.GetValueString(0));
    if (reader.IsValueEmpty(1))
        return;
    m_DelaySeconds = reader.GetValueInt(1);
    constexpr int MAX_DIALOG_DELAY_SECONDS = 10;
    if (m_DelaySeconds < -1 || m_DelaySeconds == 0 || m_DelaySeconds > MAX_DIALOG_DELAY_SECONDS)
    {
        m_DelaySeconds = -1;
        return;
    }
    m_DelayPending = true;
}

// An explicit delay of -1 queues the action once; a positive delay queues it again after each
// dialog.
// Retail: 0x06ece8c0
void CActStartDialog::Execute()
{
    if (m_DelayPending)
    {
        MissionTimer timer;
        timer.Remaining = (float)m_DelaySeconds;
        timer.Action = this;
        m_Mission->AddTimer(timer);
        m_DelayPending = false;
        return;
    }
    unsigned int const playerID = m_Mission->PlayerID;
    StartMissionDialog(&m_DialogID, &playerID);
    if (m_DelaySeconds != -1)
        m_DelayPending = true;
}
