// The population flags, the exclusion spheres and the population request of the SpacePop
// controller.
//
// Retail: Content.dll.

#pragma once

#include "NPCs/ContentSpaceObj.h"
#include "Common/IDTypes.h"

#include <vector>

class CContentPlayerShip;
struct ContentNpcShipParams;
struct CSystemInfo;
struct SystemZone;

// No traffic appears in an exclusion sphere.
struct SpacePopExclusionSphere
{
    float x;
    float y;
    float z;
    float Radius;
    // EXCLUSION_SPHERE_ALL_SYSTEMS for the spheres of the story missions and of the spawner
    // (GA-054).
    StarSystemID SystemID;
};

extern std::vector<SpacePopExclusionSphere> g_SpacePopExclusionSpheres;

// The spheres of the system and those of every system.
std::vector<SpacePopExclusionSphere> SpacePopSpheresOfSystem(StarSystemID systemID);

// The zones of a population request.
enum SpawnZoneList
{
    SPAWN_ZONES_AT_SHIP = 0,     // also for every arrival
    SPAWN_ZONES_ADDITIVE = 1,   // population_additive zones near the ship
    SPAWN_ZONES_AHEAD = 2
};

// What a zone needs to create ships around a player.
struct SpawnRequest
{
    // The player arrives: he launches, enters the system or comes out of a trade lane. Then
    // every encounter can appear, the ships do not hail, and in single player the first ship
    // gets an InitialLifeTime.
    bool Arrival;
    // SPAWN_ZONES_AT_SHIP for arrivals. The placement in a trade lane depends on it
    // (PickLaneEntry in SpawnPlacement.cpp).
    SpawnZoneList ZoneList;
    unsigned int ControllerID;
    CContentPlayerShip* PlayerShip;         // the player that the ships are created for
    SpaceObjPlacement Placement;
    Vector Velocity;                        // of the player's ship; 0 for an arrival
    // The spheres of this system.
    std::vector<SpacePopExclusionSphere> ExclusionSpheres;

    SpawnRequest(bool arrival, SpawnZoneList zoneList, unsigned int controllerID,
                  CContentPlayerShip* playerShip, SpaceObjPlacement const& placement,
                  Vector const& velocity,
                  std::vector<SpacePopExclusionSphere> const& exclusionSpheres);
};

// NPC ships with this controller id belong to SpacePop.
extern unsigned int g_SpacePopControllerID;

// Keeps SpacePop ships and other ships from attacking each other. Saved as att_clamp.
extern bool g_SpacePopAttackClamp;

// On at the start. While it is off, single player gets no ships of factions that are hostile to
// the player.
void __cdecl SpacePopSetHostileClamp(bool enabled);
bool __cdecl SpacePopGetHostileClamp();
// rpop_solar_detection of the system. On at the start; only single player can change it.
void __cdecl SpacePopSetSolarDetection(bool enabled);
bool __cdecl SpacePopGetSolarDetection();

void __cdecl SpacePopSetPopulationEnabled(bool enabled);
bool __cdecl SpacePopGetPopulationEnabled();
void __cdecl SpacePopSetEncounterEnabled(bool enabled);
bool __cdecl SpacePopGetEncounterEnabled();
void __cdecl SpacePopSetAttackClamp(bool enabled);
bool __cdecl SpacePopPositionIsExcluded(StarSystemID systemID, Vector const& position);
// The systemID of a sphere for every system.
constexpr StarSystemID EXCLUSION_SPHERE_ALL_SYSTEMS = NO_SYSTEM_ID;
void __cdecl SpacePopAddExclusionSphere(StarSystemID systemID, float x, float y, float z,
                                        float radius);
void __cdecl SpacePopRemoveExclusionSphere(StarSystemID systemID, float x, float y, float z,
                                           float radius);
void __cdecl SpacePopClearExclusionSpheres();

// Raises the attitudes between a new ship and the ships of the other side, SpacePop or not, to
// just above hostile. When g_SpacePopAttackClamp is off, only for a player with
// PLAYER_FLAG_MISSION_AREA.
void __cdecl SpacePopClampBlockAttitudes(CContentPlayerShip const* playerShip,
                                         ContentNpcShipParams const* params);
// outAtShip: the zones at the position that have a patrol path, and the smallest zone without
// one at a random place of the list. outNear and outAhead: the population_additive zones near
// the position and in view. When a zone at the position has density 0, *outBlocked is true and
// the other two lists are empty.
void __cdecl CollectSpacePopZones(CSystemInfo* system, SpaceObjPlacement const* placement,
                                  std::vector<SystemZone*>* outAtShip,
                                  std::vector<SystemZone*>* outNear,
                                  std::vector<SystemZone*>* outAhead, bool* outBlocked);

// True when the position is inside (or, without inside, outside) all of the spheres, or with
// all false at least one of them. Always true without a list.
bool __cdecl TestExclusionSpheres(Vector const& position,
                                  std::vector<SpacePopExclusionSphere> const* spheres,
                                  bool all, bool inside);
