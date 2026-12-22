// The patrol_path guide with its route and its cargo scanner declared in GuidesInternal.h.
//
// Retail: Content.dll.

#include "GuidesInternal.h"
#include "NPCs/ContentShipBase.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
#include "SpaceSupport/DockQueues.h"
#include "NPCs/FactionProps.h"
#include "Comms/Gcs.h"
#include "Missions/MissionObjList.h"
#include "Missions/MissionScript.h"
#include "NPCs/ContentNpcShip.h"
#include "Encounters/PatrolPath.h"
#include "SpaceSupport/SpacePaths.h"
#include "SpaceSupport/SpaceSupport.h"
#include "Universe/SystemInfo.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Server/GameObjectEvents.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
    // The range at which NPCs scan cargo. A ship whose scanner reaches no farther does not
    // scan.
    int s_CargoScanRange = 500;
    // The scanner looks for ships within this distance.
    float s_CargoScanSearchRange = 2500.0f;
    // The seconds a player has to jettison the demanded cargo.
    float s_CargoScanAnswerTime = 20.0f;

    const DecompExtended::Key CARGO_SCAN_KEYS[] = {
        DecompExtended::Int("CargoScan", "scan_range", &s_CargoScanRange, 500,
                          DecompExtended::SIDE_SERVER, "m",
                          "Range at which NPCs scan a ship's cargo; an NPC scans only when the "
                          "cargo scan range of its scanner is above it.")
            .AtLeast(0.0),
        DecompExtended::Float("CargoScan", "search_range", &s_CargoScanSearchRange, 2500.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Distance within which a cargo-scanning NPC picks a ship to scan "
                            "(at most 16 ships count).")
            .AtLeast(0.0),
        DecompExtended::Float("CargoScan", "jettison_time", &s_CargoScanAnswerTime, 20.0f,
                            DecompExtended::SIDE_SERVER, "s",
                            "Time a scanned ship has to jettison the demanded cargo before the "
                            "scanning NPC turns hostile (counted in whole seconds).")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_CargoScanKeysRegistration(CARGO_SCAN_KEYS);

    constexpr float PATROL_POINT_RANGE = 500.0f;
    // A directive leads to the path point when no axis differs by more than this, squared.
    constexpr double PATROL_POINT_MATCH_SQUARED = 1.0;
    // Patrols of unlawful factions leave players they like better than this alone.
    constexpr float UNLAWFUL_SCAN_MAX_PLAYER_ATTITUDE = 0.2f;
    constexpr float LOOT_GOTO_RANGE = 50.0f;
    // A hold filled above this takes no more loot.
    constexpr float FULL_HOLD_RATIO = 0.7f;
    constexpr float LOOT_COLLECT_DELAY_SECONDS = 3.1f;

    // Null when the ship is not in the system.
    CContentShipBase* FindSystemShip(CContentShipBase* ship, unsigned int id)
    {
        return static_cast<CContentShipBase*>(ship->GetSystem()->FindShip(id));
    }

    // Adds each id once.
    void AddMemberIDs(std::vector<unsigned int>* ids, std::vector<CContentShipBase*> const& members)
    {
        for (CContentShipBase* member : members)
        {
            unsigned int const memberID = member->SpaceObjID;
            AppendUnique(ids, memberID);
        }
    }
} // namespace

// Retail: 0x06f0bbb0
CGuideRoute* CPatrolRoute::Clone()
{
    return new CPatrolRoute(*this);
}

// Retail: 0x06ee9660
GuideRouteType CPatrolRoute::GetType()
{
    return GUIDE_ROUTE_PATROL;
}

// Retail: 0x06f0bc00
GuideRouteStatus CPatrolRoute::GetStatus()
{
    switch (m_State)
    {
    case PATROL_ROUTE_START:
    case PATROL_ROUTE_GOTO:
        return GUIDE_ROUTE_BUSY;
    case PATROL_ROUTE_DONE:
        return GUIDE_ROUTE_FINISHED;
    default:
        return GUIDE_ROUTE_INACTIVE;
    }
}

