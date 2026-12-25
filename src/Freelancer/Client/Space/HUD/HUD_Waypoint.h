// [Waypoint]: the waypoint the player flies to, from the player's own list (PlayerSpawn.h) or
// from the best path (BestPath.h). A solar that only the client knows marks it in space. When the
// ship arrives, the next one follows.
//
// Retail: freelancer.exe, class HUD_Waypoint.

#pragma once

#include "HUD.h"
#include "Interface/WinControl.h"

#include "Common/Object.h"

class INIReader;
class Vector;
struct IObjRW;

class CHUD_Waypoint : public CHUDItem, public CWinControl
{
public:
    explicit CHUD_Waypoint(INIReader& reader);
    ~CHUD_Waypoint() override;

    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;

    // Marks this position and targets it. user is true for a waypoint of the player. index and id
    // are those of its list.
    void SetWaypoint(Vector const* pos, bool user, int index, int id);
    // False without a waypoint.
    bool GetWaypointEntry(bool* outUser, int* outIndex);
    // The active waypoint lies within 2 m on each axis.
    bool IsWaypointAt(Vector const* pos) const;
    float GetScale() const;
    // Null without a waypoint.
    IObjRW* GetWaypointObject() const;
    bool IsActive() const;

    BaseWatcher const& GetWaypoint() const { return m_Waypoint; }
    BaseWatcher& GetWaypoint() { return m_Waypoint; }

    // Null when there is none.
    static CHUD_Waypoint* GetInstance();

    // Clears the target of the ship when it is the waypoint.
    static void OnPlayerWaypointsCleared();

    // 0 or 1.
    static int GetObjectCount();
    // Null for every index except 0.
    static IObjRW* GetObjectAt(int objectIndex);

    // Flies to this point of the best path.
    static void SelectBestPath(int index);

    // Flies to this waypoint of the player.
    static void SelectPlayerWaypoint(int index);

private:
    bool UpdateActiveWaypoint(IObjRW const* player);
    bool IsWaypointListed() const;
    void OnWaypointReached();
    void SpinWaypoint(float deltaSeconds);

    BaseWatcher m_Waypoint;          // the waypoint Solar
    int m_SpawnCounter;              // -1; "waypoint_target%d" uses it, then ++
    float m_SpinAngle;               // degrees, below 360
    bool m_User;                    // true: a player waypoint, false: a best-path point
    int m_Index;                     // the entry's index in its list
    float m_Scale;                   // 1.0; 0 inside 15 m, distance / 100 inside 100 m
    bool m_Reached;                 // the "objective_reached" latch
    int m_ID;                        // -1; the player waypoint's AutoID
    bool m_Active;                  // the waypoint is targeted

private:
    CHUD_Waypoint(CHUD_Waypoint const&) = delete;
    CHUD_Waypoint& operator=(CHUD_Waypoint const&) = delete;
};
