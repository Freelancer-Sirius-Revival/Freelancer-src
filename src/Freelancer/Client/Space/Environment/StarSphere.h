// The star of a star solar: glow, corona, lens flare and spines.
//
// Retail: freelancer.exe, SunEffect / StarSphere; source path embedded:
// Client\space\StarSphere.h.

#pragma once

#include "Common/ColorRGB.h"
#include "Math/Math3D.h"

#include <list>
#include <memory>
#include <vector>

struct ICamera;

struct TexShape;
struct CStarSphere;

// The rim of the corona and the ring inside it have this many samples each.
constexpr int CORONA_SAMPLES_PER_RING = 12;
// The highest level of detail of the corona. A larger sun on the screen gets a higher level.
constexpr int CORONA_MAX_LOD = 5;

enum StarLoadResult
{
    STAR_LOADED = 0,
    STAR_INI_NOT_OPENED = 1,
    STAR_NOT_FOUND = 2 // no [star] with this nickname
};

enum StarSectionLoadResult
{
    STAR_SECTION_LOADED = 0,
    STAR_SECTION_NOT_LOADED = 1
};

// [star_glow], for the keys star_glow and star_center.
struct StarGlowDesc
{
    char ShapeName[0x20] = {};
    float Scale = 1.0f;
    ColorRGB InnerColor = {1.0f, 1.0f, 1.0f};
    ColorRGB OuterColor = {1.0f, 1.0f, 1.0f};
    float Alpha = 1.0f;
    const TexShape* Shape = nullptr; // null until the first use
    bool ShapeAlpha = false;         // the texture has an alpha channel

    // The first section with this nickname.
    StarSectionLoadResult LoadFromINI(const char* iniPath, const char* nickname);

    // right and up: the axes of the picture.
    void DrawBillboard(const Vector& pos, float scale, const Vector& right, const Vector& up,
                       float alpha);
};

// A sample of the corona: a point around the sun and how visible it is.
struct SunCoronaSlot
{
    float x = 0.0f;
    float y = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
    float Alpha = 1.0f;

    // Moves Alpha toward (1 - occlusion) * alphaScale. The steps are per frame.
    void ApproachAlpha(float occlusion, float stepUp, float stepDown, float alphaScale);
    void EmitVertex(float sx, float sy, float scale, const ColorRGB* rgb, float intensityMul) const;
};

// [lens_glow], the corona.
struct SunEffectBody
{
private:
    SunCoronaSlot m_Centre;
    SunCoronaSlot m_Rim[CORONA_SAMPLES_PER_RING];
    // Each at interior_tween of the way from the centre to the rim sample with the same index.
    SunCoronaSlot m_Interior[CORONA_SAMPLES_PER_RING];
    // Which diagonal divides the square between the interior ring and the rim.
    bool m_EdgeFlags[CORONA_SAMPLES_PER_RING];
    ColorRGB m_InnerColor = {1.0f, 1.0f, 1.0f};
    ColorRGB m_InteriorColor = {1.0f, 1.0f, 1.0f}; // between m_InnerColor and m_OuterColor
    ColorRGB m_OuterColor = {1.0f, 1.0f, 1.0f};
    float m_RadiusScale = 2.0f;
    int m_LOD = 0;                       // from the size on the screen
    int m_MaxLOD = CORONA_MAX_LOD;
    int m_LODReduction = 0;              // levels taken off by the option for sun effects
    char m_ShapeName[0x20] = {};
    const TexShape* m_Shape = nullptr;   // null until the first draw
    bool m_ShapeAlpha = false;
    float m_GlowFadeIn = 0.25f;
    float m_GlowFadeOut = 0.25f;
    float m_InteriorTween = 0.5f;
    float m_InteriorRayTween = 1.0f;
    int m_LODPixelThresholds[CORONA_MAX_LOD] = {8, 15, 25, 40, 60};

public:
    SunEffectBody();

    const SunCoronaSlot& GetCentre() const { return m_Centre; }
    const SunCoronaSlot& GetRimSlot(int index) const { return m_Rim[index]; }
    const SunCoronaSlot& GetInteriorSlot(int index) const { return m_Interior[index]; }
    float GetRadiusScale() const { return m_RadiusScale; }
    int GetLOD() const { return m_LOD; }
    int GetMaxLOD() const { return m_MaxLOD; }
    void SetLODReduction(int lodReduction) { m_LODReduction = lodReduction; }
    float GetGlowFadeIn() const { return m_GlowFadeIn; }
    float GetGlowFadeOut() const { return m_GlowFadeOut; }
    float GetInteriorTween() const { return m_InteriorTween; }

    // The steps are per frame.
    void FadeSlotsToZero(float stepUp, float stepDown);

    // [lens_glow]
    StarSectionLoadResult LensGlowLoadFromINI(const char* iniPath, const char* nickname);

    // The places and texture coordinates of the samples. After the section is read.
    void BakeCorona();

    // The visible share of the corona, 0 to 1.
    float ComputeCoronaFactor() const;
    // Tests with rays which samples are hidden.
    void UpdateOcclusion(ICamera* cam, const CStarSphere* sphere, float dt);
    void DrawCorona(const CStarSphere* sphere, float intensityMul);

private:
    // The steps of UpdateOcclusion.
    void ChooseLOD(float pixelScale);
    void FillSkippedSamples(int rimStride, int interiorStride);
};

