// The timers of the NPC ships: when a ship may talk again, and when it repeats a lead or tether
// line.
//
// Retail: Content.dll.

#include "NPCs/ContentNpcShip.h"
#include "NpcShipEventList.h"
#include "Bases/BaseDB.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "DockQueues.h"
#include "NPCs/FactionProps.h"
#include "Comms/Gcs.h"
#include "Guides/Guides.h"
#include "Missions/MissionObjList.h"
#include "NPCs/NpcArchetypes.h"
#include "Missions/ObjListDirective.h"
#include "NPCs/PilotPersonalities.h"
#include "SpacePop.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Common/NewCharDB.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"
#include "Server/IServerTypes.h"

#include <cstring>

using pub::Controller::Message;
using pub::Controller::ReadMessage;

NpcShipEventList g_NpcShipEvents;

// Constants local to this file.
namespace
{
    // A lead or tether line is repeated as long as the status holds.
    constexpr float EVENT_REPEAT_SECONDS = 30.0f;
} // namespace

// Helpers local to this file.
namespace
{
    std::list<NpcShipEvent>::iterator FindShipEvent(std::list<NpcShipEvent>& events,
                                                     CContentShipBase const* ship)
    {
        std::list<NpcShipEvent>::iterator it = events.begin();
        while (it != events.end() && it->Ship->SpaceObjID != ship->SpaceObjID)
            ++it;
        return it;
    }

    // Replaces the timer of the event.
    void StartEventTimer(NpcShipEvent* event, float delay)
    {
        event->TimerID = NextContentTimerID();
        pub::Controller::TimerExpired timer;
        timer.TimerID = event->TimerID;
        timer.UserData = 0;
        pub::SetTimer(g_SpaceSupportControllerID, timer, delay);
    }
} // namespace

// Only the first matching record gets the message. A COMM_COMPLETE of the conversation manager
// always has the result SUCCESS.
// Retail: 0x06f683e0
void NpcShipEventList::HandleMessage(pub::Controller::Message msgID, void const* parms)
{
    if (msgID == Message::COMM_COMPLETE)
    {
        pub::Controller::CommCompleteMessage const& done = ReadMessage<Message::COMM_COMPLETE>(parms);
        for (NpcShipEvent const& event : m_Events)
        {
            if (event.Ship->SpaceObjID == done.SpeakerID && event.CommLineID == done.LastTextID &&
                done.Result == CommResult::SUCCESS)
            {
                event.Ship->OnCommLineDone();
                return;
            }
        }
        return;
    }
    if (msgID == Message::OBJECT_DESTROYED)
    {
        ObjectDestroyedMessage const& destroyed = ReadMessage<Message::OBJECT_DESTROYED>(parms);
        for (std::list<NpcShipEvent>::iterator it = m_Events.begin(); it != m_Events.end(); ++it)
        {
            if (it->Ship->SpaceObjID == destroyed.ObjID)
            {
                m_Events.erase(it);
                return;
            }
        }
        return;
    }
    if (msgID != Message::TIMER_EXPIRED)
        return;

    pub::Controller::TimerExpired const& timer = ReadMessage<Message::TIMER_EXPIRED>(parms);
    for (NpcShipEvent& event : m_Events)
    {
        if (event.TimerID != timer.TimerID)
            continue;
        CContentNpcShip* ship = event.Ship;
        // The event function sends the line again and starts the next timer. When it starts
        // none, the repeat ends.
        event.TimerID = 0;
        // In combat the AI does not report changes, so the status may be out of date: the
        // repeat ends.
        if (event.Kind != NPC_SHIP_EVENT_UNMUTE_COMM && ship->IsInCombat())
            return;
        switch (event.Kind)
        {
        case NPC_SHIP_EVENT_UNMUTE_COMM:
            ship->SetCommMuted(false);
            break;
        case NPC_SHIP_EVENT_LEAD:
            m_LastLeadProgress = {};
            ship->LeadObjectEvent(ship->SpaceObjID, event.ObjectID, event.LeadProgress,
                                  event.Value, event.Position);
            break;
        case NPC_SHIP_EVENT_FOLLOW:
            ship->FollowEvent(ship->SpaceObjID, event.ObjectID, event.FollowStatus, event.Value);
            break;
        case NPC_SHIP_EVENT_TETHER:
            m_LastTetherStatus = {};
            ship->TetherObjectEvent(ship->SpaceObjID, event.ObjectID, event.TetherStatus,
                                    event.Position);
            break;
        default:
            break;
        }
        return;
    }
}

// The record of the ship; a new one is empty.
NpcShipEvent& NpcShipEventList::FindOrAddEvent(CContentNpcShip* ship)
{
    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end())
        return *found;
    NpcShipEvent event = NpcShipEvent();
    event.Ship = ship;
    m_Events.push_back(event);
    return m_Events.back();
}

// Retail: 0x06f68570
void NpcShipEventList::SetCommLine(CContentNpcShip* ship, VoiceLineID commLineID)
{
    FindOrAddEvent(ship).CommLineID = commLineID;
}

// The timer still runs, but its message has no effect.
// Retail: 0x06f68600
void NpcShipEventList::ClearTimer(CContentNpcShip const* ship)
{
    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end())
        found->TimerID = 0;
}

void NpcShipEventList::RemoveShip(CContentNpcShip const* ship)
{
    m_Events.remove_if([ship](NpcShipEvent const& event) { return event.Ship == ship; });
}

// A timer that lets the ship talk again keeps running.
void NpcShipEventList::EndRepeat(CContentShipBase const* ship)
{
    std::list<NpcShipEvent>::iterator found = FindShipEvent(m_Events, ship);
    if (found != m_Events.end() && found->Kind != NPC_SHIP_EVENT_UNMUTE_COMM)
        found->TimerID = 0;
}

// Resets the last reported status of every ship in the list.
// Retail: 0x06f68630
void NpcShipEventList::StartTimer(CContentNpcShip* ship, float delay)
{
    ship->SetCommMuted(true);
    ship->SetCommLinesLeft(NPC_COMM_LINE_LIMIT);
    NpcShipEvent& event = FindOrAddEvent(ship);
    event.Kind = NPC_SHIP_EVENT_UNMUTE_COMM;
    m_LastLeadProgress = {};
    m_LastTetherStatus = {};
    StartEventTimer(&event, delay);
}

// Retail: 0x06f68710
void NpcShipEventList::QueueLeadEvent(CContentNpcShip* ship, WorldObjectID objectID,
                                      pub::AI::CContentCallback::LeadProgressType progress,
                                      float value, Vector const& position)
{
    NpcShipEvent& event = FindOrAddEvent(ship);
    event.Kind = NPC_SHIP_EVENT_LEAD;
    event.ObjectID = objectID;
    event.LeadProgress = progress;
    event.Value = value;
    event.Position = position;
    m_LastLeadProgress = progress;
    StartEventTimer(&event, EVENT_REPEAT_SECONDS);
}

// Retail: 0x06f68840
void NpcShipEventList::QueueTetherEvent(CContentNpcShip* ship, WorldObjectID objectID,
                                        pub::AI::CContentCallback::TetherStatusType status,
                                        Vector const& position)
{
    NpcShipEvent& event = FindOrAddEvent(ship);
    event.Kind = NPC_SHIP_EVENT_TETHER;
    event.ObjectID = objectID;
    event.TetherStatus = status;
    event.Position = position;
    m_LastTetherStatus = status;
    StartEventTimer(&event, EVENT_REPEAT_SECONDS);
}
