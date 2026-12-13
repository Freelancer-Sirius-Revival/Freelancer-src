// The waypoint element: spawns, targets, spins and replaces the waypoint solar the player flies
// to.
//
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

    // DEGREES_TO_RADIANS_FLOAT is pi / 180 rounded to float; SAME_SPOT_AXIS is a double.
    float const SCALE_ZERO_DISTANCE = 15.0f;
    float const SCALE_FULL_DISTANCE = 100.0f;
    float const SCALE_PER_METER = 0.01f;
    float const BEST_PATH_MATCH_SQ = 16.0f;
    float const SPIN_DEG_PER_SECOND = 250.0f;
    double const SAME_SPOT_AXIS = 2.0;

    // The keys of [Waypoint].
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

    // The NN voice queue (NNMessaging.cpp).
    void QueueWaypointVoice(unsigned voiceID)
    {
        NNVoiceEnqueue(voiceID, 0);
    }

    // The client gameobj behind a watched IObjRW.
    CClientGameobj* AsGameobj(IObjRW* obj)
    {
        return static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(obj));
    }

    // The release sequence of the waypoint Solar: with a watched waypoint,
    // MarkForRemoval(true), then the watcher dropped.
    void ReleaseWaypointObject(BaseWatcher& watcher)
    {
        IObjRW* const obj = WatchedObject(watcher);
        if (obj == nullptr)
            return;
        AsGameobj(obj)->MarkForRemoval(true);
        watcher.Set(nullptr);
    }

    // The original's summation order: sqrt(dz*dz + dy*dy + dx*dx).
    double Distance(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - (double)b.x;
        double const dy = (double)a.y - (double)b.y;
        double const dz = (double)a.z - (double)b.z;
        return sqrt(dz * dz + dy * dy + dx * dx);
    }

    // SetWaypoint's summation order: sqrt(dx*dx + dy*dy + dz*dz).
    double DistanceXFirst(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - (double)b.x;
        double const dy = (double)a.y - (double)b.y;
        double const dz = (double)a.z - (double)b.z;
        return sqrt(dx * dx + dy * dy + dz * dz);
    }
} // namespace

CHUD_Waypoint* CHUD_Waypoint::GetInstance()
{
    return s_HUDWaypoint;
}

