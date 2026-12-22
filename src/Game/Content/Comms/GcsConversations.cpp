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
    while (!m_Lines.empty())
    {
        if (m_Lines.front() != nullptr)
            delete m_Lines.front();
        m_Lines.erase(m_Lines.begin());
    }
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
    for (std::vector<CGcsLine*>::iterator it = m_Lines.begin(); it != m_Lines.end(); ++it)
    {
        if (!(*it)->IsDone(done))
            continue;
        if (*it != nullptr)
            delete *it;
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
bool CGcsConversation::IsFinished()
{
    return m_Finished;
}

bool CGcsConversation::AddLine(CGcsLine* line)
{
    if (line->CanPlay())
    {
        m_Lines.insert(m_Lines.end(), 1, line);
        return true;
    }
    delete line;
    return false;
}

// Only NPC ships acknowledge.
// Retail: 0x06ee8880
CGcsLaunchConversation::CGcsLaunchConversation(CGcsLaunchEvent const* event)
    : m_System(event->System)
    , m_Speaker(event->Speaker)
    , m_Listener(event->Listener)
    , m_TerminalType(event->DockType)
{
    m_Lines.reserve(2);
    if (!AddLine(new CGcsLineLaunchClearance(m_System, m_Speaker, m_Listener, m_TerminalType)))
    {
        m_System = nullptr;
        return;
    }
    if (FindContentPlayerStateByShip(&m_Listener) != nullptr)
        return;
    if (!AddLine(new CGcsLineAck(m_System, m_Listener, m_Speaker)))
        m_System = nullptr;
}

// Retail: 0x06ee8870
bool CGcsLaunchConversation::IsValid()
{
    return m_System != nullptr;
}

// The formation leader answers for the group. A group whose leader has left the system through
// a gate has none; then the hailed ship answers.
// Retail: 0x06ee4cd0
CGcsPlayerHailConversation::CGcsPlayerHailConversation(CGcsPlayerObjectEvent const* event)
    : m_System(event->System)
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
    if (!(attitude >= REP_HOSTILE_THRESHOLD))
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
            blowOff = GetContentTimeDistance(&lastHail, &now) < HAIL_REPEAT_SECONDS;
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
            {
                m_System = nullptr;
                return;
            }

            unsigned int const playerShip = m_Player->GetShipObject()->SpaceObjID;
            switch (ship->GetGuideType())
            {
            case GUIDE_TYPE_TRADE:
            {
                // Without a trade good the ship says where it is going.
                if (!AddLine(new CGcsLineTradeIDHome(m_System, leader->SpaceObjID, playerShip)))
                {
                    m_System = nullptr;
                    return;
                }
                CGcsLine* const status =
                    new CGcsLineTradeStatus(m_System, leader->SpaceObjID, playerShip);
                if (status->CanPlay())
                {
                    m_Lines.insert(m_Lines.end(), 1, status);
                    return;
                }
                delete status;
                line = new CGcsLineGoingTo(m_System, leader->SpaceObjID, playerShip);
                break;
            }
            case GUIDE_TYPE_PATROL_PATH:
                if (!AddLine(new CGcsLinePatrolIDHome(m_System, leader->SpaceObjID, playerShip)) ||
                    !AddLine(new CGcsLineGoingTo(m_System, leader->SpaceObjID, playerShip)))
                {
                    m_System = nullptr;
                    return;
                }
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

    if (!AddLine(line))
        m_System = nullptr;
}

// Retail: 0x06ee8870
bool CGcsPlayerHailConversation::IsValid()
{
    return m_System != nullptr;
}

// Helpers local to this file.
namespace
{
    bool HasFormationMembers(CContentShipBase* ship)
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, ship->GetFormationID());
        return members.size() > 1;
    }

    bool IsFormationWingman(CContentShipBase* ship)
    {
        return ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID;
    }
} // namespace

