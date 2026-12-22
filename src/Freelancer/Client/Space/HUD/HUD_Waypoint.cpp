// The object in space that marks the waypoint the player flies to.
// The class is declared in HUD_Waypoint.h.
//
// Retail: freelancer.exe, class HUD_Waypoint.

#include "HUD_Waypoint.h"
#include "Resources/StringIDs.h"
#include "Common/Solar.h"

#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "Space/Objects/ClientSolarGameobj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Core/GameOptions.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "NeuroNet/NNMessaging.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"

#include "DACOM/DACOM.h"
#include "Space/Cameras/SpaceCamera.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    CHUD_Waypoint* s_HUDWaypoint = nullptr;

    unsigned const VOICE_OBJECTIVE_REACHED = CreateID("objective_reached");

    float const SCALE_ZERO_DISTANCE = 15.0f;
    float const SCALE_FULL_DISTANCE = 100.0f;
    float const SCALE_PER_METER = 0.01f;
    float const BEST_PATH_MATCH_SQ = 4.0f * 4.0f;
    float const SPIN_DEG_PER_SECOND = 250.0f;
    double const SAME_SPOT_AXIS = 2.0;

    float s_ReachedDistance = 150.0f;
    float s_InactiveReachedDistance = 300.0f;

    const DecompExtended::Key WAYPOINT_KEYS[] = {
        DecompExtended::Float("Waypoint", "reached_distance", &s_ReachedDistance, 150.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "The waypoint the player flies to counts as reached within this "
                            "distance: the voice plays and the next waypoint follows.")
            .AtLeast(0.0),
        DecompExtended::Float("Waypoint", "inactive_reached_distance", &s_InactiveReachedDistance,
                            300.0f, DecompExtended::SIDE_CLIENT, "m",
                            "While no waypoint object is shown, the first player waypoint "
                            "within this distance counts as reached and is removed with every "
                            "waypoint before it.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_WaypointKeysRegistration(WAYPOINT_KEYS);

    void QueueWaypointVoice(unsigned voiceID)
    {
        NNVoiceEnqueue(voiceID, false);
    }

    CClientGameobj* AsGameobj(IObjRW* obj)
    {
        return static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(obj));
    }

    // Removes the object of the waypoint from the world.
    void ReleaseWaypointObject(BaseWatcher& watcher)
    {
        IObjRW* const obj = WatchedObject(watcher);
        if (obj == nullptr)
            return;
        AsGameobj(obj)->MarkForRemoval(true);
        watcher.Set(nullptr);
    }

    double Distance(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - b.x;
        double const dy = (double)a.y - b.y;
        double const dz = (double)a.z - b.z;
        return sqrt(dz * dz + dy * dy + dx * dx);
    }

    double DistanceXFirst(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - b.x;
        double const dy = (double)a.y - b.y;
        double const dz = (double)a.z - b.z;
        return sqrt(dx * dx + dy * dy + dz * dz);
    }

    // Removes the first waypoint of the player within s_InactiveReachedDistance, with all before
    // it. Only in this system.
    void RemoveReachedPlayerWaypoints(IObjRW* player)
    {
        int const count = GetPlayerWaypointCount();
        for (int i = 0; i < count; ++i)
        {
            PlayerWaypointRecord* const record = GetPlayerWaypoint(i);
            if (record == nullptr)
                continue;
            if (record->SystemID != GetPlayerStarSystemID())
                continue;
            if (!(Distance(player->GetPosition(), record->Pos) < s_InactiveReachedDistance))
                continue;

            QueueWaypointVoice(VOICE_OBJECTIVE_REACHED);
            for (int remove = i; remove >= 0; --remove)
                RemovePlayerWaypoint(remove);
            return;
        }
    }
} // namespace

CHUD_Waypoint* CHUD_Waypoint::GetInstance()
{
    return s_HUDWaypoint;
}

// Retail: 0x004f3af0
CHUD_Waypoint::CHUD_Waypoint(INIReader& /*reader*/)
    : m_SpawnCounter(-1)
    , m_SpinAngle(0.0f)
    , m_User(false)
    , m_Index(0)
    , m_Scale(1.0f)
    , m_Reached(false)
    , m_ID(-1)
    , m_Active(false)
{
    s_HUDWaypoint = this;
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    CWin3D::Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Waypoint");
    ClassName = "HUD_Waypoint";
}

// Retail: 0x004f3cd0
CHUD_Waypoint::~CHUD_Waypoint()
{
    s_HUDWaypoint = nullptr;
}

