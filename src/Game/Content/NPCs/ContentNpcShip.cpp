// The NPC ships that Content creates.
//
// Retail: Content.dll.

#include "ContentNpcShip.h"
#include "SpaceSupport/NpcShipEventList.h"
#include "Bases/BaseDB.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "SpaceSupport/DockQueues.h"
#include "FactionProps.h"
#include "Comms/Gcs.h"
#include "Comms/Voices.h"
#include "Guides/Guides.h"
#include "Missions/MissionObjList.h"
#include "NpcArchetypes.h"
#include "Missions/ObjListDirective.h"
#include "PilotPersonalities.h"
#include "SpaceSupport/SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "Server/Controller.h"

#include <algorithm>

// Constants and helpers local to this file.
namespace
{
    // Silence after a lead or tether event without a voice line.
    constexpr float NPC_COMM_MUTE_SECONDS = 1.0f;

    // The id of a line of the voice, drawn among the variants of name. 0 when there is none.
    unsigned int PickCommLine(char const* name, unsigned int voiceID)
    {
        FixedString<0x40> line;
        line.Clear();
        if (PickVoiceLine(name, "", voiceID, &line) != 0)
            return 0;
        return pub::GetNicknameID(line.Data);
    }
} // namespace

// Retail: 0x06f33500
ContentNpcShipParams::ContentNpcShipParams()
{
    Pilot.Clear();
    Position = {0.0f, 0.0f, 0.0f};
    CommCostume.PartIDs[COSTUME_HEAD] = 0;
    CommCostume.PartIDs[COSTUME_BODY] = 0;
    CommCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
    CommCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
    CommCostume.AccessoryCount = 0;
    MatrixSetIdentity(Orientation);
}

// Retail: 0x06ef4bb0
ContentNpcShipParams::~ContentNpcShipParams() = default;

// Retail: 0x06f348f0
void __cdecl ApplyNpcShipArch(ContentNpcShipParams* params, NpcShipArch const* arch,
                              IDString* pilot, IDString const* job)
{
    if (arch == nullptr)
        return;

    params->Loadout = arch->Loadout;
    params->ShipArchID = arch->ShipArchetype;
    GetShipMissionProperties(arch->ShipArchetype, &params->ClassIDs);

    if (params->Nickname.Length == 0)
        params->Nickname = arch->Nickname.GetString();

    params->StateGraph = arch->StateGraph;

    for (unsigned int classID : arch->NpcClasses)
        AppendUnique(&params->ClassIDs, classID);

    IDString jobID;
    jobID.Clear();
    if (job != nullptr)
        jobID = *job;

    if (!arch->Pilot.IsEmpty())
    {
        params->Pilot = arch->Pilot;
        GetPilotPersonalityWithJob(&params->Pilot.ID, &jobID, &params->PilotPersonality);
    }

    params->Level = arch->Level;

    if (pilot != nullptr && !pilot->IsEmpty())
    {
        params->Pilot = *pilot;
        GetPilotPersonalityWithJob(&pilot->ID, &jobID, &params->PilotPersonality);
    }
}

// Retail: 0x06f34a40
bool __cdecl ApplyNpcShipArchByID(ContentNpcShipParams* params, unsigned int archID,
                                  IDString* pilot, IDString const* job)
{
    NpcShipArch* arch = FindNpcShipArch(archID, &g_NpcShipArchs);
    ApplyNpcShipArch(params, arch, pilot, job);
    return arch != nullptr;
}

// Retail: 0x06f34a80
bool __cdecl ApplyNpcShipFaction(unsigned int factionID, CostumeGender gender, ContentNpcShipParams* params)
{
    CFactionProps* factionProps = GetFactionProps(factionID);
    if (factionProps == nullptr)
        return false;
    factionProps->PickSpaceCostume(gender, &params->CommCostume);
    factionProps->PickVoice(gender == GENDER_MALE ? VOICE_GENDER_MALE : VOICE_GENDER_FEMALE,
                            &params->Voice);
    return true;
}

