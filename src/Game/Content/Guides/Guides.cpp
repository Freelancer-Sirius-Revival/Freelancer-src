// The guide base, the guide descriptions, CreateGuide and the nothing, trade and wander guides.
//
// Retail: Content.dll.

#include "Guides.h"
#include "GuidesInternal.h"
#include "Bases/BaseDB.h"
#include "NPCs/ContentShipBase.h"
#include "SpaceSupport/DockQueues.h"
#include "Missions/MissionObject.h"
#include "Missions/MissionObjList.h"
#include "NPCs/ContentNpcShip.h"
#include "SpaceSupport/SpacePaths.h"
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Core/RandomIndex.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

float g_GuideLaneEntryRangeSquared = 10000.0f * 10000.0f;
unsigned int g_GuideLargeShipsClass = CreateID("LARGE_SHIPS");
// The scanner of a patrol leaves ships outside this range of attitudes alone.
float g_PatrolScanMinAttitude = -0.6f;
float g_PatrolScanMaxAttitude = 0.6f;
// The wander guide flies away from an obstacle within this distance.
float g_WanderObstacleRange = 150.0f;

float g_WanderMinRange = 1500.0f;
float g_WanderMaxRange = 3000.0f;

// Helpers local to this file.
namespace
{
    const DecompExtended::Key WANDER_KEYS[] = {
        DecompExtended::Float("Wander", "min_waypoint_distance", &g_WanderMinRange, 1500.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Minimum distance to the next waypoint for a wandering "
                            "NPC. If no point is free and the minimum exceeds 100 "
                            "m, the guide halves both distance limits and retries.")
            .AtLeast(0.0),
        DecompExtended::Float("Wander", "max_waypoint_distance", &g_WanderMaxRange, 3000.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Maximum distance to the next waypoint for a wandering "
                            "NPC. Keep this above min_waypoint_distance.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_WanderKeysRegistration(WANDER_KEYS);

    // The trade route ends at the radius of its target plus this.
    constexpr float TRADE_ROUTE_RANGE_MARGIN = 3000.0f;

    // Near an obstacle the ship flies to a point this far from its centre.
    constexpr double WANDER_OBSTACLE_AVOID_DISTANCE = 200.0;
    constexpr float WANDER_OBSTACLE_ARRIVAL_RANGE = 100.0f;
    constexpr float WANDER_POINT_ARRIVAL_RANGE = 500.0f;
    // ClassifyPoint gives less than this inside the zone.
    constexpr float WANDER_ZONE_EDGE = 1.0f;
    // Without a free point both ranges are halved down to this minimum, after a short delay.
    constexpr float WANDER_MIN_RANGE_HALVING_LIMIT = 100.0f;
    constexpr float WANDER_RETRY_DELAY_SECONDS = 0.5f;
    // The largest step back to the zone.
    constexpr double WANDER_ZONE_STEP = 1000.0;
    constexpr float WANDER_ZONE_ARRIVAL_RANGE = 250.0f;

    // Retail: 0x06f0bb80
    Vector Add(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x + b.x;
        out.y = a.y + b.y;
        out.z = a.z + b.z;
        return out;
    }
} // namespace

Vector GetShipPosition(CContentNpcShip* ship)
{
    Vector position;
    ship->GetPosition(&position);
    return position;
}

// Retail: 0x06f0de80
void AssignDirective(CObjListDirective** slot, CObjListDirective* newObject)
{
    if (*slot == newObject)
        return;
    if (*slot != nullptr)
    {
        (*slot)->Release();
        *slot = nullptr;
    }
    *slot = newObject;
    if (newObject != nullptr)
        newObject->AddRef();
}

void IssueOnlyDirective(CContentNpcShip* ship, CObjListDirective* directive)
{
    ship->CancelDirectives();
    ship->AddDirective(directive);
    ship->RestartDirectives();
}

// Retail: 0x06f07a80
GuideType __cdecl ParseGuideBehavior(char const* name)
{
    if (strcmp(name, "trade") == 0)
        return GUIDE_TYPE_TRADE;
    if (strcmp(name, "patrol_path") == 0)
        return GUIDE_TYPE_PATROL_PATH;
    if (strcmp(name, "nothing") == 0)
        return GUIDE_TYPE_NOTHING;
    if (strcmp(name, "wander") == 0)
        return GUIDE_TYPE_WANDER;
    if (strcmp(name, "goto_guide") == 0)
        return GUIDE_TYPE_GOTO;
    if (strcmp(name, "dock_guide") == 0)
        return GUIDE_TYPE_DOCK;
    if (strcmp(name, "patrol_guide") == 0)
        return GUIDE_TYPE_PATROL_GUIDE;
    return name[0] != '\0' ? GUIDE_TYPE_NOTHING : GUIDE_TYPE_NONE;
}

// Retail: 0x06f07b60
CMbGotoGuide::CMbGotoGuide()
    : CMetaBehavior(GUIDE_TYPE_GOTO, nullptr)
{
    TargetName.Clear();
}

// Retail: 0x06f06840
CMbGotoGuide::~CMbGotoGuide() = default;

// Retail: 0x06f07c30
void CMbGotoGuide::Parse(INIReader* reader)
{
    TargetName = reader->GetValueString(0);
    FirstPosition = reader->GetVector(1);
    Destination = reader->GetVector(4);
    Range = (float)reader->GetValueInt(7);             // read as an int
    if (!reader->IsValueEmpty(8))
        StartFollowing = reader->GetValueBool(8);
    if (reader->IsValueEmpty(9))
        return;
    if (_stricmp(reader->GetValueString(9), "NORMAL") == 0)
    {
        Priority = SCRIPT_PRIORITY_NORMAL;
        return;
    }
    if (_stricmp(reader->GetValueString(9), "ALWAYS_EXECUTE") == 0)
        Priority = SCRIPT_PRIORITY_ALWAYS_EXECUTE;
}

// Destination stays 0.
// Retail: 0x06f0a030
void CMbDockGuide::Parse(INIReader* reader)
{
    TargetName = reader->GetValueString(0);
    FirstPosition = reader->GetVector(1);
    DockTargetID = pub::GetNicknameID(reader->GetValueString(4));
    Range = reader->GetValueFloat(5);
}

// The list holds the only reference.
// Retail: 0x06f065e0
void __cdecl LoadMetaBehavior(INIReader* reader, std::list<CMetaBehavior*>* list,
                              unsigned int* outNickname)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            *outNickname = CreateID(reader->GetValueString());
            continue;
        }
        if (reader->IsValue("system"))
            continue;

