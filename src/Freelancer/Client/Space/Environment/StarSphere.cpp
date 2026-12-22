// The star: the sun effect (glow, corona, lens flare and spines) a star solar carries, the
// star archetype ini, and the list of live star spheres.
//
// The classes are declared in StarSphere.h.
//
// Retail: freelancer.exe, SunEffect / StarSphere.

#include "StarSphere.h"

#include "DALib/DALib.h"
#include "CliAsteroid.h"
#include "NebulaEffect.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIColor.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/DecompExtended.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Core/GameOptions.h"
#include "Core/Globals.h"
#include "Render/PixelFormat.h"
#include "Space/PlayerBehavior.h"
#include "Render/IRenderPipeline.h"
#include "Render/RenderPipeline.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "StarSys.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

constexpr float TINY_FADE = 1.0e-7f; // Load clamp for zero fades
constexpr float SPINE_BLEND = 0.8f;

// Written by the SunEffect perf apply.
float g_SunEffectQuality = 0.0f;

// Whether a nebula between the camera and a sun, or the camera fully inside a nebula, hides the
// sun.
bool g_SunHiddenByNebula = true;

// Constants local to this file.
namespace
{
    // The most hits SunRayIsOccluded asks of a sun ray.
    constexpr int SUN_RAY_MAX_HITS = 6;
    // A hit hides the sun when its on-screen radius exceeds this share of the sun's.
    constexpr float SUN_OCCLUDER_SIZE_SHARE = 0.65f;
    // An occluder's view depth is taken no nearer than this.
    constexpr float SUN_OCCLUDER_MAX_VIEW_Z = -0.1f;

    // Up to this corona LOD only the rim is sampled; from CORONA_INTERIOR_LOD on the interior
    // ring as well.
    constexpr int CORONA_RIM_ONLY_MAX_LOD = 2;
    constexpr int CORONA_INTERIOR_LOD = CORONA_RIM_ONLY_MAX_LOD + 1;
    // The last slot of the interior ring.
    constexpr int CORONA_LAST_INTERIOR_SLOT = CORONA_SAMPLES_PER_RING - 1;
    // The corona's on-screen margin in pixels is at least this.
    constexpr float CORONA_MIN_SCREEN_MARGIN = 50.0f;
    // ComputeCoronaFactor: the centre sample's weight against the rim's, and with the interior
    // ring against both rings.
    constexpr float CORONA_CENTRE_WEIGHT = 0.2f;
    constexpr float CORONA_RIM_WEIGHT = 0.8f;
    constexpr float CORONA_CENTRE_WEIGHT_INTERIOR = 0.1f;
    constexpr float CORONA_RINGS_WEIGHT_INTERIOR = 0.9f;
    // A corona sample above this alpha counts as opaque, below CORONA_CLEAR_ALPHA as clear.
    constexpr float CORONA_OPAQUE_ALPHA = 0.999f;
    constexpr float CORONA_CLEAR_ALPHA = 0.001f;

    // The lens flare beads fade out within this share of the viewport width of its centre.
    constexpr float FLARE_FADE_RADIUS_SHARE = 0.1f;
    // The flare axis is this many times the vector from the sun to the viewport centre.
    constexpr float FLARE_AXIS_SCALE = 3.0f;

    // The sun's view depth is taken no smaller than this.
    constexpr float MIN_SUN_SCREEN_DEPTH = 0.1f;
    // With the corona and the spines off screen, the corona fades as if this many seconds
    // passed each frame.
    constexpr float OFFSCREEN_CORONA_FADE_SECONDS = 5.0f;
} // namespace

// Helpers local to this file.
namespace
{
    // The lens flare's size factor while nothing hides the sun (DrawFlare), the flare beads'
    // alpha factor away from the screen centre (StarLensFlare::Draw), and whether a trade lane or an
    // asteroid field hides the sun (ZoneOcclusionFactor).
    double s_FlareScale = 1.0;
    float s_FlareAlpha = 1.0f;
    bool s_SunHiddenInTradeLane = true;
    bool s_SunHiddenByAsteroidField = true;

    const DecompExtended::Key SUN_KEYS[] = {
        DecompExtended::Double("Sun", "flare_scale", &s_FlareScale, 1.0,
                             DecompExtended::SIDE_CLIENT, "factor",
                             "Size factor of a sun's lens flare while nothing hides the sun; "
                             "a nebula, an asteroid field or a trade lane that hides it takes "
                             "up to 1 off it, so above 1 part of the flare stays.")
            .AtLeast(0.0),
        DecompExtended::Float("Sun", "flare_alpha", &s_FlareAlpha, 1.0f,
                            DecompExtended::SIDE_CLIENT, "factor",
                            "Alpha factor of the lens flare's beads while the sun is away from "
                            "the screen centre; near the centre they fade out.")
            .AtLeast(0.0),
        DecompExtended::Bool("Sun", "hidden_in_tradelane", &s_SunHiddenInTradeLane, true,
                           DecompExtended::SIDE_CLIENT,
                           "A sun's glow, spines and lens flare fade out while the player "
                           "travels in a trade lane."),
        DecompExtended::Bool("Sun", "hidden_by_nebula", &g_SunHiddenByNebula, true,
                           DecompExtended::SIDE_CLIENT,
                           "A sun's glow, spines and lens flare fade out while a nebula lies "
                           "between the camera and the sun, and go out while the camera is "
                           "deep inside a nebula."),
        DecompExtended::Bool("Sun", "hidden_by_asteroid_field", &s_SunHiddenByAsteroidField,
                           true, DecompExtended::SIDE_CLIENT,
                           "A sun's glow, spines and lens flare fade out while an asteroid "
                           "field lies between the camera and the sun."),
    };

    DecompExtended::Registration s_SunKeysRegistration(SUN_KEYS);

    // SunRayIsOccluded's RayHit buffer.
    PhySys::RayHit s_SunRayHits[SUN_RAY_MAX_HITS];

    // ZoneOcclusionFactor's nebula arm: walk the StarSys nebula list; each nebula's GetZone
    // gives its zone, and the zone's Intersect(cam, sun, &hit) decides. Stops at the first hit.
    bool StarSysNebulaSegmentHits(Vector const* from3, Vector const* to3)
    {
        Vector start{};
        start = *from3;
        Vector end{};
        end = *to3;
        Vector hit{};

        if (!g_SunHiddenByNebula)
            return false;
        for (CNebulaEffect* const nebula : StarSysNebulaList())
        {
            Universe::IZone* const zone = nebula->GetZone();
            if (zone->Intersect(start, end, hit))
                return true;
        }
        return false;
    }

