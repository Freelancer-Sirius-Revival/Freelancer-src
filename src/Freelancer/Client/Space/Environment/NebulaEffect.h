// The nebula with its clouds, its lightning and the pictures around it.
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp.

#pragma once

#include "Common/ExclusionZoneMgr.h"
#include "Space/Effects/EffectBase.h"
#include "Common/Universe.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/ColorRGB.h"

#include <cstddef>
#include <list>
#include <map>
#include <memory>
#include <vector>

struct TexShape;
struct ICamera;
class INIReader;
struct CGameLight;
struct CSpaceCamera;

// The pictures of [Clouds] (puff_shape, puff_weights) or of [Exterior] (shape, shape_weights).
class NebulaShapes
{
public:
    // Without shapes. The weights of new shapes are 1.
    void Clear();
    bool IsFull() const { return m_Count == CAPACITY; }
    // shape can be null.
    void Add(TexShape* shape) { m_Shapes[m_Count++] = shape; }
    // For the shapes read so far.
    void ReadWeights(INIReader& reader);
    // To a sum of 1.
    void NormalizeWeights();

    int GetCount() const { return m_Count; }
    // Null for a shape that was not found, and without shapes.
    TexShape* GetShape(int index) const { return m_Shapes[index]; }
    // The shape for fraction, which is 0 to 1; -1 when the weights have no valid sum.
    int Pick(float fraction) const;

private:
    static const int CAPACITY = 8;
    TexShape* m_Shapes[CAPACITY] = {};
    float m_Weights[CAPACITY] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    int m_Count = 0;
};

// [Lightning]
constexpr int LIGHTNING_SEGMENT_COUNT = 8;

// A cloud picture of [Clouds]. The lightning is used only with a positive lightning_duration.
struct NebulaCloudPuff
{
    Vector Position = {};
    ColorRGB Color = {};      // between puff_colora and puff_colorb
    float Size = 0.0f;        // metres
    int ShapeIndex = 0;       // in m_PuffShapes
    Vector LightningAnchor = {}; // where the lightning started
    Vector LightningDir = {};    // from the puff to the light, 5 metres
    float LightningTimer = -1.0f; // seconds; negative until the next flash
    float LightningFlash = 0.0f; // brightness in this frame
    Vector Velocity = {};     // metres per second
    bool Active = false;
    bool Hidden = false;
    float ViewDepth = 0.0f;   // the distance along the view at the last draw, for the sorting

    void Fill(Vector const& sample, float scale, ColorRGB const& colorA,
              ColorRGB const& colorB, NebulaShapes const& shapes);
};

// A [Clouds] section of a nebula or a planetary ring.
struct NebulaClouds
{
private:
    std::vector<NebulaCloudPuff> m_Puffs;        // the farthest first
    int m_PuffCountINI = 0;                      // puff_count
    float m_DetailCountScale = 1.0f;
    int m_PuffBudget = 0;                        // this many are visible
    int m_ActiveCount = 0;
    NebulaShapes m_PuffShapes;                    // puff_shape
    // Kept from frame to frame, so that the puffs do not roll with the camera.
    Vector m_Up = Normalize({1.0f, 1.0f, 0.0f});
    ColorRGB m_PuffColorA = {1.0f, 1.0f, 1.0f};  // puff_colora
    ColorRGB m_PuffColorB = {1.0f, 1.0f, 1.0f};  // puff_colorb
    ColorRGB m_LightningColor = {1.0f, 1.0f, 1.0f}; // lightning_color
    float m_LightningGap = 0.0f;                 // lightning_gap
    float m_LightningDuration = 0.0f;            // lightning_duration
    float m_PuffRadius = 50.0f;                  // puff_radius
    float m_DetailRadiusScale = 1.0f;            // from the detail level (SetDetail)
    float m_PuffDrift = 0.0f;                    // puff_drift
    float m_PuffMaxAlpha = 0.75f;                // puff_max_alpha
    float m_CentreAhead = 0.0f;                  // metres from the camera to the centre of the
                                                 // cloud sphere
    float m_NearFadeReach = 0.0f;
    float m_MaxDistance = 1500.0f;               // max_distance
    Universe::IZoneImmersion const* m_Owner = nullptr; // the zone of the nebula or the planetary
                                                       // ring
    float m_LightningIntensity = 1.0f;           // lightning_intensity
    float m_Fade = 0.0f;                         // 0 to 1
    float m_NearFadeStart = 50.0f;               // near_fade_distance
    float m_NearFadeEnd = 100.0f;
    bool m_Loaded = false;                      // the section is read
    Vector m_Centre = {};                        // ahead of the camera
    float m_CloudRadius = 0.0f;                  // metres, from max_distance and puff_radius
    float m_FullVisibility = 0.1f;               // from this visibility on the clouds are fully
                                                 // drawn
    float m_BudgetVisibility = 0.3f;             // from this visibility on all puffs are used
    float m_AcceptVisibility = 0.3f;             // from this visibility on a puff may lie outside
                                                 // the zone
    bool m_DisableLightningFlash = false;        // disable_lightning_flash

public:
    float GetPuffRadius() const { return m_PuffRadius; }
    float GetMaxDistance() const { return m_MaxDistance; }
    void SetOwner(Universe::IZoneImmersion const* owner) { m_Owner = owner; }
    void SetFullVisibility(float fullVisibility) { m_FullVisibility = fullVisibility; }
    void SetBudgetVisibility(float budgetVisibility) { m_BudgetVisibility = budgetVisibility; }
    void SetAcceptVisibility(float acceptVisibility) { m_AcceptVisibility = acceptVisibility; }

