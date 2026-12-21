// The NN path objective state of a mission (MissionNNPath, held by CMissionScript) and
// its legs (NNPathLeg). The bodies are in MissionNNPath.cpp.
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

// NNPathLeg::Kind.
enum NNPathLegKind
{
    NN_PATH_LEG_TRADE_LANE = 0,   // ObjectA / ObjectB are the rings of a trade lane
    NN_PATH_LEG_FLIGHT = 1       // plain flight from PointA to PointB
};

// One leg of the NN path. Written by BuildNNPath; read by CMissionObject::BuildPathObjectives:
// an NN_PATH_LEG_TRADE_LANE leg gives two type 5 objectives (at PointA with ObjectA's
// reputation, then at PointB with ObjectB's), an NN_PATH_LEG_FLIGHT leg one objective at PointB
// with the path target's reputation.
struct NNPathLeg
{
    NNPathLegKind Kind;
    Vector PointA;
    Vector PointB;
    unsigned int ObjectA;
    unsigned int ObjectB;
};

// MissionNNPath::m_State.
enum NNPathState
{
    NN_PATH_IDLE = 0,             // not started / reset
    NN_PATH_STARTED = 1,          // Act_NNPath / the trigger load
    NN_PATH_HEARTBEAT_SEEN = 2,    // the first heartbeat
    NN_PATH_TIMER_RUNNING = 3,     // the path timer runs
    // Timer suspended: entered on BASE_EXIT / TRADELANE_ENTER, left on TRADELANE_EXIT or
    // SPACE_ENTER.
    NN_PATH_SUSPENDED = 4,
    NN_PATH_ARRIVED = 5           // one leg left in the target's system
};

// The NN path objective state, held by the script mission (CMissionScript::m_NNPath). Filled
// by Act_NNPath or the trigger load (Load), driven by the mission's messages (HandleMessage,
// from CMissionScript::HandleMissionMessage). Rebuild builds the legs with BuildNNPath
// (SpacePaths.h).
struct MissionNNPath
{
    // Returns m_State.
    NNPathState HandleMessage(pub::Controller::Message messageID, void const* messageParms);
    // "nnpath = ..." line of the trigger save.
    void Save(FILE* file);
    // The "nnpath" key of the trigger load; starts the path.
    void Load(INIReader* reader, CMissionObject* mission);
    // Resolves the destination, rebuilds the legs (BuildNNPath) and the type 5 objectives
    // (BuildPathObjectives).
    void Rebuild();
    // Send the path objectives (all but the first with skipFirst) to the
    // mission's player; launched picks the first objective's type when the path is running.
    void SendObjectives(bool skipFirst, bool launched);
    void Reset();

    bool IsActive() const { return m_Active; }

private:
    // CActNNPath::Execute starts the path: it fills the destination, the ids, the mission and
    // the state.
    friend class CActNNPath;

    // A new timer id, stored, and its timer set on the mission's controller.
    void StartTimer();

    MissionOwnedObjectiveList m_Objectives;                // its Owner stays 0; Reset does not touch it
    Vector m_Position = {0.0f, 0.0f, 0.0f};                 // Act_NNPath f2..f4 or the target's position
    unsigned int m_TargetObjectID = 0;                      // resolved from m_Label
    float m_TargetRadius = 0.0f;                            // pub::SpaceObj::GetRadius of the target
    FixedString<0x30> m_Label = {0, {0}};                       // Act_NNPath s2 (object label)
    std::list<NNPathLeg> m_Legs;
    int m_TravelIDs = IDS_BLANK;                            // Act_NNPath i0: ids of the path objectives
    int m_TargetIDs = IDS_BLANK;                            // Act_NNPath i1: ids once the target is one leg away
    unsigned int m_SystemID = 0;                            // Act_NNPath s3/s5 (else the player's system)
    bool m_Active = false;                                     // set by Act_NNPath and Load, cleared by Reset
    NNPathState m_State = NN_PATH_IDLE;
    unsigned int m_TimerID = 0;                             // pub::SetTimer id
    CMissionObject* m_Mission = nullptr;                    // Act_NNPath writes the mission
    bool m_Arrived = false;                                    // set once with NN_PATH_ARRIVED
};
