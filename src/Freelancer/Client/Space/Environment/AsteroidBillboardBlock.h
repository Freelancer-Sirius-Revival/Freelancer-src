// The billboards of an asteroid field: rock pictures drawn beyond the real asteroids.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#pragma once

#include "Common/AsteroidSystem.h"
#include "Common/ColorRGB.h"
#include "X86Math/X86Math.h"

#include <vector>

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
    bool FlipU;                      // swaps the u coordinates, and selects the colour of the
                                     // corner
    bool FlipV;                      // swaps the v coordinates, and selects the colour of the
                                     // corner
    bool SwapAxes;                   // the base lies along up instead of right
    bool NegateApex;                 // the tip is on the other side
    float Phase;                      // 0 to 1; hidden when above m_DensityScale
};

// Corner: FlipU + 2 * FlipV.
struct AsteroidBillboardColors
{
    ColorRGB Center;
    ColorRGB Corner[4];
};

// [AsteroidBillboards]: rock pictures in a sphere ahead of the camera, beyond the real asteroids.
struct AsteroidBillboardBlock
{
private:
    // The field fills the block.
    friend struct CliAsteroid;

    float m_SphereRadius = 2500.0f;    // metres, from start_dist and the detail
    float m_SphereAhead = 4000.0f;     // metres from the camera to the centre of the sphere
    float m_StartDist = 1500.0f;       // start_dist
    std::vector<AsteroidBillboardRock> m_Rocks;
    int m_Count = 100;                 // count
    Universe::IZone* m_ZoneRef = nullptr;
    float m_DensityScale = 1.0f;       // 0 to 1; hides rocks with a higher Phase
    TexShape const* m_Shape = nullptr; // shape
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
    AsteroidBillboardColors ComputeLighting(Vector const& pos, Vector const& forward,
                                            Vector const& right) const;

    void Draw(CSpaceCamera* camera, Exclusion::CAsteroidExclusionZoneMgr* excl, Exclusion::ExcludeObjectType excludeType);
    // The steps of Draw.
    void DrawRocks(CSpaceCamera* camera, Vector const& right, Exclusion::CAsteroidExclusionZoneMgr* excl,
                   Exclusion::ExcludeObjectType excludeType);
    // blendCount: the number of rocks for the batch.
    void DrawBlendedRocks(Vector const& right, AsteroidBillboardColors const& colors, int blendCount);
    bool PlaceRock(AsteroidBillboardRock* rock, Vector const& farCenter, bool scatterAll,
                   Exclusion::CAsteroidExclusionZoneMgr* excl, Exclusion::ExcludeObjectType excludeType,
                   float& distSq);
    bool FadeRock(AsteroidBillboardRock* rock, Vector const& camPos, Vector const& forward, float distSq);

    // shapes: the shapes of the field.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // For the current detail.
    void EnsureRocks();
    // False when the camera is too far from the zone to see a rock.
    bool NearCamera(Vector const& camPos);
    // One triangle.
    void EmitRock(AsteroidBillboardRock const& rock, Vector const& right, ColorRGB const& cornerColor,
                  ColorRGB const& centerColor);
    // A rock at the farther depth is drawn fully, one before the nearer depth not at all.
    void SetFadePlanes(float a, float b);
    // From the colours of the field.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // 0 to 1. Builds the rocks again.
    void SetQuality(float detail);
};

// Turn up, the up axis the billboards of one block keep from frame to frame, square to the view
// axis of the camera and return their right axis. A camera that looks along up sets both to its
// own axes.
Vector UpdateBillboardAxes(Vector& up, Matrix const& cameraOrientation);
