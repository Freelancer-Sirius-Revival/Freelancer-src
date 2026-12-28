// The timers of the NPC ships: when a ship may talk again, and when it repeats a lead or tether
// line.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"
#include "Common/INIReader.h"
#include "Common/PubAI.h"

#include <list>

class CContentNpcShip;
class CContentShipBase;

// What happens when the timer ends.
enum NpcShipEventKind
{
    NPC_SHIP_EVENT_UNMUTE_COMM = 0,
    NPC_SHIP_EVENT_LEAD = 1,
    NPC_SHIP_EVENT_FOLLOW = 2,
    NPC_SHIP_EVENT_TETHER = 3
};

// Each ship has at most one record and one timer.
struct NpcShipEvent
{
    CContentNpcShip* Ship;
    VoiceLineID CommLineID;       // the line that has to end
    unsigned int TimerID;         // 0 for no timer
    WorldObjectID ObjectID;       // lead or tether object
    pub::AI::CContentCallback::LeadProgressType LeadProgress;
    // For NPC_SHIP_EVENT_FOLLOW, which is never set.
    pub::AI::CContentCallback::FollowStatusType FollowStatus;
    pub::AI::CContentCallback::TetherStatusType TetherStatus;
    float Value;                  // of the lead event
    Vector Position;
    NpcShipEventKind Kind;
};

class NpcShipEventList
{
public:
    // Takes TIMER_EXPIRED, OBJECT_DESTROYED and COMM_COMPLETE.
    void HandleMessage(pub::Controller::Message msgID, void const* parms);
    void SetCommLine(CContentNpcShip* ship, VoiceLineID commLineID);
    void ClearTimer(CContentNpcShip const* ship);
    // The ship is about to be deleted.
    void RemoveShip(CContentNpcShip const* ship);
    // Ends the repeat of the lead or tether line.
    void EndRepeat(CContentShipBase const* ship);
    // The ship does not talk for delay seconds.
    void StartTimer(CContentNpcShip* ship, float delay);
    // Repeats the event in 30 s, in place of the ship's timer.
    void QueueLeadEvent(CContentNpcShip* ship, WorldObjectID objectID,
                        pub::AI::CContentCallback::LeadProgressType progress,
                        float value, Vector const& position);
    // Repeats the event in 30 s, in place of the ship's timer.
    void QueueTetherEvent(CContentNpcShip* ship, WorldObjectID objectID,
                          pub::AI::CContentCallback::TetherStatusType status,
                          Vector const& position);

    pub::AI::CContentCallback::LeadProgressType GetLastLeadProgress() const
    {
        return m_LastLeadProgress;
    }

    pub::AI::CContentCallback::TetherStatusType GetLastTetherStatus() const
    {
        return m_LastTetherStatus;
    }

private:
    NpcShipEvent& FindOrAddEvent(CContentNpcShip* ship);

    std::list<NpcShipEvent> m_Events;
    pub::AI::CContentCallback::LeadProgressType m_LastLeadProgress = {};
    pub::AI::CContentCallback::TetherStatusType m_LastTetherStatus = {};
};

extern NpcShipEventList g_NpcShipEvents;