// The server ship must exist before the AI gets its callbacks. Directives come before the guide.
// Retail: 0x06f336a0
CContentNpcShip::CContentNpcShip(ContentNpcShipParams const* params)
    : CContentShipBase(params)
    , m_CreationKind(params->CreationType)
    , Longevity(params->Longevity)
    , LifeTime(params->InitialLifeTime)
    , m_ExcludeFromShipCount(params->ExcludeFromShipCount)
{
    m_PilotID.Clear();
    m_EncounterParamsID.Clear();

    // The base class does not take a reference; the destructor of this class releases one.
    ReputationHandle->AddRef();

    pub::SpaceObj::ShipInfo info = {};
    info.ControllerID = GetControllerID();
    info.SystemID = params->System->GetSystemID();
    info.ShipArchID = GetShipArchID();
    info.Position = params->Position;
    info.Orientation = params->Orientation;
    info.LoadoutID = params->Loadout;
    info.HitPts = params->HitPoints;
    info.VibeGroupID = params->ReputationHandle->GetReputation();
    info.VoiceID = params->Voice;
    info.ReputationRank = (unsigned int)params->Level;
    if (params->Base != nullptr)
        info.DockingBaseID = params->Base->BaseID;
    for (pub::SpaceObj::CargoDesc const& cargo : params->Cargo)
        info.Cargo.Append(new pub::SpaceObj::CargoDesc(cargo));

    Costume const& costume = params->CommCostume;
    info.CostumeHead = costume.PartIDs[COSTUME_HEAD];
    info.CostumeBody = costume.PartIDs[COSTUME_BODY];
    info.CostumeLeftHand = costume.PartIDs[COSTUME_LEFT_HAND];
    info.CostumeRightHand = costume.PartIDs[COSTUME_RIGHT_HAND];
    info.CostumeAccessoryCount = (std::min)((int)costume.AccessoryCount, (int)COSTUME_ACCESSORY_CAPACITY);
    for (int index = 0; index < info.CostumeAccessoryCount; ++index)
        info.CostumeAccessory[index] = costume.AccessoryIDs[index];

    m_LabelIDs = params->LabelIDs;

    pub::SpaceObj::Create(SpaceObjID, info);

    pub::AI::CSetPersonalityParams personalize;
    personalize.ValueSet = 1;
    personalize.Value = params->PilotPersonality;

    m_Personality = params->PilotPersonality;

    int stateGraph = params->StateGraph;
    if (stateGraph == -1)
        stateGraph = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
    personalize.StateGraphID = stateGraph;
    personalize.ContentCallbackObject = static_cast<pub::AI::CContentCallback*>(this);
    personalize.DirectiveCallbackObject = static_cast<pub::AI::CDirectiveCallback*>(this);
    pub::AI::SubmitState(SpaceObjID, &personalize);

    SetPriority(0);
    SetDirectives(&params->Directives.Items, SCRIPT_PRIORITY_ALWAYS_EXECUTE);

    CGuideDescBase* desc = params->GuideDesc;
    if (desc != nullptr)
    {
        if (desc->Type == GUIDE_TYPE_NONE)
        {
            if (m_Guide != nullptr)
            {
                m_Guide->Release();
                m_Guide = nullptr;
            }
        }
        else
        {
            desc->Ship = this;
            bool start = true;
            if (params->GuideTargetID != 0)
            {
                unsigned int targetType = 0;
                pub::SpaceObj::GetType(params->GuideTargetID, targetType);
                if ((targetType & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
                    start = false;
            }
            if (m_Guide != nullptr)
            {
                pub::AI::CDirectiveCancelOp cancel;
                SubmitDirective(&cancel);
                if (m_Guide != nullptr)
                {
                    m_Guide->Release();
                    m_Guide = nullptr;
                }
            }
            if (desc->Type != GUIDE_TYPE_NONE)
            {
                CreateGuide(desc, &m_Guide.Pointer);
                if (start && GetDirectives().Items.empty())
                    m_Guide->Start();
            }
        }
    }

    ClearFlee();
}

// Retail: 0x06f34680
CContentNpcShip::~CContentNpcShip()
{
    ReputationHandle->Release();
}

// Retail: 0x06ea1460
bool CContentNpcShip::IsNpcShip()
{
    return true;
}

// Retail: 0x06f33e70
pub::AI::Personality* CContentNpcShip::GetPersonality()
{
    return &m_Personality;
}

// Retail: 0x06f341f0
int CContentNpcShip::GetScanForCargo(unsigned int* out, int maxCount)
{
    CFactionProps* factionProps = GetFactionProps(ReputationHandle->GetAffiliation());
    if (factionProps == nullptr)
        return 0;
    int count = 0;
    for (FactionScanCargo const& cargo : factionProps->ScanForCargo)
    {
        if (count >= maxCount)
            break;
        out[count] = cargo.Archetype;
        ++count;
    }
    return count;
}

// The guide goes on when the list of directives is empty.
// Retail: 0x06f33f90
void CContentNpcShip::OnDirectiveComplete(int completedBehavior, int directiveResult)
{
    g_NpcShipEvents.EndRepeat(this);
    CContentShipBase::OnDirectiveComplete(completedBehavior, directiveResult);
    if (HasNoDirectives() && m_Guide != nullptr)
        m_Guide->OnDirectivesDone();
}

// A muted ship sends no controller message either.
// Retail: 0x06f34250
void CContentNpcShip::TetherObjectEvent(Uint objectID1, Uint objectID2, TetherStatusType status,
                                          Vector const& position)
{
    if (m_CommMuted)
        return;
    if (g_NpcShipEvents.GetLastTetherStatus() == status)
        return;
    CSystemInfo* sys = GetSystem();
    if (sys == nullptr)
        return;

    unsigned int lineID = 0;
    unsigned int voice = 0;
    pub::SpaceObj::GetVoiceID(SpaceObjID, voice);
    switch (status)
    {
    case TETHER_ENTER_NEAR:
        lineID = PickCommLine("bc_enter_near_teth", voice);
        g_NpcShipEvents.StartTimer(this, NPC_COMM_MUTE_SECONDS);
        break;
    case TETHER_ENTER_FAR:
        lineID = PickCommLine("bc_enter_far_teth", voice);
        g_NpcShipEvents.StartTimer(this, NPC_COMM_MUTE_SECONDS);
        break;
    case TETHER_EXIT_FAR:
        lineID = PickCommLine("bc_exit_far_teth", voice);
        g_NpcShipEvents.SetCommLine(this, lineID);
        g_NpcShipEvents.QueueTetherEvent(this, objectID2, TETHER_EXIT_FAR, position);
        break;
    default:
        break;
    }

    if (IsSetID(lineID))
        sys->SendComm(SpaceObjID, objectID2, lineID, 0, 0, nullptr, 0.5f);

    pub::Controller::TetherObjectMessage msg;
    msg.ShipID = objectID1;
    msg.WatchedID = objectID2;
    unsigned int controller = GetControllerID();
    pub::Controller::_SendMessage(controller, pub::Controller::Message::TETHER_OBJECT, &msg);
}

// A line that calls the player back is repeated; after any other the ship is mute for a moment.
unsigned int CContentNpcShip::StartLeadLine(unsigned int objectID, LeadProgressType progress,
                                            float value, Vector const& position)
{
    unsigned int voice = 0;
    pub::SpaceObj::GetVoiceID(SpaceObjID, voice);
    LeadProgressType const lastProgress = g_NpcShipEvents.GetLastLeadProgress();

    char const* repeatedLine = nullptr;
    switch (progress)
    {
    case LEAD_GOTO_POS:
    {
        unsigned int const lineID = PickCommLine("bc_goto_pos", voice);
        g_NpcShipEvents.StartTimer(this, NPC_COMM_MUTE_SECONDS);
        return lineID;
    }
    case LEAD_GOTO_FLAT:
    {
        if (lastProgress == LEAD_FOLLOW_FLAT)
            return 0;
        unsigned int const lineID = PickCommLine("bc_goto_flat", voice);
        g_NpcShipEvents.StartTimer(this, NPC_COMM_MUTE_SECONDS);
        return lineID;
    }
    case LEAD_SELF:
    case LEAD_FOLLOW_POS:
        g_NpcShipEvents.StartTimer(this, NPC_COMM_MUTE_SECONDS);
        return 0;
    case LEAD_FOLLOW_FLAT:
        if (lastProgress == LEAD_GOTO_FLAT)
            return 0;
        repeatedLine = "bc_follow_flat";
        break;
    case LEAD_GOTO_NEG:
        repeatedLine = "bc_goto_neg";
        break;
    case LEAD_FOLLOW_POS_APP_OFF:
        repeatedLine = "bc_follow_pos_app_off";
        break;
    case LEAD_FOLLOW_NEG:
        repeatedLine = "bc_follow_neg";
        break;
    default:
        return 0;
    }

    unsigned int const lineID = PickCommLine(repeatedLine, voice);
    g_NpcShipEvents.SetCommLine(this, lineID);
    g_NpcShipEvents.QueueLeadEvent(this, objectID, progress, value, position);
    return lineID;
}

// The controller message is sent also when the ship is muted.
// Retail: 0x06f34400
void CContentNpcShip::LeadObjectEvent(Uint objectID1, Uint objectID2, LeadProgressType progress,
                                        float value, Vector const& position)
{
    CSystemInfo* sys = GetSystem();
    if (!m_CommMuted && g_NpcShipEvents.GetLastLeadProgress() != progress && sys != nullptr)
    {
        unsigned int const lineID = StartLeadLine(objectID2, progress, value, position);
        if (IsSetID(lineID))
            sys->SendComm(SpaceObjID, objectID2, lineID, 0, 0, nullptr, 0.5f);
    }

    pub::Controller::LeadObjectMessage msg;
    msg.ShipID = objectID1;
    msg.WatchedID = objectID2;
    msg.Progress = progress;
    msg.Value = value;
    msg.Position = position;
    unsigned int controller = GetControllerID();
    pub::Controller::_SendMessage(controller, pub::Controller::Message::LEAD_OBJECT, &msg);
}

// Retail: 0x06f34000
void CContentNpcShip::ShipInSightsEvent(Uint objectID)
{
    pub::Controller::ObjectPairMessage msg;
    msg.ObjectID = SpaceObjID;
    msg.OtherID = objectID;
    msg.SystemID = GetSystem()->GetSystemID();
    pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::SHIP_IN_SIGHTS,
                                  &msg);
}

// When the guide knows a place, the ship also gets a goto directive to it.
// Retail: 0x06f34ce0
bool CContentNpcShip::RequestFleeDestination(Uint objectID, FleeReason reason,
                                               FleeDestinationType& outType,
                                               Vector& outPosition, Uint& outParam,
                                               float& outFloat)
{
    (void)objectID;
    bool result = false;
    switch (m_FleeState)
    {
    case FLEE_STATE_GUIDE:
        if (m_Guide != nullptr)
        {
            result = m_Guide->RequestFleeDestination(outType, outPosition, outParam, outFloat);
            if (result)
            {
                Vector destination = {0.0f, 0.0f, 0.0f};
                int kind = (int)outType;
                if (kind > FLEE_DEST_NONE)
                {
                    if (kind <= FLEE_DEST_DOCK)
                    {
                        Matrix orientation;
                        pub::SpaceObj::GetLocation(outParam, destination, orientation);
                    }
                    else if (kind == FLEE_DEST_POINT)
                    {
                        destination = outPosition;
                    }
                }
                RefHandle<CObjListDirective> directive;
                CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
                static_cast<CObjListGotoVec*>(directive.Pointer)
                    ->SetDestination(destination, outFloat, -1.0f, 0, false, false);
                if (m_ActiveDirective != directive.Pointer)
                {
                    if (m_ActiveDirective != nullptr)
                    {
                        m_ActiveDirective->Release();
                        m_ActiveDirective = nullptr;
                    }
                    m_ActiveDirective = directive.Pointer;
                    if (m_ActiveDirective != nullptr)
                        m_ActiveDirective->AddRef();
                }
            }
        }
        break;
    case FLEE_STATE_POSITION:
        outType = FLEE_DEST_POINT;
        outPosition = m_FleePosition;
        outFloat = m_FleeDistance;
        result = true;
        break;
    case FLEE_STATE_OBJECT:
        outType = FLEE_DEST_OBJECT;
        outParam = m_FleeObjectID;
        outFloat = m_FleeDistance;
        result = true;
        break;
    case FLEE_STATE_DOCK:
        outType = FLEE_DEST_DOCK;
        outParam = m_FleeObjectID;
        outFloat = m_FleeDistance;
        result = true;
        break;
    default:
        break;
    }

    pub::Controller::FleeRequestMessage msg;
    msg.ShipID = SpaceObjID;
    msg.Reason = reason;
    msg.SystemID = GetSystem()->GetSystemID();
    pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::FLEE_REQUEST,
                                  &msg);
    return result;
}

