// The real asteroids of a field, in cubes around the camera.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "Space/Objects/GameObj.h"
#include "Common/AsteroidSystem.h"
#include "Common/Csys.h"

#include <map>

struct CliAsteroid;

// m_WatchListed: the asteroid explodes when a ship touches it.
class CCliMedAsteroidGameobj : public CClientGameobj
{
public:
    CCliMedAsteroidGameobj();

    // False when the asteroid does not exist.
    bool Find(WorldObjectID const& id) override;
    // An asteroid that explodes on contact does so when a ship touches it.
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* subObjID,
                               CClientGameobj const* other, void const* otherSubObjID) override;
    // An asteroid that explodes on contact is reported with SPBadLandsObjCollision, in multiplayer
    // only for objects of the local player.
    void ReportCollisionToServer(ClientCollisionRecord const* contact, void const* subObjID,
                                 CClientGameobj const* other, void const* otherSubObjID) override;
    // Once. The process of the explosion archetype must be PROCESS_NONE.
    void Explode(Vector const* pos) override;
};

// A cube of the field and its asteroids.
struct CliAsteroidCube
{
    CliAsteroidCube() = default;
    CliAsteroidCube(CliAsteroidCube const& other) = default;
    // The object database deletes the asteroids later.
    ~CliAsteroidCube();

    CliAsteroidCube& operator=(CliAsteroidCube const&) = delete;

    // An active cube creates the asteroid, an inactive one removes it.
    void ApplyEvent(CmnAsteroid::AsteroidMarker const* event);

    unsigned long CubeID = 0;
    Matrix Orient = {};
    Vector Pos = {};
    // By asteroid id.
    std::map<unsigned long, CCliMedAsteroidGameobj*> Asteroids;
};

// By cube id.
typedef std::map<unsigned long, CliAsteroidCube> CliAsteroidCubeMap;