// Retail: 0x06f0bfe0
GuideRouteStatus CPatrolRoute::Update(std::list<CObjListDirective*>* out)
{
    if (m_State == PATROL_ROUTE_START)
    {
        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.Pointer);
        objListGotoVec->SetDestination(&m_Path->Points[m_NextPoint], PATROL_POINT_RANGE, -1.0f, 0, false, false);
        objListGotoVec->Op.FlyThrough = 1;
        objListGotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
        out->push_back(directive.Pointer);
        directive->AddRef();
        m_State = PATROL_ROUTE_GOTO;
    }
    else if (m_State == PATROL_ROUTE_GOTO)
    {
        // A new leader that takes over the guide may not have had a directive yet.
        CObjListDirective* const active = *m_Ship->GetActiveDirectiveSlot();
        if (active != nullptr && active->GetType() == OBJLIST_GOTO_VEC)
        {
            Vector const destination = static_cast<CObjListGotoVec*>(active)->Op.Destination;
            Vector const& point = m_Path->Points[m_NextPoint];
            double const dx = (double)destination.x - point.x;
            double const dy = (double)destination.y - point.y;
            double const dz = (double)destination.z - point.z;
            bool const reached = dx * dx <= PATROL_POINT_MATCH_SQUARED &&
                                 dy * dy <= PATROL_POINT_MATCH_SQUARED &&
                                 dz * dz <= PATROL_POINT_MATCH_SQUARED;
            if (reached)
            {
                if (m_NextPoint == m_EndPoint)
                    m_State = PATROL_ROUTE_DONE;
                else
                    AdvancePoint();
            }
        }
        if (m_State != PATROL_ROUTE_DONE)
        {
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
            CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.Pointer);
            objListGotoVec->SetDestination(&m_Path->Points[m_NextPoint], PATROL_POINT_RANGE, -1.0f, 0, false, false);
            objListGotoVec->Op.FlyThrough = 1;
            objListGotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
            out->push_back(directive.Pointer);
            directive->AddRef();
        }
    }
    else if (m_State == PATROL_ROUTE_FLEE)
    {
        m_State = PATROL_ROUTE_GOTO;
        Update(out);
    }
    return GetStatus();
}

// The flee point is the next path point, or a point in its direction when it is far away.
// Retail: 0x06f0bc40
bool CPatrolRoute::RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                          Vector& outPosition, unsigned int& outParam,
                                          float& outFloat)
{
    (void)outParam;
    outFloat = 500.0f;
    if (m_State != PATROL_ROUTE_START && m_State != PATROL_ROUTE_GOTO && m_State != PATROL_ROUTE_FLEE)
        return false;

    m_State = PATROL_ROUTE_FLEE;
    outType = pub::AI::CContentCallback::FLEE_DEST_POINT;
    Vector const point = m_Path->Points[m_NextPoint];
    Vector const shipPosition = GetShipPosition(m_Ship);
    Vector delta;
    delta.x = (float)((double)point.x - shipPosition.x);
    delta.y = (float)((double)point.y - shipPosition.y);
    delta.z = (float)((double)point.z - shipPosition.z);
    double const lengthSquared =
        ((double)delta.y * delta.y + (double)delta.z * delta.z) +
        (double)delta.x * delta.x;
    if (!(lengthSquared > g_GuideLaneEntryRangeSquared))
    {
        outPosition = point;
    }
    else
    {
        double const inverse = 1.0 / std::sqrt(lengthSquared);
        float const nx = (float)(delta.x * inverse);
        float const ny = (float)(delta.y * inverse);
        float const nz = (float)(delta.z * inverse);
        float const sz = (float)((double)nz * FLEE_POINT_DISTANCE);
        float const sy = (float)((double)ny * FLEE_POINT_DISTANCE);
        float const sx = (float)(FLEE_POINT_DISTANCE * nx);
        Vector const from = GetShipPosition(m_Ship);
        outPosition.x = (float)((double)sx + from.x);
        outPosition.y = (float)((double)sy + from.y);
        outPosition.z = (float)((double)sz + from.z);
    }
    return true;
}

// A loop has the same first and last point, so one of them is skipped.
// Retail: 0x06f0bf10
void CPatrolRoute::AdvancePoint()
{
    if (m_NextPoint == m_EndPoint)
        return;
    int const count = (int)m_Path->Points.size();
    if (m_Direction == -1 && m_NextPoint == 0)
    {
        if (m_Path->Loop)
        {
            m_NextPoint = count - 2;
            return;
        }
        m_Direction = 1;
        m_NextPoint = 1;
        return;
    }
    if (m_Direction == 1 && m_NextPoint == count - 1)
    {
        if (m_Path->Loop)
        {
            m_NextPoint = 1;
            return;
        }
        --m_NextPoint;
        m_Direction = -1;
        return;
    }
    m_NextPoint = m_Direction + m_NextPoint;
}

// Also counts across the end of the path.
// Retail: 0x06f0be60
int CPatrolRoute::GetPointsToGo() const
{
    if (m_State != PATROL_ROUTE_GOTO && m_State != PATROL_ROUTE_START)
        return 0;
    int const count = (int)m_Path->Points.size();
    if (m_Direction > 0)
    {
        if (m_NextPoint <= m_EndPoint)
            return m_EndPoint - m_NextPoint;
        return (m_EndPoint - m_NextPoint) + count + 1;
    }
    if (m_NextPoint >= m_EndPoint)
        return m_NextPoint - m_EndPoint;
    return (m_NextPoint - m_EndPoint) + count + 1;
}

CCargoScanRoute::CCargoScanRoute(CContentNpcShip* ship)
{
    m_Ship = ship;
    SetShip(ship);
}

// The scanned ships and the loot are not copied, and the loot timer is off.
// Retail: 0x06f0c2c0
CCargoScanRoute::CCargoScanRoute(CCargoScanRoute const& other)
    : CGuideRoute(other)
    , m_Directives(other.m_Directives)
    , m_State(other.m_State)
    , m_ScanRange(other.m_ScanRange)
    , m_CargoCount(other.m_CargoCount)
    , m_TargetID(other.m_TargetID)
    , m_CommSpeakerID(other.m_CommSpeakerID)
    , m_CargoGoodID(other.m_CargoGoodID)
    , m_Cargo(other.m_Cargo)
    , m_AnswerTimer(other.m_AnswerTimer)
    , m_ScanChance(other.m_ScanChance)
    , m_ScanEnabled(other.m_ScanEnabled)
    , m_ScanAnnounce(other.m_ScanAnnounce)
{
}