        CMetaBehavior* created = nullptr;
        GuideType type = GUIDE_TYPE_NONE;
        if (_stricmp(reader->GetNamePtr(), "MB_GOTOGUIDE") == 0)
        {
            created = new CMbGotoGuide();
            type = GUIDE_TYPE_GOTO;
        }
        else if (_stricmp(reader->GetNamePtr(), "MB_DOCKGUIDE") == 0)
        {
            created = new CMbDockGuide();
            type = GUIDE_TYPE_DOCK;
        }
        else
        {
            continue;
        }
        RefHandle<CMetaBehavior> behavior;
        behavior = created;
        behavior->AddRef();
        behavior->Type = type;
        behavior->Line = reader->GetLinePtr();
        behavior->Parse(reader);
        list->push_back(behavior);
        behavior->AddRef();
        created->Release();
    }
}

// The new guide starts with one reference, which *outGuide holds.
// Retail: 0x06f05f00
bool __cdecl CreateGuide(CGuideDescBase* desc, CContentGuide** outGuide)
{
    CContentGuide* guide = nullptr;
    switch (desc->Type)
    {
    case GUIDE_TYPE_NOTHING:
        guide = new CNothingGuide(static_cast<CGuideDesc const*>(desc));
        break;
    case GUIDE_TYPE_TRADE:
        guide = new CTradeGuide(static_cast<CGuideDesc const*>(desc));
        break;
    case GUIDE_TYPE_PATROL_PATH:
        guide = new CPatrolGuide(static_cast<CGuideDesc const*>(desc));
        break;
    case GUIDE_TYPE_WANDER:
        guide = new CWanderGuide(static_cast<CGuideDesc const*>(desc));
        break;
    case GUIDE_TYPE_GOTO:
        guide = new CGotoGuide(static_cast<CMbGotoGuide const*>(desc));
        break;
    case GUIDE_TYPE_DOCK:
        guide = new CDockGuide(static_cast<CMbDockGuide const*>(desc));
        break;
    default:
        break;
    }

    if (*outGuide != guide)
    {
        if (*outGuide != nullptr)
        {
            (*outGuide)->Release();
            *outGuide = nullptr;
        }
        *outGuide = guide;
        if (guide == nullptr)
            return false;
        guide->AddRef();
    }
    if (*outGuide != nullptr)
        (*outGuide)->Release();
    return *outGuide != nullptr;
}