    // Move the reader to the first section with the header whose nickname key matches (without case);
    // the next ReadValue reads the line after the nickname. False when there is none.
    bool FindStarSection(INIReader& reader, char const* header, char const* nickname)
    {
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader(header))
                continue;
            while (reader.ReadValue())
            {
                if (!reader.IsValue("nickname"))
                    continue;
                char const* nick = reader.GetValueString();
                if (nick != nullptr && _stricmp(nick, nickname) == 0)
                    return true;
                break;
            }
        }
        return false;
    }

    // Open the file and call readKey(reader) for every line after the nickname of the first
    // section with that header and nickname.
    template <typename ReadKeyType>
    StarSectionLoadResult LoadStarSection(char const* iniPath, char const* header,
                                          char const* nickname, ReadKeyType readKey)
    {
        if (iniPath == nullptr || nickname == nullptr)
            return STAR_SECTION_NOT_LOADED;

        INIReader reader;
        if (!reader.Open(iniPath, false))
            return STAR_SECTION_NOT_LOADED;

        bool const found = FindStarSection(reader, header, nickname);
        if (found)
        {
            while (reader.ReadValue())
                readKey(reader);
        }
        reader.Close();
        return found ? STAR_SECTION_LOADED : STAR_SECTION_NOT_LOADED;
    }

    // The value of a "shape" line, cut to the buffer; empty without a value.
    template <size_t SIZE>
    void ReadShapeName(INIReader& reader, char (&outName)[SIZE])
    {
        char const* const name = reader.GetValueString();
        if (name == nullptr)
            outName[0] = '\0';
        else
            CopyBoundedString(outName, SIZE, name);
    }

    // How many slots apart the corona samples of the rim and of the interior ring are at a LOD; 14
    // samples only the first slot.
    void GetCoronaStrides(int lod, int& outRimStride, int& outInteriorStride)
    {
        outRimStride = 14;
        outInteriorStride = 14;
        switch (lod)
        {
        case 1:
            outRimStride = 4;
            break;
        case 2:
            outRimStride = 2;
            break;
        case 3:
            outRimStride = 2;
            outInteriorStride = 2;
            break;
        case 4:
            outRimStride = 1;
            outInteriorStride = 2;
            break;
        case 5:
            outRimStride = 1;
            outInteriorStride = 1;
            break;
        default:
            break;
        }
    }
} // namespace

    // ------------------------------------------------------------------ helpers

    // The alpha flag both probe sites write (DrawCorona into m_ShapeAlpha, UpdateIntensity into
    // the glow descriptor's ShapeAlpha): cleared, the format seeded with
    // PixelFormatFromD3D(D3DFMT_UNKNOWN);
    // with a shape, the pipeline's GetTextureFormat on its frame-0 handle, and only a 0 result
    // sets the flag -- ids 10..14 have alpha, any other id takes PixelFormatGetDesc(id)'s
    // HasAlpha byte.
    bool ProbeShapeAlpha(TexShape const* shape)
    {
        bool hasAlpha = false;
        int format = PixelFormatFromD3D(D3DFMT_UNKNOWN);
        if (shape == nullptr)
            return hasAlpha;

        IRenderPipeline* const pipe = DALib::g_Pipeline;
        if (pipe->GetTextureFormat(shape->GetGPUHandle(0), &format) == 0)
        {
            if (format >= TEXTURE_FORMAT_DXT1 && format <= TEXTURE_FORMAT_DXT5)
                hasAlpha = true;
            else
                hasAlpha = (PixelFormatGetDesc(format)->HasAlpha & 0xff) != 0;
        }
        return hasAlpha;
    }

    TexShape const* ResolveNamedShape(char const* name, TexShape const** cacheSlot,
                                       bool* alphaFlagSlot)
    {
        // ShapeDB path used by UpdateIntensity, DrawCorona and the draws of flare and spines: every
        // site tests only the cache slot, then keys the find on the owner's inline name buffer
        // as it is -- no null or empty-name test, so an empty name still reaches the ShapeDB miss
        // warning. The found record is cached and its format alpha probed into *alphaFlagSlot.
        if (*cacheSlot != nullptr)
            return *cacheSlot;
        TexShape const* const shape = g_StarSphereShapeDB.Find(name);
        *cacheSlot = shape;
        if (alphaFlagSlot != nullptr)
            *alphaFlagSlot = ProbeShapeAlpha(shape);
        return shape;
    }

    void ResolveGlowDescShape(StarGlowDesc* desc)
    {
        // UpdateIntensity's lookup, once per descriptor: when Shape is still null, look
        // ShapeName up, store the shape in Shape and the alpha probe in ShapeAlpha.
        ResolveNamedShape(desc->ShapeName, &desc->Shape, &desc->ShapeAlpha);
    }

    float ApproachFloat(float current, float target, float stepUp, float stepDown)
    {
        // Shared approach used by UpdateIntensity / Draw m_ZoneOcclusion /
        // SunCoronaSlot::ApproachAlpha.
        if (target > current)
        {
            current += stepUp;
            if (current > target)
                current = target;
        }
        else if (target < current)
        {
            current -= stepDown;
            if (current < target)
                current = target;
        }
        return current;
    }

    // Per-corona-slot alpha approach toward (1-occlusion)*alphaScale.
    // Retail: 0x00512460
    void SunCoronaSlot::ApproachAlpha(float occlusion, float stepUp, float stepDown, float alphaScale)
    {
        Touched = true;
        float target = (1.0f - occlusion) * alphaScale;
        Alpha = std::clamp(ApproachFloat(Alpha, target, stepUp, stepDown), 0.0f, 1.0f);
    }

    void SunEffectBody::FadeSlotsToZero(float stepUp, float stepDown)
    {
        for (SunCoronaSlot& slot : m_Slots)
            slot.ApproachAlpha(1.0f, stepUp, stepDown, 1.0f);
        for (SunCoronaSlot& slot : m_InteriorSlots)
            slot.ApproachAlpha(1.0f, stepUp, stepDown, 1.0f);
    }

    // Weighted corona alpha → Draw stores 1−result at m_CoronaOcclusion.
    // Retail: 0x0050f2a0
    float SunEffectBody::ComputeCoronaFactor()
    {
        int const lod = m_LOD;
        float const center = m_Slots[0].Alpha;
        if (lod == 0)
            return center;
        float sum = 0.0f;
        for (int i = 1; i < CORONA_SLOT_COUNT; ++i)
            sum += m_Slots[i].Alpha;
        if (lod < CORONA_INTERIOR_LOD)
            return center * CORONA_CENTRE_WEIGHT +
                   sum * (1.0f / CORONA_SAMPLES_PER_RING) * CORONA_RIM_WEIGHT;
        for (int i = 0; i < CORONA_SAMPLES_PER_RING; ++i)
            sum += m_InteriorSlots[i].Alpha;
        return center * CORONA_CENTRE_WEIGHT_INTERIOR +
               sum * (1.0f / (2 * CORONA_SAMPLES_PER_RING)) * CORONA_RINGS_WEIGHT_INTERIOR;
    }

