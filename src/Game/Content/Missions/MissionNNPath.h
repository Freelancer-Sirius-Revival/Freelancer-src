// The NN path of a mission script (MissionNNPath) and its legs (NNPathLeg).
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"

#include "MissionObjective.h"
#include "Common/FixedString.h"
#include "Math/Math3D.h"
#include "Server/Pub.h"
#include "Resources/StringIDs.h"

#include <cstdio>
#include <list>

class INIReader;
class CMissionObject;

enum NNPathLegKind
{
    NN_PATH_LEG_TRADE_LANE = 0,   // ObjectA and ObjectB are the rings
    NN_PATH_LEG_FLIGHT = 1       // from PointA to PointB
};

// One leg of the NN path. A trade lane leg gives two objectives, at PointA with ObjectA's
// reputation and at PointB with ObjectB's; a flight leg gives one at PointB.
struct NNPathLeg
{
    NNPathLegKind Kind;
    Vector PointA;
    Vector PointB;
    WorldObjectID ObjectA;
    WorldObjectID ObjectB;
};

enum NNPathState
{
    NN_PATH_IDLE = 0,
    NN_PATH_STARTED = 1,
    NN_PATH_HEARTBEAT_SEEN = 2,
    NN_PATH_TIMER_RUNNING = 3,
    // The timer stops from BASE_EXIT or TRADELANE_ENTER to TRADELANE_EXIT or SPACE_ENTER.
    NN_PATH_SUSPENDED = 4,
    NN_PATH_ARRIVED = 5           // one leg left, in the target's system
};

// The way to a position or an object, shown as objectives. Act_NNPath or a loaded save starts
// it, and the mission's messages advance it.
struct MissionNNPath
{
    NNPathState HandleMessage(pub::Controller::Message messageID, void const* messageParms);
    void Save(FILE* file);
    // Also starts the path.
    void Load(INIReader* reader, CMissionObject* mission);
    // Finds the destination and builds the legs and the objectives again.
    void Rebuild();
    // skipFirst leaves out the first objective; launched selects its type while the path timer
    // runs.
    void SendObjectives(bool skipFirst, bool launched);
    void Reset();

    bool IsActive() const { return m_Active; }

private:
    friend class CActNNPath;

    void StartTimer();

    MissionOwnedObjectiveList m_Objectives;
    Vector m_Position = {0.0f, 0.0f, 0.0f};
    WorldObjectID m_TargetObjectID = NO_OBJECT_ID;
    float m_TargetRadius = 0.0f;
    FixedString<0x30> m_Label = {0, {0}};
    std::list<NNPathLeg> m_Legs;
    int m_TravelIDs = IDS_BLANK;                            // ids of the path objectives
    int m_TargetIDs = IDS_BLANK;                            // ids once one leg is left
    StarSystemID m_SystemID = NO_SYSTEM_ID;
    bool m_Active = false;
    NNPathState m_State = NN_PATH_IDLE;
    unsigned int m_TimerID = 0;
    CMissionObject* m_Mission = nullptr;
    bool m_Arrived = false;
};