CTargetGuide::CTargetGuide(CGuideDesc const* desc)
    : CContentGuide(desc)
{
    desc->GetTargets(&m_OriginID, &m_DestinationID, &m_OriginBase, &m_DestinationBase);
}

// Retail: 0x06ebf720
void CTargetGuide::Reset()
{
}

// Retail: 0x06f068f0
void CTargetGuide::GetTargets(unsigned int* outOriginID, unsigned int* outDestinationID,
                              CContentBase** outOriginBase, CContentBase** outDestinationBase)
{
    *outOriginID = m_OriginID;
    *outDestinationID = m_DestinationID;
    if (outOriginBase == nullptr)
        return;
    *outOriginBase = m_OriginBase;
    if (outDestinationBase == nullptr)
        return;
    *outDestinationBase = m_DestinationBase;
}

// Retail: 0x06f068d0
void CTargetGuide::SwapTargets()
{
    unsigned int const oldOriginID = m_OriginID;
    CContentBase* const oldOriginBase = m_OriginBase;
    m_OriginID = m_DestinationID;
    m_OriginBase = m_DestinationBase;
    m_DestinationID = oldOriginID;
    m_DestinationBase = oldOriginBase;
}

// Retail: 0x06f06a50
void CTargetGuide::IssueDelayDirective()
{
    constexpr int MIN_DOCKED_SECONDS = 20;
    constexpr int DOCKED_SECONDS_CHOICES = 11;
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_DELAY, &directive.Pointer);
    int const seconds = RandomIndex(DOCKED_SECONDS_CHOICES) + MIN_DOCKED_SECONDS;
    CObjListDelay* delay = static_cast<CObjListDelay*>(directive.Pointer);
    delay->SetDelay((float)(long long)seconds);
    delay->Op.Priority = pub::AI::DIR_PRI_LOW;
    IssueOnlyDirective(m_Ship, directive);
}

// Retail: 0x06f069c0
void CTargetGuide::IssueLaunchDirective()
{
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_LAUNCH, &directive.Pointer);
    static_cast<CObjListLaunch*>(directive.Pointer)->SetOpPriority(pub::AI::DIR_PRI_LOW);
    IssueOnlyDirective(m_Ship, directive);
}

// Retail: 0x06f06920
void CTargetGuide::IssueDockDirective()
{
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_DOCK, &directive.Pointer);
    unsigned int const zero = 0;
    CObjListDock* dock = static_cast<CObjListDock*>(directive.Pointer);
    dock->SetTarget(&m_DestinationID, &zero);
    dock->Op.Priority = pub::AI::DIR_PRI_LOW;
    IssueOnlyDirective(m_Ship, directive);
}