// bead of [lens_flare]
struct LensFlareBead
{
    float Along;             // along the line from the sun through the centre of the screen
    float Size;
    ColorRGB Color;
    float Alpha;
};

// [lens_flare]: pictures on the line from the star through the centre of the screen.
class StarLensFlare
{
public:
    // Replaces the beads.
    StarSectionLoadResult LoadFromINI(const char* iniPath, const char* nickname);
    void Draw(const ICamera* cam, const CStarSphere* sphere, float intensityMul);

private:
    std::vector<LensFlareBead> m_Beads;
    char m_ShapeName[0x20] = {};
    const TexShape* m_Shape = nullptr; // null until the first draw
    float m_MinRadius = 5.0f;
    float m_MaxRadius = 800.0f;
};

// spine of [spines]. The index gives the direction: index * 2 pi / count.
struct StarSpine
{
    float Cos;
    float Sin;
    float Length;            // radius_scale included
    float Width;             // radius_scale included
    ColorRGB InnerColor;     // near the star
    ColorRGB OuterColor;     // at the tip
    float Alpha;
};

// [spines]: rays around the star with equal angles between them.
class StarSpines
{
public:
    // Replaces the spines.
    StarSectionLoadResult LoadFromINI(const char* iniPath, const char* nickname);
    void Draw(CStarSphere* sphere, float intensityMul);
    // 0 without spines.
    float GetMaxLength() const;

private:
    std::vector<StarSpine> m_Spines;
    char m_ShapeName[0x20] = {};
    const TexShape* m_Shape = nullptr; // null until the first draw
    float m_MinRadius = 1.0f;
    float m_MaxRadius = 1000.0f;
};

struct IObjInspect;
struct CSpaceCamera;
struct CStarSphere;

// [star]
struct CStarSphere
{
    explicit CStarSphere(IObjInspect* owner);
    virtual ~CStarSphere();
    virtual StarLoadResult Load(const char* iniPath, const char* nickname);
    virtual void UpdateIntensity(float dt);
    virtual void DrawSimple(CSpaceCamera* camera);
    virtual void Draw(CSpaceCamera* camera, float dt);
    virtual void DrawFlare(CSpaceCamera* camera, float dt);
    virtual void DrawBillboard(CSpaceCamera* camera, float alpha, float radiusScale);

private:
    IObjInspect* m_Owner;              // the solar, not owned
    float m_Radius = 1000.0f;
    std::unique_ptr<StarGlowDesc> m_StarCenter; // null without star_center
    StarGlowDesc m_StarGlow;
    SunEffectBody m_SunBody;
    StarLensFlare m_LensFlare;
    StarSpines m_Spines;
    float m_IntensityFadeIn = 1.0f;
    float m_IntensityFadeOut = 1.0f;
    float m_ZoneOcclusionFadeIn = 2.0f;
    float m_ZoneOcclusionFadeOut = 2.0f;
    float m_ZoneOcclusion = 0.0f;      // 0 to 1: hidden by a nebula, an asteroid field or a trade
                                       // lane
    float m_CoronaOcclusion = 0.0f;    // 0 to 1: the hidden share of the corona
    float m_Dt = 0.0f;                 // seconds of this frame
    float m_Intensity = 1.0f;
    Vector m_ViewPos = {0.0f, 0.0f, 0.0f}; // the place of the solar in the frame of the camera
    float m_ScreenDepth = 0.0f;        // metres in front of the camera
    float m_ScreenX = 0.0f;            // pixels
    float m_ScreenY = 0.0f;            // pixels
    float m_ScreenZFlat = 0.0f;        // always 0
    float m_PixelScale = 0.0f;         // pixels per metre at the sun

public:
    IObjInspect* GetOwner() const { return m_Owner; }
    SunEffectBody* GetSunBody() { return &m_SunBody; }
    void SetZoneOcclusion(float zoneOcclusion) { m_ZoneOcclusion = zoneOcclusion; }
    float GetIntensity() const { return m_Intensity; }
    float GetScreenX() const { return m_ScreenX; }
    float GetScreenY() const { return m_ScreenY; }
    float GetScreenZFlat() const { return m_ScreenZFlat; }
    float GetPixelScale() const { return m_PixelScale; }

    Vector* GetOwnerPosition(Vector* out) const;

    // The larger of the glow and the centre, in metres.
    float MaxGlowScale() const;

private:
    // 0 or 1.
    float ZoneOcclusionFactor(void* cam);
    // Moves m_ZoneOcclusion toward ZoneOcclusionFactor.
    void UpdateZoneOcclusion(CSpaceCamera* cam);
};

// The option for sun effects. At 0 the corona, the spines and the lens flare are not drawn.
extern float g_SunEffectQuality;

// [Sun] hidden_by_nebula: a nebula in front of the sun hides it, and so does a nebula the camera is
// fully inside.
extern bool g_SunHiddenByNebula;

// The shapes of solar\StarArch.ini.
void LoadSolarStarArchINI();
// When space is left.
void ClearSolarStarArchShapes();

// In the order of their creation.
const std::list<CStarSphere*>& GetStarSphereList();
// owner: the solar.
CStarSphere* StarSphereCreateListed(IObjInspect* owner);
void StarSphereDestroyAll();
