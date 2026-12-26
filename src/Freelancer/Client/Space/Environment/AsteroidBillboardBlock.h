// The billboards of an asteroid field: rock pictures drawn beyond the real asteroids.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#pragma once

#include "Common/AsteroidSystem.h"
#include "Common/ColorRGB.h"
#include "X86Math/X86Math.h"

#include <vector>

class BillboardBatch;
class INIReader;
struct CSpaceCamera;
class ShapeDB;
struct TexShape;

// A rock of the billboards.
struct AsteroidBillboardRock
{
    Vector Pos;
    float HalfSize;
    float Alpha;
    bool Visible;
    int TextureSide;                 // 0 to 3: the side of the texture at the base, and the
                                     // colour of the corners
    bool SwapAxes;                   // the base lies along right instead of up
    bool NegateApex;                 // the tip is on the other side
    float Phase;                      // 0 to 1; hidden when above m_DensityScale
};

// Corner: by the TextureSide of the rock.
struct AsteroidBillboardColors
{
    ColorRGB Center;
    ColorRGB Corner[4];
};

// [AsteroidBillboards]: rock pictures in a sphere ahead of the camera, beyond the real asteroids.
struct AsteroidBillboardBlock
{
private:
    float m_SphereRadius = 2500.0f;    // metres, from start_dist and the detail
    float m_SphereAhead = 4000.0f;     // metres from the camera to the centre of the sphere
    float m_StartDist = 1500.0f;       // start_dist
    std::vector<AsteroidBillboardRock> m_Rocks;
    int m_Count = 100;                 // count
    const Universe::IZone* m_Zone = nullptr;
    float m_DensityScale = 1.0f;       // 0 to 1; hides rocks with a higher Phase
    const TexShape* m_Shape = nullptr; // shape
    float m_SizeMin = 500.0f;
    float m_SizeMax = 100.0f;
    float m_SphereFadeWidth = 700.0f;  // metres, the shell of the sphere in which the rocks fade
    float m_FadeDistPercent = 0.3f;    // fade_dist_percent
    Vector m_Up = {0.0f, 1.0f, 0.0f};  // kept from frame to frame, so that the rocks do not roll
                                        // with the camera
    float m_NearFadeEnd = 2000.0f;     // a rock at this depth is drawn fully
    float m_NearFadeStart = 1500.0f;   // a closer rock is hidden
    int m_MaxLights = 4;
    ColorRGB m_TintedDiffuse = {1.0f, 1.0f, 1.0f};
    ColorRGB m_TintedAmbient = {1.0f, 1.0f, 1.0f};
    ColorRGB m_ColorShift = {1.0f, 1.0f, 1.0f}; // color_shift
    float m_AmbientIntensity = 1.0f;
    float m_CountScale = 1.0f;
    float m_StartDistScale = 1.0f;
    bool m_Parsed = false;             // ParseINI has read the section

public:
    // From the ambient light and up to m_MaxLights directional lights near pos.
    AsteroidBillboardColors ComputeLighting(const Vector& pos, const Vector& forward,
                                            const Vector& right) const;

    void Draw(CSpaceCamera* camera, Exclusion::CAsteroidExclusionZoneMgr* excl);

    void SetZone(const Universe::IZone* zone) { m_Zone = zone; }
    // The exclusion zones can ask for more rocks than the field. m_DensityScale hides the surplus
    // outside of them.
    void RaiseCount(Exclusion::CAsteroidExclusionZoneMgr* excl);
    // shapes: the shapes of the field.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // For the current detail.
    void EnsureRocks();
    // False when the camera is too far from the zone to see a rock.
    bool NearCamera(const Vector& camPos) const;
    // A rock at the farther depth is drawn fully, one before the nearer depth not at all.
    void SetFadePlanes(float a, float b);
    // From the colours of the field.
    void ApplyTints(const ColorRGB* diffuse, const ColorRGB* ambient);
    // 0 to 1. Builds the rocks again.
    void SetQuality(float detail);

private:
    // The steps of Draw.
    void DrawRocks(CSpaceCamera* camera, const Vector& right, Exclusion::CAsteroidExclusionZoneMgr* excl);
    bool PlaceRock(AsteroidBillboardRock& rock, const Vector& farCenter, bool scatterAll,
                   Exclusion::CAsteroidExclusionZoneMgr* excl) const;
    bool IsPlaceAllowed(const AsteroidBillboardRock& rock, Exclusion::CAsteroidExclusionZoneMgr* excl) const;
    void FadeRock(AsteroidBillboardRock& rock, const Vector& camPos, const Vector& forward,
                  const Vector& farCenter) const;
    void EmitRock(BillboardBatch& batch, const AsteroidBillboardRock& rock, const Vector& right,
                  const AsteroidBillboardColors& colors) const;
};

// Turn up, the up axis the billboards of one block keep from frame to frame, square to the view
// axis of the camera and return their right axis. A camera that looks along up sets both to its
// own axes.
Vector UpdateBillboardAxes(Vector& up, const Matrix& cameraOrientation);