// The scanned ship can be scanned by others again.
// Retail: 0x06f0c560
CCargoScanRoute::~CCargoScanRoute()
{
    if (m_TargetID == 0)
        return;

    CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
    if (target != nullptr)
        target->ClearScanTarget();
    m_TargetID = 0;
}

// Retail: 0x06f0c500
CGuideRoute* CCargoScanRoute::Clone()
{
    return new CCargoScanRoute(*this);
}

// Retail: 0x06f5e540
GuideRouteType CCargoScanRoute::GetType()
{
    return GUIDE_ROUTE_CARGO_SCAN;
}

// Retail: 0x06f0abe0
GuideRouteStatus CCargoScanRoute::GetStatus()
{
    if (m_State == SCAN_OFF)
        return GUIDE_ROUTE_INACTIVE;
    if (m_State == SCAN_IDLE)
        return GUIDE_ROUTE_IDLE;
    return GUIDE_ROUTE_BUSY;
}

// Retail: 0x06f0ac00
void CCargoScanRoute::SetScanEnabled(bool enabled)
{
    m_ScanEnabled = enabled;
}

// The ships scanned before are remembered.
// Retail: 0x06f0ac10
void CCargoScanRoute::Reset()
{
    if (m_TargetID != 0)
    {
        CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
        if (target != nullptr)
            target->ClearScanTarget();
        m_TargetID = 0;
    }
    m_LootIDs.clear();
    m_Directives.Clear();
    m_LootTimer = -1.0f;
    if (m_State != SCAN_OFF)
        m_State = SCAN_IDLE;
}

// Null switches the scanner off. A ship scans when its faction looks for goods
// ("scan_for_cargo") and its scanner reaches farther than s_CargoScanRange. The scan chance of
// the pilot's job comes before that of the faction.
// Retail: 0x06f0c3f0
void CCargoScanRoute::SetShip(CContentNpcShip* ship)
{
    if (ship == nullptr)
        Reset();
    m_Ship = ship;
    if (ship == nullptr)
    {
        m_State = SCAN_OFF;
        return;
    }

    unsigned int affiliation = ship->ReputationHandle->GetAffiliation();
    CFactionProps* props = GetFactionProps(&affiliation);
    if (props == nullptr || props->ScanForCargo.empty())
    {
        if (m_State != SCAN_OFF)
            Reset();
        m_State = SCAN_OFF;
        return;
    }

    int radarRange;
    if (pub::SpaceObj::GetScannerRange(m_Ship->SpaceObjID, radarRange, m_ScanRange) != 0 ||
        m_ScanRange <= s_CargoScanRange)
    {
        if (m_State != SCAN_OFF)
            Reset();
        m_State = SCAN_OFF;
        return;
    }
    m_ScanRange = s_CargoScanRange;
    m_ScanAnnounce = props->ScanAnnounce;
    pub::AI::Personality* personality = ship->GetPersonality();
    if (personality->JobParams.ScanChance != pub::AI::Personality::SCAN_CHANCE_DEFAULT)
        m_ScanChance = personality->JobParams.ScanChance;
    else
        m_ScanChance = props->ScanChance;
    if (m_State == SCAN_OFF)
        m_State = SCAN_IDLE;
}

// Retail: 0x06f0ca10
void CCargoScanRoute::AddTractorBeamDirective(unsigned int targetID,
                                              std::list<CObjListDirective*>* list)
{
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_TRACTOR_BEAM, &directive.Pointer);
    CObjListTractorBeam* tractor = static_cast<CObjListTractorBeam*>(directive.Pointer);
    tractor->SetTarget(targetID, false);
    tractor->SetOpPriority(pub::AI::DIR_PRI_NONE);
    list->push_back(directive.Pointer);
    directive->AddRef();
}

// Retail: 0x06f0cad0
void CCargoScanRoute::AddGotoShipDirective(unsigned int targetID,
                                           std::list<CObjListDirective*>* list)
{
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_GOTO_SHIP, &directive.Pointer);
    CObjListGotoShip* objListGotoShip = static_cast<CObjListGotoShip*>(directive.Pointer);
    objListGotoShip->SetTarget(&targetID, LOOT_GOTO_RANGE, -1.0f);
    objListGotoShip->Op.Priority = pub::AI::DIR_PRI_NONE;
    list->push_back(directive.Pointer);
    directive->AddRef();
    pub::AI::SubmitForcedTarget(m_Ship->SpaceObjID, targetID);
}