// Zone occlusion factor for the Draw, 0 or 1. The player's tradelane state first, then the
// segment camera -> sun against every nebula zone and every asteroid field zone; the first hit
// gives 1.
// Retail: 0x00511b90
float CStarSphere::ZoneOcclusionFactor(void* cam)
{
    // A player using a tradelane returns 1.0f (with s_SunHiddenInTradeLane).
    IObjRW* const playerRw = GetPlayerObjRW();
    if (s_SunHiddenInTradeLane && playerRw != nullptr)
    {
        bool usingTradelane = false;
        playerRw->IsUsingTradelane(&usingTradelane);
        if (usingTradelane)
            return 1.0f;
    }

    // Camera position copied.
    Vector const* const camPosPtr = static_cast<ICamera*>(cam)->GetPosition();
    Vector camPos = {camPosPtr->x, camPosPtr->y, camPosPtr->z};

    // Owner position copied.
    Vector const& sunPosRef = m_Owner->GetPosition();
    Vector sunPos = {sunPosRef.x, sunPosRef.y, sunPosRef.z};

    // The nebula arm; a hit skips the asteroid arm.
    if (StarSysNebulaSegmentHits(&camPos, &sunPos))
        return 1.0f;

    // The asteroid field list; each field's zone Intersect(cam, sun, &hit), read unchecked. The
    // walk stops at the first hit. Without s_SunHiddenByAsteroidField no field hides the sun.
    if (!s_SunHiddenByAsteroidField)
        return 0.0f;
    struct AsteroidHitCtx
    {
        float const* From;
        float const* To;
        bool Hit;
    };
    AsteroidHitCtx ctx = {&camPos.x, &sunPos.x, false};
    CliAsteroidForEach(
        [](CliAsteroid* field, void* raw) {
            AsteroidHitCtx* hitCtx = static_cast<AsteroidHitCtx*>(raw);
            if (hitCtx->Hit)
                return;
            Vector start{};
            start = {hitCtx->From[0], hitCtx->From[1], hitCtx->From[2]};
            Vector end{};
            end = {hitCtx->To[0], hitCtx->To[1], hitCtx->To[2]};
            Vector hit{};
            if (field->Zone->Intersect(start, end, hit))
                hitCtx->Hit = true;
        },
        &ctx);
    if (ctx.Hit)
        return 1.0f;
    return 0.0f;
}

    // The CObject an owner record exposes (inlined twice in SunRayIsOccluded).
    CObject* SunRayOwnerObject(void* record)
    {
        if (record == nullptr)
            return nullptr;
        return static_cast<IObjInspectImpl*>(record)->GetCObject();
    }

    // Is the ray from -> to blocked by something big enough on screen?
    // Retail: 0x0050c750
    bool SunRayIsOccluded(CStarSphere* sphere, Vector const* from, Vector const* to,
                          ICamera* cam)
    {
        // The sun's own solar is excluded when it is a CLASS_SOLAR.
        CObject* excludeOwn = nullptr;
        {
            CObject* const own = SunRayOwnerObject(sphere->GetOwner());
            if (own != nullptr && IsObjectClass(own, CObject::CLASS_SOLAR))
                excludeOwn = own;
        }

        // From the cockpit the player's ship is excluded too, when it is a CLASS_OBJECT.
        CObject* excludePlayer = nullptr;
        if (IsFirstPersonCameraCurrent())
        {
            CObject* const player = SunRayOwnerObject(GetPlayerObjRW());
            if (player != nullptr && IsObjectClass(player, CObject::CLASS_OBJECT))
                excludePlayer = player;
        }

        // FindRayCollisions into s_SunRayHits.
        int const count =
            PhySys::FindRayCollisions(StarSysGetActiveSystemID(), *from, *to, s_SunRayHits,
                                      SUN_RAY_MAX_HITS);

        float const threshold = sphere->GetPixelScale() * SUN_OCCLUDER_SIZE_SHARE;

        for (int index = 0; index < count; ++index)
        {
            PhySys::RayHit const& hit = s_SunRayHits[index];
            CObject* const obj = hit.Object;

            // Skip a hit on a shield part (CObject::IsShieldPart's scan).
            unsigned const partID = hit.PartID;
            if (obj->IsShieldPart(partID))
                continue;

            if (obj == excludeOwn || obj == excludePlayer)
                continue;

            // The object's centre into view space.
            float const radius = obj->GetRadius();
            ICamera* const camera = cam;
            Transform const* const view = camera->GetViewTransform();
            Vector const viewPos = TransformPoint(*view, obj->GetPosition());

            // z <= SUN_OCCLUDER_MAX_VIEW_Z, or unordered, is kept.
            float z = viewPos.z;
            if (z > SUN_OCCLUDER_MAX_VIEW_Z)
                z = SUN_OCCLUDER_MAX_VIEW_Z;

            // Occluded only on an ordered size > threshold.
            float const xScaleOverNear = (float)camera->GetXScaleOverNear();
            float const zNear = camera->GetZNear();
            float const size = zNear * xScaleOverNear * (-1.0f / z) * radius;
            if (size > threshold)
                return true;
        }
        return false;
    }

    // Whether a point is inside the screen widened by the margin on every side.
    bool SunSampleOnScreen(float sx, float sy, float margin, int width, int height)
    {
        return sx > -margin && sx < (float)width + margin && sy > -margin &&
               sy < (float)height + margin;
    }

    // Whether the ray from the camera through the screen point is blocked within dist.
    bool SunSampleRayBlocked(CStarSphere* sphere, ICamera* camera, Vector const& camPos,
                             float dist, float sx, float sy)
    {
        Vector dir;
        camera->Unproject(&dir, sx, sy);
        Vector const to = camPos + Normalize(dir) * dist;
        return SunRayIsOccluded(sphere, &camPos, &to, camera);
    }

    // The alpha of a skipped corona sample between two others: nearer to the smaller one.
    float CoronaBlendPair(float own, float neighbour)
    {
        return std::min<float>(own, neighbour) * 0.7f + std::max<float>(own, neighbour) * 0.3f;
    }

    // The corona LOD from the sun's size on screen.
    void SunEffectBody::ChooseLOD(float pixelScale)
    {
        // The first LOD whose pixel threshold is above the pixel scale, else CORONA_MAX_LOD.
        int lod = 0;
        while (lod < CORONA_MAX_LOD && (float)m_LODPixelThresholds[lod] <= pixelScale)
            ++lod;
        m_LOD = std::min<int>(std::max<int>(lod - m_LODReduction, 0), m_MaxLOD);
    }

    // Give the slots that were not sampled this frame values from their sampled neighbours.
    void SunEffectBody::FillSkippedSamples(int rimStride, int interiorStride)
    {
        // LOD 0 copies the main alpha into all 12 rim slots; a LOD outside 1..4 leaves the slots.
        int const lodPost = m_LOD;
        if (lodPost == 0)
        {
            float const mainValue = m_Slots[0].Alpha;
            for (int i = 1; i < CORONA_SLOT_COUNT; ++i)
                m_Slots[i].Alpha = mainValue;
            return;
        }
        if (lodPost < 0 || lodPost > 4)
            return;

        // While the rim stride > 1, the skipped rim samples are filled halfway: dst slot i + half,
        // src slot i, the neighbour slot i + stride wrapped past 12; the stride then halves.
        if (rimStride > 1)
        {
            int stride = rimStride;
            do
            {
                int const half = stride / 2;
                for (int i = 1; i < CORONA_SLOT_COUNT;)
                {
                    int const next = i + stride;
                    int const neighbourSlot =
                        next > CORONA_SAMPLES_PER_RING ? next - CORONA_SAMPLES_PER_RING : next;
                    float const neighbour = m_Slots[neighbourSlot].Alpha;
                    m_Slots[i + half].Alpha = CoronaBlendPair(m_Slots[i].Alpha, neighbour);
                    i = next;
                }
                stride = half;
            } while (stride > 1);
        }

        // At LOD 2 every other interior sample is halfway between its rim sample and the centre.
        if (m_LOD == 2)
        {
            for (int j = 0; j < CORONA_SAMPLES_PER_RING; j += 2)
                m_InteriorSlots[j].Alpha = (m_Slots[j + 1].Alpha + m_Slots[0].Alpha) * 0.5f;
        }

        // Only LOD 3/4 with an interior stride > 1 go on; the interior ring's skipped samples are
        // filled like the rim ones, from slot 0, wrap past 11.
        if (m_LOD <= CORONA_RIM_ONLY_MAX_LOD)
            return;
        if (interiorStride <= 1)
            return;
        int stride = interiorStride;
        do
        {
            int const half = stride / 2;
            for (int i = 0; i < CORONA_SAMPLES_PER_RING;)
            {
                int const next = i + stride;
                int const neighbourSlot =
                    next > CORONA_LAST_INTERIOR_SLOT ? next - CORONA_SAMPLES_PER_RING : next;
                float const neighbour = m_InteriorSlots[neighbourSlot].Alpha;
                m_InteriorSlots[i + half].Alpha =
                    CoronaBlendPair(m_InteriorSlots[i].Alpha, neighbour);
                i = next;
            }
            stride = half;
        } while (stride > 1);
    }

    // Per-frame occlusion of the corona samples. The centre slot 0 and the rim ring 1..12 are
    // m_Slots, the interior ring 0..11 m_InteriorSlots.
    // Retail: 0x0050da20
    void SunEffectBody::UpdateOcclusion(ICamera* cam, CStarSphere* sphere, float dt)
    {
        float const stepUp = dt / m_GlowFadeIn;
        float const stepDown = dt / m_GlowFadeOut;

        // Viewport W = r - l + 1, H = b - t + 1.
        int const* const vp = cam->GetViewport();
        int const width = vp[2] - vp[0] + 1;
        int const height = vp[3] - vp[1] + 1;
        float const screenX = sphere->GetScreenX();
        float const screenY = sphere->GetScreenY();
        float const pixelScale = sphere->GetPixelScale();

        // Touched flags cleared -- rim and interior slot i for i = 0..11, then rim slot 12.
        for (int i = 0; i < CORONA_SAMPLES_PER_RING; ++i)
        {
            m_Slots[i].Touched = false;
            m_InteriorSlots[i].Touched = false;
        }
        m_Slots[CORONA_SAMPLES_PER_RING].Touched = false;

        ChooseLOD(pixelScale);

        float const margin =
            std::max<float>(pixelScale * m_RadiusScale, CORONA_MIN_SCREEN_MARGIN);
        Vector const& camPos = *cam->GetPosition();
        float const dist = Length(sphere->GetOwner()->GetPosition() - camPos);

        // Cast a ray through the slot's screen position, radius pixels per unit of its offset. The
        // alpha approaches visibleAlpha, or 0 when the sample is blocked or off screen.
        auto const sampleSlot = [&](SunCoronaSlot& slot, float radius, float visibleAlpha)
        {
            float const sx = slot.x * radius + screenX;
            float const sy = slot.y * radius + screenY;
            bool const hidden = !SunSampleOnScreen(sx, sy, margin, width, height) ||
                                SunSampleRayBlocked(sphere, cam, camPos, dist, sx, sy);
            slot.ApproachAlpha(hidden ? 1.0f : 0.0f, stepUp, stepDown, visibleAlpha);
        };
        sampleSlot(m_Slots[0], pixelScale, 1.0f);

        int rimStride = 0;
        int interiorStride = 0;
        GetCoronaStrides(m_LOD, rimStride, interiorStride);

        // The interior ring is sampled from slot 0, the rim from slot 1. A hidden sample further in
        // halves the alpha of a visible one: the centre that of the interior ring, and the
        // interior slot, or below CORONA_INTERIOR_LOD the centre, that of the rim slot.
        float const centreFactor = (m_Slots[0].Alpha + 1.0f) * 0.5f;
        if (m_LOD >= CORONA_INTERIOR_LOD)
        {
            for (int i = 0; i < CORONA_SAMPLES_PER_RING; i += interiorStride)
                sampleSlot(m_InteriorSlots[i], pixelScale * m_InteriorRayTween, centreFactor);
        }
        if (m_LOD > 0)
        {
            for (int i = 1; i < CORONA_SLOT_COUNT; i += rimStride)
            {
                float const factor = m_LOD >= CORONA_INTERIOR_LOD
                                         ? (m_InteriorSlots[i - 1].Alpha + 1.0f) * 0.5f
                                         : centreFactor;
                sampleSlot(m_Slots[i], pixelScale, factor);
            }
        }

        FillSkippedSamples(rimStride, interiorStride);
    }

    // The range a corona sample's alpha is in.
    enum CoronaAlphaBand
    {
        CORONA_ALPHA_CLEAR = -1,      // below CORONA_CLEAR_ALPHA
        CORONA_ALPHA_INTERMEDIATE = 0,
        CORONA_ALPHA_OPAQUE = 1       // above CORONA_OPAQUE_ALPHA
    };

    // Classify a sample as opaque, transparent or intermediate to choose a quad diagonal.
    CoronaAlphaBand CoronaAlphaSignBand(float v)
    {
        if (v > CORONA_OPAQUE_ALPHA)
            return CORONA_ALPHA_OPAQUE;
        if (v < CORONA_CLEAR_ALPHA)
            return CORONA_ALPHA_CLEAR;
        return CORONA_ALPHA_INTERMEDIATE;
    }

    // One corona vertex at the slot's offset and UV.
    // Retail: 0x0050f230
    void SunCoronaSlot::EmitVertex(float sx, float sy, float scale, ColorRGB const* rgb,
                                   float intensityMul) const
    {
        Win3DColor4f(rgb->r, rgb->g, rgb->b, 0.5f * Alpha * intensityMul);
        Win3DTexCoord2f(u, v);
        Win3DVertex3f(scale * x + sx, scale * y + sy, 0.0f);
    }

    // Corona/glow via Win3D. LOD<3 fan + LOD≥3 triangle adjacency + outer fan.
    // Retail: 0x0050e6f0
    void SunEffectBody::DrawCorona(CStarSphere* sphere, float intensityMul)
    {
        TexShape const** shapeSlot = &m_Shape;
        bool* alphaFlag = &m_ShapeAlpha;
        char const* shapeName = m_ShapeName;
        TexShape const* shape = ResolveNamedShape(shapeName, shapeSlot, alphaFlag);
        if (shape == nullptr)
            return;

        int const blendSrc = *alphaFlag ? WIN3D_BLEND_SRC_ALPHA : WIN3D_BLEND_ONE;
        Win3DSetBlendFunc(blendSrc, WIN3D_BLEND_ONE);

        float const scale = m_RadiusScale * sphere->GetPixelScale();
        float const cx = sphere->GetScreenX();
        float const cy = sphere->GetScreenY();
        int const lod = m_LOD;
        ColorRGB const* const centerRGB = &m_InnerColor;
        ColorRGB const* const midRGB = &m_InteriorColor;
        ColorRGB const* const outerRGB = &m_OuterColor;
        // The centre is Slots[0], the ring slots k = 1..12 Slots[k], the mid ring slots
        // i = 0..11 m_InteriorSlots[i].
        SunCoronaSlot const* const centre = &m_Slots[0];

        if (lod < CORONA_INTERIOR_LOD)
        {
            // The shape's texture bound, a fan: the centre in the centre colour, ring slots
            // 1 .. CORONA_SLOT_COUNT - 1 and slot 1 again in the outer colour.
            Win3DBindTexture(shape->GetGPUHandle(0));
            Win3DBegin(WIN3D_TRIANGLE_FAN);
            centre->EmitVertex(cx, cy, scale, centerRGB, intensityMul);
            for (int index = 1; index < CORONA_SLOT_COUNT; ++index)
                m_Slots[index].EmitVertex(cx, cy, scale, outerRGB, intensityMul);
            m_Slots[1].EmitVertex(cx, cy, scale, outerRGB, intensityMul);
            Win3DEnd();
        }
        else
        {
            // The shape's texture bound, triangles for every mid slot. For mid slot i: A = i + 1 (0 past 11) in the mid ring, B = i + 1
            // and C = i + 2 (1 past 12) in the outer ring; the edge flag m_EdgeFlags[i] picks the
            // diagonal.
            Win3DBindTexture(shape->GetGPUHandle(0));
            Win3DBegin(WIN3D_TRIANGLES);
            for (int index = 0; index < CORONA_SAMPLES_PER_RING; ++index)
            {
                int const local = index + 1;
                int const slotA = (local <= CORONA_LAST_INTERIOR_SLOT) ? local : local - CORONA_SAMPLES_PER_RING;
                int const slotB = (local <= CORONA_SAMPLES_PER_RING) ? local : local - CORONA_SAMPLES_PER_RING;
                int const slotC = (local + 1 <= CORONA_SAMPLES_PER_RING)
                                      ? local + 1
                                      : local + 1 - CORONA_SAMPLES_PER_RING;
                SunCoronaSlot const* const mid = &m_InteriorSlots[index];
                SunCoronaSlot const* const midA = &m_InteriorSlots[slotA];
                SunCoronaSlot const* const ringB = &m_Slots[slotB];
                SunCoronaSlot const* const ringC = &m_Slots[slotC];
                bool* const edgeFlag = &m_EdgeFlags[index];

                // Alpha bands (unordered counts as intermediate) of mid i and mid A;
                // equal -> the bands of ring B and ring C decide instead. Where they differ:
                // the first opaque clears the flag, the first clear sets it, the second opaque
                // sets it, the second clear clears it; equal pairs keep the flag.
                CoronaAlphaBand const bandMid = CoronaAlphaSignBand(mid->Alpha);
                CoronaAlphaBand const bandMidA = CoronaAlphaSignBand(midA->Alpha);
                CoronaAlphaBand first = bandMid;
                CoronaAlphaBand second = bandMidA;
                if (bandMid == bandMidA)
                {
                    first = CoronaAlphaSignBand(ringB->Alpha);
                    second = CoronaAlphaSignBand(ringC->Alpha);
                }
                if (first != second)
                {
                    if (first == CORONA_ALPHA_OPAQUE)
                        *edgeFlag = false;
                    else if (first == CORONA_ALPHA_CLEAR)
                        *edgeFlag = true;
                    else if (second == CORONA_ALPHA_OPAQUE)
                        *edgeFlag = true;
                    else if (second == CORONA_ALPHA_CLEAR)
                        *edgeFlag = false;
                }

                // Flag clear -> (mid A, mid i, ring B) (mid A, ring B,
                // ring C); otherwise (mid A, mid i, ring C) (mid i, ring B, ring C). Mid slots
                // in the mid colour, ring slots in the outer colour.
                if (!*edgeFlag)
                {
                    midA->EmitVertex(cx, cy, scale, midRGB, intensityMul);
                    mid->EmitVertex(cx, cy, scale, midRGB, intensityMul);
                    ringB->EmitVertex(cx, cy, scale, outerRGB, intensityMul);
                    midA->EmitVertex(cx, cy, scale, midRGB, intensityMul);
                    ringB->EmitVertex(cx, cy, scale, outerRGB, intensityMul);
                    ringC->EmitVertex(cx, cy, scale, outerRGB, intensityMul);
                }
                else
                {
                    midA->EmitVertex(cx, cy, scale, midRGB, intensityMul);
                    mid->EmitVertex(cx, cy, scale, midRGB, intensityMul);
                    ringC->EmitVertex(cx, cy, scale, outerRGB, intensityMul);
                    mid->EmitVertex(cx, cy, scale, midRGB, intensityMul);
                    ringB->EmitVertex(cx, cy, scale, outerRGB, intensityMul);
                    ringC->EmitVertex(cx, cy, scale, outerRGB, intensityMul);
                }
            }
            Win3DEnd();

            // The texture bound again and a fan: the centre in the centre colour, mid slots
            // 0 .. CORONA_SAMPLES_PER_RING - 1 in the mid colour, then mid slot 0 again in the
            // mid colour.
            Win3DBindTexture((*shapeSlot)->GetGPUHandle(0));
            Win3DBegin(WIN3D_TRIANGLE_FAN);
            centre->EmitVertex(cx, cy, scale, centerRGB, intensityMul);
            for (int fan = 0; fan < CORONA_SAMPLES_PER_RING; ++fan)
                m_InteriorSlots[fan].EmitVertex(cx, cy, scale, midRGB, intensityMul);
            m_InteriorSlots[0].EmitVertex(cx, cy, scale, midRGB, intensityMul);
            Win3DEnd();
        }
    }

    // The lens-flare quads in Win3D quads mode. No argument is tested.
    // Retail: 0x0050f850
    void StarLensFlare::Draw(ICamera* cam, CStarSphere* sphere, float intensityMul)
    {
        // The shape cached in m_Shape; a miss looks m_ShapeName up in the star ShapeDB as it is
        // (a warning and null when absent).
        ResolveNamedShape(m_ShapeName, &m_Shape, nullptr);

        int const* const rect = cam->GetViewport();
        float const sunX = sphere->GetScreenX();
        float const sunY = sphere->GetScreenY();

        // From the sun to the viewport centre.
        Vector const toCentre = {(float)(rect[0] + rect[2]) * 0.5f - sunX,
                                 (float)(rect[1] + rect[3]) * 0.5f - sunY,
                                 -sphere->GetScreenZFlat()};

        // The beads fade out as the sun comes close to the centre.
        float const fadeRadius = (float)(rect[2] - rect[0]) * FLARE_FADE_RADIUS_SHARE;
        float const fadeRadiusSq = fadeRadius * fadeRadius;
        float const distSq = Dot(toCentre, toCentre);
        float const fade = distSq < fadeRadiusSq ? distSq / fadeRadiusSq : s_FlareAlpha;

        // The size falls with the square of the hidden share of the sun.
        float const hidden = 1.0f - sphere->GetIntensity();
        float const brightness = 1.0f - hidden * hidden;
        float const scale =
            std::min<float>(std::max<float>(sphere->GetPixelScale(), m_MinRadius), m_MaxRadius);
        float const halfBase = scale * brightness * intensityMul;

        // No shape -> nothing drawn.
        if (m_Shape == nullptr)
            return;

        // The shape's frame-0 texture bound, quads begun.
        Win3DBindTexture(m_Shape->GetGPUHandle(0));
        Win3DBegin(WIN3D_QUADS);

        // Every bead is a square with its centre on the flare axis.
        for (LensFlareBead const& bead : m_Beads)
        {
            Win3DColor4f(bead.Color.r, bead.Color.g, bead.Color.b, fade * bead.Alpha);
            float const cx = sunX + toCentre.x * FLARE_AXIS_SCALE * bead.Along;
            float const cy = sunY + toCentre.y * FLARE_AXIS_SCALE * bead.Along;
            float const half = halfBase * bead.Size;
            Win3DTexCoord2f(0.0f, 0.0f);
            Win3DVertex3f(cx - half, cy - half, 0.0f);
            Win3DTexCoord2f(1.0f, 0.0f);
            Win3DVertex3f(cx + half, cy - half, 0.0f);
            Win3DTexCoord2f(1.0f, 1.0f);
            Win3DVertex3f(cx + half, cy + half, 0.0f);
            Win3DTexCoord2f(0.0f, 1.0f);
            Win3DVertex3f(cx - half, cy + half, 0.0f);
        }

        Win3DEnd();
    }

    // The spine's intensity: a weighted average of the SunEffect body's slots around the spine,
    // from CORONA_INTERIOR_LOD on with the interior ring. Counts other than 2, 4, 6 and 12 give 0.
    // Retail: 0x00510990
    float SpineIntensityFromCorona(int spineIndex, int spineCount, CStarSphere* sphere)
    {
        // The rim ring is slots 1 to 12, so slot 0, which the first spine of 2, 4 or 6 also reads,
        // is the centre.
        SunEffectBody const* const body = sphere->GetSunBody();
        auto const rim = [body](int slot)
        {
            return body->GetSlot(slot > CORONA_SAMPLES_PER_RING ? slot - CORONA_SAMPLES_PER_RING
                                                                : slot).Alpha;
        };
        auto const interior = [body](int slot)
        {
            return body->GetInteriorSlot((slot + CORONA_SAMPLES_PER_RING) %
                                         CORONA_SAMPLES_PER_RING).Alpha;
        };
        bool const hasInterior = body->GetLOD() >= CORONA_INTERIOR_LOD;

        switch (spineCount)
        {
        case CORONA_SAMPLES_PER_RING:
        {
            float const sum = rim(spineIndex + 1);
            return hasInterior ? (sum + interior(spineIndex)) / 2.0f : sum;
        }
        case 4:
        case 6:
        {
            int const base = spineIndex * (CORONA_SAMPLES_PER_RING / spineCount);
            float const sum = rim(base) + 2.0f * rim(base + 1) + rim(base + 2);
            if (!hasInterior)
                return sum / 4.0f;
            return (sum + interior(base - 1) + 3.0f * interior(base) + interior(base + 1)) / 9.0f;
        }
        case 2:
        {
            int const base = spineIndex * (CORONA_SAMPLES_PER_RING / spineCount);
            int const previous = base > 0 ? base - 1 : CORONA_SAMPLES_PER_RING - 1;
            float const sum = rim(previous) + 2.0f * rim(base) + 4.0f * rim(base + 1) +
                              3.0f * rim(base + 2);
            if (!hasInterior)
                return sum / 10.0f;
            return (sum + interior(base - 2) + 3.0f * interior(base - 1) + 6.0f * interior(base) +
                    3.0f * interior(base + 1) + interior(base + 2)) / 24.0f;
        }
        default:
            return 0.0f;
        }
    }

    // The spine strips in Win3D quads mode.
    // Retail: 0x00510160
    void StarSpines::Draw(CStarSphere* sphere, float intensityMul)
    {
        // The blend func is set first, before the shape is resolved, so it is applied even when
        // the shape is missing. No argument test (the sphere's sun body is read as it is).
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_ONE);

        // The out-of-line copy of the same cached find; a null shape leaves.
        TexShape const* const shape = ResolveNamedShape(m_ShapeName, &m_Shape, nullptr);
        if (shape == nullptr)
            return;

        float const scale =
            std::min<float>(std::max<float>(sphere->GetPixelScale(), m_MinRadius), m_MaxRadius);

        // The radius of the corona's interior ring, and the one halfway from it to the rim.
        SunEffectBody const* const body = sphere->GetSunBody();
        float const tween = body->GetInteriorTween();
        float const innerRadius = tween * body->GetRadiusScale() * scale;
        float const outerRadius = (tween + 1.0f) * 0.5f * body->GetRadiusScale() * scale;

        // The shape's frame-0 texture bound, quads begun -- before the count test, so End always
        // follows.
        Win3DBindTexture(shape->GetGPUHandle(0));
        Win3DBegin(WIN3D_QUADS);

        // A cross section of the spine: its distance from the sun, texture u and colour.
        struct Section
        {
            float Distance;
            float U;
            ColorRGB Color;
            float Alpha;
        };

        int const count = (int)m_Spines.size();
        for (int index = 0; index < count; ++index)
        {
            StarSpine const& spine = m_Spines[index];
            float const length = scale * spine.Length;
            float const halfWidth = scale * spine.Width * 0.5f;
            float const intensity =
                (1.0f - SPINE_BLEND) * sphere->GetIntensity() +
                SPINE_BLEND * SpineIntensityFromCorona(index, count, sphere);
            float const alpha = intensity * spine.Alpha * intensityMul;

            // Texture and colour run evenly from the base to the tip.
            auto const sectionAt = [&](float distance, float sectionAlpha)
            {
                float const t = distance / length;
                return Section{distance, shape->u0 * (1.0f - t) + shape->u1 * t,
                               spine.InnerColor * (1.0f - t) + spine.OuterColor * t, sectionAlpha};
            };
            Section const sections[] = {
                {0.0f, shape->u0, spine.InnerColor, 0.0f},
                sectionAt(innerRadius, alpha * body->GetSlot(0).Alpha),
                sectionAt(outerRadius, alpha),
                {length, shape->u1, spine.OuterColor, alpha},
            };

            auto const emitVertex = [&](Section const& section, float side, float v)
            {
                Win3DTexCoord2f(section.U, v);
                Win3DColor4f(section.Color.r, section.Color.g, section.Color.b, section.Alpha);
                Win3DVertex3f(sphere->GetScreenX() + spine.Cos * section.Distance + spine.Sin * side,
                              sphere->GetScreenY() - spine.Sin * section.Distance + spine.Cos * side,
                              0.0f);
            };
            for (int quad = 0; quad < 3; ++quad)
            {
                emitVertex(sections[quad], -halfWidth, shape->v0);
                emitVertex(sections[quad + 1], -halfWidth, shape->v0);
                emitVertex(sections[quad + 1], halfWidth, shape->v1);
                emitVertex(sections[quad], halfWidth, shape->v1);
            }
        }

        Win3DEnd();
    }

    // Cam-basis oriented star_glow / star_center triangle fan (world verts).
    // Retail: 0x0050cd50
    void StarGlowDesc::DrawBillboard(Vector const& pos, float drawScale, Vector const& right,
                                     Vector const& up, float drawAlpha)
    {
        // The only test is the shape; no shape lookup here (UpdateIntensity resolves it).
        TexShape const* glowShape = Shape;
        if (glowShape == nullptr)
            return;

        Win3DEnable(WIN3D_BLEND);
        if (!ShapeAlpha)
            Win3DSetBlendFunc(WIN3D_BLEND_ONE, D3DBLEND_INVSRCCOLOR);
        else
            Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        RpTextureHandle* const tex = glowShape->GetGPUHandle(0);
        Win3DBindTexture(tex);

        Vector const rightHalf = right * (drawScale * Scale);
        Vector const upHalf = up * (drawScale * Scale);

        float const u0 = glowShape->u0;
        float const v0 = glowShape->v0;
        float const u1 = glowShape->u1;
        float const v1 = glowShape->v1;
        float const um = (u0 + u1) * 0.5f;
        float const vm = (v0 + v1) * 0.5f;

        auto const emitVertex = [](float u, float v, Vector const& point)
        {
            Win3DTexCoord2f(u, v);
            Win3DVertex3f(point.x, point.y, point.z);
        };

        // The centre, then once around the edge from the upper left corner.
        Win3DBegin(WIN3D_TRIANGLE_FAN);
        Win3DColor4f(InnerColor.r, InnerColor.g, InnerColor.b, drawAlpha);
        emitVertex(um, vm, pos);
        Win3DColor4f(OuterColor.r, OuterColor.g, OuterColor.b, drawAlpha);
        emitVertex(u0, v0, pos - rightHalf + upHalf);
        emitVertex(um, v0, pos + upHalf);
        emitVertex(u1, v0, pos + rightHalf + upHalf);
        emitVertex(u1, vm, pos + rightHalf);
        emitVertex(u1, v1, pos + rightHalf - upHalf);
        emitVertex(um, v1, pos - upHalf);
        emitVertex(u0, v1, pos - rightHalf - upHalf);
        emitVertex(u0, vm, pos - rightHalf);
        emitVertex(u0, v0, pos - rightHalf + upHalf);
        Win3DEnd();
    }

    // Resolve the named star and its effects. Bake the corona even when loading fails.
    // Retail: 0x00511020
    StarLoadResult CStarSphere::Load(char const* iniPath, char const* nickname)
    {
        // Nothing is null-tested.
        StarLoadResult result = STAR_NOT_FOUND;
        bool lensFlare = false;
        bool lensGlow = false;
        bool starGlow = false;
        bool spines = false;

        INIReader reader;
        if (!reader.Open(iniPath, false))
        {
            // The failed open still falls through to BakeCorona.
            result = STAR_INI_NOT_OPENED;
        }
        else
        {
            if (FindStarSection(reader, "star", nickname))
            {
                // STAR_LOADED, then every value of that section.
                result = STAR_LOADED;
                while (reader.ReadValue())
                {
                    if (reader.IsValue("radius"))
                    {
                        m_Radius = reader.GetValueFloat(0);
                    }
                    else if (!starGlow && reader.IsValue("star_glow"))
                    {
                        // Set when LoadFromINI returns STAR_SECTION_LOADED.
                        starGlow =
                            m_StarGlow.LoadFromINI(iniPath, reader.GetValueString()) ==
                            STAR_SECTION_LOADED;
                    }
                    else if (reader.IsValue("star_center"))
                    {
                        // The last star_center line counts: a section that is not found leaves
                        // the star without a centre.
                        m_StarCenter = std::make_unique<StarGlowDesc>();
                        if (m_StarCenter->LoadFromINI(iniPath, reader.GetValueString()) !=
                            STAR_SECTION_LOADED)
                        {
                            m_StarCenter.reset();
                        }
                    }
                    else if (!lensFlare && reader.IsValue("lens_flare"))
                    {
                        lensFlare =
                            m_LensFlare.LoadFromINI(iniPath, reader.GetValueString()) ==
                            STAR_SECTION_LOADED;
                    }
                    else if (!lensGlow && reader.IsValue("lens_glow"))
                    {
                        lensGlow =
                            m_SunBody.LensGlowLoadFromINI(iniPath, reader.GetValueString()) ==
                            STAR_SECTION_LOADED;
                    }
                    else if (!spines && reader.IsValue("spines"))
                    {
                        spines =
                            m_Spines.LoadFromINI(iniPath, reader.GetValueString()) ==
                            STAR_SECTION_LOADED;
                    }
                    else if (reader.IsValue("intensity_fade_in"))
                    {
                        // Exactly 0.0 -> 1e-7f.
                        m_IntensityFadeIn = reader.GetValueFloat(0);
                        if (m_IntensityFadeIn == 0.0f)
                            m_IntensityFadeIn = TINY_FADE;
                    }
                    else if (reader.IsValue("intensity_fade_out"))
                    {
                        // The same on m_IntensityFadeOut.
                        m_IntensityFadeOut = reader.GetValueFloat(0);
                        if (m_IntensityFadeOut == 0.0f)
                            m_IntensityFadeOut = TINY_FADE;
                    }
                    else if (reader.IsValue("zone_occlusion_fade_in"))
                    {
                        // The original stores this into m_IntensityFadeIn and only then tests
                        // m_ZoneOcclusionFadeIn for 0.
                        m_ZoneOcclusionFadeIn = reader.GetValueFloat(0);
                        if (m_ZoneOcclusionFadeIn == 0.0f)
                            m_ZoneOcclusionFadeIn = TINY_FADE;
                    }
                    else if (reader.IsValue("zone_occlusion_fade_out"))
                    {
                        // Likewise, the original stores this into m_IntensityFadeOut.
                        m_ZoneOcclusionFadeOut = reader.GetValueFloat(0);
                        if (m_ZoneOcclusionFadeOut == 0.0f)
                            m_ZoneOcclusionFadeOut = TINY_FADE;
                    }
                }
            }
        }

        // BakeCorona on every path.
        m_SunBody.BakeCorona();
        return result;
    }

    // Fade toward the last measured corona visibility and resolve the glow textures on demand.
    // Retail: 0x00511690
    void CStarSphere::UpdateIntensity(float dt)
    {
        // dt is stored in m_Dt. No `this` test.
        this->m_Dt = dt;
        float const target = 1.0f - m_CoronaOcclusion;
        m_Intensity = ApproachFloat(m_Intensity, target, dt / m_IntensityFadeIn,
                                        dt / m_IntensityFadeOut);
        ResolveGlowDescShape(&m_StarGlow);
        // Then m_StarCenter, only when it exists (the same find on the same DB, inlined).
        if (m_StarCenter != nullptr)
            ResolveGlowDescShape(m_StarCenter.get());
    }

    // Draw the glow and optional centre with the distant far plane, then restore the camera.
    // Retail: 0x005118d0
    void CStarSphere::DrawBillboard(CSpaceCamera* cam, float alpha, float radiusScale)
    {
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_DEPTH_TEST);
        Win3DSetDepthWrite(false);

        // The far plane pushed to g_DistantFarPlane and the camera applied.
        CSpaceCamera* const spaceCam = cam;
        ICamera* const camera = AsCamera(spaceCam);
        float const savedNear = camera->GetZNear();
        float const savedFar = camera->GetZFar();
        spaceCam->ZNear = savedNear;
        spaceCam->ZFar = g_DistantFarPlane;
        Win3DApplyCamera(camera);

        // The owner's position.
        Vector pos = m_Owner->GetPosition();

        // The billboard faces the camera, upright in the picture.
        Vector const direction = Normalize(pos - *camera->GetPosition());
        Vector const right =
            Normalize(Cross(direction, GetMatrixColumn(*camera->GetOrientation(), 1)));
        Vector const up = Cross(right, direction);

        float const scale = m_Radius * radiusScale;
        m_StarGlow.DrawBillboard(pos, scale, right, up, alpha);
        // The star_center when present, with squared alpha.
        if (m_StarCenter != nullptr)
            m_StarCenter->DrawBillboard(pos, scale, right, up, alpha * alpha);

        // Near / far back, the camera applied, then the states back.
        spaceCam->ZNear = savedNear;
        spaceCam->ZFar = savedFar;
        Win3DApplyCamera(camera);
        Win3DSetDepthWrite(true);
        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DEnable(WIN3D_CULL_FACE);
    }

    // Draw the glow at full size and opacity without the corona or lens flare.
    // Retail: 0x00511b70
    void CStarSphere::DrawSimple(CSpaceCamera* cam)
    {
        // No tests.
        DrawBillboard(cam, 1.0f, 1.0f);
    }

    void CStarSphere::UpdateZoneOcclusion(CSpaceCamera* cam)
    {
        m_ZoneOcclusion = ApproachFloat(m_ZoneOcclusion, ZoneOcclusionFactor(cam),
                                        m_Dt / m_ZoneOcclusionFadeOut,
                                        m_Dt / m_ZoneOcclusionFadeIn);
    }

    float StarSpines::GetMaxLength() const
    {
        float maxLength = 0.0f;
        for (StarSpine const& spine : m_Spines)
            maxLength = std::max<float>(maxLength, spine.Length);
        return maxLength;
    }

    // The step it uses is the m_Dt UpdateIntensity stores; its own dt argument is never read.
    // Retail: 0x00511ca0
    void CStarSphere::Draw(CSpaceCamera* cam, float /*dt*/)
    {
        ICamera* const camera = cam;

        // [EFFECTS], SUN and SUN_EFFECTS, in that order; any zero returns.
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
            return;
        if (GetGameOption(GAME_OPT_SUN) == 0)
            return;
        if (GetGameOption(GAME_OPT_SUN_EFFECTS) == 0)
            return;
        // g_SunEffectQuality less than or equal to 0 returns; greater or unordered go on.
        if (g_SunEffectQuality <= 0.0f)
            return;

        UpdateZoneOcclusion(cam);
        // Only an ordered m_ZoneOcclusion < 1 goes on.
        if (!(m_ZoneOcclusion < 1.0f))
            return;

        // The ray query counter is reset.
        Vector const localPos = m_Owner->GetPosition();
        float const radius = this->m_Radius;

        // m_ViewPos = the position in view space.
        Transform const* const view =
            camera->GetViewTransform();
        m_ViewPos = TransformPoint(*view, localPos);

        m_CoronaOcclusion = 1.0f - m_SunBody.ComputeCoronaFactor();

        // Project takes the untransformed position, not m_ViewPos.
        SunEffectBody* const body = &m_SunBody;
        if (!camera->Project(&this->m_ScreenX, &this->m_ScreenY, &m_ScreenDepth, &localPos))
        {
            // Off screen the corona fades out.
            if (m_CoronaOcclusion < 1.0f)
                body->FadeSlotsToZero(m_Dt / body->GetGlowFadeIn(), m_Dt / body->GetGlowFadeOut());
            return;
        }

        // Depth below the minimum (ordered) is raised to it.
        m_ScreenZFlat = 0.0f;
        if (m_ScreenDepth < MIN_SUN_SCREEN_DEPTH)
            m_ScreenDepth = MIN_SUN_SCREEN_DEPTH;

        m_PixelScale = camera->GetZNear() * (float)camera->GetXScaleOverNear() * radius /
                       m_ScreenDepth;

        // Viewport W = r - l + 1, H = b - t + 1; the projection (l, r, b, t, -1.0f, 0.0f).
        int const* const vp = camera->GetViewport();
        int const width = vp[2] - vp[0] + 1;
        int const height = vp[3] - vp[1] + 1;
        Win3DSetProjection((float)vp[0], (float)vp[2],
                           (float)vp[3], (float)vp[1], -1.0f, 0.0f);

        // View z >= 0 returns; less or unordered go on.
        if (m_ViewPos.z >= 0.0f)
            return;

        float const bodyExtent = std::max<float>(2.0f * body->GetRadiusScale() * m_PixelScale,
                                                 CORONA_MIN_SCREEN_MARGIN);
        bool const bodyOnScreen =
            SunSampleOnScreen(m_ScreenX, m_ScreenY, bodyExtent, width, height);
        float const spinesExtent = m_Spines.GetMaxLength() * m_PixelScale;
        bool const spinesOnScreen =
            SunSampleOnScreen(m_ScreenX, m_ScreenY, spinesExtent, width, height);

        if (bodyOnScreen)
        {
            body->UpdateOcclusion(cam, this, this->m_Dt);
        }
        else
        {
            // The corona fades out, faster when the spines are off screen too.
            if (m_CoronaOcclusion < 1.0f)
            {
                float const seconds = spinesOnScreen ? m_Dt : OFFSCREEN_CORONA_FADE_SECONDS;
                body->FadeSlotsToZero(seconds / body->GetGlowFadeIn(),
                                      seconds / body->GetGlowFadeOut());
            }
            if (!spinesOnScreen)
                return;
        }

        Win3DEnable(WIN3D_BLEND);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_DEPTH_TEST);

        if (spinesOnScreen)
            m_Spines.Draw(this, 1.0f - m_ZoneOcclusion);
        // DrawCorona takes no camera argument here.
        if (bodyOnScreen)
            body->DrawCorona(this, 1.0f - m_ZoneOcclusion);

        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DEnable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_BLEND);
        Win3DApplyCamera(camera);
    }

    // Use the last view position and zone fade from Draw to scale the screen-space flare.
    // Retail: 0x005124f0
    void CStarSphere::DrawFlare(CSpaceCamera* cam, float dt)
    {
        // Quality and occlusion gates, then the Win3D ortho box and the lens flare. No test of
        // `this`, the camera or the flare child.
        // g_SunEffectQuality <= 0 returns (a NaN quality goes on).
        if (g_SunEffectQuality <= 0.0f)
            return;
        // What hides the sun takes from the flare's scale.
        float const faded = (float)(s_FlareScale - m_ZoneOcclusion) * dt;
        if (!(faded * m_Intensity > 0.0f))
            return;
        // Only an ordered m_ViewPos.z < 0 goes on.
        if (!(m_ViewPos.z < 0.0f))
            return;

        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_ONE);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_DEPTH_TEST);

        // The camera's viewport rect as the projection (left, right, bottom, top, -1.0f, 0).
        ICamera* const camera = cam;
        int const* const vp = camera->GetViewport();
        Win3DSetProjection((float)vp[0], (float)vp[2],
                           (float)vp[3], (float)vp[1], -1.0f, 0.0f);

        m_LensFlare.Draw(camera, this, faded);

        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DEnable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_BLEND);
        Win3DApplyCamera(camera);
    }