// Retail: 0x06f34ad0
void CContentNpcShip::ScanStateChange(bool scanning)
{
    if (m_Guide != nullptr)
        m_Guide->OnScanStateChange(scanning);
}

// Retail: 0x06f34090
void CContentNpcShip::CombatStateNotification(CSNType type, Uint objectID, Uint targetID)
{
    pub::Controller::CombatStateMessage msg;
    msg.Type = type;
    msg.ObjectID = objectID;
    msg.TargetID = targetID;
    msg.SystemID = GetSystem()->GetSystemID();
    m_InCombat = (type == CSN_ENGAGE);
    unsigned int controller = 0;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::COMBAT_STATE, &msg);
}

// Retail: 0x06f34050
void CContentNpcShip::CombatDriftEvent()
{
    pub::Controller::NpcShipSystemMessage msg;
    msg.ShipID = SpaceObjID;
    msg.SystemID = GetSystem()->GetSystemID();
    pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::COMBAT_DRIFT,
                                  &msg);
}

// Retail: 0x06f34cb0
pub::AI::CContentCallback::CreationType CContentNpcShip::GetCreationType()
{
    if (m_CreationKind == NPC_CREATION_MISSION)
        return CREATION_MISSION;
    if (m_CreationKind == NPC_CREATION_ENCOUNTER)
        return CREATION_ENCOUNTER;
    return m_CreationKind == NPC_CREATION_RANDOM_MISSION ? CREATION_RANDOM_MISSION : CREATION_NONE;
}