// Retail: 0x06f0dbd0
GuideRouteStatus CCargoScanRoute::Update(std::list<CObjListDirective*>* out)
{
    for (CObjListDirective* directive : *out)
        directive->Release();
    out->clear();
    if (out != &m_Directives.Items)
        *out = m_Directives.Items;
    for (CObjListDirective* directive : *out)
        directive->AddRef();
    for (CObjListDirective* directive : m_Directives.Items)
        directive->Release();
    m_Directives.Items.clear();
    return GetStatus();
}

// Picks a ship nearby that was not scanned before. A formation is judged by its first member
// and counts as scanned as a whole. The attitude towards the ship must be in range: at most 0.6
// for an NPC and 1.0 for a player, or 0.2 for a player when the patrol's faction is unlawful.
// Retail: 0x06f0c6b0
bool CCargoScanRoute::FindScanTarget()
{
    if (g_MissionScanClamp)
        return false;

    CSystemInfo* system = m_Ship->GetSystem();
    unsigned int const systemID = system->GetSystemID();
    unsigned int count = 0;
    unsigned int const MAX_SCAN_SHIPS = 16;
    unsigned int objects[MAX_SCAN_SHIPS];
    Vector const position = GetShipPosition(m_Ship);
    pub::System::ScanObjects(systemID, objects, MAX_SCAN_SHIPS, position, s_CargoScanSearchRange,
                             OBJ_SHIP_MASK, count);

    for (unsigned int index = 0; index < count; ++index)
    {
        unsigned int const objectID = objects[index];
        if (Contains(m_ScannedIDs, objectID))
            continue;
        if (m_Ship->SpaceObjID == objectID)
            continue;

        std::vector<CContentShipBase*> members;
        CContentShipBase* object = static_cast<CContentShipBase*>(system->FindShip(objectID));
        if (object == nullptr)
            continue;
        CollectFormationMembers(&members, object->GetFormationID());
        if (members.empty())
            members.push_back(object);
        CContentShipBase* first = members[0];
        if (first->IsScanTarget())
            continue;
        if (first->IsInTradeLane())
            continue;
        unsigned int firstID = first->SpaceObjID;
        AddMemberIDs(&m_ScannedIDs, members);

        int reputation;
        if (pub::SpaceObj::GetRep(firstID, reputation) != 0)
            continue;
        int const ownReputation = m_Ship->ReputationHandle->GetReputation();
        float attitude = 0.0f;
        pub::Reputation::GetAttitude(ownReputation, reputation, attitude);
        float const minAttitude = g_PatrolScanMinAttitude;
        float maxAttitude = g_PatrolScanMaxAttitude;
        if (FindContentPlayerStateByShip(&firstID) != nullptr)
        {
            unsigned int affiliation = m_Ship->ReputationHandle->GetAffiliation();
            CFactionProps* props = GetFactionProps(&affiliation);
            maxAttitude = props->Legality == FACTION_LEGALITY_UNLAWFUL ? UNLAWFUL_SCAN_MAX_PLAYER_ATTITUDE
                                                                         : 1.0f;
        }
        if (!(attitude >= minAttitude))
            continue;
        if (!(attitude <= maxAttitude))
            continue;
        double const roll = (double)std::rand() * (1.0 / 32768.0);
        if (!(roll < m_ScanChance))
            continue;

        first->MarkScanTarget();
        m_TargetID = first->SpaceObjID;
        break;
    }
    return m_TargetID != 0;
}

void CCargoScanRoute::QueueScanEvent(GcsEventType type, unsigned int lootTakerID)
{
    CGcsScanEvent event;
    event.System = m_Ship->GetSystem();
    event.Type = type;
    event.Speaker = m_Ship->SpaceObjID;
    event.Listener = m_TargetID;
    event.LootTakerID = lootTakerID;
    m_CommSpeakerID = m_Ship->SpaceObjID;
    g_GcsConversations.QueueConversation(&event);
}

