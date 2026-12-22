// CStarSphere, the SunEffect: the glow, corona, lens flare and spines of a star, drawn for a
// star solar. Distinct from TexturePanels and from the skybox "star_sphere" perf option.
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

// Corona samples per ring: the rim ring around the centre and the interior ring.
constexpr int CORONA_SAMPLES_PER_RING = 12;
constexpr int CORONA_SLOT_COUNT = CORONA_SAMPLES_PER_RING + 1; // rim and centre
// The highest corona LOD; [lens_glow] gives a pixel threshold for each lower one.
constexpr int CORONA_MAX_LOD = 5;

// CStarSphere::Load's result.
enum StarLoadResult
{
    STAR_LOADED = 0,
    STAR_INI_NOT_OPENED = 1,
    STAR_NOT_FOUND = 2 // no [star] with the nickname
};

// The result of the [star_glow], [lens_glow], [lens_flare] and [spines] loaders.
enum StarSectionLoadResult
{
    STAR_SECTION_LOADED = 0,
    STAR_SECTION_NOT_LOADED = 1
};

// A [star_glow] record (star_glow and star_center): the shape name, scale, colours and alpha,
// and the shape resolved from the name.
struct StarGlowDesc
{
    char ShapeName[0x20] = {};
    float Scale = 1.0f;
    ColorRGB InnerColor = {1.0f, 1.0f, 1.0f};
    ColorRGB OuterColor = {1.0f, 1.0f, 1.0f};
    float Alpha = 1.0f;
    TexShape const* Shape = nullptr; // resolved from ShapeName on first use (UpdateIntensity)
    bool ShapeAlpha = false;         // the shape's texture has alpha

    // Parse [star_glow] nickname into this record from iniPath.
    StarSectionLoadResult LoadFromINI(char const* iniPath, char const* nickname);

    // The camera-basis oriented glow triangle fan (world vertices).
    void DrawBillboard(Vector const* pos, float scale, Vector const* right, Vector const* up,
                       float alpha);
};

// One corona sample of the lens glow: a screen offset around the sun, its UV, and the
// visibility alpha the occlusion pass (UpdateOcclusion) approaches.
struct SunCoronaSlot
{
    float x = 0.0f;
    float y = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
    float Alpha = 1.0f;
    bool Touched = false;   // set by the pass that updated Alpha this frame

    // The alpha approaches (1 - occlusion) * alphaScale, clamped to [0, 1].
    void ApproachAlpha(float occlusion, float stepUp, float stepDown, float alphaScale);
    // One corona vertex at the slot's offset and UV.
    void EmitVertex(float sx, float sy, float scale, ColorRGB const* rgb, float intensityMul) const;
};

// The SunEffect body a CStarSphere owns: the corona samples and the [lens_glow] keys.
struct SunEffectBody
{
private:
    // The centre (0) and the rim ring (1..12).
    SunCoronaSlot m_Slots[CORONA_SLOT_COUNT];
    // Between the centre and the rim, at interior_tween.
    SunCoronaSlot m_InteriorSlots[CORONA_SAMPLES_PER_RING];
    // The diagonal choice per interior quad (LOD >= 3).
    bool m_EdgeFlags[CORONA_SAMPLES_PER_RING];
    ColorRGB m_InnerColor = {1.0f, 1.0f, 1.0f};    // inner_color
    ColorRGB m_InteriorColor = {1.0f, 1.0f, 1.0f}; // inner / outer lerp by interior_tween
    ColorRGB m_OuterColor = {1.0f, 1.0f, 1.0f};    // outer_color
    float m_RadiusScale = 2.0f;          // radius_scale
    int m_LOD = 0;                       // 0..m_MaxLOD, from the pixel size
    int m_MaxLOD = CORONA_MAX_LOD;       // max_LOD
    int m_LODReduction = 0;              // from the SunEffect perf option
    char m_ShapeName[0x20] = {};         // shape
    TexShape const* m_Shape = nullptr;   // resolved on first draw
    bool m_ShapeAlpha = false;
    float m_GlowFadeIn = 0.25f;          // glow_fade_in_seconds
    float m_GlowFadeOut = 0.25f;         // glow_fade_out_seconds
    float m_InteriorTween = 0.5f;        // interior_tween
    float m_InteriorRayTween = 1.0f;     // interior_ray_tween
    int m_LODPixelThresholds[CORONA_MAX_LOD] = {8, 15, 25, 40, 60};

public:
    SunEffectBody();

