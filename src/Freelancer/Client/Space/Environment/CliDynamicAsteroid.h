// The dynamic asteroids of a field: places them around the camera and draws them.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "AsteroidMesh.h"
#include "Common/AsteroidSystem.h"
#include "Common/ColorRGB.h"
#include "X86Math/X86Math.h"

#include <vector>

class CCliDynamicAsteroidGameobj;
class INIReader;
struct CliAsteroid;
struct CSpaceCamera;

namespace Archetype
{
    struct CDynamicAsteroidArchetype;
}

// [DynamicAsteroids]: small asteroids that move around the camera. A rock that is left behind gets
// a new place ahead.
struct CliDynamicAsteroid
{
private:
    Universe::IZone* m_Zone = nullptr;
    CmnAsteroid::AsteroidField* m_CmnField;
    Archetype::CDynamicAsteroidArchetype* m_Arch = nullptr;
    // An entry is null until its rock is created. Empty while the rocks are switched off.
    std::vector<CCliDynamicAsteroidGameobj*> m_Slots;
    int m_CountINI = 10;                           // count
    float m_MaxVelocity = 50.0f;
    float m_MaxAngularVelocity = 5.0f;
    float m_PlacementRadius = 150.0f;
    float m_PlacementRadiusInner = 75.0f;
    Vector m_CameraPos = {0.0f, 0.0f, 0.0f};
    bool m_SpawnAllowed = false;                  // the point ahead of the camera is inside the
                                                  // zone, outside of exclusion zones and trade
                                                  // lanes
    bool m_AnyVisible = false;
    AsteroidMesh m_Mesh;
    ColorRGB m_TintedDiffuse = {1.0f, 1.0f, 1.0f};
    ColorRGB m_TintedAmbient = {1.0f, 1.0f, 1.0f};
    ColorRGB m_ColorShift = {1.0f, 1.0f, 1.0f};
    float m_DetailScale = 1.0f;                   // the share of count that exists

    // From count and the detail.
    void AllocateSlots();
    void LoadMesh();
    // The steps of Update.
    void UpdateSpawnAllowed(const Vector& centre, Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr);
    void PlaceInSlot(CCliDynamicAsteroidGameobj*& rock, const Vector& centre);
    void StartEffect(CCliDynamicAsteroidGameobj* go);

public:
    explicit CliDynamicAsteroid(CmnAsteroid::AsteroidField* cmnField);
    ~CliDynamicAsteroid();
    CliDynamicAsteroid(const CliDynamicAsteroid&) = delete;
    CliDynamicAsteroid& operator=(const CliDynamicAsteroid&) = delete;

    void SetZone(Universe::IZone* zone) { m_Zone = zone; }
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    const Vector& GetCameraPos() const { return m_CameraPos; }
    float GetDetailScale() const { return m_DetailScale; }
    void SetDetailScale(float detailScale) { m_DetailScale = detailScale; }

    // The rocks must be released before (ReleaseSlots).
    void ResizeSlots(float detailScale);

    void ParseINI(INIReader& reader);

    // From the colours of the field.
    void ApplyParentTints(const CliAsteroid* parent);

    // The object database deletes the rocks later.
    void ReleaseSlots();

    // Around a point ahead of the camera.
    void Update(CSpaceCamera* cam, float dt, Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr);

    // ambientDone: the field is already lit in this frame.
    void Draw(CSpaceCamera* cam, bool* ambientDone, CliAsteroid* field);

    // Without collisions.
    CCliDynamicAsteroidGameobj* Spawn();
};