// Retail: 0x0050d300
SunEffectBody::SunEffectBody()
{
    for (bool& edgeFlag : m_EdgeFlags)
        edgeFlag = true;
}


// Read the first matching [star_glow] section. Both glow and centre use this format.
// Retail: 0x0050c950
StarSectionLoadResult StarGlowDesc::LoadFromINI(char const* iniPath, char const* nickname)
{
    return LoadStarSection(iniPath, "star_glow", nickname, [this](INIReader& reader)
    {
        if (reader.IsValue("shape"))
        {
            ReadShapeName(reader, ShapeName);
        }
        else if (reader.IsValue("scale"))
        {
            Scale = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("inner_color"))
        {
            InnerColor = ReadColor(reader);
        }
        else if (reader.IsValue("outer_color"))
        {
            OuterColor = ReadColor(reader);
        }
        else if (reader.IsValue("alpha"))
        {
            Alpha = reader.GetValueFloat(0);
        }
    });
}


// Derive the interior ring colour from the two endpoint colours after reading the section.
// Retail: 0x0050d420
StarSectionLoadResult SunEffectBody::LensGlowLoadFromINI(char const* iniPath, char const* nickname)
{
    StarSectionLoadResult const result = LoadStarSection(iniPath, "lens_glow", nickname, [this](INIReader& reader)
    {
        if (reader.IsValue("shape"))
        {
            ReadShapeName(reader, m_ShapeName);
        }
        else if (reader.IsValue("radius_scale"))
        {
            m_RadiusScale = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("inner_color"))
        {
            m_InnerColor = ReadColor(reader);
        }
        else if (reader.IsValue("outer_color"))
        {
            m_OuterColor = ReadColor(reader);
        }
        else if (reader.IsValue("glow_fade_in_seconds"))
        {
            m_GlowFadeIn = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("glow_fade_out_seconds"))
        {
            m_GlowFadeOut = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("interior_tween"))
        {
            m_InteriorTween = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("interior_ray_tween"))
        {
            m_InteriorRayTween = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_LOD"))
        {
            m_MaxLOD =
                (unsigned)reader.GetValueFloat(0);
        }
    });

    if (result == STAR_SECTION_LOADED)
    {
        m_InteriorColor =
            m_InnerColor * (1.0f - m_InteriorTween) + m_OuterColor * m_InteriorTween;
    }
    return result;
}


// Replace the existing beads.
// Retail: 0x0050f3a0
StarSectionLoadResult StarLensFlare::LoadFromINI(char const* iniPath, char const* nickname)
{
    m_Beads.clear();
    m_Shape = nullptr;

    return LoadStarSection(iniPath, "lens_flare", nickname, [this](INIReader& reader)
    {
        if (reader.IsValue("bead"))
        {
            LensFlareBead bead;
            bead.Along = (float)reader.GetValueFloat(0);
            bead.Size = (float)reader.GetValueFloat(1);
            bead.Color = ReadColor(reader, 2);
            bead.Alpha = (float)reader.GetValueFloat(5);
            m_Beads.push_back(bead);
        }
        else if (reader.IsValue("min_radius"))
        {
            m_MinRadius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_radius"))
        {
            m_MaxRadius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("shape"))
        {
            ReadShapeName(reader, m_ShapeName);
        }
    });
}


// Space the spines evenly around the star before applying the final radius scale.
// Retail: 0x0050fba0
StarSectionLoadResult StarSpines::LoadFromINI(char const* iniPath, char const* nickname)
{
    m_Spines.clear();
    m_Shape = nullptr;
    m_ShapeName[0] = '\0';
    float radiusScale = 1.0f;

    StarSectionLoadResult const result = LoadStarSection(iniPath, "spines", nickname, [&](INIReader& reader)
    {
        if (reader.IsValue("radius_scale"))
        {
            radiusScale = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("shape"))
        {
            ReadShapeName(reader, m_ShapeName);
        }
        else if (reader.IsValue("min_radius"))
        {
            m_MinRadius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_radius"))
        {
            m_MaxRadius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("spine"))
        {
            StarSpine spine{};
            spine.Length = (float)reader.GetValueFloat(0);
            spine.Width = (float)reader.GetValueFloat(1);
            spine.InnerColor = ReadColor(reader, 2);
            spine.OuterColor = ReadColor(reader, 5);
            spine.Alpha = (float)reader.GetValueFloat(8);
            m_Spines.push_back(spine);
        }
    });

    if (!m_Spines.empty())
    {
        float const step = (PI_FLOAT * 2.0f) / (float)(int)m_Spines.size();
        float angle = 0.0f;
        for (StarSpine& spine : m_Spines)
        {
            spine.Cos = cosf(angle);
            spine.Sin = sinf(angle);
            angle += step;
            spine.Length *= radiusScale;
            spine.Width *= radiusScale;
        }
    }
    return result;
}


// Compute positions and UVs for the centre, rim and interpolated interior ring.
// Retail: 0x0050d930
void SunEffectBody::BakeCorona()
{
    SunCoronaSlot* const centre = &m_Slots[0];
    centre->u = 0.5f;
    centre->v = 0.5f;
    centre->x = 0.0f;
    centre->y = 0.0f;
    for (int i = 1; i < CORONA_SLOT_COUNT; ++i)
    {
        float const angle = (float)(i - 1) * (TWO_PI_FLOAT / CORONA_SAMPLES_PER_RING);
        float const c = cosf(angle);
        float const s = sinf(angle);
        SunCoronaSlot* const rim = &m_Slots[i];
        rim->x = c;
        rim->y = -s;
        rim->u = (c + 1.0f) * 0.5f;
        rim->v = 0.5f - s * 0.5f;
    }
    // Each interior slot sits interior_tween of the way from the centre to rim slot i + 1.
    float const tween = m_InteriorTween;
    float const oneMinus = 1.0f - tween;
    for (int i = 0; i < CORONA_SAMPLES_PER_RING; ++i)
    {
        SunCoronaSlot* const interior = &m_InteriorSlots[i];
        SunCoronaSlot const* const rim = &m_Slots[i + 1];
        interior->x = oneMinus * centre->x + tween * rim->x;
        interior->y = oneMinus * centre->y + tween * rim->y;
        interior->u = oneMinus * centre->u + tween * rim->u;
        interior->v = oneMinus * centre->v + tween * rim->v;
    }
}


// Temporarily allow 32-bit textures while loading the shared star shapes.
// Retail: 0x00510f90
void LoadSolarStarArchINI()
{
    // The star sphere ShapeDB loaded with 32-bit textures allowed, with no base filesystem.
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, "solar\\StarArch.ini", DALib::g_DataFileSystem);
    if (DALib::g_Pipeline == nullptr)
        return;
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int saved = 0;
    pipe->GetPipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, &saved);
    pipe->SetPipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, 1);
    g_StarSphereShapeDB.Load(fullPath, nullptr);
    pipe->SetPipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, saved);
}


