// The GCS conversations declared in Gcs.h and GcsInternal.h. Each constructor adds the lines of
// one event.
//
// Retail: Content.dll.

#include "GcsInternal.h"

#include "NPCs/ContentShipBase.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/ShipFormations.h"
#include "Decomp/Vc6Sort.h"
#include "Core/RandomIndex.h"
#include "Guides/Guides.h"
#include "Guides/GuidesInternal.h"
#include "NPCs/ContentNpcShip.h"
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"

// Retail: 0x06ee2b70
CGcsConversation::~CGcsConversation()
{
}

// Retail: 0x06ee1f40
void CGcsConversation::Start()
{
    if (!m_Lines.empty())
        m_Lines.front()->Play();
}

// Retail: 0x06ee1f60
bool CGcsConversation::OnMessage(pub::Controller::CommCompleteMessage const* done)
{
    for (std::vector<std::unique_ptr<CGcsLine>>::iterator it = m_Lines.begin(); it != m_Lines.end(); ++it)
    {
        if (!(*it)->IsDone(done))
            continue;
        it = m_Lines.erase(it);
        if (it != m_Lines.end() && (*it)->CanPlay())
        {
            (*it)->Play();
            return true;
        }
        m_Finished = true;
        return true;
    }
    return false;
}

// Retail: 0x06ed6da0
bool CGcsConversation::IsFinished() const
{
    return m_Finished;
}

CGcsEventConversation::CGcsEventConversation(CSystemInfo* system)
    : m_System(system)
    , m_Cancelled(system == nullptr)
{
}

// Retail: 0x06ee8870
bool CGcsEventConversation::IsValid() const
{
    return !m_Cancelled;
}

// Lines added before it stay until the conversation is deleted.
bool CGcsEventConversation::AddLine(CGcsLine* line)
{
    if (AddOptionalLine(line))
        return true;
    Cancel();
    return false;
}

bool CGcsEventConversation::AddOptionalLine(CGcsLine* line)
{
    std::unique_ptr<CGcsLine> added(line);
    if (!added->CanPlay())
        return false;
    m_Lines.push_back(std::move(added));
    return true;
}

// Only NPC ships acknowledge.
// Retail: 0x06ee8880
CGcsLaunchConversation::CGcsLaunchConversation(CGcsLaunchEvent const* event)
    : CGcsEventConversation(event->System)
    , m_Speaker(event->Speaker)
    , m_Listener(event->Listener)
    , m_TerminalType(event->DockType)
{
    m_Lines.reserve(2);
    if (!AddLine(new CGcsLineLaunchClearance(m_System, m_Speaker, m_Listener, m_TerminalType)))
        return;
    if (FindContentPlayerStateByShip(m_Listener) != nullptr)
        return;
    AddLine(new CGcsLineAck(m_System, m_Listener, m_Speaker));
}