// The messages that move the scan on: the end of the scanner's own line, cargo that a player
// jettisons, and loot that appears, is collected or is destroyed. A ship outside the formation
// that takes the loot becomes hostile. The scan ends when the target is gone or the scanner is
// attacked.
// Retail: 0x06f0cbc0
GuideRouteStatus CCargoScanRoute::HandleEvent(pub::Controller::Message msgID, void const* parms)
{
    using pub::Controller::Message;
    switch (msgID)
    {
    case Message::COMM_COMPLETE:
    {
        pub::Controller::CommCompleteMessage const* const done =
            static_cast<pub::Controller::CommCompleteMessage const*>(parms);
        if (m_State == SCAN_WAIT_STAND_BY)
        {
            if (done->SpeakerID == m_CommSpeakerID && done->ListenerID == m_TargetID)
                m_State = SCAN_CLOSING_IN_AGAIN;
        }
        else if (m_State == SCAN_WAIT_DEMAND)
        {
            if (done->SpeakerID == m_CommSpeakerID && done->ListenerID == m_TargetID)
            {
                pub::AI::GetScanResponse(m_Ship->SpaceObjID, m_TargetID, m_CargoGoodID);
                m_State = SCAN_WAIT_ANSWER;
            }
        }
        break;
    }

    case Message::LOOT_ACQUIRED:
    {
        if (m_State != SCAN_TRACTORING && m_State != SCAN_COLLECTING)
            break;
        LootAcquiredMessage const* const acquired = static_cast<LootAcquiredMessage const*>(parms);
        if (!Contains(m_LootIDs, acquired->LootID))
            break;
        if (acquired->ShipID == m_Ship->SpaceObjID)
        {
            if (m_State != SCAN_TRACTORING)
                break;
            unsigned int const occupied = m_Ship->GetCargoSpaceOccupied();
            unsigned int const hold = m_Ship->GetCargoHoldSize();
            // A ship without a hold counts as full.
            if (hold == 0)
            {
                m_State = SCAN_COLLECTING;
                break;
            }
            // An integer division: only a full hold ends the tractoring.
            unsigned int const ratio = occupied / hold;
            if ((double)ratio > FULL_HOLD_RATIO)
                m_State = SCAN_COLLECTING;
            break;
        }
        if (IsSameShipOrFormation(m_Ship, acquired->ShipID))
            break;
        QueueScanEvent(GCS_EVENT_SCAN_LOOT_TAKEN, acquired->ShipID);
        SetFormationAttitudes(m_Ship->GetSystem(), m_Ship->SpaceObjID, acquired->ShipID, true,
                              true, REP_HOSTILE_MAXIMUM);
        break;
    }

    case Message::HEARTBEAT:
        HandleTimer(static_cast<float const*>(parms));
        break;

    case Message::CARGO_JETTISONED:
    {
        if (m_State == SCAN_IDLE || m_State == SCAN_OFF)
            break;
        CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
        if (target == nullptr || target->IsInTradeLane())
        {
            Reset();
            break;
        }
        if (m_TargetID == 0)
            break;
        pub::Controller::CargoJettisonedMessage const* const jettisoned =
            static_cast<pub::Controller::CargoJettisonedMessage const*>(parms);
        if (jettisoned->ShipID != m_TargetID)
            break;
        if (FindContentPlayerStateByShip(&m_TargetID) == nullptr)
            break;
        if (m_CargoGoodID != jettisoned->GoodID)
            break;
        if (jettisoned->Count != (unsigned int)m_CargoCount)
            break;
        m_State = SCAN_JETTISONED;
        HandleEvent(Message::HEARTBEAT, nullptr);
        break;
    }

    case Message::LOOT_SPAWNED:
    {
        if (m_State != SCAN_TRACTORING && m_State != SCAN_COLLECTING)
            break;
        pub::Controller::LootSpawnedMessage const* const spawned =
            static_cast<pub::Controller::LootSpawnedMessage const*>(parms);
        if (spawned->SourceObjID != m_TargetID)
            break;
        if (spawned->GoodID != m_CargoGoodID)
            break;
        AppendUnique(&m_LootIDs, spawned->LootID);
        if (m_State != SCAN_TRACTORING)
            break;
        // Not an integer division, unlike LOOT_ACQUIRED.
        float const occupied = (float)m_Ship->GetCargoSpaceOccupied();
        double const fill = (double)occupied / (double)m_Ship->GetCargoHoldSize();
        if (fill > FULL_HOLD_RATIO)
        {
            m_State = SCAN_COLLECTING;
            if (m_LootTimer < 0.0f)
                m_LootTimer = LOOT_COLLECT_DELAY_SECONDS;
            break;
        }
        if (m_LootIDs.size() != 1)
            break;
        if (m_LootTimer < 0.0f)
            m_LootTimer = LOOT_COLLECT_DELAY_SECONDS;
        break;
    }

    case Message::OBJECT_DESTROYED:
    {
        if (m_State == SCAN_IDLE || m_State == SCAN_OFF)
            break;
        ObjectDestroyedMessage const* const destroyed =
            static_cast<ObjectDestroyedMessage const*>(parms);
        if (destroyed->ObjID == m_TargetID)
        {
            Reset();
            break;
        }
        if (m_LootIDs.empty())
            break;
        std::vector<unsigned int>::iterator loot =
            std::find(m_LootIDs.begin(), m_LootIDs.end(), destroyed->ObjID);
        if (loot == m_LootIDs.end())
            break;
        m_LootIDs.erase(loot);
        if (!m_LootIDs.empty())
        {
            if (m_State == SCAN_TRACTORING || m_State == SCAN_COLLECTING)
            {
                if (m_LootTimer < 0.0f)
                    m_LootTimer = LOOT_COLLECT_DELAY_SECONDS;
            }
        }
        else
        {
            Reset();
        }
        unsigned int const taker = destroyed->KillerID;
        if (taker == 0)
            break;
        if (IsSameShipOrFormation(m_Ship, taker))
            break;
        DestroyType const reason = destroyed->Kind;
        if (reason >= DESTROY_VANISH && reason <= DESTROY_TRACTORED)
            QueueScanEvent(GCS_EVENT_SCAN_LOOT_TAKEN, taker);
        SetFormationAttitudes(m_Ship->GetSystem(), m_Ship->SpaceObjID, taker, true, true,
                              REP_HOSTILE_MAXIMUM);
        break;
    }

    case Message::SYSTEM_EXIT:
    {
        if (m_State == SCAN_IDLE || m_State == SCAN_OFF)
            break;
        CContentPlayerState* player = FindContentPlayerState(
            static_cast<pub::Controller::SystemExitMessage const*>(parms)->PlayerID);
        if (player == nullptr)
            break;
        if (player->GetShipObject() == nullptr)
            break;
        if (player->GetShipID() != m_TargetID)
            break;
        Reset();
        break;
    }

    case Message::COMBAT_STATE:
    {
        pub::Controller::CombatStateMessage const* const msg =
            static_cast<pub::Controller::CombatStateMessage const*>(parms);
        if (msg->ObjectID != m_Ship->SpaceObjID)
            break;
        if (msg->Type != pub::AI::CContentCallback::CSN_ENGAGE)
            break;
        if (m_State >= SCAN_CLOSING_IN && m_State <= SCAN_WAIT_DEMAND)
            Reset();
        break;
    }

    default:
        break;
    }
    return GetStatus();
}