// Flees to the nearer target. When that is the origin, the targets change places.
// Retail: 0x06f06b20
bool CTargetGuide::RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                          Vector& outPosition, unsigned int& outParam,
                                          float& outFloat)
{
    if (m_OriginID == 0 || m_DestinationID == 0)
        return false;

    Vector originPosition;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_OriginID, originPosition, orientation);
    Vector const originDelta = SubtractVectors(GetShipPosition(m_Ship), originPosition);
    float const originDistanceSq = (float)(
        ((double)originDelta.z * originDelta.z + (double)originDelta.y * originDelta.y) +
        (double)originDelta.x * originDelta.x);

    Vector destinationPosition;
    pub::SpaceObj::GetLocation(m_DestinationID, destinationPosition, orientation);
    Vector const destinationDelta = SubtractVectors(GetShipPosition(m_Ship), destinationPosition);
    float const destinationDistanceSq = (float)(
        ((double)destinationDelta.z * destinationDelta.z + (double)destinationDelta.y * destinationDelta.y) +
        (double)destinationDelta.x * destinationDelta.x);

    MissionDirectiveList directives;
    float const range = 2500.0f;
    if (originDistanceSq < destinationDistanceSq)
    {
        Vector const shipPosition = GetShipPosition(m_Ship);
        BuildPathDirectives(m_Ship->GetSystem(), &shipPosition, &originPosition,
                            &directives.Items, &range);
        SwapTargets();
    }
    else
    {
        Vector const shipPosition = GetShipPosition(m_Ship);
        BuildPathDirectives(m_Ship->GetSystem(), &shipPosition, &destinationPosition,
                            &directives.Items, &range);
    }
    if (directives.Items.empty())
        return false;

    RefHandle<CObjListDirective> first;
    first = directives.Items.front();
    if (first.Pointer != nullptr)
        first->AddRef();
    ObjListDirectiveType const type = first->GetType();
    if (type == OBJLIST_GOTO_VEC)
    {
        RefHandle<CObjListDirective> typed(first);
        outType = pub::AI::CContentCallback::FLEE_DEST_POINT;
        outPosition = static_cast<CObjListGotoVec*>(typed.Pointer)->Op.Destination;
        outFloat = 2000.0f;
        return true;
    }
    if (type != OBJLIST_DOCK)
        return false;

    RefHandle<CObjListDirective> typed(first);
    outType = pub::AI::CContentCallback::FLEE_DEST_DOCK;
    outParam = static_cast<CObjListDock*>(typed.Pointer)->Op.DockObjectID;
    return true;
}

// The directive keeps the reference of its creator and is never deleted.
CNothingGuide::CNothingGuide(CGuideDesc const* desc)
    : CTargetGuide(desc)
{
    CObjListDelay* delay = new CObjListDelay();
    AssignDirective(&m_DelayDirective.Pointer, delay);
    constexpr float NOTHING_DELAY_SECONDS = 10000.0f;
    static_cast<CObjListDelay*>(m_DelayDirective.Pointer)->SetDelay(NOTHING_DELAY_SECONDS);
    static_cast<CObjListDelay*>(m_DelayDirective.Pointer)->Op.Priority = pub::AI::DIR_PRI_LOW;
}

// Retail: 0x06f06e00
CNothingGuide::~CNothingGuide() = default;

// Retail: 0x06f06ed0
CContentGuide* CNothingGuide::Clone()
{
    return new CNothingGuide(*this);
}

// Retail: 0x06f06fa0
void CNothingGuide::Start()
{
    IssueOnlyDirective(m_Ship, m_DelayDirective);
}

// Retail: 0x06f0af30
void CNothingGuide::OnDirectivesDone()
{
    Start();
}

// Retail: 0x06f070f0
GuideRouteStatus CGuideRoute::HandleEvent(pub::Controller::Message msgID, void const* parms)
{
    (void)msgID;
    (void)parms;
    return GetStatus();
}

// Retail: 0x06f07100
void CGuideRoute::SetShip(CContentNpcShip* ship)
{
    m_Ship = ship;
}

// Retail: 0x06f07750
CGuideRoute* CTradeRoute::Clone()
{
    CTradeRoute* copy = new CTradeRoute(*this);
    return copy;
}

// Retail: 0x06ee9e10
GuideRouteType CTradeRoute::GetType()
{
    return GUIDE_ROUTE_TRADE;
}

// Retail: 0x06f07110
GuideRouteStatus CTradeRoute::GetStatus()
{
    return m_State == TRADE_ROUTE_DONE ? GUIDE_ROUTE_FINISHED : GUIDE_ROUTE_BUSY;
}