// Retail: 0x004f3d70
bool CHUD_Waypoint::Create(CWin3D* newParent, void* data)
{
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// Retail: 0x004f4c50
void CHUD_Waypoint::Update()
{
    if (GetClientMouseCursorDrawFlag()
        && GetGameOption(GAME_OPT_INTERFACE_GROUP) != 0
        && GetGameOption(GAME_OPT_HUD) != 0
        && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
        CWin3D::Update();
        return;
    }
    SetHiddenWithChildren(true);
}

// Retail: 0x004d6140
void CHUD_Waypoint::UpdateInactive()
{
    if (GetClientMouseCursorDrawFlag() && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

// When the player's target is the waypoint, it is checked for arrival, otherwise the player's
// waypoints nearby.
// Retail: 0x004f3de0
void CHUD_Waypoint::Render(CSpaceCamera* /*camera*/, float deltaSeconds)
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    m_Scale = 1.0f;

    if (WatchedObject(m_Waypoint) != nullptr && m_Active)
    {
        if (!UpdateActiveWaypoint(player))
            return;
    }
    else
    {
        RemoveReachedPlayerWaypoints(player);
    }
    SpinWaypoint(deltaSeconds);
}

// False when the waypoint is no longer in its list. The first point of the route then takes the
// place of one of the route.
bool CHUD_Waypoint::UpdateActiveWaypoint(IObjRW* player)
{
    IObjRW* target = nullptr;
    player->GetTarget(target);
    if (target == nullptr || target->GetID() != WatchedObject(m_Waypoint)->GetID())
    {
        m_Active = false;
        return true;
    }

    if (!IsWaypointListed())
    {
        ReleaseWaypointObject(m_Waypoint);
        if (!m_User)
            SelectBestPath(0);
        return false;
    }

    // The mark is smaller nearby and invisible within 15 m.
    double const dist = Distance(player->GetPosition(), target->GetPosition());
    if (dist < SCALE_ZERO_DISTANCE)
    {
        m_Scale = 0.0f;
    }
    else if (dist < SCALE_FULL_DISTANCE)
    {
        m_Scale = (float)(SCALE_PER_METER * dist);
    }

    if (!m_Reached && dist < s_ReachedDistance)
        OnWaypointReached();
    return true;
}

bool CHUD_Waypoint::IsWaypointListed()
{
    if (m_User)
    {
        int const count = GetPlayerWaypointCount();
        for (int i = 0; i < count; ++i)
        {
            if (GetPlayerWaypoint(i)->AutoID == m_ID)
                return true;
        }
        return false;
    }

    int const count = BestPathGetWaypointCount();
    Vector const waypointPos = WatchedObject(m_Waypoint)->GetPosition();
    for (int i = 0; i < count; ++i)
    {
        BestPathWaypoint* const record = BestPathGetWaypoint(i);
        Vector recordPos;
        unsigned recordSystem = 0;
        if (!record->ResolvePosition(&recordPos, &recordSystem))
            continue;
        if (GetPlayerStarSystemID() != recordSystem)
            continue;
        Vector const offset = recordPos - waypointPos;
        double const sq = (double)offset.y * offset.y + (double)offset.z * offset.z +
                          (double)offset.x * offset.x;
        if (sq < BEST_PATH_MATCH_SQ)
            return true;
    }
    return false;
}

// The voice reports the arrival. After a waypoint of the player the next one of the list follows.
void CHUD_Waypoint::OnWaypointReached()
{
    m_Reached = true;
    QueueWaypointVoice(VOICE_OBJECTIVE_REACHED);
    if (!m_User)
        return;

    // The later entries move up, so the index stays the same.
    if (m_Index >= 0)
    {
        for (int left = m_Index + 1; left != 0; --left)
            RemovePlayerWaypoint(m_Index);
    }
    ReleaseWaypointObject(m_Waypoint);
    PlayerWaypointRecord* const next = GetPlayerWaypoint(m_Index);
    if (next != nullptr)
        SetWaypoint(&next->Pos, true, m_Index, next->AutoID);
}

void CHUD_Waypoint::SpinWaypoint(float deltaSeconds)
{
    if (WatchedObject(m_Waypoint) == nullptr)
        return;
    m_SpinAngle = fmodf(m_SpinAngle + deltaSeconds * SPIN_DEG_PER_SECOND, 360.0f);

    IObjRW* const obj = WatchedObject(m_Waypoint);
    if (obj == nullptr)
        return;
    CObject* const object = static_cast<CBase*>(static_cast<IObjInspectImpl*>(obj))->Cobject();
    if (object == nullptr)
        return;
    if (!IsObjectClass(object, CObject::CLASS_SIMPLE))
        return;
    object->SetOrientation(RotationY(m_SpinAngle * DEGREES_TO_RADIANS_FLOAT));
}

// Makes the object, or only targets it again when it is there already. Within 100 m the voice
// does not report the arrival.
// Retail: 0x004f42e0
void CHUD_Waypoint::SetWaypoint(Vector const* pos, bool newUser, int newIndex, int newID)
{
    IObjRW* const current = WatchedObject(m_Waypoint);
    if (current != nullptr && newUser == m_User && newIndex == m_Index &&
        newID == m_ID)
    {
        Vector const waypointPos = current->GetPosition();
        double const dx = (double)waypointPos.x - pos->x;
        float const dy = waypointPos.y - pos->y;
        float const dz = waypointPos.z - pos->z;
        if (fabs(dx) < SAME_SPOT_AXIS && fabs(dy) < SAME_SPOT_AXIS && fabs(dz) < SAME_SPOT_AXIS)
        {
            m_Active = true;
            SpaceSendSetTarget(WatchedObject(m_Waypoint)->GetID(), SUBOBJ_ID_NONE);
            return;
        }
    }

    ReleaseWaypointObject(m_Waypoint);
    m_User = newUser;
    m_Index = newIndex;
    m_ID = newID;

    IDString archName;
    archName.ID = CreateID("waypoint");
    Archetype::CSolarArchetype* const arch = Archetype::GetSolar(Archetype::GetSolarID(archName));
    arch->Load();
    arch->Companion->Load(0);

    CSolar::CreateParms parms;
    parms.SetDefaults();
    parms.NicknameSrc.Clear();
    parms.VisitValue = 0;
    parms.ParentNicknameID = 0;
    parms.Destructible = 0;
    parms.Dynamic = 0;
    parms.DestSystem = 0;
    parms.DestGateID = 0;
    parms.PrevRing = 0;
    parms.NextRing = 0;
    parms.TradelaneSpaceNameID = 0;
    parms.AtmosphereRange = 0.0f;
    parms.DockWithBaseID = 0;

    // Each object has a nickname of its own.
    char nickname[0x80];
    int const suffix = m_SpawnCounter;
    parms.ObjDB = GetClientObjDB();
    m_SpawnCounter = suffix + 1;
    sprintf(nickname, "waypoint_target%d", suffix);
    unsigned const newObjectID = CreateID(nickname);
    parms.NicknameSrc.ID = newObjectID;
    parms.ID = newObjectID;
    parms.VibeID = newObjectID;
    int const repGroup = (int)parms.VibeID;
    Reputation::Vibe::Alloc(repGroup);
    Reputation::Vibe::SetAffiliation(repGroup, NO_AFFILIATION, false);

    // The name is "Waypoint".
    FmtStr name;
    FmtStr name2;
    name.BeginMadLib(IDS_WAYPOINT);
    Reputation::Vibe::SetName(repGroup, name, name2, nullptr);
    Reputation::Vibe::SetInfocard(repGroup, 0);

    parms.Pos = *pos;

    CClientSolarGameobj* const solar = new CClientSolarGameobj();
    solar->Create(arch);
    CObject* const solarObject = static_cast<CBase*>(solar)->Cobject();
    CSolar* const solarCObject = ObjectCast<CSolar>(solarObject, CObject::CLASS_SOLAR);
    solarCObject->Init(parms);
    solar->PostCreateInit();
    ClientObjDB_RegisterGameobj(solar, false);

    arch->Release();
    solarCObject->EnableCollisionsR(false);

    SpaceSendSetTarget(solar->GetID(), SUBOBJ_ID_NONE);

    m_Waypoint.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(solar)));
    m_Active = true;
    m_Reached = false;

    // So close that the voice need not report the arrival.
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        Vector const& waypointPos = WatchedObject(m_Waypoint)->GetPosition();
        if (DistanceXFirst(player->GetPosition(), waypointPos) <= SCALE_FULL_DISTANCE)
            m_Reached = true;
    }
}