// Retail: 0x06ee2c20
CGcsCombatConversation::CGcsCombatConversation(CGcsCombatEvent const* event)
    : m_System(event->System)
{
    unsigned int const objectA = event->ObjectA;
    unsigned int const objectB = event->ObjectB;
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
        AddLineOrClear(new CGcsLineCombatDrift(m_System, objectA, 0));
        return;
    case GCS_EVENT_FLEE:
        AddFleeLines(static_cast<CGcsCombatFleeEvent const*>(event), objectA);
        return;
    case GCS_EVENT_FRIENDLY_FIRE:
        if (m_System->FindSpaceObj(objectB) == nullptr)
            return;
        AddLineOrClear(new CGcsLineCombatFriendlyFire(m_System, objectB, objectA));
        return;
    case GCS_EVENT_LEADER_CHANGED:
        AddLineOrClear(new CGcsLineCombatTakingLead(m_System, objectA));
        return;
    default:
        return;
    }
}

void CGcsCombatConversation::AddDamagedLines(unsigned int objectA, unsigned int objectB,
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
            line = new CGcsLineCombatInflictingDamage(m_System, objectA, 0, health);
        else
            line = new CGcsLineCombatTakingDamage(m_System, objectB, 0, health);
    }
    else
    {
        // A station shoots at a ship.
        if ((typeA & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            return;
        if ((typeB & OBJ_SHIP_MASK) == 0)
            return;
        line = new CGcsLineCombatTakingDamage(m_System, objectB, 0, health);
    }
    AddLineOrClear(line);
}

// Only the death fuse message names the victim and only the destruction message names the
// killer.
void CGcsCombatConversation::AddKilledLines(unsigned int objectA, unsigned int objectB)
{
    CContentSpaceObj* const shipA = m_System->FindShip(objectA);
    CContentSpaceObj* const shipB = m_System->FindShip(objectB);
    bool brag = false;
    if (shipB == nullptr)
    {
        if (shipA == nullptr)
        {
            m_System = nullptr;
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
            m_System = nullptr;
            return;
        }
    }
    CGcsLine* line = nullptr;
    if (brag)
    {
        line = new CGcsLineCombatBrag(m_System, objectA, 0);
    }
    else if (RandomIndex(2) != 0)
    {
        line = new CGcsLineCombatScream(m_System, objectB, 0);
    }
    else
    {
        // The leader mourns its wingman; a leader that dies screams.
        CContentShipBase* const leader =
            static_cast<CContentShipBase*>(shipB)->GetFormationLeader();
        if (leader->SpaceObjID == objectB)
            line = new CGcsLineCombatScream(m_System, objectB, 0);
        else
            line = new CGcsLineCombatDeathSympathy(m_System, leader->SpaceObjID);
    }
    AddLineOrClear(line);
}

void CGcsCombatConversation::AddInSightsLines(unsigned int objectA, unsigned int objectB)
{
    CContentSpaceObj* const objA = m_System->FindSpaceObj(objectA);
    CContentSpaceObj* const objB = m_System->FindSpaceObj(objectB);
    CGcsLine* line = nullptr;
    if (objA == nullptr)
        line = new CGcsLineCombatInSights(m_System, objectB, 0);
    else if (objB == nullptr)
        line = new CGcsLineCombatHasInSights(m_System, objectA, 0);
    else if (RandomIndex(2) != 0)
        line = new CGcsLineCombatHasInSights(m_System, objectA, 0);
    else
        line = new CGcsLineCombatInSights(m_System, objectB, 0);
    AddLineOrClear(line);
}

// Only leaders with an id divisible by five give orders for the formation.
void CGcsCombatConversation::AddEngageLines(unsigned int objectA, unsigned int objectB)
{
    CContentSpaceObj* const object = m_System->FindSpaceObj(objectA);
    if (object == nullptr)
    {
        // A station.
        if (MakeObjectLocationName(objectA).Length == 0)
        {
            m_System = nullptr;
            return;
        }
        AddLineOrClear(new CGcsLineStationEngage(m_System, objectA, 0));
        return;
    }
    CContentShipBase* const ship = static_cast<CContentShipBase*>(object);
    if (!HasFormationMembers(ship))
        return;
    if (IsFormationWingman(ship))
    {
        if (ship->GetFormationLeader()->SpaceObjID % GCS_ORDERING_LEADER_ID_DIVISOR == 0)
            return;
        AddLineOrClear(new CGcsLineCombatEngaging(m_System, ship->SpaceObjID, objectB));
        return;
    }
    if (ship->SpaceObjID % GCS_ORDERING_LEADER_ID_DIVISOR != 0)
    {
        AddLineOrClear(new CGcsLineCombatEngaging(m_System, ship->SpaceObjID, objectB));
        return;
    }
    if (!AddEnemySightedLine(ship))
        return;
    if (!AddLineOrClear(new CGcsLineCombatOrderEngage(m_System, ship->SpaceObjID, 0)))
        return;
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddCombatOverLines(CGcsCombatOverEvent const* event,
                                                unsigned int objectA)
{
    CContentSpaceObj* const object = m_System->FindSpaceObj(objectA);
    if (object == nullptr)
    {
        // A station.
        if (MakeObjectLocationName(objectA).Length == 0)
        {
            m_System = nullptr;
            return;
        }
        AddLineOrClear(new CGcsLineStationAllClear(m_System, objectA, 0));
        return;
    }
    CContentShipBase* const ship = static_cast<CContentShipBase*>(object);
    if (!HasFormationMembers(ship))
    {
        AddLineOrClear(new CGcsLineCombatAllClear(m_System, ship->SpaceObjID, 0));
        return;
    }
    if (IsFormationWingman(ship))
    {
        // State 3 returns to the formation, any other state only reports that the fight is
        // over.
        if (ship->GetFormationLeader()->SpaceObjID % GCS_ORDERING_LEADER_ID_DIVISOR == 0)
            return;
        pub::AI::CContentCallback::CSNType const reason = event->Reason;
        if (reason == 3)
            AddLineOrClear(new CGcsLineCombatRejoiningForm(m_System, ship->SpaceObjID, 0));
        else
            AddLineOrClear(new CGcsLineCombatAllClear(m_System, ship->SpaceObjID, 0));
        return;
    }
    if (!static_cast<CContentNpcShip*>(object)->IsSpacePopShip() ||
        ship->SpaceObjID % GCS_ORDERING_LEADER_ID_DIVISOR != 0)
    {
        AddLineOrClear(new CGcsLineCombatAllClear(m_System, ship->SpaceObjID, 0));
        return;
    }
    if (!AddLineOrClear(new CGcsLineCombatOrderDisengage(m_System, ship->SpaceObjID, 0)))
        return;
    GuideType const guideType = static_cast<CContentNpcShip*>(object)->GetGuideType();
    if (guideType == GUIDE_TYPE_TRADE)
    {
        if (!AddLineOrClear(new CGcsLineCombatResumeTrade(m_System, ship->SpaceObjID, 0)))
            return;
    }
    else if (guideType > GUIDE_TYPE_TRADE && guideType <= GUIDE_TYPE_WANDER)
    {
        if (!AddLineOrClear(new CGcsLineCombatResumePatrol(m_System, ship->SpaceObjID, 0)))
            return;
    }
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddNoEngageLines(CGcsCombatNoEngageEvent const* event,
                                              unsigned int objectA)
{
    CContentSpaceObj* const object = m_System->FindSpaceObj(objectA);
    if (object == nullptr)
        return;
    CContentShipBase* const ship = static_cast<CContentShipBase*>(object);
    if (!HasFormationMembers(ship))
        return;
    pub::AI::CContentCallback::CSNType const reason = event->Reason;
    bool orders = false;
    if (IsFormationWingman(ship))
    {
        if (ship->GetFormationLeader()->SpaceObjID % GCS_ORDERING_LEADER_ID_DIVISOR == 0)
            return;
    }
    else
    {
        orders = ship->SpaceObjID % GCS_ORDERING_LEADER_ID_DIVISOR == 0;
    }
    if (!orders)
    {
        if (!AddLineOrClear(new CGcsLineCombatEnemySighted(m_System, ship->SpaceObjID, 0)))
            return;
        AddLineOrClear(new CGcsLineCombatNoEngaging(m_System, ship->SpaceObjID, 0, reason));
        return;
    }
    if (!AddEnemySightedLine(ship))
        return;
    if (!AddLineOrClear(
            new CGcsLineCombatOrderNoEngage(m_System, ship->SpaceObjID, 0, reason)))
    {
        return;
    }
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddHelpLines(unsigned int objectA, unsigned int objectB)
{
    // A is no wingman.
    CContentSpaceObj* const objA = m_System->FindSpaceObj(objectA);
    if (objA == nullptr || !static_cast<CContentShipBase*>(objA)->IsNpcShip())
        return;
    if (IsFormationWingman(static_cast<CContentShipBase*>(objA)))
        return;
    CContentSpaceObj* const objB = m_System->FindSpaceObj(objectB);
    if (objB == nullptr || !static_cast<CContentShipBase*>(objB)->IsNpcShip())
        return;
    if (RandomIndex(2) != 0)
    {
        AddLineOrClear(new CGcsLineCombatOfferHelp(m_System, objectA, objectB));
        return;
    }
    if (!AddLineOrClear(new CGcsLineCombatAskForHelp(m_System, objectB, objectA)))
        return;
    AddLineOrClear(new CGcsLineCombatComingIn(m_System, objectA, objectB));
}

void CGcsCombatConversation::AddFleeLines(CGcsCombatFleeEvent const* event,
                                          unsigned int objectA)
{
    CContentShipBase* const ship =
        static_cast<CContentShipBase*>(m_System->FindSpaceObj(objectA));
    pub::AI::CContentCallback::FleeReason const reason = event->Reason;
    if (!HasFormationMembers(ship))
    {
        AddLineOrClear(new CGcsLineCombatAnnounceFlee(m_System, ship->SpaceObjID, 0, reason));
        return;
    }
    if (IsFormationWingman(ship))
    {
        if (IsSpaceObjIDMultipleOf5(ship->GetFormationLeader()))
            return;
        AddLineOrClear(new CGcsLineCombatAnnounceFlee(m_System, ship->SpaceObjID, 0, reason));
        return;
    }
    if (!static_cast<CContentNpcShip*>(ship)->IsSpacePopShip() ||
        ship->SpaceObjID % GCS_ORDERING_LEADER_ID_DIVISOR != 0)
    {
        AddLineOrClear(new CGcsLineCombatAnnounceFlee(m_System, ship->SpaceObjID, 0, reason));
        return;
    }
    if (!AddLineOrClear(
            new CGcsLineCombatRetreatTowards(m_System, ship->SpaceObjID, 0, reason)))
    {
        return;
    }
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

// Retail: 0x06ee8870
bool CGcsCombatConversation::IsValid()
{
    return m_System != nullptr;
}

// Lines added before it stay until the conversation is deleted.
bool CGcsCombatConversation::AddLineOrClear(CGcsLine* line)
{
    if (line->CanPlay())
    {
        m_Lines.insert(m_Lines.end(), 1, line);
        return true;
    }
    delete line;
    m_System = nullptr;
    return false;
}

void CGcsCombatConversation::AddFormationAcks(CContentShipBase* ship)
{
    // The first member is the leader.
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (std::size_t index = 1; index < members.size(); ++index)
    {
        unsigned int memberID = members[index]->SpaceObjID;
        if (FindContentPlayerStateByShip(&memberID) != nullptr)
            continue;
        if (!AddLineOrClear(new CGcsLineAck(m_System, members[index]->SpaceObjID,
                                            ship->SpaceObjID)))
        {
            return;
        }
    }
}

// Either the leader reports the enemy or its first NPC wingman asks to attack.
bool CGcsCombatConversation::AddEnemySightedLine(CContentShipBase* ship)
{
    if (RandomIndex(2) == 0)
    {
        return AddLineOrClear(new CGcsLineCombatEnemySighted(m_System, ship->SpaceObjID, 0));
    }
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    CContentShipBase* asker = nullptr;
    for (std::size_t index = 1; index < members.size() && asker == nullptr; ++index)
    {
        unsigned int memberID = members[index]->SpaceObjID;
        if (FindContentPlayerStateByShip(&memberID) == nullptr)
            asker = members[index];
    }
    CGcsLine* line = nullptr;
    if (asker != nullptr)
        line = new CGcsLineCombatAskEngage(m_System, asker->SpaceObjID, 0);
    else
        line = new CGcsLineCombatEnemySighted(m_System, ship->SpaceObjID, 0);
    return AddLineOrClear(line);
}

// Retail: 0x06ee55f0
CGcsScanConversation::CGcsScanConversation(CGcsScanEvent const* event)
    : m_System(event->System)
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
        if (FindContentPlayerStateByShip(&m_Listener) != nullptr)
        {
            line = new CGcsLineScanHappy(m_System, m_Speaker, m_Listener);
            break;
        }
        // The scanned ship is the speaker of this line.
        line = new CGcsLineScanComply(m_System, m_Listener, m_Speaker);
        if (!line->CanPlay())
            break;
        m_Lines.insert(m_Lines.end(), 1, line);
        line = new CGcsLineScanHappy(m_System, m_Speaker, m_Listener);
        break;
    }
    case GCS_EVENT_SCAN_RESPONSE:
        // The scanned ship is the speaker of this line. A player does not answer.
        if (FindContentPlayerStateByShip(&m_Listener) != nullptr)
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

    // Without a line the conversation is not valid.
    if (line != nullptr && line->CanPlay())
    {
        m_Lines.insert(m_Lines.end(), 1, line);
        return;
    }
    delete line;
    m_System = nullptr;
}

// Retail: 0x06ee8870
bool CGcsScanConversation::IsValid()
{
    return m_System != nullptr;
}

// Helpers local to this file.
namespace
{
    // The NPC members of a formation in all systems, in the order of their slots.
    void CollectSystemFormationMembers(std::vector<CContentShipBase*>* out,
                                       unsigned int formationID)
    {
        if (formationID == NO_FORMATION_ID)
            return;

        std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
        for (auto const& [systemID, system] : *systems)
        {
            std::list<CContentSpaceObj*> const& objects = system.GetSpaceObjs();
            for (CContentSpaceObj* object : objects)
            {
                CContentShipBase* const member = static_cast<CContentShipBase*>(object);
                if (member->GetFormationID() == formationID)
                    out->insert(out->end(), 1, member);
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
    : m_System(event->System)
    , m_Ship(event->Ship)
    , m_Kind(event->Kind)
{
    m_Lines.reserve(1);

    // A former wingman can have no guide; it then has nothing to talk about.
    CContentGuide* const guide = GetShipGuide(m_Ship);
    if (guide == nullptr)
    {
        m_System = nullptr;
        return;
    }
    GuideType const guideType = guide->GetType();
    unsigned int const shipID = m_Ship->SpaceObjID;
    CGcsLine* line = nullptr;
    if (guideType == GUIDE_TYPE_TRADE)
    {
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
        {
            unsigned int const good = static_cast<CTradeGuide*>(GetShipGuide(m_Ship))->GetTradeGood();
            if (good != 0 && RandomIndex(2) == 0)
                line = new CGcsLineFidgetTradeIHear(m_System, shipID, 0, good);
            else
                line = new CGcsLineFidgetTradeSimple(m_System, shipID, 0);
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
            if (!AddLine(new CGcsLineFidgetTradeSimple(m_System, shipID, 0)))
                m_System = nullptr;
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetTradeRumor(m_System, shipID, 0);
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
            line = new CGcsLineFidgetPatrolSimple(m_System, shipID, 0);
            break;
        case GCS_FIDGET_FORMATION_STATUS:
        {
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->GetFormationID());
            if (members.size() <= 1)
            {
                if (!AddLine(new CGcsLineFidgetPatrolSimple(m_System, shipID, 0)))
                    m_System = nullptr;
                return;
            }
            if (RandomIndex(2) != 0)
            {
                AddStatusQuery(members);
                return;
            }
            unsigned int const wingmanID = members[1]->SpaceObjID;
            if (!AddLine(new CGcsLineFidgetWaypointQuery(m_System, wingmanID, shipID)) ||
                !AddLine(new CGcsLineFidgetPatrolStatus(m_System, shipID, wingmanID)))
            {
                m_System = nullptr;
            }
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetPatrolRumor(m_System, shipID, 0);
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
            line = new CGcsLineFidgetPatrolSimple(m_System, shipID, 0);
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
            if (!AddLine(new CGcsLineFidgetPatrolSimple(m_System, shipID, 0)))
                m_System = nullptr;
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetPatrolRumor(m_System, shipID, 0);
            break;
        default:
            return;
        }
    }
    else
    {
        return;
    }

    if (!AddLine(line))
        m_System = nullptr;
}

// Retail: 0x06ee8870
bool CGcsFidgetConversation::IsValid()
{
    return m_System != nullptr;
}

bool CGcsFidgetConversation::AddStatusQuery(std::vector<CContentShipBase*> const& members)
{
    unsigned int const shipID = m_Ship->SpaceObjID;
    if (!AddLine(new CGcsLineFidgetStatusQuery(m_System, shipID, 0)))
    {
        m_System = nullptr;
        return false;
    }
    for (std::vector<CContentShipBase*>::const_iterator it = members.begin() + 1;
         it != members.end(); ++it)
    {
        if (!AddLine(new CGcsLineFidgetStatusReport(m_System, (*it)->SpaceObjID, shipID)))
        {
            m_System = nullptr;
            return false;
        }
    }
    return true;
}

// At gates and trade lanes the formation leader speaks to its wingmen instead of the dock.
// Retail: 0x06ee6e60
CGcsDockConversation::CGcsDockConversation(CGcsDockGrantedEvent const* event)
    : m_System(event->System)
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
        CContentSpaceObj* const object = m_System->FindSpaceObj(m_Listener);
        if (object == nullptr)
            return;
        CContentNpcShip* const ship = static_cast<CContentNpcShip*>(object);
        if (!ship->IsSpacePopShip())
            return;
        if (!HasFormationWingmen(object))
            return;
        if (ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
            return;

        CGcsLine* line = nullptr;
        if (targetType == OBJ_TRADELANE_RING)
        {
            line = new CGcsLineTradeLaneStart(m_System, m_Listener, 0);
        }
        else
        {
            unsigned int targetSystem = 0;
            unsigned int targetObject = 0;
            pub::SpaceObj::GetJumpTarget(m_Speaker, targetSystem, targetObject);
            if (m_Response == DOCK_HOST_RESPONSE_PROCEED)
            {
                if (m_WaitedInQueue)
                {
                    if (!AddLine(new CGcsLineJumpGateOpenAfterDelay(m_System, m_Listener, 0)))
                    {
                        m_System = nullptr;
                        return;
                    }
                }
                line = new CGcsLineJumpGateOpen(m_System, m_Listener, 0, targetSystem);
            }
            else
            {
                line = new CGcsLineJumpGateDelayed(m_System, m_Listener, 0, targetSystem);
            }
        }
        if (!AddLine(line))
            m_System = nullptr;
        return;
    }

    // Any other target is a dock.
    CContentSpaceObj* const object = m_System->FindSpaceObj(m_Listener);
    if (m_WaitedInQueue)
    {
        if (!AddLine(new CGcsLineDockNowCleared(m_System, m_Speaker, m_Listener, m_DockType)))
            m_System = nullptr;
        return;
    }

    if (object != nullptr && static_cast<CContentNpcShip*>(object)->IsSpacePopShip())
    {
        // SpacePop ships ask aloud; a leader first thanks its escort.
        CContentNpcShip* const ship = static_cast<CContentNpcShip*>(object);
        bool const wingmen = HasFormationWingmen(object);
        if (wingmen && (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID))
        {
            if (!AddLine(new CGcsLineThisOurStop(m_System, m_Listener, 0)))
            {
                m_System = nullptr;
                return;
            }
        }
        if (!AddLine(new CGcsLineDockRequest(m_System, m_Listener, m_Speaker, m_DockType)))
        {
            m_System = nullptr;
            return;
        }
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
    if (!AddLine(answer))
        m_System = nullptr;
}

// Retail: 0x06ee2000
CGcsDockHailConversation::CGcsDockHailConversation(CGcsObjectEvent const* event)
    : m_System(event->System)
    , m_Speaker(event->Speaker)
    , m_Listener(event->Listener)
{
    m_Lines.reserve(4);

    // A station without a reputation says nothing.
    int shipRep = 0;
    pub::SpaceObj::GetRep(m_Listener, shipRep);
    CContentSpaceObj* const station = m_System->FindShipOrSolar(m_Speaker);
    if (station->ReputationHandle == nullptr)
        return;
    int stationRep = station->ReputationHandle->GetReputation();
    float attitude = 0.0f;
    pub::Reputation::GetAttitude(stationRep, shipRep, attitude);

    if (!AddLine(new CGcsLineDockHail(m_System, m_Speaker, m_Listener, attitude)))
    {
        m_System = nullptr;
        return;
    }

    CContentNpcShip* const ship = static_cast<CContentNpcShip*>(m_System->FindSpaceObj(m_Listener));
    if (!ship->IsSpacePopShip())
        return;

    if (!(attitude > REP_HOSTILE_THRESHOLD))
    {
        if (!AddLine(new CGcsLineHaileeAngry(m_System, m_Listener, m_Speaker)))
            m_System = nullptr;
        return;
    }

    if (!AddLine(new CGcsLineHaileeDataSubmit(m_System, m_Listener, m_Speaker)))
    {
        m_System = nullptr;
        return;
    }
    if (!AddLine(new CGcsLineDockHailReceived(m_System, m_Speaker, m_Listener)))
    {
        m_System = nullptr;
        return;
    }

    switch (ship->GetGuideType())
    {
    case GUIDE_TYPE_TRADE:
    {
        // Without a trade good the ship says where it is going.
        if (!AddLine(new CGcsLineTradeIDHome(m_System, m_Listener, m_Speaker)))
        {
            m_System = nullptr;
            return;
        }
        CGcsLine* const status = new CGcsLineTradeStatus(m_System, m_Listener, m_Speaker);
        if (status->CanPlay())
        {
            m_Lines.insert(m_Lines.end(), 1, status);
            return;
        }
        delete status;
        if (!AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)))
            m_System = nullptr;
        return;
    }
    case GUIDE_TYPE_PATROL_PATH:
        if (!AddLine(new CGcsLinePatrolIDHome(m_System, m_Listener, m_Speaker)) ||
            !AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)) ||
            !AddLine(new CGcsLinePatrolStatus(m_System, m_Listener, m_Speaker)))
        {
            m_System = nullptr;
        }
        return;
    case GUIDE_TYPE_WANDER:
        if (!AddLine(new CGcsLinePatrolIDHome(m_System, m_Listener, m_Speaker)) ||
            !AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)))
        {
            m_System = nullptr;
        }
        return;
    default:
        return;
    }
}

// Retail: 0x06ee6e20
bool CGcsDockHailConversation::IsValid()
{
    return m_System != nullptr && m_System->FindShip(m_Listener) != nullptr &&
           m_System->FindShipOrSolar(m_Speaker) != nullptr;
}

// Retail: 0x06ee6e20
bool CGcsDockConversation::IsValid()
{
    return m_System != nullptr && m_System->FindShip(m_Listener) != nullptr &&
           m_System->FindShipOrSolar(m_Speaker) != nullptr;
}