// The path is built again after each part. After a trade lane the ship waits until its
// formation has left the lane.
// Retail: 0x06f077b0
GuideRouteStatus CTradeRoute::Update(std::list<CObjListDirective*>* out)
{
    for (;;)
    {
        switch (m_State)
        {
        case TRADE_ROUTE_START:
        {
            Vector const shipPosition = GetShipPosition(m_Ship);
            BuildPathDirectives(m_Ship->GetSystem(), &shipPosition, &m_Center, out, &m_Range);
            if (out->empty())
            {
                m_State = TRADE_ROUTE_DONE;
                return GetStatus();
            }
            ObjListDirectiveType const type = out->front()->GetType();
            if (type == OBJLIST_GOTO_VEC)
                m_State = TRADE_ROUTE_GOTO;
            else
                m_State = type == OBJLIST_DOCK ? TRADE_ROUTE_DOCK : TRADE_ROUTE_GOTO;
            return GetStatus();
        }
        case TRADE_ROUTE_GOTO:
        {
            CObjListDirective* const active = *m_Ship->GetActiveDirectiveSlot();
            Vector from;
            if (active != nullptr && active->GetType() == OBJLIST_GOTO_VEC)
                from = static_cast<CObjListGotoVec*>(active)->Op.Destination;
            else
                from = GetShipPosition(m_Ship);
            BuildPathDirectives(m_Ship->GetSystem(), &from, &m_Center, out, &m_Range);
            if (out->empty())
            {
                m_State = TRADE_ROUTE_DONE;
                return GetStatus();
            }
            ObjListDirectiveType const type = out->front()->GetType();
            if (type == OBJLIST_GOTO_VEC)
                m_State = TRADE_ROUTE_GOTO;
            else if (type == OBJLIST_DOCK)
                m_State = TRADE_ROUTE_DOCK;
            return GetStatus();
        }
        case TRADE_ROUTE_DOCK:
            m_State = TRADE_ROUTE_FORMATION_WAIT;
            continue;
        case TRADE_ROUTE_FORMATION_WAIT:
            if (AddFormationWaitDirective(out))
                return GetStatus();
            m_State = TRADE_ROUTE_GOTO;
            continue;
        case TRADE_ROUTE_DONE:
            return GetStatus();
        default:
            continue;
        }
    }
}

// Retail: 0x06f07950
bool CTradeRoute::AddFormationWaitDirective(std::list<CObjListDirective*>* out)
{
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, m_Ship->GetFormationID());
    for (CContentShipBase* member : members)
    {
        if (member->SpaceObjID == m_Ship->SpaceObjID)
            continue;
        if (!member->IsInTradeLane())
            continue;
        constexpr float FORMATION_WAIT_SECONDS = 1.0f;
        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_DELAY, &directive.Pointer);
        CObjListDelay* delay = static_cast<CObjListDelay*>(directive.Pointer);
        delay->SetDelay(FORMATION_WAIT_SECONDS);
        delay->Op.Priority = pub::AI::DIR_PRI_LOW;
        out->push_back(directive.Pointer);
        directive->AddRef();
        return true;
    }
    return false;
}

// Retail: 0x06f06fe0
CTradeGuide::CTradeGuide(CGuideDesc const* desc)
    : CTargetGuide(desc)
    , m_TradeGood(desc->TradeGood)
    , m_ReturnGood(desc->ReturnGood)
{
    float radius;
    Vector radiusCenter;
    pub::SpaceObj::GetRadius(m_DestinationID, radius, radiusCenter);
    CTradeRoute* newRoute = new CTradeRoute();
    newRoute->m_Ship = desc->Ship;
    newRoute->m_State = TRADE_ROUTE_START;
    newRoute->m_Center = radiusCenter;
    newRoute->m_Range = radius + TRADE_ROUTE_RANGE_MARGIN;
    m_Route = newRoute;
}

CTradeGuide::CTradeGuide(CTradeGuide const& other)
    : CTargetGuide(other)
    , m_State(other.m_State)
    , m_TradeGood(other.m_TradeGood)
    , m_ReturnGood(other.m_ReturnGood)
{
    m_Route = other.m_Route != nullptr ? static_cast<CTradeRoute*>(other.m_Route->Clone()) : nullptr;
}

// Retail: 0x06f07160
CTradeGuide::~CTradeGuide()
{
    delete m_Route;
}

// Retail: 0x06f07180
CContentGuide* CTradeGuide::Clone()
{
    return new CTradeGuide(*this);
}