// Retail: 0x00511010
void ClearSolarStarArchShapes()
{
    g_StarSphereShapeDB.Clear();
}


// Retail: 0x00510d10
CStarSphere::CStarSphere(IObjInspect* owner)
    : m_Owner(owner)
{
    // The lower the quality, the more LODs are taken off, rounded to the nearest.
    m_SunBody.SetLODReduction((int)((1.0 - g_SunEffectQuality) * m_SunBody.GetMaxLOD() + 0.5));
}

// Retail: 0x00510f10
CStarSphere::~CStarSphere() = default;

// ------------------------------------------------ the star list

// Variables local to this file.
namespace
{
    std::list<CStarSphere*> s_StarSpheres;
} // namespace

// Retail: 0x0050c620
std::list<CStarSphere*> const& GetStarSphereList()
{
    return s_StarSpheres;
}

// Retail: 0x005125f0
Vector* CStarSphere::GetOwnerPosition(Vector* out) const
{
    Vector const& pos = static_cast<IObjInspect const*>(m_Owner)->GetPosition();
    *out = pos;
    return out;
}

// Retail: 0x00512620
float CStarSphere::MaxGlowScale() const
{
    // The centre's scale when it is strictly greater than the glow's.
    float const glow = m_StarGlow.Scale;
    float center = 0.0f;
    if (m_StarCenter != nullptr)
        center = m_StarCenter->Scale;
    float const scale = (center > glow) ? center : glow;
    return scale * m_Radius;
}

// Retail: 0x0050c630
CStarSphere* StarSphereCreateListed(IObjInspect* owner)
{
    CStarSphere* const sphere = new CStarSphere(owner);
    s_StarSpheres.push_back(sphere);
    return sphere;
}

// Retail: 0x0050c6e0
void StarSphereDestroyAll()
{
    for (CStarSphere* const sphere : s_StarSpheres)
        delete sphere;
    s_StarSpheres.clear();
}