// Retail: 0x004f3af0
CHUD_Waypoint::CHUD_Waypoint(INIReader& /*reader*/)
    : m_SpawnCounter(0)
    , m_SpinAngle(0.0f)
    , m_User(0)
    , m_Index(0)
    , m_Scale(1.0f)
    , m_Reached(0)
    , m_ID(-1)
    , m_Active(0)
{
    // Create's steps run here, with CWin3D::Create called directly; m_SpawnCounter is
    // written twice, as in the original. The original leaves m_Index unset; here it starts at
    // 0.
    s_HUDWaypoint = this;
    CHUDItem::m_Name = "Waypoint";
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    CWin3D::Create(nullptr, nullptr);
    m_SpawnCounter = 0;
    m_SpinAngle = 0.0f;
    CWin3D::SetName("HUD_Waypoint");
    m_SpawnCounter = -1;
    m_ID = -1;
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
    if (GetClientMouseCursorDrawFlag() != 0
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
    // The same body as CHUD_CruiseProgress::UpdateInactive.
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

// Check arrival against the targeted waypoint or, with no active target, the first
// nearby player waypoint in this system. Spin any surviving waypoint object.
// Retail: 0x004f3de0
void CHUD_Waypoint::Render(CSpaceCamera* /*camera*/, float deltaSeconds)
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    m_Scale = 1.0f;

    if (WatchedObject(m_Waypoint) != nullptr && m_Active != 0)
    {
        // The player must still target the waypoint Solar.
        IObjRW* target = nullptr;
        player->GetTarget(target);
        if (target == nullptr)
        {
            m_Active = 0;
        }
        else if (target->GetID() != WatchedObject(m_Waypoint)->GetID())
        {
            m_Active = 0;
        }
        else
        {
            bool found = false;
            if (m_User != 0)
            {
                // The entry with our id is still in the player's list.
                int const count = GetPlayerWaypointCount();
                for (int i = 0; i < count; ++i)
                {
                    if (GetPlayerWaypoint(i)->AutoID == m_ID)   // no null test
                    {
                        found = true;
                        break;
                    }
                }
            }
            else
            {
                // A best-path record in the player's system lies within 4 m (squared 16) of the
                // waypoint Solar.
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
                    // Float differences, then dy^2 + dz^2 + dx^2 strictly below 16.
                    float const dx = recordPos.x - waypointPos.x;
                    float const dy = recordPos.y - waypointPos.y;
                    float const dz = recordPos.z - waypointPos.z;
                    double const sq = (double)dy * dy + (double)dz * dz + (double)dx * dx;
                    if (sq < BEST_PATH_MATCH_SQ)
                    {
                        found = true;
                        break;
                    }
                }
            }

            if (!found)
            {
                // Drop the waypoint; a best-path one moves on to the route's first point.
                ReleaseWaypointObject(m_Waypoint);
                if (m_User != 0)
                    return;
                SelectBestPath(0);
                return;
            }

            // The distance from the waypoint to the player sets the scale -- 0 inside 15 m,
            // dist * 0.01 below 100 m (NaN keeps 1).
            double const dist = Distance(player->GetPosition(), target->GetPosition());
            if (dist < SCALE_ZERO_DISTANCE)
            {
                m_Scale = 0.0f;
            }
            else if (dist < SCALE_FULL_DISTANCE)
            {
                m_Scale = (float)((double)SCALE_PER_METER * dist);
            }

            // First time within s_ReachedDistance (150 m) -- reached.
            if (m_Reached == 0 && dist < s_ReachedDistance)
            {
                m_Reached = 1;
                QueueWaypointVoice(VOICE_OBJECTIVE_REACHED);
                if (m_User != 0)
                {
                    // Remove at the same index each time. Later entries shift into that slot.
                    if (m_Index >= 0)
                    {
                        for (int left = m_Index + 1; left != 0; --left)
                            RemovePlayerWaypoint(m_Index);
                    }
                    ReleaseWaypointObject(m_Waypoint);
                    // The entry now at m_Index becomes the waypoint.
                    PlayerWaypointRecord* const next = GetPlayerWaypoint(m_Index);
                    if (next != nullptr)
                        SetWaypoint(&next->Pos, true, m_Index, next->AutoID);
                }
            }
        }
    }
    else
    {
        // No live waypoint -- the first player waypoint of the player's system within
        // s_InactiveReachedDistance (300 m) counts as reached, and it and every entry before it
        // are removed. A waypoint in another system at the same coordinates is not reached.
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
            break;
        }
    }

    // Spin the waypoint Solar about its Y axis.
    if (WatchedObject(m_Waypoint) == nullptr)
        return;
    // The sum stays unrounded for the radians; the cosine takes the unrounded angle, the sine
    // the angle rounded to float.
    double const sum = (double)deltaSeconds * SPIN_DEG_PER_SECOND + (double)m_SpinAngle;
    m_SpinAngle = (float)sum;
    double const radians = sum * (double)DEGREES_TO_RADIANS_FLOAT;
    float const radiansF = (float)radians;
    float const cosValue = (float)cos(radians);
    float const sinValue = (float)sin((double)radiansF);
    Matrix rotation(cosValue, 0.0f, sinValue, 0.0f, 1.0f, 0.0f, -sinValue, 0.0f, cosValue);
    HUDMatrixRotateRows12(&rotation, 0.0f);
    HUDMatrixRotateRows01(&rotation, 0.0f);

    // Into the CObject's orientation when it is a CSimple.
    IObjRW* const obj = WatchedObject(m_Waypoint);
    if (obj == nullptr)
        return;
    CObject* const object = static_cast<CBase*>(static_cast<IObjInspectImpl*>(obj))->Cobject();
    if (object == nullptr)
        return;
    if (!IsObjectClass(object, CObject::CLASS_SIMPLE))
        return;
    object->SetOrientation(rotation);
}