// Without a dock at the destination the ship turns back at once; else it docks, waits and
// launches.
// Retail: 0x06f07240
void CTradeGuide::Start()
{
    for (;;)
    {
        switch (m_State)
        {
        case TRADE_GUIDE_ROUTE:
        {
            MissionDirectiveList next;
            if (m_Route->Update(&next.Items) == GUIDE_ROUTE_FINISHED)
            {
                m_State = TRADE_GUIDE_DOCK;
                continue;
            }
            m_Ship->SetDirectives(&next.Items, SCRIPT_PRIORITY_ALWAYS_EXECUTE);
            return;
        }
        case TRADE_GUIDE_DOCK:
            IssueDockDirective();
            m_State = TRADE_GUIDE_DOCKING;
            return;
        case TRADE_GUIDE_DOCKING:
        {
            unsigned int const shipID = m_Ship->SpaceObjID;
            unsigned int dockTarget;
            int dockIndex;
            if (GetShipDockingTarget(&shipID, &dockTarget, &dockIndex, nullptr))
            {
                IssueDelayDirective();
                m_State = TRADE_GUIDE_LAUNCH;
                return;
            }
            SwapTargets();
            m_State = TRADE_GUIDE_ROUTE;
            continue;
        }
        case TRADE_GUIDE_LAUNCH:
            IssueLaunchDirective();
            SwapTargets();
            m_State = TRADE_GUIDE_ROUTE;
            continue;
        default:
            continue;
        }
    }
}

// Retail: 0x06f061a0
void CTradeGuide::Reset()
{
    m_State = TRADE_GUIDE_ROUTE;
}

// Retail: 0x06f0af30
void CTradeGuide::OnDirectivesDone()
{
    Start();
}

// Retail: 0x06f07120
void CTradeGuide::SetShip(CContentNpcShip* ship)
{
    m_Ship = ship;
    m_Route->SetShip(ship);
}

// Retail: 0x06f07140
unsigned int CTradeGuide::GetTradeGood()
{
    return m_TradeGood;
}

// Retail: 0x06f07150
unsigned int CTradeGuide::GetReturnGood()
{
    return m_ReturnGood;
}

// Retail: 0x06f076c0
void CTradeGuide::SwapTargets()
{
    unsigned int const good = m_TradeGood;
    m_TradeGood = m_ReturnGood;
    m_ReturnGood = good;
    CTargetGuide::SwapTargets();

    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_DestinationID, position, orientation);
    float radius;
    Vector radiusCenter;
    pub::SpaceObj::GetRadius(m_DestinationID, radius, radiusCenter);
    m_Route->m_Range = radius + TRADE_ROUTE_RANGE_MARGIN;
    m_Route->m_Center = position;
    m_Route->m_State = TRADE_ROUTE_START;
}

// Flees into the trade lane of its route when it is near, else towards it; without a lane it
// docks at the destination.
// Retail: 0x06f07470
bool CTradeGuide::RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                         Vector& outPosition, unsigned int& outParam,
                                         float& outFloat)
{
    std::list<NNPathLeg> legs;
    Vector const shipPosition = GetShipPosition(m_Ship);
    Vector targetPosition;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_DestinationID, targetPosition, orientation);
    float const range = 1500.0f;
    BuildNNPath(m_Ship->GetSystem(), &shipPosition, &targetPosition, &legs, &range);

    if (legs.empty() || legs.front().Kind == NN_PATH_LEG_FLIGHT)
    {
        outType = pub::AI::CContentCallback::FLEE_DEST_DOCK;
        outParam = m_DestinationID;
        return true;
    }

    NNPathLeg const& first = legs.front();
    Vector ringPosition;
    Matrix ringOrientation;
    pub::SpaceObj::GetLocation(first.ObjectA, ringPosition, ringOrientation);
    double const dz = (double)ringPosition.z - shipPosition.z;
    float const dy = (float)((double)ringPosition.y - shipPosition.y);
    float const dx = (float)((double)ringPosition.x - shipPosition.x);
    double const lengthSquared =
        ((double)dx * dx + (double)dy * dy) + dz * dz;
    if (!(lengthSquared > g_GuideLaneEntryRangeSquared))
    {
        outType = pub::AI::CContentCallback::FLEE_DEST_DOCK;
        outParam = first.ObjectA;
        return true;
    }

    float const inverse = (float)(1.0 / std::sqrt(lengthSquared));
    float const nx = (float)((double)dx * inverse);
    float const ny = (float)((double)dy * inverse);
    double const nz = dz * inverse;
    float const sx = (float)((double)nx * FLEE_POINT_DISTANCE);
    float const sy = (float)((double)ny * FLEE_POINT_DISTANCE);
    float const sz = (float)(nz * FLEE_POINT_DISTANCE);
    outPosition.x = (float)((double)sx + shipPosition.x);
    outPosition.y = (float)((double)sy + shipPosition.y);
    outPosition.z = (float)((double)sz + shipPosition.z);
    outType = pub::AI::CContentCallback::FLEE_DEST_POINT;
    outFloat = 500.0f;
    return true;
}

