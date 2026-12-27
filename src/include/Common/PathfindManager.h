// PathfindManager: how an AI ship avoids obstacles and stays in its zone.
//
// Retail: Common.dll, class PathfindManager.

#pragma once

#include "Exports.h"
#include "INIReader.h"
#include "Csys.h"
#include "Common/Geometry.h"
#include "AISteer.h"

#include <cstddef>

// How the ship avoids something. Bit 0: a nudge, bit 1: a point.
enum AvoidRecordKind
{
    AVOID_RECORD_NONE = 0,
    AVOID_RECORD_NUDGE = 1,   // NudgeDirection
    AVOID_RECORD_POINT = 2,   // TargetPoint and PointScale
};

// Why the ship avoids something.
enum AvoidSource
{
    AVOID_SOURCE_NONE = 0,
    AVOID_SOURCE_AVOIDANCE = 1,   // a contact of ObstacleAvoidance
    AVOID_SOURCE_USER_ZONE = 2,   // the ship leaves its zone
    AVOID_SOURCE_REACTION = 3,    // an obstacle on the way
    AVOID_SOURCE_NUDGE = 4,       // a close obstacle
};

// What the ship avoids at the moment.
struct AvoidRecord
{
    AvoidRecordKind Kind = AVOID_RECORD_NONE;
    AvoidSource Source = AVOID_SOURCE_NONE;
    BaseWatcher Obstacle;
    Vector NudgeDirection = {0.0f, 0.0f, 0.0f};
    Vector TargetPoint = {0.0f, 0.0f, 0.0f};
    float PointScale = 1.0f;
};

// The space around an obstacle: all points within Radius of the line from Start to Start + Axis.
struct Capsule
{
    float Radius;
    Vector Start;
    Vector Axis;
};

// The way of an AI ship and the obstacles on it. Owned by IBehaviorManager.
class PathfindManager
{
public:
    enum ReactionState
    {
        REACTION_DEFLECT = 0,  // to a point beside the obstacle
        REACTION_ESCAPE = 1,   // away from the obstacle
        REACTION_BLEND = 2,    // back to the target
        REACTION_IDLE = 3,
    };

    enum ObstaclePhase
    {
        OBSTACLE_PHASE_COMMITTED = 0,    // the ship reacts
        OBSTACLE_PHASE_TOO_CLOSE = 1,    // too close, or the obstacle is straight ahead
        OBSTACLE_PHASE_NO_REROUTE = 2,   // the way keeps enough distance
        OBSTACLE_PHASE_PATH_CLEAR = 3,   // the obstacle is not on the way
        OBSTACLE_PHASE_NO_OBSTACLE = 4,
    };

    // The zone that the ship stays in, from CSetZoneBehaviorParams.
    struct UserZone
    {
        // Only Box has a value.
        UserZone()
        {
            MatrixSetIdentity(Box.xform.rotation);
            Box.xform.translation = {0.0f, 0.0f, 0.0f};
        }

        int Mode;                // a CSetZoneBehaviorParams::ZoneMode, no zone for other values
        int Invert;              // not 0: the ship stays outside
        Vector TargetPoint;      // the centre; for an object its last position
        float Radius;
        // Half of the size in dim.
        ZoneFrame Box;
        WorldObjectID TargetKey;  // for ZONE_OBJECT
    };

    explicit PathfindManager(IBehaviorManager* newOwner);

    COMMON_API void ClearUserZone();  // retail: clear_user_zone
    COMMON_API void SubmitUserZone(UserZone const& zone);  // retail: submit_user_zone
    COMMON_API bool GetUserZone(UserZone& outZone);  // retail: get_user_zone

    // Cruise is only possible while this is true.
    bool IsCruiseUnobstructed() const
    {
        bool obstructed = (m_Avoidance.ContactFound == 1);
        if (m_Reaction.State != REACTION_IDLE && m_Reaction.InReaction)
            obstructed = true;
        return !obstructed;
    }

    // False also ends the current avoidance.
    void SetAvoidanceAllowed(bool allowed);

    // Only for ships. dt is in seconds.
    void Update(float dt);

    // A point to steer at has priority over a nudge. Only fighters, freighters and transports use
    // nudges.
    void RefreshAvoidance();

    // False without a point.
    bool SelectAvoidancePoint(Vector* outPoint, float* outScale, AvoidSource* outSource);

    // False without an obstacle.
    bool SelectObstacleDirection(Vector* outDirection, IObjRW** outObstacle, WorldObjectID excludeID);

    // True without a zone.
    bool UserZoneContainsPoint(Vector const* probePoint);

    // False if the ship is where it has to be. outDir leads into the zone, or out of it if Invert is
    // set.
    bool GetUserZoneApproachDirection(Vector* outDir);

    // Of the obstacles around the ship the one nearest to the target counts.
    ObstaclePhase ClassifyObstaclePhase();

    // Turns the heading back to the target within 4 seconds.
    void UpdateHeadingBlend(float dt);

    struct ObstacleReaction
    {
        void ResetState();

        ReactionState State;
        Vector Heading;
        bool InReaction;
        bool CloseEncounter;
    };

private:
    IObjRW* FindDeflectionObstacle(Vector const& ship, Vector const& target, bool lookahead,
                                   Capsule& bestCapsule);
    bool TryCelestialEscape(IObjRW const* obstacle, Capsule const& capsule,
                            Vector const& ship, bool lookahead, Vector& destination);
    void CommitDeflection(Transform const& ship, Vector const& point);

    bool m_UserZoneActive;
    UserZone m_Zone;
    // The target of the ship, which it does not avoid. 0 for none.
    WorldObjectID m_AvoidExcludeID;
    ObstacleReaction m_Reaction;
    float m_BlendTimer;                          // in seconds
    Vector m_BlendStart;
    bool m_BlendEnabled;
    Vector m_TargetPosition;                     // without a value at first
    IBehaviorManager* m_Owner;
    unsigned int m_OwnerType;                    // an OBJ_ type
    // In seconds. The timers start at a random value, so that not all ships compute in the same
    // frame.
    float m_AvoidanceTickTimer;
    float m_AvoidanceTickPeriod;                 // 0.5, or 0.1 while the ship avoids something
    // How far the ship coasts from a speed of 300. 0 if this is not known.
    float m_CoastDistanceFrom300;
public:
    Vector CachedTargetPosition;
private:
    float m_AvoidRecordTimer;
    float m_AvoidRecordPeriod;
    AvoidRecord m_Avoid;
    // Whether the nudge starts slowly.
    bool m_BlendAvoidNudge;
    // Off: the ship avoids nothing.
    unsigned char m_ObstacleAvoidanceEnabled;
    // OBJ_ types.
    int m_NudgeObstacleTypeMask;
    // The current behavior can switch the avoidance off.
    bool m_AvoidanceAllowed;
    WorldObjectID m_CachedObstacleID;
    bool m_HasCachedObstacle;
    ObstacleAvoidance m_Avoidance;

public:
    void SetAvoidExcludeID(WorldObjectID value) { m_AvoidExcludeID = value; }
    AvoidRecord const& GetAvoid() const { return m_Avoid; }
    void SetObstacleAvoidanceEnabled(unsigned char value) { m_ObstacleAvoidanceEnabled = value; }
    void SetNudgeObstacleTypeMask(int value) { m_NudgeObstacleTypeMask = value; }
    WorldObjectID GetCachedObstacleID() const { return m_CachedObstacleID; }
    bool HasCachedObstacle() const { return m_HasCachedObstacle; }

    void SetObjectDB(IObjDB const* objectDB);
};