    // [Clouds]. Once. shapes: the shapes of the owner.
    void ParseINI(class INIReader& reader, ShapeDB* shapes);
    // 0 to 1. Without new puffs.
    void SetDetail(float detail);
    // 0 to 1. With new puffs.
    void ApplyDetail(float detail);
    // All puffs get a new place. exclusionMgr can be null.
    void RegenExcluded(Exclusion::CNebulaExclusionZoneMgr* exclusionMgr);

    // visibility: 0 to 1, how far the camera is inside. exclusionMgr may be null.
    void Update(ICamera const* camera, float dt, float visibility,
                Exclusion::CNebulaExclusionZoneMgr* exclusionMgr);

    // exclusionMgr can be null.
    void DrawClouds(CSpaceCamera const* camera, Exclusion::CNebulaExclusionZoneMgr* exclusionMgr);

private:
    void ComputeNearFadeReach();
    // The steps of Update.
    void SortPuffsByDepth();
    bool RespawnPuff(NebulaCloudPuff* puff, float visibility,
                     Exclusion::CNebulaExclusionZoneMgr* exclusionMgr);
    void UpdatePuffLightning(NebulaCloudPuff* puff, ICamera const* camera, float dt);
    float PuffAlpha(Vector const& centre) const;
    // The colour of the vertices of a puff.
    unsigned PuffDiffuse(NebulaCloudPuff const& puff, float alpha, bool hasAlpha) const;
    // New puffs, once the section is read.
    void RebuildBits();
};

struct NebulaZoneShell;
// By the CreateID of the mesh name.
typedef std::map<unsigned, std::unique_ptr<NebulaZoneShell>> NebulaZoneShellMap;

struct INebula
{
    virtual void Load(char const* filePath, char const* zoneName) = 0;
    virtual void Shutdown() = 0;
    virtual void Update(CSpaceCamera const* camera, float dt) = 0;
    virtual void DrawFogOverlay(CSpaceCamera* camera) = 0;
    virtual void DrawFogShell(CSpaceCamera* camera) = 0;
    virtual void DrawExteriorBitsPass(CSpaceCamera* camera) = 0;
    virtual void DrawExclusionShell(CSpaceCamera* camera) = 0;
    virtual void DrawCloudsPanels(CSpaceCamera const* camera) = 0;
    virtual float ZoneExteriorFactor(Vector const* camPos) = 0;
    virtual float GetInsideFade() const = 0;
    virtual float GetSunBurnthroughIntensity() const = 0;
    virtual float GetSunBurnthroughScaler() const = 0;
    virtual float* CopyFogRGB(float* outRGB3) = 0;
    virtual ColorRGB* FillFogRGB(ColorRGB* outRGB3) = 0;
    virtual float GetFogStart() const = 0;
    virtual float FogFactor(Vector const* camPos) = 0;
    virtual float GetFogEnd() const = 0;
    virtual float FogFarClamp(float drawFar) = 0;
    virtual unsigned char const* GetAmbientBytes() const = 0;
    virtual Universe::IZone* GetZone() const = 0;
    virtual float GetZoneCenterRadius(float* outPos3) = 0;
    virtual void Detail(float detailLevel) = 0;
    virtual ~INebula() {}
};