// Reuse a matching waypoint or replace it with a client solar. A newly placed marker
// within 100 metres starts with its arrival already recorded.
// Retail: 0x004f42e0
void CHUD_Waypoint::SetWaypoint(Vector const* pos, bool newUser, int newIndex, int newID)
{
    // The same entry, and its Solar strictly within 2 m on every axis -- just target it again.
    // dx stays unrounded, dy / dz are rounded to float.
    IObjRW* const current = WatchedObject(m_Waypoint);
    if (current != nullptr && (unsigned char)newUser == m_User && newIndex == m_Index &&
        newID == m_ID)
    {
        Vector const waypointPos = current->GetPosition();
        double const dx = (double)waypointPos.x - (double)pos->x;
        float const dy = waypointPos.y - pos->y;
        float const dz = waypointPos.z - pos->z;
        if (fabs(dx) < SAME_SPOT_AXIS && fabs((double)dy) < SAME_SPOT_AXIS &&
            fabs((double)dz) < SAME_SPOT_AXIS)
        {
            m_Active = 1;
            SpaceSendSetTarget(WatchedObject(m_Waypoint)->GetID(), SUBOBJ_ID_NONE);
            return;
        }
    }

    // Drop the old Solar, remember the entry.
    ReleaseWaypointObject(m_Waypoint);
    m_User = (unsigned char)newUser;
    m_Index = newIndex;
    m_ID = newID;

    // The "waypoint" solar archetype, loaded, and its companion's Load(0). Neither is tested
    // for null, as in the original.
    IDString archName;
    archName.ID = CreateID("waypoint");
    Archetype::CSolarArchetype* const arch = Archetype::GetSolar(Archetype::GetSolarID(archName));
    arch->Load();
    arch->Companion->Load(0);

    // CSolar::CreateParms on the stack: the CEqObj part through SetDefaults, then the CSolar
    // part cleared.
    CSolar::CreateParms parms;
    parms.SetDefaults();
    parms.NicknameSrc.Clear();
    parms.VisitValue = 0;
    parms.ParentNicknameID = 0;                                     // IDString::Clear
    parms.Destructible = 0;
    parms.Dynamic = 0;
    parms.DestSystem = 0;
    parms.DestGateID = 0;                                           // IDString::Clear
    parms.PrevRing = 0;
    parms.NextRing = 0;
    parms.TradelaneSpaceNameID = 0;
    parms.AtmosphereRange = 0.0f;
    parms.DockWithBaseID = 0;

    // Nickname "waypoint_target<old counter>", the counter incremented; the id goes into ID,
    // the nickname and the reputation group, which gets an entry and affiliation -1.
    char nickname[0x80];
    int const suffix = m_SpawnCounter;
    parms.ObjDB = GetClientObjDB();
    m_SpawnCounter = suffix + 1;
    sprintf(nickname, "waypoint_target%d", suffix);
    unsigned const newObjectID = CreateID(nickname);
    parms.NicknameSrc.ID = newObjectID;
    parms.ID = newObjectID;
    parms.VibeID = newObjectID;
    int const& repGroup = reinterpret_cast<int const&>(parms.VibeID);
    Reputation::Vibe::Alloc(repGroup);
    Reputation::Vibe::SetAffiliation(repGroup, NO_AFFILIATION, false);

    // The name is mad-lib ids IDS_WAYPOINT with no values, the second name empty; no infocard.
    FmtStr name;
    FmtStr name2;
    name.BeginMadLib(IDS_WAYPOINT);
    name.EndMadLib();
    Reputation::Vibe::SetName(repGroup, name, name2, nullptr);
    Reputation::Vibe::SetInfocard(repGroup, 0);

    parms.Pos = *pos;

    // A client Solar, created, CSolar::Init on its CObject when that is a solar (called on
    // whatever that yields, null included, as in the original), then registered.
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

    // Watch it; live, not reached yet.
    m_Waypoint.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(solar)));
    m_Active = 1;
    m_Reached = 0;

    // Already within 100 m (at most 100) counts as reached.
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        Vector const& waypointPos = WatchedObject(m_Waypoint)->GetPosition();
        if (DistanceXFirst(player->GetPosition(), waypointPos) <= SCALE_FULL_DISTANCE)
            m_Reached = 1;
    }
}

// Retail: 0x004f42a0
bool CHUD_Waypoint::GetWaypointEntry(unsigned char* outUser, int* outIndex)
{
    if (WatchedObject(m_Waypoint) == nullptr || m_Active == 0)
        return false;
    *outUser = m_User;
    *outIndex = m_Index;
    return true;
}