// Retail: 0x06f33e80
bool CContentNpcShip::IsSpacePopShip() const
{
    return GetControllerID() == g_SpacePopControllerID;
}

// Retail: 0x06f33ea0
void CContentNpcShip::SetFleePosition(Vector const& position, float distance)
{
    m_FleeState = FLEE_STATE_POSITION;
    m_FleePosition = position;
    m_FleeDistance = distance;
}

// Retail: 0x06f33ee0
void CContentNpcShip::SetFleeObject(unsigned int objectID, float distance, bool dock)
{
    m_FleeObjectID = objectID;
    m_FleeDistance = distance;
    m_FleeState = dock ? FLEE_STATE_DOCK : FLEE_STATE_OBJECT;
}

// Retail: 0x06f33f20
void CContentNpcShip::SetLastHailPlayer(CContentPlayerState* player)
{
    m_LastHailTime = GetContentGameTime();
    m_LastHailPlayer = player;
}

// Retail: 0x06f33f40
void CContentNpcShip::ClearFlee()
{
    m_FleePosition = {0.0f, 0.0f, 0.0f};
    m_FleeState = FLEE_STATE_GUIDE;
    m_FleeObjectID = 0;
    m_FleeDistance = 0.0f;
}

// Retail: 0x06f33fd0
void CContentNpcShip::SetCommMuted(bool value)
{
    m_CommMuted = value;
    if (value)
        g_NpcShipEvents.ClearTimer(this);
}