// The formation leader answers for the group. A group whose leader has left the system through
// a gate has none; then the hailed ship answers.
// Retail: 0x06ee4cd0
CGcsPlayerHailConversation::CGcsPlayerHailConversation(CGcsPlayerObjectEvent const* event)
    : CGcsEventConversation(event->System)
    , m_Player(event->Player)
    , m_Object(event->Object)
{
    m_Lines.reserve(2);

    CContentShipBase* leader = static_cast<CContentShipBase*>(m_Object);
    if (leader->GetFormationID() != NO_FORMATION_ID)
    {
        CContentShipBase* const formationLeader = FindFormationLeader(leader->GetFormationID());
        if (formationLeader != nullptr)
            leader = formationLeader;
    }

    int leaderRep = leader->ReputationHandle->GetReputation();
    int playerRep = m_Player->GetReputation();
    float attitude = 0.0f;
    pub::Reputation::GetAttitude(leaderRep, playerRep, attitude);
    if (attitude < REP_HOSTILE_THRESHOLD)
        return;
    CContentNpcShip* const ship = static_cast<CContentNpcShip*>(leader);
    if (!ship->IsSpacePopShip())
        return;

    CGcsLine* line = nullptr;
    if (leader->IsInCombat())
    {
        line = new CGcsLinePlayerHailCombatBlowOff(m_System, leader->SpaceObjID,
                                                   m_Player->GetShipObject()->SpaceObjID);
    }
    else
    {
        constexpr double HAIL_REPEAT_SECONDS = 15.0;
        bool blowOff = false;
        if (m_Player == ship->GetLastHailPlayer())
        {
            double const now = GetContentGameTime();
            double const lastHail = ship->GetLastHailTime();
            blowOff = GetContentTimeDistance(lastHail, now) < HAIL_REPEAT_SECONDS;
        }
        ship->SetLastHailPlayer(m_Player);
        if (blowOff)
        {
            line = new CGcsLinePlayerHailBlowOff(m_System, leader->SpaceObjID,
                                                 m_Player->GetShipObject()->SpaceObjID);
        }
        else
        {
            if (!AddLine(new CGcsLinePlayerHailIdentify(m_System, leader->SpaceObjID,
                                                        m_Player->GetShipID())))
                return;

            WorldObjectID const playerShip = m_Player->GetShipObject()->SpaceObjID;
            switch (ship->GetGuideType())
            {
            case GUIDE_TYPE_TRADE:
            {
                // Without a trade good the ship says where it is going.
                if (!AddLine(new CGcsLineTradeIDHome(m_System, leader->SpaceObjID, playerShip)))
                    return;
                if (AddOptionalLine(new CGcsLineTradeStatus(m_System, leader->SpaceObjID, playerShip)))
                    return;
                line = new CGcsLineGoingTo(m_System, leader->SpaceObjID, playerShip);
                break;
            }
            case GUIDE_TYPE_PATROL_PATH:
                if (!AddLine(new CGcsLinePatrolIDHome(m_System, leader->SpaceObjID, playerShip)) ||
                    !AddLine(new CGcsLineGoingTo(m_System, leader->SpaceObjID, playerShip)))
                    return;
                line = new CGcsLinePatrolStatus(m_System, leader->SpaceObjID, playerShip);
                break;
            case GUIDE_TYPE_WANDER:
                line = new CGcsLinePatrolIDHome(m_System, leader->SpaceObjID, playerShip);
                break;
            default:
                return;
            }
        }
    }

    AddLine(line);
}

// Retail: 0x06ee2c20
CGcsCombatConversation::CGcsCombatConversation(CGcsCombatEvent const* event)
    : CGcsEventConversation(event->System)
{
    WorldObjectID const objectA = event->ObjectA;
    WorldObjectID const objectB = event->ObjectB;
    switch (event->GetType())
    {
    case GCS_EVENT_DAMAGED:
        AddDamagedLines(objectA, objectB,
                        static_cast<CGcsCombatDamageEvent const*>(event)->Health);
        return;
    case GCS_EVENT_KILLED:
        AddKilledLines(objectA, objectB);
        return;
    case GCS_EVENT_IN_SIGHTS:
        AddInSightsLines(objectA, objectB);
        return;
    case GCS_EVENT_ENGAGE:
        AddEngageLines(objectA, objectB);
        return;
    case GCS_EVENT_COMBAT_OVER:
        AddCombatOverLines(static_cast<CGcsCombatOverEvent const*>(event), objectA);
        return;
    case GCS_EVENT_NO_ENGAGE:
        AddNoEngageLines(static_cast<CGcsCombatNoEngageEvent const*>(event), objectA);
        return;
    case GCS_EVENT_HELP:
        AddHelpLines(objectA, objectB);
        return;
    case GCS_EVENT_DRIFT:
        AddLine(new CGcsLineCombatDrift(m_System, objectA, NO_OBJECT_ID));
        return;
    case GCS_EVENT_FLEE:
        AddFleeLines(static_cast<CGcsCombatFleeEvent const*>(event), objectA);
        return;
    case GCS_EVENT_FRIENDLY_FIRE:
        if (m_System->FindSpaceObj(objectB) == nullptr)
            return;
        AddLine(new CGcsLineCombatFriendlyFire(m_System, objectB, objectA));
        return;
    case GCS_EVENT_LEADER_CHANGED:
        AddLine(new CGcsLineCombatTakingLead(m_System, objectA));
        return;
    default:
        return;
    }
}