// Test the active waypoint against a two-metre tolerance on each axis separately.
// Retail: 0x004f4b90
bool CHUD_Waypoint::IsWaypointAt(Vector const* pos)
{
    // SetWaypoint's same-spot test.
    if (WatchedObject(m_Waypoint) == nullptr || m_Active == 0)
        return false;
    Vector const waypointPos = WatchedObject(m_Waypoint)->GetPosition();
    double const dx = (double)waypointPos.x - (double)pos->x;
    float const dy = waypointPos.y - pos->y;
    float const dz = waypointPos.z - pos->z;
    if (!(fabs(dx) < SAME_SPOT_AXIS))
        return false;
    if (!(fabs((double)dy) < SAME_SPOT_AXIS))
        return false;
    if (!(fabs((double)dz) < SAME_SPOT_AXIS))
        return false;
    return true;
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
    return m_Active != 0;
}

// Clear the player's target only while the HUD still has an active waypoint object.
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
    // No null test of the instance.
    return s_HUDWaypoint->GetWaypointObject() != nullptr ? 1 : 0;
}

// Retail: 0x004c83e0
IObjRW* CHUD_Waypoint::GetObjectAt(int objectIndex)
{
    if (objectIndex != 0)
        return nullptr;
    return s_HUDWaypoint->GetWaypointObject();
}

// Initialise the equipped-object portion of the waypoint's creation parameters.
// A zero accessory count leaves the accessory IDs unused.
// Retail: 0x004f4930
void CEqObj::CreateParms::SetDefaults()
{
    // In the original's store order.
    HitPts = -1.0f;
    ID = 0;
    ObjDB = nullptr;
    OwnerPlayer = 0;
    Pos = {0.0f, 0.0f, 0.0f};
    Velocity = {0.0f, 0.0f, 0.0f};
    AngularVelocity = {0.0f, 0.0f, 0.0f};
    MarkedByPlayerID = 0;
    Win3DIdentityRotation3X3(&Orient);
    DockingBaseID = 0;
    VibeID = 0xffffffff;
    SpaceCostume.PartIDs[COSTUME_HEAD] = 0;
    SpaceCostume.PartIDs[COSTUME_BODY] = 0;
    SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
    SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
    SpaceCostume.AccessoryCount = 0;
    VoiceID = 0;
    // The equipment and arch group lists are already empty from their std constructors.
    // SpaceCostume's accessory ids are not written.
}

// Target the route object directly when available, otherwise create a marker at its position.
// Retail: 0x004cef30
void CHUD_Waypoint::SelectBestPath(int pointIndex)
{
    if (pointIndex >= BestPathGetWaypointCount())                  // signed
        return;
    BestPathWaypoint* const record = BestPathGetWaypoint(pointIndex);

    // A record that names an object -- target it.
    IObjRW* const obj = record->ResolveObject();
    if (obj != nullptr)
    {
        SpaceSendSetTarget(obj->GetID(), SUBOBJ_ID_NONE);
        return;
    }

    // Otherwise its position becomes the waypoint (the system is not read; the instance is not
    // tested for null).
    Vector pos;
    unsigned system = 0;
    if (record->ResolvePosition(&pos, &system))
        s_HUDWaypoint->SetWaypoint(&pos, false, pointIndex, pointIndex);
}

// Object waypoints target the object directly. Position markers keep the waypoint's AutoID.
// Retail: 0x004ceeb0
void CHUD_Waypoint::SelectPlayerWaypoint(int index)
{
    if (index >= GetPlayerWaypointCount())                   // signed
        return;
    PlayerWaypointRecord* const record = GetPlayerWaypoint(index);

    // A waypoint on an object -- target it.
    if (record->ObjectID != 0)
    {
        SpaceSendSetTarget(record->ObjectID, SUBOBJ_ID_NONE);
        return;
    }

    // Otherwise its position becomes the waypoint (the instance is not tested for null).
    s_HUDWaypoint->SetWaypoint(&record->Pos, true, index, record->AutoID);
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_Waypoint> s_HUDWaypointFactory("Waypoint");
} // namespace