CWanderGuide::CWanderGuide(CGuideDesc const* desc)
    : CTargetGuide(desc)
    , m_Zone(desc->WanderZone)
{
}

// Retail: 0x06f0b300
CWanderGuide::~CWanderGuide() = default;

// Retail: 0x06f0b350
CContentGuide* CWanderGuide::Clone()
{
    return new CWanderGuide(*this);
}

// Retail: 0x06f0af30
void CWanderGuide::OnDirectivesDone()
{
    Start();
}

// Flies away from a near obstacle, else to a free random point in the zone. When no point is
// free, the ship waits and tries again with half the range; at the smallest range it flies back
// towards the zone.
// Retail: 0x06f0b410
void CWanderGuide::Start()
{
    Vector const shipPosition = GetShipPosition(m_Ship);
    CSystemInfo* system = m_Ship->GetSystem();
    Vector obstacle;
    if (FindObstacleCenter(system->GetSystemID(), shipPosition, g_WanderObstacleRange, &obstacle))
    {
        Vector away = SubtractVectors(shipPosition, obstacle);
        double const length = std::sqrt(
            ((double)away.x * away.x + (double)away.y * away.y) +
            (double)away.z * away.z);
        double const inverse = 1.0 / length;
        double const x = away.x * inverse;
        away.y = (float)(away.y * inverse);
        away.z = (float)(away.z * inverse);
        away.x = (float)(x * WANDER_OBSTACLE_AVOID_DISTANCE);
        away.y = (float)((double)away.y * WANDER_OBSTACLE_AVOID_DISTANCE);
        away.z = (float)((double)away.z * WANDER_OBSTACLE_AVOID_DISTANCE);

        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &newObject.Pointer);
        Vector const destination = Add(shipPosition, away);
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(newObject.Pointer);
        objListGotoVec->SetDestination(&destination, WANDER_OBSTACLE_ARRIVAL_RANGE, -1.0f, 0,
                                       false, false);
        objListGotoVec->Op.GotoCruise = 0;
        objListGotoVec->Op.GotoNoCruise = 1;
        objListGotoVec->Op.FlyThrough = 1;
        objListGotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
        AssignDirective(&m_Directive.Pointer, newObject);
        IssueOnlyDirective(m_Ship, m_Directive);
        return;
    }

    Vector center;
    center.x = shipPosition.x;
    center.y = m_Height;
    center.z = shipPosition.z;
    Vector points[WANDER_POINT_COUNT];
    PickPointsAround(&center, &m_MinRange, m_MaxRange, points);

    std::vector<int> used;
    used.reserve(WANDER_POINT_COUNT);
    bool found = false;
    Vector destination = {};
    for (unsigned int attempt = 0; attempt < WANDER_POINT_COUNT; ++attempt)
    {
        int index = RandomIndex(WANDER_POINT_COUNT);
        for (;;)
        {
            bool seen = false;
            for (int usedIndex : used)
            {
                if (usedIndex == (index & (WANDER_POINT_COUNT - 1)))
                {
                    seen = true;
                    break;
                }
            }
            if (!seen)
                break;
            ++index;
        }
        index &= WANDER_POINT_COUNT - 1;
        used.push_back(index);

        if (m_Zone != nullptr &&
            !(pub::Zone::ClassifyPoint(*m_Zone, points[index]) < WANDER_ZONE_EDGE))
            continue;
        if (IsSegmentClear(&shipPosition, &points[index], m_Ship->GetSystem()))
        {
            found = true;
            destination = points[index];
            break;
        }
    }

    if (found)
    {
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &newObject.Pointer);
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(newObject.Pointer);
        objListGotoVec->SetDestination(&destination, WANDER_POINT_ARRIVAL_RANGE, -1.0f, 0,
                                       false, false);
        objListGotoVec->Op.GotoCruise = 0;
        objListGotoVec->Op.GotoNoCruise = 1;
        objListGotoVec->Op.FlyThrough = 1;
        objListGotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
        AssignDirective(&m_Directive.Pointer, newObject);
        if (m_MinRange < g_WanderMinRange)
        {
            m_MaxRange = g_WanderMaxRange;
            m_MinRange = g_WanderMinRange;
        }
    }
    else if (m_MinRange > WANDER_MIN_RANGE_HALVING_LIMIT)
    {
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_DELAY, &newObject.Pointer);
        CObjListDelay* delay = static_cast<CObjListDelay*>(newObject.Pointer);
        delay->SetDelay(WANDER_RETRY_DELAY_SECONDS);
        delay->Op.Priority = pub::AI::DIR_PRI_LOW;
        AssignDirective(&m_Directive.Pointer, newObject);
        m_MinRange = (float)(m_MinRange * 0.5);
        m_MaxRange = (float)(m_MaxRange * 0.5);
    }
    else
    {
        m_MaxRange = g_WanderMaxRange;
        m_MinRange = g_WanderMinRange;
        if (m_Zone != nullptr)
        {
            Vector const zonePosition = pub::Zone::GetPos(*m_Zone);
            Vector toward;
            toward.x = zonePosition.x - shipPosition.x;
            toward.y = zonePosition.y - shipPosition.y;
            toward.z = zonePosition.z - shipPosition.z;
            double const lengthSquared =
                ((double)toward.z * toward.z + (double)toward.y * toward.y) +
                (double)toward.x * toward.x;
            Vector target;
            if (!(lengthSquared > WANDER_ZONE_STEP * WANDER_ZONE_STEP))
            {
                target = zonePosition;
            }
            else
            {
                double const inverse = 1.0 / std::sqrt(lengthSquared);
                double const x = toward.x * inverse;
                toward.y = (float)(toward.y * inverse);
                toward.z = (float)(toward.z * inverse);
                toward.x = (float)(x * WANDER_ZONE_STEP);
                toward.y = (float)((double)toward.y * WANDER_ZONE_STEP);
                double const z = (double)toward.z * WANDER_ZONE_STEP;
                toward.z = (float)z;
                target.x = (float)((double)shipPosition.x + toward.x);
                target.y = (float)((double)toward.y + shipPosition.y);
                target.z = (float)(z + shipPosition.z);
            }

            RefHandle<CObjListDirective> newObject;
            CreateObjListDirective(OBJLIST_GOTO_VEC, &newObject.Pointer);
            CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(newObject.Pointer);
            objListGotoVec->SetDestination(&target, WANDER_ZONE_ARRIVAL_RANGE, -1.0f, 0, false,
                                           false);
            objListGotoVec->Op.GotoCruise = 0;
            objListGotoVec->Op.GotoNoCruise = 1;
            objListGotoVec->Op.FlyThrough = 1;
            objListGotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
            AssignDirective(&m_Directive.Pointer, newObject);
        }
    }

    IssueOnlyDirective(m_Ship, m_Directive);
}