// Of the wanted goods in the cargo, the one with the highest level; of equal levels the one
// that takes more space.
void CCargoScanRoute::SelectScanCargo(EquipDescVector* cargo)
{
    unsigned int affiliation = m_Ship->ReputationHandle->GetAffiliation();
    CFactionProps* props = GetFactionProps(&affiliation);
    m_Cargo = nullptr;
    FactionScanLevel bestLevel = SCAN_LEVEL_LOW;
    float bestSpace = -1.0f;
    for (FactionScanCargo const& wanted : props->ScanForCargo)
    {
        EquipDesc* found = cargo->TraverseEquipmentType(wanted.Archetype, nullptr);
        if (found == nullptr)
            continue;
        float const space = (float)found->GetCargoSpaceOccupied();
        if (wanted.Level > bestLevel ||
            (wanted.Level == bestLevel && space > bestSpace))
        {
            bestSpace = space;
            bestLevel = wanted.Level;
            m_Cargo = found;
        }
    }
}

// One step of the scan. A state that sets stop to false goes on with the next state at once.
void CCargoScanRoute::HandleTimer(float const* deltaSeconds)
{
    bool stop = true;
    for (;;)
    {
        switch (m_State)
        {
        case SCAN_IDLE:
        {
            if (!m_ScanEnabled)
                break;
            if (m_ScannedIDs.empty())
            {
                std::vector<CContentShipBase*> members;
                CollectFormationMembers(&members, m_Ship->GetFormationID());
                AddMemberIDs(&m_ScannedIDs, members);
            }
            if (!FindScanTarget())
                return;
            m_State = SCAN_CLOSING_IN;
            stop = false;
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_TRAIL, &directive.Pointer);
            CObjListTrail* trail = static_cast<CObjListTrail*>(directive.Pointer);
            trail->SetTarget(&m_TargetID, (float)m_ScanRange);
            trail->SetOpPriority(pub::AI::DIR_PRI_LOW);
            m_Directives.Items.push_back(directive.Pointer);
            directive->AddRef();
            continue;
        }
        case SCAN_CLOSING_IN:
        case SCAN_CLOSING_IN_AGAIN:
        {
            Vector targetPosition;
            Matrix orientation;
            pub::SpaceObj::GetLocation(m_TargetID, targetPosition, orientation);
            Vector const shipPosition = GetShipPosition(m_Ship);
            double const dx = (double)shipPosition.x - targetPosition.x;
            double const dy = (double)shipPosition.y - targetPosition.y;
            double const dz = (double)shipPosition.z - targetPosition.z;
            double const distance = std::sqrt((dx * dx + dz * dz) + dy * dy);
            if (!((double)m_ScanRange > distance))
                return;
            m_State = m_State == SCAN_CLOSING_IN ? SCAN_IN_RANGE : SCAN_SCANNING;
            stop = false;
            continue;
        }
        case SCAN_IN_RANGE:
            if (m_ScanAnnounce)
            {
                QueueScanEvent(GCS_EVENT_SCAN_ANNOUNCE, 0);
                m_State = SCAN_WAIT_STAND_BY;
                return;
            }
            m_State = SCAN_CLOSING_IN_AGAIN;
            stop = false;
            continue;
        case SCAN_SCANNING:
        {
            CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
            if (target == nullptr || target->IsInTradeLane())
            {
                Reset();
                return;
            }
            pub::SpaceObj::EQInfo scan;
            scan.Type = pub::SpaceObj::EQINFO_TYPE_SCAN_CARGO;
            scan.On = true;
            scan.TargetObjID = m_TargetID;
            unsigned int const shipID = m_Ship->SpaceObjID;
            pub::SpaceObj::ActivateEquipment(shipID, &scan);
            SelectScanCargo(&scan.CargoOut);

            if (m_Cargo == nullptr)
            {
                if (m_ScanAnnounce)
                    QueueScanEvent(GCS_EVENT_SCAN_NOTHING_FOUND, 0);
                Reset();
                stop = true;
                break;
            }

            unsigned int const archID = m_Cargo->ArchID;
            pub::TranslateArchToGood(archID, m_CargoGoodID);
            m_CargoCount = m_Cargo->Count;
            if (FindContentPlayerStateByShip(&m_TargetID) == nullptr)
            {
                // An NPC with mission cargo gives a neutral answer.
                pub::AI::ScanResponse response = pub::AI::SCAN_RESP_NEUTRAL;
                if (!m_Cargo->Mission)
                {
                    QueueScanEvent(GCS_EVENT_SCAN_CONTRABAND, 0);
                    response = pub::AI::GetScanResponse(shipID, m_TargetID, m_CargoGoodID);
                }
                stop = false;
                if (response == pub::AI::SCAN_RESP_NONE)
                {
                    unsigned short const equipID = m_Cargo->ID;
                    pub::SpaceObj::JettisonEquipment(m_TargetID, equipID, m_CargoCount);
                    m_State = SCAN_JETTISONED;
                }
                else if (response == pub::AI::SCAN_RESP_FRIENDLY ||
                         response == pub::AI::SCAN_RESP_HOSTILE)
                {
                    QueueScanEvent(GCS_EVENT_SCAN_RESPONSE, 0);
                    m_State = SCAN_HOSTILE;
                }
                else
                {
                    // The scan ends as if nothing was found.
                    Reset();
                    stop = true;
                }
            }
            else if (m_Cargo->Mission)
            {
                m_State = SCAN_HOSTILE;
            }
            else
            {
                m_AnswerTimer = 0.0f;
                QueueScanEvent(GCS_EVENT_SCAN_CONTRABAND, 0);
                m_State = SCAN_WAIT_DEMAND;
                stop = true;
            }
            break;
        }
        case SCAN_WAIT_ANSWER:
        {
            double const sum = (double)m_AnswerTimer + *deltaSeconds;
            m_AnswerTimer = (float)sum;
            int const whole = (int)sum;
            if ((double)whole < (double)s_CargoScanAnswerTime)
                return;
            m_State = SCAN_HOSTILE;
            stop = false;
            continue;
        }
        case SCAN_JETTISONED:
        {
            CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
            if (target == nullptr || target->IsInTradeLane())
            {
                Reset();
                return;
            }
            QueueScanEvent(GCS_EVENT_SCAN_JETTISONED, 0);
            m_State = SCAN_TRACTORING;
            return;
        }
        case SCAN_TRACTORING:
        case SCAN_COLLECTING:
        {
            if (!(m_LootTimer > 0.0f))
                break;
            double const left = (double)m_LootTimer - *deltaSeconds;
            m_LootTimer = (float)left;
            if (!(left <= 0.0))
                break;
            m_LootTimer = -1.0f;
            if (m_LootIDs.empty())
                break;
            if (m_State == SCAN_TRACTORING)
                AddTractorBeamDirective(m_LootIDs[0], &m_Directives.Items);
            else
                AddGotoShipDirective(m_LootIDs[0], &m_Directives.Items);
            break;
        }
        case SCAN_HOSTILE:
        {
            CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
            if (target == nullptr || target->IsInTradeLane())
            {
                Reset();
                return;
            }
            QueueScanEvent(GCS_EVENT_SCAN_HOSTILE, 0);
            SetFormationAttitudes(m_Ship->GetSystem(), m_Ship->SpaceObjID, m_TargetID, true, true,
                                  REP_HOSTILE_MAXIMUM);
            Reset();
            return;
        }
        default:
            break;
        }
        if (stop)
            return;
    }
}