void CGcsCombatConversation::AddDamagedLines(WorldObjectID objectA, WorldObjectID objectB,
                                             float health)
{
    unsigned int typeB = 0;
    if (pub::SpaceObj::GetType(objectB, typeB) != 0)
        typeB = 0;
    unsigned int typeA = 0;
    if (pub::SpaceObj::GetType(objectA, typeA) != 0)
        typeA = 0;
    CGcsLine* line = nullptr;
    if ((typeA & OBJ_SHIP_MASK) != 0)
    {
        // Either ship can speak.
        if ((typeB & OBJ_SHIP_MASK) == 0)
            return;
        if (RandomIndex(2) != 0)
            line = new CGcsLineCombatInflictingDamage(m_System, objectA, NO_OBJECT_ID, health);
        else
            line = new CGcsLineCombatTakingDamage(m_System, objectB, NO_OBJECT_ID, health);
    }
    else
    {
        // A station shoots at a ship.
        if ((typeA & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            return;
        if ((typeB & OBJ_SHIP_MASK) == 0)
            return;
        line = new CGcsLineCombatTakingDamage(m_System, objectB, NO_OBJECT_ID, health);
    }
    AddLine(line);
}

// Only the death fuse message names the victim and only the destruction message names the
// killer.
void CGcsCombatConversation::AddKilledLines(WorldObjectID objectA, WorldObjectID objectB)
{
    CContentShipBase const* const shipA = m_System->FindShip(objectA);
    CContentShipBase* const shipB = m_System->FindShip(objectB);
    bool brag = false;
    if (shipB == nullptr)
    {
        if (shipA == nullptr)
        {
            Cancel();
            return;
        }
        brag = true;
    }
    else if (shipA != nullptr)
    {
        int const pick = RandomIndex(2);
        if (pick == 1)
        {
            brag = true;
        }
        else if (pick != 0)
        {
            Cancel();
            return;
        }
    }
    CGcsLine* line = nullptr;
    if (brag)
    {
        line = new CGcsLineCombatBrag(m_System, objectA, NO_OBJECT_ID);
    }
    else if (RandomIndex(2) != 0)
    {
        line = new CGcsLineCombatScream(m_System, objectB, NO_OBJECT_ID);
    }
    else
    {
        // The leader mourns its wingman; a leader that dies screams.
        CContentShipBase const* const leader = shipB->GetFormationLeader();
        if (leader->SpaceObjID == objectB)
            line = new CGcsLineCombatScream(m_System, objectB, NO_OBJECT_ID);
        else
            line = new CGcsLineCombatDeathSympathy(m_System, leader->SpaceObjID);
    }
    AddLine(line);
}

void CGcsCombatConversation::AddInSightsLines(WorldObjectID objectA, WorldObjectID objectB)
{
    CContentNpcShip const* const objA = m_System->FindSpaceObj(objectA);
    CContentNpcShip const* const objB = m_System->FindSpaceObj(objectB);
    CGcsLine* line = nullptr;
    if (objA == nullptr)
        line = new CGcsLineCombatInSights(m_System, objectB, NO_OBJECT_ID);
    else if (objB == nullptr)
        line = new CGcsLineCombatHasInSights(m_System, objectA, NO_OBJECT_ID);
    else if (RandomIndex(2) != 0)
        line = new CGcsLineCombatHasInSights(m_System, objectA, NO_OBJECT_ID);
    else
        line = new CGcsLineCombatInSights(m_System, objectB, NO_OBJECT_ID);
    AddLine(line);
}

// Only leaders with an id divisible by five give orders for the formation.
void CGcsCombatConversation::AddEngageLines(WorldObjectID objectA, WorldObjectID objectB)
{
    CContentNpcShip* const ship = m_System->FindSpaceObj(objectA);
    if (ship == nullptr)
    {
        // A station.
        if (MakeObjectLocationName(objectA).Length == 0)
        {
            Cancel();
            return;
        }
        AddLine(new CGcsLineStationEngage(m_System, objectA, NO_OBJECT_ID));
        return;
    }
    if (!HasFormationWingmen(ship))
        return;
    if (ship->IsFormationWingman())
    {
        if (GivesFormationOrders(ship->GetFormationLeader()))
            return;
        AddLine(new CGcsLineCombatEngaging(m_System, ship->SpaceObjID, objectB));
        return;
    }
    if (!GivesFormationOrders(ship))
    {
        AddLine(new CGcsLineCombatEngaging(m_System, ship->SpaceObjID, objectB));
        return;
    }
    if (!AddEnemySightedLine(ship))
        return;
    if (!AddLine(new CGcsLineCombatOrderEngage(m_System, ship->SpaceObjID, NO_OBJECT_ID)))
        return;
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddCombatOverLines(CGcsCombatOverEvent const* event,
                                                WorldObjectID objectA)
{
    CContentNpcShip* const ship = m_System->FindSpaceObj(objectA);
    if (ship == nullptr)
    {
        // A station.
        if (MakeObjectLocationName(objectA).Length == 0)
        {
            Cancel();
            return;
        }
        AddLine(new CGcsLineStationAllClear(m_System, objectA, NO_OBJECT_ID));
        return;
    }
    if (!HasFormationWingmen(ship))
    {
        AddLine(new CGcsLineCombatAllClear(m_System, ship->SpaceObjID, NO_OBJECT_ID));
        return;
    }
    if (ship->IsFormationWingman())
    {
        // State 3 returns to the formation, any other state only reports that the fight is
        // over.
        if (GivesFormationOrders(ship->GetFormationLeader()))
            return;
        pub::AI::CContentCallback::CSNType const reason = event->Reason;
        if (reason == 3)
            AddLine(new CGcsLineCombatRejoiningForm(m_System, ship->SpaceObjID, NO_OBJECT_ID));
        else
            AddLine(new CGcsLineCombatAllClear(m_System, ship->SpaceObjID, NO_OBJECT_ID));
        return;
    }
    if (!ship->IsSpacePopShip() || !GivesFormationOrders(ship))
    {
        AddLine(new CGcsLineCombatAllClear(m_System, ship->SpaceObjID, NO_OBJECT_ID));
        return;
    }
    if (!AddLine(new CGcsLineCombatOrderDisengage(m_System, ship->SpaceObjID, NO_OBJECT_ID)))
        return;
    GuideType const guideType = ship->GetGuideType();
    if (guideType == GUIDE_TYPE_TRADE)
    {
        if (!AddLine(new CGcsLineCombatResumeTrade(m_System, ship->SpaceObjID, NO_OBJECT_ID)))
            return;
    }
    else if (guideType > GUIDE_TYPE_TRADE && guideType <= GUIDE_TYPE_WANDER)
    {
        if (!AddLine(new CGcsLineCombatResumePatrol(m_System, ship->SpaceObjID, NO_OBJECT_ID)))
            return;
    }
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddNoEngageLines(CGcsCombatNoEngageEvent const* event,
                                              WorldObjectID objectA)
{
    CContentNpcShip* const ship = m_System->FindSpaceObj(objectA);
    if (ship == nullptr)
        return;
    if (!HasFormationWingmen(ship))
        return;
    pub::AI::CContentCallback::CSNType const reason = event->Reason;
    bool orders = false;
    if (ship->IsFormationWingman())
    {
        if (GivesFormationOrders(ship->GetFormationLeader()))
            return;
    }
    else
    {
        orders = GivesFormationOrders(ship);
    }
    if (!orders)
    {
        if (!AddLine(new CGcsLineCombatEnemySighted(m_System, ship->SpaceObjID, NO_OBJECT_ID)))
            return;
        AddLine(new CGcsLineCombatNoEngaging(m_System, ship->SpaceObjID, NO_OBJECT_ID, reason));
        return;
    }
    if (!AddEnemySightedLine(ship))
        return;
    if (!AddLine(new CGcsLineCombatOrderNoEngage(m_System, ship->SpaceObjID, NO_OBJECT_ID, reason)))
        return;
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddHelpLines(WorldObjectID objectA, WorldObjectID objectB)
{
    // A is no wingman.
    CContentNpcShip const* const objA = m_System->FindSpaceObj(objectA);
    if (objA == nullptr || !objA->IsNpcShip())
        return;
    if (objA->IsFormationWingman())
        return;
    CContentNpcShip const* const objB = m_System->FindSpaceObj(objectB);
    if (objB == nullptr || !objB->IsNpcShip())
        return;
    if (RandomIndex(2) != 0)
    {
        AddLine(new CGcsLineCombatOfferHelp(m_System, objectA, objectB));
        return;
    }
    if (!AddLine(new CGcsLineCombatAskForHelp(m_System, objectB, objectA)))
        return;
    AddLine(new CGcsLineCombatComingIn(m_System, objectA, objectB));
}

void CGcsCombatConversation::AddFleeLines(CGcsCombatFleeEvent const* event,
                                          WorldObjectID objectA)
{
    CContentNpcShip* const ship = m_System->FindSpaceObj(objectA);
    pub::AI::CContentCallback::FleeReason const reason = event->Reason;
    if (!HasFormationWingmen(ship))
    {
        AddLine(new CGcsLineCombatAnnounceFlee(m_System, ship->SpaceObjID, NO_OBJECT_ID, reason));
        return;
    }
    if (ship->IsFormationWingman())
    {
        if (GivesFormationOrders(ship->GetFormationLeader()))
            return;
        AddLine(new CGcsLineCombatAnnounceFlee(m_System, ship->SpaceObjID, NO_OBJECT_ID, reason));
        return;
    }
    if (!ship->IsSpacePopShip() || !GivesFormationOrders(ship))
    {
        AddLine(new CGcsLineCombatAnnounceFlee(m_System, ship->SpaceObjID, NO_OBJECT_ID, reason));
        return;
    }
    if (!AddLine(new CGcsLineCombatRetreatTowards(m_System, ship->SpaceObjID, NO_OBJECT_ID, reason)))
        return;
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddFormationAcks(CContentShipBase const* ship)
{
    // The first member is the leader.
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (std::size_t index = 1; index < members.size(); ++index)
    {
        if (FindContentPlayerStateByShip(members[index]->SpaceObjID) != nullptr)
            continue;
        if (!AddLine(new CGcsLineAck(m_System, members[index]->SpaceObjID, ship->SpaceObjID)))
            return;
    }
}

// Either the leader reports the enemy or its first NPC wingman asks to attack.
bool CGcsCombatConversation::AddEnemySightedLine(CContentShipBase const* ship)
{
    if (RandomIndex(2) == 0)
    {
        return AddLine(new CGcsLineCombatEnemySighted(m_System, ship->SpaceObjID, NO_OBJECT_ID));
    }
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    CContentShipBase const* asker = nullptr;
    for (std::size_t index = 1; index < members.size() && asker == nullptr; ++index)
    {
        if (FindContentPlayerStateByShip(members[index]->SpaceObjID) == nullptr)
            asker = members[index];
    }
    CGcsLine* line = nullptr;
    if (asker != nullptr)
        line = new CGcsLineCombatAskEngage(m_System, asker->SpaceObjID, NO_OBJECT_ID);
    else
        line = new CGcsLineCombatEnemySighted(m_System, ship->SpaceObjID, NO_OBJECT_ID);
    return AddLine(line);
}

// Retail: 0x06ee55f0
CGcsScanConversation::CGcsScanConversation(CGcsScanEvent const* event)
    : CGcsEventConversation(event->System)
    , m_Speaker(event->Speaker)
    , m_Listener(event->Listener)
{
    m_Lines.reserve(2);
    CGcsLine* line = nullptr;
    switch (event->GetType())
    {
    case GCS_EVENT_SCAN_ANNOUNCE:
        line = new CGcsLineScanAnnounce(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_NOTHING_FOUND:
        line = new CGcsLineScanNothingFound(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_CONTRABAND:
        line = new CGcsLineScanOrderDrop(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_JETTISONED:
    {
        // A player does not answer.
        if (FindContentPlayerStateByShip(m_Listener) != nullptr)
        {
            line = new CGcsLineScanHappy(m_System, m_Speaker, m_Listener);
            break;
        }
        // The scanned ship is the speaker of this line.
        if (!AddLine(new CGcsLineScanComply(m_System, m_Listener, m_Speaker)))
            return;
        line = new CGcsLineScanHappy(m_System, m_Speaker, m_Listener);
        break;
    }
    case GCS_EVENT_SCAN_RESPONSE:
        // The scanned ship is the speaker of this line. A player does not answer.
        if (FindContentPlayerStateByShip(m_Listener) != nullptr)
            break;
        line = new CGcsLineScanRefuse(m_System, m_Listener, m_Speaker);
        break;
    case GCS_EVENT_SCAN_HOSTILE:
        line = new CGcsLineScanAngry(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_LOOT_TAKEN:
        line = new CGcsLineScanLootDestroyed(m_System, m_Speaker, event->LootTakerID);
        break;
    default:
        break;
    }

    if (line != nullptr)
        AddLine(line);
    else
        Cancel();
}

// Helpers local to this file.
namespace
{
    // The NPC members of a formation in all systems, in the order of their slots.
    void CollectSystemFormationMembers(std::vector<CContentShipBase*>* out,
                                       ShipFormationID formationID)
    {
        if (formationID == NO_FORMATION_ID)
            return;

        std::map<StarSystemID, CSystemInfo> const* systems = GetSystemInfos();
        for (auto const& [systemID, system] : *systems)
        {
            for (CContentNpcShip* member : system.GetSpaceObjs())
            {
                if (member->GetFormationID() == formationID)
                    out->push_back(member);
            }
        }

        Vc6Sort::Sort(out->data(), out->data() + out->size(),
                      [](CContentShipBase* a, CContentShipBase* b)
                      {
                          return (int)a->GetFormationSlot() < (int)b->GetFormationSlot();
                      });
    }
} // namespace

// Players take no part in the reports.
// Retail: 0x06ee7b00
CGcsFidgetConversation::CGcsFidgetConversation(CGcsFidgetEvent const* event)
    : CGcsEventConversation(event->System)
    , m_Ship(event->Ship)
    , m_Kind(event->Kind)
{
    m_Lines.reserve(1);

    // A former wingman can have no guide; it then has nothing to talk about.
    CContentGuide const* const guide = GetShipGuide(m_Ship);
    if (guide == nullptr)
    {
        Cancel();
        return;
    }
    GuideType const guideType = guide->GetType();
    WorldObjectID const shipID = m_Ship->SpaceObjID;
    CGcsLine* line = nullptr;
    if (guideType == GUIDE_TYPE_TRADE)
    {
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
        {
            TradeGoodID const good = static_cast<CTradeGuide*>(GetShipGuide(m_Ship))->GetTradeGood();
            if (good != NO_GOOD_ID && RandomIndex(2) == 0)
                line = new CGcsLineFidgetTradeIHear(m_System, shipID, NO_OBJECT_ID, good);
            else
                line = new CGcsLineFidgetTradeSimple(m_System, shipID, NO_OBJECT_ID);
            break;
        }
        case GCS_FIDGET_FORMATION_STATUS:
        {
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->GetFormationID());
            if (members.size() > 1)
            {
                AddStatusQuery(members);
                return;
            }
            AddLine(new CGcsLineFidgetTradeSimple(m_System, shipID, NO_OBJECT_ID));
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetTradeRumor(m_System, shipID, NO_OBJECT_ID);
            break;
        default:
            return;
        }
    }
    else if (guideType == GUIDE_TYPE_PATROL_PATH)
    {
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
            line = new CGcsLineFidgetPatrolSimple(m_System, shipID, NO_OBJECT_ID);
            break;
        case GCS_FIDGET_FORMATION_STATUS:
        {
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->GetFormationID());
            if (members.size() <= 1)
            {
                AddLine(new CGcsLineFidgetPatrolSimple(m_System, shipID, NO_OBJECT_ID));
                return;
            }
            if (RandomIndex(2) != 0)
            {
                AddStatusQuery(members);
                return;
            }
            WorldObjectID const wingmanID = members[1]->SpaceObjID;
            if (AddLine(new CGcsLineFidgetWaypointQuery(m_System, wingmanID, shipID)))
                AddLine(new CGcsLineFidgetPatrolStatus(m_System, shipID, wingmanID));
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetPatrolRumor(m_System, shipID, NO_OBJECT_ID);
            break;
        default:
            return;
        }
    }
    else if (guideType == GUIDE_TYPE_WANDER)
    {
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
            line = new CGcsLineFidgetPatrolSimple(m_System, shipID, NO_OBJECT_ID);
            break;
        case GCS_FIDGET_FORMATION_STATUS:
        {
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->GetFormationID());
            if (members.size() > 1)
            {
                AddStatusQuery(members);
                return;
            }
            AddLine(new CGcsLineFidgetPatrolSimple(m_System, shipID, NO_OBJECT_ID));
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetPatrolRumor(m_System, shipID, NO_OBJECT_ID);
            break;
        default:
            return;
        }
    }
    else
    {
        return;
    }

    AddLine(line);
}

bool CGcsFidgetConversation::AddStatusQuery(std::vector<CContentShipBase*> const& members)
{
    WorldObjectID const shipID = m_Ship->SpaceObjID;
    if (!AddLine(new CGcsLineFidgetStatusQuery(m_System, shipID, NO_OBJECT_ID)))
        return false;
    for (std::vector<CContentShipBase*>::const_iterator it = members.begin() + 1;
         it != members.end(); ++it)
    {
        if (!AddLine(new CGcsLineFidgetStatusReport(m_System, (*it)->SpaceObjID, shipID)))
            return false;
    }
    return true;
}

// At gates and trade lanes the formation leader speaks to its wingmen instead of the dock.
// Retail: 0x06ee6e60
CGcsDockConversation::CGcsDockConversation(CGcsDockGrantedEvent const* event)
    : CGcsEventConversation(event->System)
    , m_Speaker(event->Speaker)
    , m_Listener(event->Listener)
    , m_DockIndex(event->DockIndex)
    , m_DockType(event->DockType)
    , m_Response(event->Response)
    , m_WaitedInQueue(event->WaitedInQueue)
{
    m_Lines.reserve(2);
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(m_Speaker, targetType);

    if (targetType == OBJ_AIRLOCK_GATE)
        return;

    if (targetType == OBJ_JUMP_GATE || targetType == OBJ_TRADELANE_RING ||
        targetType == OBJ_JUMP_HOLE)
    {
        CContentNpcShip* const ship = m_System->FindSpaceObj(m_Listener);
        if (ship == nullptr)
            return;
        if (!ship->IsSpacePopShip())
            return;
        if (!HasFormationWingmen(ship))
            return;
        if (ship->IsFormationWingman())
            return;

        CGcsLine* line = nullptr;
        if (targetType == OBJ_TRADELANE_RING)
        {
            line = new CGcsLineTradeLaneStart(m_System, m_Listener, NO_OBJECT_ID);
        }
        else
        {
            StarSystemID targetSystem = NO_SYSTEM_ID;
            WorldObjectID targetObject = NO_OBJECT_ID;
            pub::SpaceObj::GetJumpTarget(m_Speaker, targetSystem, targetObject);
            if (m_Response == DOCK_HOST_RESPONSE_PROCEED)
            {
                if (m_WaitedInQueue)
                {
                    if (!AddLine(new CGcsLineJumpGateOpenAfterDelay(m_System, m_Listener, NO_OBJECT_ID)))
                        return;
                }
                line = new CGcsLineJumpGateOpen(m_System, m_Listener, NO_OBJECT_ID, targetSystem);
            }
            else
            {
                line = new CGcsLineJumpGateDelayed(m_System, m_Listener, NO_OBJECT_ID, targetSystem);
            }
        }
        AddLine(line);
        return;
    }

    // Any other target is a dock.
    CContentNpcShip* const ship = m_System->FindSpaceObj(m_Listener);
    if (m_WaitedInQueue)
    {
        AddLine(new CGcsLineDockNowCleared(m_System, m_Speaker, m_Listener, m_DockType));
        return;
    }

    if (ship != nullptr && ship->IsSpacePopShip())
    {
        // SpacePop ships ask aloud; a leader first thanks its escort.
        bool const wingmen = HasFormationWingmen(ship);
        if (wingmen && !ship->IsFormationWingman())
        {
            if (!AddLine(new CGcsLineThisOurStop(m_System, m_Listener, NO_OBJECT_ID)))
                return;
        }
        if (!AddLine(new CGcsLineDockRequest(m_System, m_Listener, m_Speaker, m_DockType)))
            return;
    }

    CGcsLine* answer = nullptr;
    switch (m_Response)
    {
    case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
        answer = new CGcsLineDockHostile(m_System, m_Speaker, m_Listener);
        break;
    case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        answer = new CGcsLineDockDenied(m_System, m_Speaker, m_Listener, m_DockType);
        break;
    case DOCK_HOST_RESPONSE_BUSY:
        answer = new CGcsLineDockStandby(m_System, m_Speaker, m_Listener);
        break;
    case DOCK_HOST_RESPONSE_PROCEED:
        answer = new CGcsLineDockGranted(m_System, m_Speaker, m_Listener, m_DockType, m_DockIndex);
        break;
    default:
        return;
    }
    AddLine(answer);
}

// Retail: 0x06ee2000
CGcsDockHailConversation::CGcsDockHailConversation(CGcsObjectEvent const* event)
    : CGcsEventConversation(event->System)
    , m_Speaker(event->Speaker)
    , m_Listener(event->Listener)
{
    m_Lines.reserve(4);

    // A station without a reputation says nothing.
    int shipRep = 0;
    pub::SpaceObj::GetRep(m_Listener, shipRep);
    CContentSpaceObj const* const station = m_System->FindShipOrSolar(m_Speaker);
    if (station->ReputationHandle == nullptr)
        return;
    int stationRep = station->ReputationHandle->GetReputation();
    float attitude = 0.0f;
    pub::Reputation::GetAttitude(stationRep, shipRep, attitude);

    if (!AddLine(new CGcsLineDockHail(m_System, m_Speaker, m_Listener, attitude)))
        return;

    CContentNpcShip const* const ship = m_System->FindSpaceObj(m_Listener);
    if (!ship->IsSpacePopShip())
        return;

    if (attitude <= REP_HOSTILE_THRESHOLD)
    {
        AddLine(new CGcsLineHaileeAngry(m_System, m_Listener, m_Speaker));
        return;
    }

    if (!AddLine(new CGcsLineHaileeDataSubmit(m_System, m_Listener, m_Speaker)))
        return;
    if (!AddLine(new CGcsLineDockHailReceived(m_System, m_Speaker, m_Listener)))
        return;

    switch (ship->GetGuideType())
    {
    case GUIDE_TYPE_TRADE:
    {
        // Without a trade good the ship says where it is going.
        if (!AddLine(new CGcsLineTradeIDHome(m_System, m_Listener, m_Speaker)))
            return;
        if (AddOptionalLine(new CGcsLineTradeStatus(m_System, m_Listener, m_Speaker)))
            return;
        AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker));
        return;
    }
    case GUIDE_TYPE_PATROL_PATH:
        if (AddLine(new CGcsLinePatrolIDHome(m_System, m_Listener, m_Speaker)) &&
            AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)))
        {
            AddLine(new CGcsLinePatrolStatus(m_System, m_Listener, m_Speaker));
        }
        return;
    case GUIDE_TYPE_WANDER:
        if (AddLine(new CGcsLinePatrolIDHome(m_System, m_Listener, m_Speaker)))
            AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker));
        return;
    default:
        return;
    }
}

// Retail: 0x06ee6e20
bool CGcsDockHailConversation::IsValid() const
{
    return CGcsEventConversation::IsValid() && m_System->FindShip(m_Listener) != nullptr &&
           m_System->FindShipOrSolar(m_Speaker) != nullptr;
}

// Retail: 0x06ee6e20
bool CGcsDockConversation::IsValid() const
{
    return CGcsEventConversation::IsValid() && m_System->FindShip(m_Listener) != nullptr &&
           m_System->FindShipOrSolar(m_Speaker) != nullptr;
}