// A picture on the surface of the zone.
struct NebulaExteriorBit
{
    Vector Offset;
    float Radius;
    TexShape* Shape;
    Vector Axis;    // square to the view
};

// A part of a lightning bolt.
struct NebulaLightningSegment
{
    Vector a;
    Vector b;
    float const* UVs;   // indices 2 to 5 are used
};

// [Lightning]
struct NebulaLightning
{
    float Timer = 0.0f;                    // seconds; negative until the flash, and never advanced
    float Intensity = 0.0f;
    ColorRGB Color = {};
    float Gap = 0.0f;
    float Size = 0.0f;
    float Duration = 0.0f;
    TextureRef const* Texture = nullptr;  // never set
    NebulaLightningSegment Segments[LIGHTNING_SEGMENT_COUNT] = {};
    int SegmentAge[LIGHTNING_SEGMENT_COUNT] = {}; // a segment is drawn up to
                                                  // LIGHTNING_SEGMENT_MAX_AGE
    Universe::IZone* Zone = nullptr;
    bool Active = false;

    void LoadINI(class INIReader& reader);
    // Before the shapes are released.
    void Disable();
    void Draw(ICamera* camera);
};

struct CNebulaEffect : INebula
{
    CNebulaEffect();
    void Load(char const* filePath, char const* zoneName) override;
    void Shutdown() override;
    void Update(CSpaceCamera const* camera, float dt) override;
    void DrawFogOverlay(CSpaceCamera* camera) override;
    void DrawFogShell(CSpaceCamera* camera) override;
    void DrawExteriorBitsPass(CSpaceCamera* camera) override;
    void DrawExclusionShell(CSpaceCamera* camera) override;
    void DrawCloudsPanels(CSpaceCamera const* camera) override;
    float ZoneExteriorFactor(Vector const* camPos) override;
    float GetInsideFade() const override;
    float GetSunBurnthroughIntensity() const override;
    float GetSunBurnthroughScaler() const override;
    float* CopyFogRGB(float* outRGB3) override;
    ColorRGB* FillFogRGB(ColorRGB* outRGB3) override;
    float GetFogStart() const override;
    float FogFactor(Vector const* camPos) override;
    float GetFogEnd() const override;
    float FogFarClamp(float drawFar) override;
    unsigned char const* GetAmbientBytes() const override;
    Universe::IZone* GetZone() const override;
    float GetZoneCenterRadius(float* outPos3) override;
    void Detail(float detailLevel) override;
    ~CNebulaEffect() override;

private:
    ShapeDB m_Shapes;
    float m_FrameDelta;
    Universe::IZone* m_Zone;
    Exclusion::NebulaExclusionZone* m_ActiveExclusionZone;
    float m_ExclusionImmersion;                        // of the camera
    bool m_HasExclusionShell;
    NebulaZoneShell* m_ActiveExclusionShell;
    std::unique_ptr<Exclusion::CNebulaExclusionZoneMgr> m_ExclusionMgr;
    NebulaZoneShellMap m_ZoneShells;
    bool m_ReachPending = true;                       // the exclusion zones do not know the reach
                                                      // of the clouds yet
    float m_ExclusionSortTimer;
    float m_ExteriorSortTimer;
    float m_ExteriorOrientTimer;
    TexShape* m_FillShape;                            // [Exterior] fill_shape
    NebulaShapes m_ExteriorShapes;                    // [Exterior] shape
    float m_BitRadius;                                 // [Exterior] bit_radius
    ColorRGB m_ExteriorColor;                          // [Exterior] color
    float m_Opacity = 0.75f;                           // [Exterior] opacity
    float m_BitAlpha = 0.75f;                          // m_Opacity for the current detail
    int m_PlaneSlices = 1;                             // [Exterior] plane_slices
    int m_MinBits;                                     // [Exterior] min_bits
    int m_MaxBits;                                     // [Exterior] max_bits
    float m_BitRadiusMin;                              // factors for m_BitRadius
    float m_BitRadiusMax;
    float m_EquatorBias;                               // 1 - [Exterior] equator_bias
    float m_MoveBitPercent;                            // [Exterior] move_bit_percent
    bool m_CullBackBits;                              // pictures on the far side of the zone are
                                                      // not drawn
    std::vector<NebulaExteriorBit> m_ExteriorBits;
    std::list<NebulaClouds> m_Clouds;                  // [Clouds]
    NebulaLightning m_Lightning;
    float m_BackLightningGap;                          // [BackgroundLightning] gap
    float m_BackLightningDuration;                     // [BackgroundLightning] duration
    float m_BackLightningTimer;
    ColorRGB m_BackLightningColor;                     // [BackgroundLightning] color
    float m_BackLightningIntensity;                    // [BackgroundLightning] intensity
    bool m_BackLightningFlash;                        // a flash is visible
    CGameLight* m_DynamicLight;                        // null without [DynamicLightning]
    float m_DynLightningGap;                           // [DynamicLightning] gap
    float m_DynLightningDuration;                      // [DynamicLightning] duration
    float m_DynLightningTimer;
    ColorRGB m_DynLightningColor;                      // [DynamicLightning] color
    float m_DynAmbientIntensity;                       // [DynamicLightning] ambient_intensity
    float m_DynIntensityIncrease;                      // [DynamicLightning] intensity_increase
    float m_InsideFade;                                // 0 outside, 1 when the camera is the fog
                                                       // distance inside the zone
    float m_FogDistance = 10000.0f;                     // [Fog] distance
    float m_FogNear = 0.0f;                             // [Fog] near
    ColorRGB m_FogColor;                               // [Fog] color
    float m_FogStart = 0.0f;                           // metres from the camera
    float m_FogEnd = 0.0f;
    float m_MaxCloudsReach;                            // metres
    bool m_FullOverlayDrawn = false;                  // for the full fog
    float m_FogFarMin;                                 // the draw distance does not get smaller, in
                                                       // metres
    bool m_FlagLoaded;
    float m_SunBurnthroughIntensity;                   // [NebulaLight] sun_burnthrough_intensity
    float m_SunBurnthroughScaler;                      // [NebulaLight] sun_burnthrough_scaler
    bool m_HasAmbient;
    unsigned char m_Ambient[3] = {};                   // [NebulaLight] ambient

public:
    void Rebuild();