// Retail: 0x06f33ff0
bool CContentNpcShip::IsCommMuted() const
{
    return m_CommMuted;
}

// Counts the lines that call the player back. After the last one the mission fails with the text
// of the current directive.
// Retail: 0x06f34100
void CContentNpcShip::OnCommLineDone()
{
    --m_CommLinesLeft;
    if (m_CommLinesLeft > 0)
        return;

    pub::Controller::GuideNotFollowedMessage msg;
    msg.ShipID = SpaceObjID;
    msg.FailTextID = DEFAULT_FAIL_TEXT_ID;
    if (!GetDirectives().Items.empty())
        msg.FailTextID = (unsigned int)GetDirectives().Items.front()->GetFailTextID();
    unsigned int controller = GetControllerID();
    pub::Controller::_SendMessage(controller, pub::Controller::Message::GUIDE_NOT_FOLLOWED, &msg);
}

// The controller hears about it only when the ship leaves all systems.
// Retail: 0x06f34800
void CContentNpcShip::Relocate(CSystemInfo* newSystem, Vector const* position,
                               Matrix const* orientation)
{
    if (System != nullptr)
        System->RemoveSpaceObj(SpaceObjID, false);

    unsigned int newSystemID = 0;
    if (newSystem != nullptr)
    {
        newSystemID = newSystem->GetSystemID();
    }
    else if (System != nullptr)
    {
        pub::Controller::NpcShipSystemMessage msg;
        msg.ShipID = SpaceObjID;
        msg.SystemID = System->GetSystemID();
        unsigned int controller = GetControllerID();
        pub::Controller::_SendMessage(controller, pub::Controller::Message::NPC_SYSTEM_EXIT, &msg);
    }

    // Not used when the ship leaves all systems.
    Vector localPosition = {0.0f, 0.0f, 0.0f};
    Matrix localOrientation(1.0f, 0.0f, 0.0f,
                            0.0f, 1.0f, 0.0f,
                            0.0f, 0.0f, 1.0f);
    if (position != nullptr)
        localPosition = *position;
    if (orientation != nullptr)
        localOrientation = *orientation;
    RelocateShip(SpaceObjID, newSystemID, localPosition, localOrientation);

    if (newSystem != nullptr)
        newSystem->AddSpaceObj(this);
    else
        System = nullptr;
}