// Retail: 0x004f42a0
bool CHUD_Waypoint::GetWaypointEntry(bool* outUser, int* outIndex)
{
    if (WatchedObject(m_Waypoint) == nullptr || !m_Active)
        return false;
    *outUser = m_User;
    *outIndex = m_Index;
    return true;
}

// Within 2 m on each axis.
// Retail: 0x004f4b90
bool CHUD_Waypoint::IsWaypointAt(Vector const* pos)
{
    if (WatchedObject(m_Waypoint) == nullptr || !m_Active)
        return false;
    Vector const waypointPos = WatchedObject(m_Waypoint)->GetPosition();
    double const dx = (double)waypointPos.x - pos->x;
    float const dy = waypointPos.y - pos->y;
    float const dz = waypointPos.z - pos->z;
    return fabs(dx) < SAME_SPOT_AXIS && fabs(dy) < SAME_SPOT_AXIS && fabs(dz) < SAME_SPOT_AXIS;
}

// Retail: 0x004f4ca0
float CHUD_Waypoint::GetScale() const
{
    return m_Scale;
}

// Retail: 0x004f4cb0
IObjRW* CHUD_Waypoint::GetWaypointObject() const
{
    return WatchedObject(m_Waypoint);
}

// Retail: 0x004f4d20
bool CHUD_Waypoint::IsActive() const
{
    return m_Active;
}