// Retail: 0x06f0aa40
CPatrolGuide::CPatrolGuide(CGuideDesc const* desc)
    : CTargetGuide(desc)
{
    CPatrolRoute* newRoute = new CPatrolRoute();
    newRoute->m_Ship = desc->Ship;
    newRoute->m_Path = desc->Plan.Path;
    newRoute->m_Direction = desc->Plan.PathDirection;
    newRoute->m_NextPoint = desc->Plan.PathTargetPoint;
    newRoute->m_EndPoint = desc->Plan.PathPoint;
    newRoute->m_State = PATROL_ROUTE_START;
    m_Route = newRoute;
    m_Scanner = new CCargoScanRoute(desc->Ship);
    RegisterGuidedShip(m_Ship);
}

// The copy is not registered for the messages of the ship.
CPatrolGuide::CPatrolGuide(CPatrolGuide const& other)
    : CTargetGuide(other)
    , m_Undocked(other.m_Undocked)
    , m_ScanState(other.m_ScanState)
    , m_State(other.m_State)
{
    m_Route = other.m_Route != nullptr ? static_cast<CPatrolRoute*>(other.m_Route->Clone()) : nullptr;
    m_Scanner = other.m_Scanner != nullptr ? static_cast<CCargoScanRoute*>(other.m_Scanner->Clone())
                                       : nullptr;
}

// Retail: 0x06f0acf0
CPatrolGuide::~CPatrolGuide()
{
    if (m_Ship != nullptr)
        UnregisterGuidedShip(m_Ship);
    delete m_Route;
    delete m_Scanner;
}

// Retail: 0x06f0adb0
CContentGuide* CPatrolGuide::Clone()
{
    return new CPatrolGuide(*this);
}