    SunCoronaSlot const& GetSlot(int index) const { return m_Slots[index]; }
    SunCoronaSlot const& GetInteriorSlot(int index) const { return m_InteriorSlots[index]; }
    float GetRadiusScale() const { return m_RadiusScale; }
    int GetLOD() const { return m_LOD; }
    int GetMaxLOD() const { return m_MaxLOD; }
    void SetLODReduction(int lodReduction) { m_LODReduction = lodReduction; }
    float GetGlowFadeIn() const { return m_GlowFadeIn; }
    float GetGlowFadeOut() const { return m_GlowFadeOut; }
    float GetInteriorTween() const { return m_InteriorTween; }

    // ApproachAlpha(1.0f, stepUp, stepDown, 1.0f) on every rim slot, then every interior slot.
    void ApproachSlotAlphas(float stepUp, float stepDown);
    // Every rim and interior slot's alpha fades toward 0 with the two steps.
    void FadeSlotsToZero(double stepUp, double stepDown);

    // Parse [lens_glow] into m_SunBody.
    StarSectionLoadResult LensGlowLoadFromINI(char const* iniPath, char const* nickname);

    // Bake corona ring positions/UVs after lens_glow load.
    void BakeCorona();

    // The weighted corona alpha; the Draw stores 1 - it at m_CoronaOcclusion.
    float ComputeCoronaFactor();
    // Per-frame occlusion of the corona samples.
    void UpdateOcclusion(ICamera* cam, CStarSphere* sphere, float dt);
    // The corona / glow in Win3D.
    void DrawCorona(CStarSphere* sphere, float intensityMul);

private:
    // UpdateOcclusion's phases.
    void ChooseLOD(float pixelScale);
    void FillSkippedSamples(int rimStride, int interiorStride);
};

// A "bead" line of [lens_flare].
struct LensFlareBead
{
    float Along;             // position along the flare axis
    float Size;              // half size, times the clamped pixel scale
    ColorRGB Color;
    float Alpha;
};

// The lens flare of a star: textured quads along the line from the star to the screen centre,
// drawn in the order of their lines in the file.
class StarLensFlare
{
public:
    // Replace the beads by those of [lens_flare] nickname.
    StarSectionLoadResult LoadFromINI(char const* iniPath, char const* nickname);
    void Draw(ICamera* cam, CStarSphere* sphere, float intensityMul);

private:
    std::vector<LensFlareBead> m_Beads;
    char m_ShapeName[0x20] = {};       // shape
    TexShape const* m_Shape = nullptr; // resolved on first draw
    float m_MinRadius = 5.0f;          // min_radius (the pixel scale's floor)
    float m_MaxRadius = 800.0f;        // max_radius (its ceiling)
};

// A "spine" line of [spines]. Its index determines its direction, an angle of index * 2pi / count.
struct StarSpine
{
    float Cos;
    float Sin;
    float Length;            // times radius_scale at load
    float Width;             // times radius_scale at load
    ColorRGB InnerColor;     // the colour at the base
    ColorRGB OuterColor;     // the colour at the tip
    float Alpha;
};

// The spines of a star: strips from the star outwards, evenly spaced around it.
class StarSpines
{
public:
    // Replace the spines by those of [spines] nickname.
    StarSectionLoadResult LoadFromINI(char const* iniPath, char const* nickname);
    void Draw(CStarSphere* sphere, float intensityMul);
    // The length of the longest spine, 0 without spines.
    double GetMaxLength() const;

private:
    std::vector<StarSpine> m_Spines;
    char m_ShapeName[0x20] = {};       // shape
    TexShape const* m_Shape = nullptr; // resolved on first draw
    float m_MinRadius = 1.0f;          // min_radius (the pixel scale's floor)
    float m_MaxRadius = 1000.0f;       // max_radius (its ceiling)
};

