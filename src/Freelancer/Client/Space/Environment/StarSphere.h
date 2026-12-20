// CStarSphere, the SunEffect: the glow, corona, lens flare and spines of a star, drawn for a
// star solar. Distinct from TexturePanels and from the skybox "star_sphere" perf option.
//
// Retail: freelancer.exe, SunEffect / StarSphere; source path embedded:
// Client\space\StarSphere.h.

#pragma once

#include <cstddef>
#include "Common/ColorRGB.h"

#include "Math/Math3D.h"

struct ICamera;

struct TexShape;
struct CStarSphere;

// Corona samples per ring: the rim ring around the centre and the interior ring.
constexpr int CORONA_SAMPLES_PER_RING = 12;
constexpr int CORONA_SLOT_COUNT = CORONA_SAMPLES_PER_RING + 1; // rim and centre
// The highest corona LOD; [lens_glow] gives a pixel threshold for each lower one.
constexpr int CORONA_MAX_LOD = 5;

// The values of a lens flare "bead" line, in the order of the stored float[BEAD_VALUE_COUNT].
enum LensFlareBeadValue
{
    BEAD_ALONG,  // position along the flare axis
    BEAD_SIZE,   // half size, times the clamped pixel scale
    BEAD_RED,
    BEAD_GREEN,
    BEAD_BLUE,
    BEAD_ALPHA,
    BEAD_VALUE_COUNT
};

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
    unsigned ShapeLen;      // the bounded copy's returned length
    char ShapeName[0x20];
    float Scale;
    ColorRGB InnerColor;
    ColorRGB OuterColor;
    float Alpha;
    // The original has a dword here that the constructor and the load's initialisation zero;
    // nothing reads it.
    TexShape const* Shape; // resolved from ShapeName on first use (UpdateIntensity)
    unsigned char ShapeAlpha; // the shape's texture has alpha

    // Parse [star_glow] nickname into this record from iniPath. Returns 0 on ok.
    int LoadFromINI(char const* iniPath, char const* nickname);

    // Defined in StarSphere.cpp.
    void InitDefaults(unsigned char ownerTag);

    // The camera-basis oriented glow triangle fan (world vertices).
    void DrawBillboard(Vector const* pos, float scale, Vector const* right, Vector const* up,
                       float alpha);
};

// One corona sample of the lens glow: a screen offset around the sun, its UV, and the
// visibility alpha the occlusion pass (UpdateOcclusion) approaches.
struct SunCoronaSlot
{
    float x;
    float y;
    float u;
    float v;
    float Alpha;
    unsigned char Touched;  // set by the pass that updated Alpha this frame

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
    int m_EdgeFlags[CORONA_SAMPLES_PER_RING];
    ColorRGB m_InnerColor;               // inner_color
    ColorRGB m_InteriorColor;            // inner / outer lerp by interior_tween
    ColorRGB m_OuterColor;               // outer_color
    float m_RadiusScale;                 // radius_scale
    int m_LOD;                           // 0..m_MaxLOD, from the pixel size
    int m_MaxLOD;                        // max_LOD
    int m_LODReduction;                  // from the SunEffect perf option
    unsigned m_ShapeLen;
    char m_ShapeName[0x20];              // shape
    TexShape const* m_Shape;            // resolved on first draw
    unsigned char m_ShapeAlpha;
    float m_GlowFadeIn;                  // glow_fade_in_seconds
    float m_GlowFadeOut;                 // glow_fade_out_seconds
    float m_InteriorTween;               // interior_tween
    float m_InteriorRayTween;            // interior_ray_tween
    int m_LODPixelThresholds[CORONA_MAX_LOD];

public:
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

    // Parse [lens_glow] into m_SunBody. Returns 0 on ok.
    int LensGlowLoadFromINI(char const* iniPath, char const* nickname);

    // Bake corona ring positions/UVs after lens_glow load.
    int BakeCorona();

    SunEffectBody* Init();

    // The weighted corona alpha; the Draw stores 1 - it at m_CoronaOcclusion.
    float ComputeCoronaFactor();
    // Per-frame occlusion of the corona samples.
    void UpdateOcclusion(ICamera* cam, CStarSphere* sphere, float dt);
    // The corona / glow in Win3D.
    void DrawCorona(CStarSphere* sphere, float intensityMul);
};

// One element of the spines vector (stride 0x2c; PushSpine appends it). SpinesLoadFromINI
// reads the nine values of a "spine" line into +0x08..+0x28 and then sets the direction from
// the element's index; SpinesDraw reads them in this order.
struct StarSpine
{
    float Cos;               // +0x00 direction, cos(index * 2pi / count)
    float Sin;               // +0x04 direction, sin(...)
    float Length;            // +0x08 times radius_scale at load
    float Width;             // +0x0c times radius_scale at load
    ColorRGB InnerColor;     // +0x10 the colour at the base
    ColorRGB OuterColor;     // +0x1c the colour at the tip
    float Alpha;             // +0x28
};
static_assert(offsetof(StarSpine, Length) == 0x08, "spine length +0x08");
static_assert(offsetof(StarSpine, InnerColor) == 0x10, "spine inner colour +0x10");
static_assert(offsetof(StarSpine, OuterColor) == 0x1c, "spine outer colour +0x1c");
static_assert(offsetof(StarSpine, Alpha) == 0x28, "spine alpha +0x28");
static_assert(sizeof(StarSpine) == 0x2c, "spine element 0x2c");

// A StarSpine as floats, and the values of a "spine" line, which fill it from Length on.
constexpr int SPINE_FLOAT_COUNT = (int)(sizeof(StarSpine) / sizeof(float));
constexpr int SPINE_FIRST_INI_FLOAT = (int)(offsetof(StarSpine, Length) / sizeof(float));
constexpr int SPINE_INI_VALUE_COUNT = SPINE_FLOAT_COUNT - SPINE_FIRST_INI_FLOAT;

