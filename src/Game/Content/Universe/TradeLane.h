// The jump objects and trade lanes of a system.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "X86Math/X86Math.h"

#include <utility>
#include <vector>

struct SystemZone;

// The travel direction in a trade lane, towards the last or the first ring. Also the sign of a
// distance along the lane.
constexpr int TRADE_LANE_FORWARD = 1;
constexpr int TRADE_LANE_BACKWARD = -1;

// A jump gate or jump hole.
struct SystemJump
{
    // Random missions also use the values for the kind of jump they prefer, with 0 for any.
    enum JumpType
    {
        JUMP_GATE = 1,
        JUMP_HOLE = 2,
    };

    WorldObjectID ObjectID;
    JumpType Type;
    Vector Position;
    StarSystemID GotoSystem;
    WorldObjectID GotoObject;   // the object where the ship arrives
};

// A ring as read from the ini file.
struct TradeLaneRingInfo
{
    WorldObjectID ObjectID;
    Vector Position;
    // The translation is zero.
    Transform Placement;
    WorldObjectID PrevRing;         // by nickname; 0 for none
    WorldObjectID NextRing;         // by nickname; 0 for none
    ReputationGroupID Reputation;   // 0 for none
};

struct TradeLaneRing
{
    WorldObjectID ObjectID = NO_OBJECT_ID;
    Vector Position = {0.0f, 0.0f, 0.0f};
    Transform Placement;                            // the translation is zero
    // NO_AFFILIATION for a ring that is read from the live objects.
    ReputationGroupID Reputation = NO_AFFILIATION;

    TradeLaneRing();
};

// The zones near a ring whose NPCs can attack the lane there.
struct TradeLaneRingCandidates
{
    int RingIndex = 0;
    // Patrol zones with factions hostile to the owner of the ring, and their tradelane_attack.
    std::vector<std::pair<SystemZone*, float>> Candidates;
    float MaxWeight = 0.0f;                                    // the largest tradelane_attack
};

struct TradeLane
{
    std::vector<TradeLaneRing> Rings;          // from the first to the last
    // Of the first and the last ring; the origin when a ring names a neighbour that does not exist.
    Vector StartPosition = {0.0f, 0.0f, 0.0f};
    Vector EndPosition = {0.0f, 0.0f, 0.0f};
    Transform Placement;                       // of one of the rings; only the rotation is used
    // The ids of the ships that travel towards the last ring, and towards the first.
    std::vector<WorldObjectID> ForwardShips;
    std::vector<WorldObjectID> BackwardShips;
    // Game time; -1 before the first ship leaves.
    float LastForwardLeaveTime = -1.0f;
    float LastBackwardLeaveTime = -1.0f;
    float MaxWeight = 0.0f;                     // the largest tradelane_attack of all rings
    // Game time of the last chance for an attack; 0 for none yet.
    float LastAttackTime = 0.0f;
    std::vector<TradeLaneRingCandidates> RingCandidates;

    TradeLane();
};