struct IObjInspect;
struct CSpaceCamera;
struct CStarSphere;

// The star a star solar carries: glow, corona, lens flare and spines.
struct CStarSphere
{
    explicit CStarSphere(IObjInspect* owner);
    virtual ~CStarSphere();
    virtual StarLoadResult Load(char const* iniPath, char const* nickname);
    virtual void UpdateIntensity(float dt);
    virtual void DrawSimple(CSpaceCamera* camera);
    virtual void Draw(CSpaceCamera* camera, float dt);
    virtual void DrawFlare(CSpaceCamera* camera, float dt);
    virtual void DrawBillboard(CSpaceCamera* camera, float alpha, float radiusScale);

private:
    IObjInspect* m_Owner;              // borrowed solar IObjRW primary base
    float m_Radius = 1000.0f;
    std::unique_ptr<StarGlowDesc> m_StarCenter; // null without a star_center key
    StarGlowDesc m_StarGlow;
    SunEffectBody m_SunBody;           // lens_glow target
    StarLensFlare m_LensFlare;
    StarSpines m_Spines;
    float m_IntensityFadeIn = 1.0f;
    float m_IntensityFadeOut = 1.0f;
    float m_ZoneOcclusionFadeIn = 2.0f;
    float m_ZoneOcclusionFadeOut = 2.0f;
    float m_ZoneOcclusion = 0.0f;      // approaches ZoneOcclusionFactor
    float m_CoronaOcclusion = 0.0f;    // 1 - ComputeCoronaFactor, the hidden corona share
    float m_Dt = 0.0f;                 // UpdateIntensity stores dt
    float m_Intensity = 1.0f;
    Vector m_ViewPos = {0.0f, 0.0f, 0.0f}; // owner position in view space (Draw)
    float m_ScreenDepth = 0.0f;        // Project outZ
    float m_ScreenX = 0.0f;            // Project outX
    float m_ScreenY = 0.0f;            // Project outY
    float m_ScreenZFlat = 0.0f;        // forced 0 for 2D corona
    float m_PixelScale = 0.0f;         // znear·xscale / depth

public:
    IObjInspect* GetOwner() const { return m_Owner; }
    SunEffectBody* GetSunBody() { return &m_SunBody; }
    void SetZoneOcclusion(float zoneOcclusion) { m_ZoneOcclusion = zoneOcclusion; }
    float GetIntensity() const { return m_Intensity; }
    float GetScreenX() const { return m_ScreenX; }
    float GetScreenY() const { return m_ScreenY; }
    float GetScreenZFlat() const { return m_ScreenZFlat; }
    float GetPixelScale() const { return m_PixelScale; }

    // The owner's GetPosition copied into *out; returns out.
    Vector* GetOwnerPosition(Vector* out) const;

    // max(glow scale, centre scale or 0) * m_Radius.
    float MaxGlowScale() const;

private:
    // The zone occlusion factor Draw approaches, 0 or 1.
    float ZoneOcclusionFactor(void* cam);
    // Move m_ZoneOcclusion towards that factor by the frame's step.
    void UpdateZoneOcclusion(CSpaceCamera* cam);
};

// SunEffect perf quality. Draw/DrawFlare gate on > 0.
extern float g_SunEffectQuality;

// Whether a nebula between the camera and a sun, or the camera fully inside a nebula, hides the
// sun ([Sun] hidden_by_nebula of decomp_extended.ini, default true).
extern bool g_SunHiddenByNebula;

// Load the shapes of solar\\StarArch.ini.
void LoadSolarStarArchINI();
// Clear the StarArch ShapeDB; called by the space teardown (SpaceApp::Destroy).
void ClearSolarStarArchShapes();


// The live stars in the order of their creation. Walked by the cockpit env-fx passes and the
// field draw (SceneObjDraw.cpp), and by the SunEffect perf apply.
std::list<CStarSphere*> const& GetStarSphereList();
// A new CStarSphere for owner, appended to the list.
CStarSphere* StarSphereCreateListed(IObjInspect* owner);
// Destroy every star and empty the list.
void StarSphereDestroyAll();