// Clears the target of the player when it is the waypoint.
// Retail: 0x004f4cd0
void CHUD_Waypoint::OnPlayerWaypointsCleared()
{
    if (s_HUDWaypoint == nullptr)
        return;
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    if (WatchedObject(s_HUDWaypoint->GetWaypoint()) == nullptr)
        return;
    if (!s_HUDWaypoint->IsActive())
        return;
    static_cast<IObjAffect*>(player)->SetTarget(nullptr, SUBOBJ_ID_NONE,
                                                 (int)GetPlayerConnectionID());
}

// Retail: 0x004c83c0
int CHUD_Waypoint::GetObjectCount()
{
    return s_HUDWaypoint->GetWaypointObject() != nullptr ? 1 : 0;
}

// Retail: 0x004c83e0
IObjRW* CHUD_Waypoint::GetObjectAt(int objectIndex)
{
    if (objectIndex != 0)
        return nullptr;
    return s_HUDWaypoint->GetWaypointObject();
}

// AccessoryCount 0 leaves the ids of the accessories undefined.
// Retail: 0x004f4930
void CEqObj::CreateParms::SetDefaults()
{
    HitPts = HIT_PTS_USE_MAX;
    ID = 0;
    ObjDB = nullptr;
    OwnerPlayer = 0;
    Pos = {0.0f, 0.0f, 0.0f};
    Velocity = {0.0f, 0.0f, 0.0f};
    AngularVelocity = {0.0f, 0.0f, 0.0f};
    Win3DIdentityRotation3X3(&Orient);
    DockingBaseID = 0;
    VibeID = 0xffffffff;
    SpaceCostume.PartIDs[COSTUME_HEAD] = 0;
    SpaceCostume.PartIDs[COSTUME_BODY] = 0;
    SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
    SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
    SpaceCostume.AccessoryCount = 0;
    VoiceID = 0;
}

// Targets the object of the point, or marks its position when it has none.
// Retail: 0x004cef30
void CHUD_Waypoint::SelectBestPath(int pointIndex)
{
    if (pointIndex >= BestPathGetWaypointCount())
        return;
    BestPathWaypoint* const record = BestPathGetWaypoint(pointIndex);

    IObjRW* const obj = record->ResolveObject();
    if (obj != nullptr)
    {
        SpaceSendSetTarget(obj->GetID(), SUBOBJ_ID_NONE);
        return;
    }

    Vector pos;
    unsigned system = 0;
    if (record->ResolvePosition(&pos, &system))
        s_HUDWaypoint->SetWaypoint(&pos, false, pointIndex, pointIndex);
}

// Targets the object of the waypoint, or marks its position when it has none.
// Retail: 0x004ceeb0
void CHUD_Waypoint::SelectPlayerWaypoint(int index)
{
    if (index >= GetPlayerWaypointCount())
        return;
    PlayerWaypointRecord* const record = GetPlayerWaypoint(index);

    if (record->ObjectID != 0)
    {
        SpaceSendSetTarget(record->ObjectID, SUBOBJ_ID_NONE);
        return;
    }

    s_HUDWaypoint->SetWaypoint(&record->Pos, true, index, record->AutoID);
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_Waypoint> s_HUDWaypointFactory("Waypoint");
} // namespace