// Retail: 0x06f06260
void CGuideDesc::SetTargets(unsigned int const* originID, unsigned int const* destinationID,
                            int const* rep)
{
    OriginID = *originID;
    DestinationID = *destinationID;
    OriginBase = FindTargetBase(originID, rep);
    DestinationBase = FindTargetBase(destinationID, rep);
}

// Retail: 0x06f06300
CContentBase* CGuideDesc::FindTargetBase(unsigned int const* objectID, int const* rep)
{
    unsigned int baseID = 0;
    unsigned int objectType;
    pub::SpaceObj::GetType(*objectID, objectType);
    if ((objectType & OBJ_JUMP_GATE) != 0)
    {
        unsigned int systemID;
        unsigned int jumpTarget;
        pub::SpaceObj::GetJumpTarget(*objectID, systemID, jumpTarget);
        unsigned int const MAX_BASES = 20;
        unsigned int bases[MAX_BASES];
        unsigned int count = 0;
        pub::GetBases(systemID, bases, MAX_BASES, count);
        std::vector<unsigned int> candidates;
        candidates.reserve(count);
        for (unsigned int index = 0; index < count; ++index)
            candidates.push_back(bases[index]);
        while (!candidates.empty() && baseID == 0)
        {
            int const pick = RandomIndex((int)candidates.size());
            if (IsBaseOfAffiliation(rep, &candidates[(size_t)pick]))
                baseID = candidates[(size_t)pick];
            else
                candidates.erase(candidates.begin() + pick);
        }
    }
    else
    {
        pub::SpaceObj::GetDockingTarget(*objectID, baseID);
    }
    return FindContentBaseInfo(&baseID);
}