// Flies along the path, docks, waits and flies back. Without a dock the ship turns back at
// once. While the scanner is busy its directives come first.
// Retail: 0x06f0af40
void CPatrolGuide::Start()
{
    for (;;)
    {
        switch (m_State)
        {
        case PATROL_GUIDE_BEGIN:
            m_State = PATROL_GUIDE_ROUTE;
            continue;
        case PATROL_GUIDE_ROUTE:
        {
            MissionDirectiveList next;
            if (m_Route->Update(&next.Items) == GUIDE_ROUTE_FINISHED)
            {
                m_State = PATROL_GUIDE_DOCK;
                continue;
            }
            m_Ship->SetDirectives(&next.Items, SCRIPT_PRIORITY_ALWAYS_EXECUTE);
            return;
        }
        case PATROL_GUIDE_DOCK:
            m_Undocked = false;
            m_Scanner->SetScanEnabled(false);
            IssueDockDirective();
            m_State = PATROL_GUIDE_DOCKED;
            return;
        case PATROL_GUIDE_DOCKED:
        {
            unsigned int const shipID = m_Ship->SpaceObjID;
            unsigned int dockTarget;
            int dockIndex;
            if (GetShipDockingTarget(&shipID, &dockTarget, &dockIndex, nullptr))
            {
                IssueDelayDirective();
                m_State = PATROL_GUIDE_LAUNCH;
                return;
            }
            SwapTargets();
            m_State = PATROL_GUIDE_ROUTE;
            continue;
        }
        case PATROL_GUIDE_LAUNCH:
        {
            IssueLaunchDirective();
            SwapTargets();
            std::vector<int> points;
            m_Route->m_Path->GetObjectPointIndices(&m_DestinationID, &points);
            int const count = (int)points.size();
            // A destination far from the path has no point.
            if (count != 0)
                m_Route->m_EndPoint = points[RandomIndex(count)];
            m_Route->m_State = PATROL_ROUTE_START;
            if (!m_Route->m_Path->Loop)
                m_Route->m_Direction = -m_Route->m_Direction;
            m_State = PATROL_GUIDE_ROUTE;
            m_Undocked = true;
            m_Scanner->SetScanEnabled(m_ScanState);
            return;
        }
        case PATROL_GUIDE_SCAN:
        {
            MissionDirectiveList next;
            if (m_Scanner->Update(&next.Items) == GUIDE_ROUTE_BUSY)
            {
                if (!next.Items.empty())
                    m_Ship->SetDirectives(&next.Items, SCRIPT_PRIORITY_ALWAYS_EXECUTE);
                return;
            }
            m_State = PATROL_GUIDE_ROUTE;
            continue;
        }
        default:
            continue;
        }
    }
}

// Retail: 0x06f0aa10
void CPatrolGuide::Reset()
{
    m_State = PATROL_GUIDE_BEGIN;
}

// Retail: 0x06f0af30
void CPatrolGuide::OnDirectivesDone()
{
    Start();
}

// Only a change of the scanner restarts the patrol. A restart on every message would give the
// dock directive again while docking is being cancelled, without end.
// Retail: 0x06f0aee0
void CPatrolGuide::HandleEvent(pub::Controller::Message msgID, void const* parms)
{
    GuideRouteStatus const statusBefore = m_Scanner->GetStatus();
    GuideRouteStatus const scanStatus = m_Scanner->HandleEvent(msgID, parms);
    if (scanStatus == GUIDE_ROUTE_BUSY)
    {
        m_State = PATROL_GUIDE_SCAN;
        Start();
        return;
    }
    if (statusBefore != scanStatus)
    {
        m_State = PATROL_GUIDE_ROUTE;
        Start();
    }
}

// Retail: 0x06f0ad60
void CPatrolGuide::SetShip(CContentNpcShip* ship)
{
    if (m_Ship != nullptr)
        UnregisterGuidedShip(m_Ship);
    m_Ship = ship;
    m_Route->SetShip(ship);
    m_Scanner->SetShip(ship);
    if (m_Ship != nullptr)
        RegisterGuidedShip(m_Ship);
}

// While the ship is docked the scanner stays off until the launch.
// Retail: 0x06f0aeb0
void CPatrolGuide::OnScanStateChange(bool scanning)
{
    m_ScanState = scanning;
    m_Scanner->SetScanEnabled(scanning && m_Undocked);
}

// Follows the route, or docks at the destination when the route has ended.
// Retail: 0x06f0b1e0
bool CPatrolGuide::RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                          Vector& outPosition, unsigned int& outParam,
                                          float& outFloat)
{
    Vector const shipPosition = GetShipPosition(m_Ship);
    (void)shipPosition;
    Vector targetPosition;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_DestinationID, targetPosition, orientation);
    if (!m_Route->RequestFleeDestination(outType, outPosition, outParam, outFloat))
    {
        outType = pub::AI::CContentCallback::FLEE_DEST_DOCK;
        outParam = m_DestinationID;
    }
    return true;
}

// Retail: 0x06f0b2d0
int CPatrolGuide::GetPathPointsToGo()
{
    return m_Route->GetPointsToGo();
}