// The directives of the old guide are cancelled. A new guide waits until the list of directives
// is empty.
// Retail: 0x06f34af0
void CContentNpcShip::SetGuideFromDesc(CGuideDescBase* desc, bool start)
{
    if (m_Guide != nullptr)
    {
        pub::AI::CDirectiveCancelOp cancel;
        SubmitDirective(&cancel);
        if (m_Guide != nullptr)
        {
            m_Guide->Release();
            m_Guide = nullptr;
        }
    }
    if (desc->Type == GUIDE_TYPE_NONE)
        return;
    CreateGuide(desc, &m_Guide.Pointer);
    if (start && GetDirectives().Items.empty())
        m_Guide->Start();
}

// Retail: 0x06f34b70
void CContentNpcShip::SetGuide(CContentGuide* newGuide, bool start, bool reset)
{
    if (newGuide != nullptr)
    {
        if (m_Guide != newGuide)
        {
            if (m_Guide != nullptr)
            {
                m_Guide->Release();
                m_Guide = nullptr;
            }
            m_Guide = newGuide;
            newGuide->AddRef();
        }
        m_Guide->SetShip(this);
        if (reset)
            m_Guide->Reset();
        if (start && GetDirectives().Items.empty())
            m_Guide->Start();
        return;
    }

    if (m_Guide != nullptr)
    {
        pub::AI::CDirectiveCancelOp cancel;
        SubmitDirective(&cancel);
    }
    if (m_Guide != nullptr)
    {
        m_Guide->Release();
        m_Guide = nullptr;
    }
}

// Retail: 0x06f34c30
void CContentNpcShip::ForwardToGuide(pub::Controller::Message msgID, void const* parms)
{
    if (m_Guide == nullptr)
        return;
    m_Guide->HandleEvent(msgID, parms);
    if (m_Guide->IsDone() && m_Guide != nullptr)
    {
        m_Guide->Release();
        m_Guide = nullptr;
    }
}

// Retail: 0x06f34c80
GuideType CContentNpcShip::GetGuideType() const
{
    if (m_Guide == nullptr)
        return GUIDE_TYPE_NONE;
    return m_Guide->GetType();
}

// Retail: 0x06f34ca0
CContentGuide* CContentNpcShip::GetGuide() const
{
    return m_Guide;
}