// Lens-flare / spines child. The load parsers fill the element ranges; the draws walk
// [begin, end). The lens flare keeps a vector of float[BEAD_VALUE_COUNT] bead pointers, the
// spines a vector of StarSpine records.
struct StarFXChild40
{
private:
    unsigned char m_AllocatorByte;
    union                        // vector begin
    {
        float** m_BeadBegin;       // lens flare: float[BEAD_VALUE_COUNT] bead pointers
        StarSpine* m_SpineBegin;   // spines
    };
    union                        // vector end
    {
        float** m_BeadEnd;
        StarSpine* m_SpineEnd;
    };
    union                        // vector capacity end
    {
        float** m_BeadCapacity;
        StarSpine* m_SpineCapacity;
    };
    unsigned m_ShapeLen;
    char m_ShapeName[0x20];        // shape
    TexShape const* m_Shape;      // resolved on first draw
    float m_MinRadius;             // min_radius (the pixel scale's floor)
    float m_MaxRadius;             // max_radius (its ceiling)

public:
    // Parse [lens_flare] into the lens-flare child. Returns 0 on ok.
    int LensFlareLoadFromINI(char const* iniPath, char const* nickname);

    // Parse [spines] into the spines child. Returns 0 on ok.
    int SpinesLoadFromINI(char const* iniPath, char const* nickname);

    // Defined in StarSphere.cpp.
    void LensFlareFree();

    // Defined in StarSphere.cpp.
    void SpinesFree();

    // The lens-flare quads (this = the lens-flare child).
    void LensFlareDraw(ICamera* cam, CStarSphere* sphere, float intensityMul);

    // The spine strips (this = the spines child; the camera is never read).
    void SpinesDraw(void* cam, CStarSphere* sphere, float intensityMul);

    StarSpine* GetSpineBegin() const { return m_SpineBegin; }
    StarSpine* GetSpineEnd() const { return m_SpineEnd; }

    // The lens-flare / spines child. The inline name past its first byte is not written.
    static StarFXChild40* Create(float minRadius, float maxRadius);

private:
    // Push a float[BEAD_VALUE_COUNT] bead into the bead pointer vector.
    void PushBead(float const values[BEAD_VALUE_COUNT]);
    // Append one StarSpine record, given as its floats.
    void PushSpine(float const elem[SPINE_FLOAT_COUNT]);
};


struct IObjInspect;
struct CSpaceCamera;
struct CStarSphere;

// The star a star solar carries: glow, corona, lens flare and spines.
struct CStarSphere
{
    explicit CStarSphere(IObjInspect* owner);
    virtual ~CStarSphere();
    virtual int Load(char const* iniPath, char const* nickname);
    virtual void UpdateIntensity(float dt);
    virtual void DrawSimple(CSpaceCamera* camera);
    virtual void Draw(CSpaceCamera* camera, float dt);
    virtual void DrawFlare(CSpaceCamera* camera, float dt);
    virtual void DrawBillboard(CSpaceCamera* camera, float alpha, float radiusScale);

private:
    IObjInspect* m_Owner;              // borrowed solar IObjRW primary base
    float m_Radius;                    // default 1000
    StarGlowDesc* m_StarCenter;
    StarGlowDesc* m_StarGlow;
    SunEffectBody* m_SunBody;         // lens_glow target
    StarFXChild40* m_LensFlare;
    StarFXChild40* m_Spines;
    float m_IntensityFadeIn;           // default 1
    float m_IntensityFadeOut;          // default 1
    float m_ZoneOcclusionFadeIn;       // default 2
    float m_ZoneOcclusionFadeOut;      // default 2
    // The original has a float here that the constructor sets to pi; nothing reads it.
    float m_ZoneOcclusion;             // approaches ZoneOcclusionFactor
    float m_CoronaOcclusion;           // 1 - ComputeCoronaFactor, the hidden corona share
    // The original has 0x24 bytes here that nothing writes or reads.
    float m_Dt;                       // UpdateIntensity stores dt
    float m_Intensity;                 // default 1
    Vector m_ViewPos;               // owner position in view space (Draw)
    // The original has a dword here that nothing writes or reads.
    float m_ScreenDepth;               // Project outZ
    float m_ScreenX;                   // Project outX
    float m_ScreenY;                   // Project outY
    float m_ScreenZFlat;               // forced 0 for 2D corona
    float m_PixelScale;                // znear·xscale / depth

public:
    IObjInspect* GetOwner() const { return m_Owner; }
    SunEffectBody* GetSunBody() const { return m_SunBody; }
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


// The live star list, a std::list<CStarSphere*>: allocator byte, head (the sentinel), size. Its
// static initializer allocates the self-linked sentinel and registers the exit cleanup, which
// frees every node and the sentinel.
struct StarSphereListNode
{
    StarSphereListNode* Next;
    StarSphereListNode* Prev;
    CStarSphere* Sphere;
};
struct StarSphereList
{
    unsigned char AllocatorByte;
    StarSphereListNode* Sentinel;
    int Count;
};

// The live star list. Walked by the cockpit env-fx passes and the field draw
// (SceneObjDraw.cpp), and by the SunEffect perf apply.
StarSphereList* GetStarSphereList();
// A new CStarSphere for owner, appended to the list; returns the list's last element.
CStarSphere* StarSphereCreateListed(IObjInspect* owner);
// The deleting destructor on every non-null element, then every node erased.
void StarSphereDestroyAll();
class Vector;