    // Turns the pictures toward the camera.
    void OrientExteriorBits(Vector const& camPos);

    // Two crossing fog sheets with fill_shape.
    void DrawFillSheets(Vector const& camPos);

    // The pictures around the zone.
    void DrawExteriorBits(CSpaceCamera* camera);

private:
    // The dynamic lightning.
    void AmbientTick(Vector const* camPos3);
    // On the surface of the zone, in the direction of point, a little inside.
    void PlaceBit(NebulaExteriorBit* bit, Vector const& point) const;
    void RandomizeBit(NebulaExteriorBit* bit, float scale) const;
    // The farthest first.
    void SortExteriorBits(Vector const& camPos, Vector const& zonePos);
    // The fades of DrawExteriorBits, 0 to 1.
    float ExteriorEdgeFade() const;
    float ExteriorFacingFade(NebulaExteriorBit const& bit, Vector const& toCam, float edgeFade) const;

    // The steps of Update.
    void UpdateCloudsReach();
    float UpdateInsideFade(Vector const& camPos);
    void UpdateActiveExclusionZone(Vector const& camPos);

    // The sections of the file.
    void ParseExteriorSection(INIReader& reader);
    void ParseFogSection(INIReader& reader);
    void ParseBackgroundLightningSection(INIReader& reader);
    void ParseDynamicLightningSection(INIReader& reader);
    void ParseNebulaLightSection(INIReader& reader);
    void ParseExclusionZonesSection(INIReader& reader);
    // [DynamicLightning]
    void CreateDynamicLight();
};

CNebulaEffect* NebulaCreate();
void NebulaDestroy(CNebulaEffect* nebula);

// 0 to 1. For all nebulae of the system.
void NebulaApplyGlobalDetail(float detail);

// rgb3: 0 to 1. fogStart and fogEnd in metres.
void FogApplyColorAndRange(float const* rgb3, float fogStart, float fogEnd);
