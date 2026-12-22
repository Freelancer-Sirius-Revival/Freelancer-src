// Draws the scene in space: lights the objects, sorts them from far to near and draws them, the
// nebula and the effects.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp (scene draw) and Gameobj.cpp (object draw).

#include "SceneObjDraw.h"
#include "Decomp/EngineSettings.h"

#include "Alchemy/Alchemy.h"
#include "Space/Effects/BeamEffect.h"
#include "Space/Objects/ClientSolarGameobj.h"
#include "Common/Geometry.h"
#include "Common/Solar.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/CliArch.h"
#include "Space/Environment/CliAsteroid.h"
#include "Space/Environment/NebulaEffect.h"
#include "Space/Effects/CliLauncher.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/Universe.h"
#include "Space/Effects/EffectBase.h"
#include "Space/Effects/EffectVertexBatch.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Space/Effects/EffectTypes.h"
#include "Space/Effects/EffectTypeBucket.h"
#include "Core/GameOptions.h"
#include "Space/Effects/GateTunnel.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUD.h"
#include "Space/Effects/JumpEffect.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Graphics/PartCache.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Cameras/GameCam.h"
#include "PlayerBehavior.h"
#include "Core/PerfOptions.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Environment/TexturePanels.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "EngBase/EngBase.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Render/IFLAppearance.h"
#include "RendComp/RendComp.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "SoundManager/SoundManager.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <windows.h>

// Constants local to this file.
namespace
{
    constexpr float DEFAULT_DISTANT_FAR_PLANE = 250000.0f;
    constexpr float DEFAULT_OBJECT_QUERY_RANGE = 150000.0f;

    // The far clip is this much farther than the draw range, and never nearer than this.
    constexpr float FAR_CLIP_MARGIN = 1000.0f;

    // The near bucket, the objects in the nebula that controls the scene, and distant objects,
    // which are drawn first. The Nomad objects of the first two are DRAW_BUCKET_NOMAD_OFFSET
    // higher.
    constexpr unsigned DRAW_BUCKET_NEAR = 0;
    constexpr unsigned DRAW_BUCKET_IN_FIELD = 1;
    constexpr unsigned DRAW_BUCKET_DISTANT = 2;
    constexpr unsigned DRAW_BUCKET_NOMAD_OFFSET = 3;
    constexpr unsigned DRAW_BUCKET_COUNT = 5;

    enum DrawCategory : int
    {
        DRAW_CATEGORY_SHIP = 0,
        DRAW_CATEGORY_SOLAR = 1,
        DRAW_CATEGORY_OTHER = 2,
    };

    // Not drawn with the option PLANETS off. Without a star sphere their distance is measured
    // from the surface.
    constexpr unsigned CELESTIAL_BODY_TYPES = OBJ_MOON | OBJ_PLANET | OBJ_SUN;

    // An object in another nebula with more fog than this is not drawn.
    constexpr double OTHER_NEBULA_MAX_FOG_FACTOR = 0.25;

    // An asteroid field nearer than this part of the draw range is sorted as if it were at that
    // distance. Its pieces are moved back by ASTEROID_NEAR_SCORE_SCALE of the rest.
    constexpr float ASTEROID_NEAR_RANGE_FRACTION = 0.25f;
    constexpr float ASTEROID_NEAR_SCORE_SCALE = 0.05f;

    // A planet ring counts as near up to the draw range less this margin. In meters.
    constexpr float PLANET_RING_NEAR_MARGIN = 5000.0f;
    constexpr float PLANET_RING_MIN_SCORE = 1.0f;

    // Seconds.
    constexpr float EFFECT_MAX_STEP_SECONDS = 0.1f;

    constexpr int EFFECT_TYPE_ALL = -1;

    // Below this value of EffectPerfOneMinus() dynamic lights do not light objects.
    constexpr double FULL_EFFECT_PERF = 0.999;

    constexpr int MAX_COLLECTED_LIGHT_NODES = 0x101;
    constexpr int MAX_SORTED_LIGHTS = 0x100;
} // namespace

float g_DistantFarPlane = DEFAULT_DISTANT_FAR_PLANE;

// Types and helpers local to this file.
namespace
{
    constexpr unsigned OBJ_DB_TYPE_MASK = OBJ_SOLAR_NO_WAYPOINT_MASK;
    float s_ObjDBFillRange = DEFAULT_OBJECT_QUERY_RANGE;
    // Objects nearer than 200 m go to the near or the field bucket.
    constexpr float NEAR_BUCKET_DIST_SQ = 40000.0f;
    constexpr float DEFAULT_DRAW_RANGE = 40000.0f;
    float s_DefaultDrawRange = DEFAULT_DRAW_RANGE;
    float s_SpaceDrawRange = DEFAULT_DRAW_RANGE;
    // The far plane of a nebula is at most the far clip.
    bool s_ClampFieldFarPlane = true;

    const DecompExtended::Key SCENE_DRAW_KEYS[] = {
        DecompExtended::Float("Space", "default_draw_range", &s_DefaultDrawRange,
                            DEFAULT_DRAW_RANGE, DecompExtended::SIDE_CLIENT, "m",
                            "Draw distance of ships and small solars in systems without "
                            "space_farclip; the far plane of the camera is 1000 m behind it. "
                            "Multiplayer advantage: ships drawn farther away.")
            .AtLeast(0.0),
        DecompExtended::Float("Space", "object_query_range", &s_ObjDBFillRange,
                            DEFAULT_OBJECT_QUERY_RANGE,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Search radius around the camera for "
                            "small solars to draw each frame. Ships, "
                            "projectiles, loot and debris are not "
                            "limited by it.")
            .AtLeast(0.0),
        DecompExtended::Float("Space", "distant_far_plane", &g_DistantFarPlane,
                            DEFAULT_DISTANT_FAR_PLANE,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Far plane for distant solars, the star sphere and asteroid bands, "
                            "also used to pick the detail level of distant solars. The far clip "
                            "still limits other objects. Multiplayer advantage: these are drawn "
                            "farther away.")
            .AtLeast(1000.0),
        DecompExtended::Bool("Space", "clamp_field_far_plane", &s_ClampFieldFarPlane, true,
                           DecompExtended::SIDE_CLIENT,
                           "Limit the fog distance deep inside a nebula "
                           "to the system's far clip. Disabling this "
                           "can increase visibility. Multiplayer "
                           "servers must enforce their own limits."),
    };

    DecompExtended::Registration s_SceneDrawKeysRegistration(SCENE_DRAW_KEYS);

    struct CFZItem
    {
        CFZItem(float distSq, void* object) : DistSq(distSq), Object(object) {}
        virtual ~CFZItem() = default;
        virtual void Draw(CSpaceCamera* cam) = 0;
        virtual DrawCategory GetCategory() = 0;
        float DistSq;           // squared distance
        void* Object;           // the type depends on the class
    };

    struct CFZItemNebula final : CFZItem
    {
        CFZItemNebula(float distSq, CNebulaEffect* nebula) : CFZItem(distSq, nebula) {}
        void Draw(CSpaceCamera* cam) override;
        // Retail: 0x00517320
        DrawCategory GetCategory() override { return DRAW_CATEGORY_OTHER; }
        CNebulaEffect* Nebula() const { return static_cast<CNebulaEffect*>(Object); }
    };

    struct CFZItemGameObject final : CFZItem
    {
        CFZItemGameObject(float distSq, IObjInspect* inspect, unsigned lodWord)
            : CFZItem(distSq, inspect), LODWord(lodWord)
        {
        }
        void Draw(CSpaceCamera* cam) override;
        DrawCategory GetCategory() override;
        CClientGameobj* Gameobj() const
        {
            return static_cast<CClientGameobj*>(static_cast<IObjInspect*>(Object));
        }
        unsigned LODWord;       // packed LOD
    };

    struct CFZItemAsteroidField final : CFZItem
    {
        CFZItemAsteroidField(float distSq, CliAsteroid* field, unsigned piece)
            : CFZItem(distSq, field), LODWord(piece)
        {
        }
        void Draw(CSpaceCamera* cam) override;
        // Retail: 0x00517320
        DrawCategory GetCategory() override { return DRAW_CATEGORY_OTHER; }
        CliAsteroid* Field() const { return static_cast<CliAsteroid*>(Object); }
        unsigned LODWord;
    };

    struct CFZItemPlanetRing final : CFZItem
    {
        CFZItemPlanetRing(float distSq, CTexturePanels* panels, unsigned piece)
            : CFZItem(distSq, panels), LODWord(piece)
        {
        }
        void Draw(CSpaceCamera* cam) override;
        // Retail: 0x00517320
        DrawCategory GetCategory() override { return DRAW_CATEGORY_OTHER; }
        CTexturePanels* Panels() const { return static_cast<CTexturePanels*>(Object); }
        unsigned LODWord;
    };

    std::vector<CFZItem*> s_Buckets[DRAW_BUCKET_COUNT];

    // The nebula that controls the scene.
    FieldEnclosure s_FieldEnclosure = FIELD_ENCLOSURE_NONE;
    CNebulaEffect* s_FieldController = nullptr;
    float s_FieldRadiusSq = 0.0f;
    // Squared distance.
    float s_FieldBestScore = DEFAULT_DRAW_RANGE * DEFAULT_DRAW_RANGE;

    float s_DrawCtxZFar = DEFAULT_DISTANT_FAR_PLANE;
    float s_SpaceDrawFar = FAR_CLIP_MARGIN + DEFAULT_DRAW_RANGE;

    // The [Ambient] colour, and the same after the option AMBIENT.
    unsigned char (&g_AmbientBaseRGB)[3] = g_StarSysAmbientRGB;
    unsigned char (&g_AmbientWorkRGB)[3] = g_StarSysAmbientWorkRGB;
    // The ambient colour in a nebula with a colour of its own.
    unsigned char s_AmbientLerpRGB[3] = {0, 0, 0};

    bool CameraHasWatchedObject(CSpaceCamera* cam)
    {
        CGameCamera* gc = static_cast<CGameCamera*>(cam);
        return IsWatcherLive(gc->GetWatched());
    }

    // Retail: 0x0051ed20
    void ClearBuckets()
    {
        for (std::vector<CFZItem*>& nodes : s_Buckets)
        {
            for (CFZItem* const node : nodes)
                delete node;
            nodes.clear();
        }
    }

    void PushNebulaZItem(float score, CNebulaEffect* nebula)
    {
        s_Buckets[DRAW_BUCKET_DISTANT].push_back(new CFZItemNebula(score, nebula));
    }

    // The square of the distance to the surface of the zone, at least minScore.
    float ZoneSurfaceScore(Universe::IZone const* zone, Vector const& camPos, float minScore)
    {
        Vector const toZone = zone->GetPos() - camPos;
        float const surface = (float)zone->GetRadiusAlong(Normalize(toZone));
        float const beyond = std::max<float>(0.0f, Length(toZone) - surface);
        return std::max<float>(minScore, beyond * beyond);
    }
} // namespace

// Picks the nebula that controls the scene; the others are drawn with the distant objects. A
// nebula that encloses the camera completely ends the search.
// Retail: 0x0051b730
void CGameCamera::SelectFieldControllers()
{
    s_FieldBestScore = s_SpaceDrawRange * s_SpaceDrawRange;
    s_FieldController = nullptr;
    s_FieldEnclosure = FIELD_ENCLOSURE_NONE;
    s_FieldRadiusSq = 0.0f;

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEBULA) == 0)
        return;

    ICamera* const camera = AsCamera(this);

    for (CNebulaEffect* const field : StarSysNebulaList())
    {
        float const score = ZoneSurfaceScore(field->GetZone(), *camera->GetPosition(), 0.0f);

        if (s_FieldEnclosure != FIELD_ENCLOSURE_NONE)
        {
            PushNebulaZItem(score, field);
            continue;
        }

        const float enclose = field->ZoneExteriorFactor(camera->GetPosition());

        if (enclose >= 1.0f)
        {
            s_FieldEnclosure = FIELD_ENCLOSURE_INSIDE;
            s_FieldController = field;
            const double radius = field->GetFogEnd();
            s_FieldRadiusSq = (float)(radius * radius);
            ClearBuckets();
            return;
        }

        // Partly inside: this nebula takes over, and the one before is drawn with the distant
        // objects.
        if (enclose > 0.0f)
        {
            if (s_FieldController != nullptr)
                PushNebulaZItem(s_FieldBestScore, s_FieldController);
            s_FieldEnclosure = FIELD_ENCLOSURE_PARTIAL;
            s_FieldController = field;
            const double radius = field->GetFogEnd();
            s_FieldRadiusSq = (float)(radius * radius);
            continue;
        }

        // Outside: the nearest nebula controls the scene.
        if (!(score < s_FieldBestScore))
        {
            PushNebulaZItem(score, field);
            continue;
        }
        if (s_FieldController != nullptr)
            PushNebulaZItem(s_FieldBestScore, s_FieldController);
        s_FieldBestScore = score;
        s_FieldController = field;
    }
}

    // False also when the engine has no IFLAppearance.
    // Retail: 0x00533880
    bool SetAppearanceInstanceValue(InstanceIndex instID, void* value)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance, reinterpret_cast<void**>(&ifl)) < 0)
        {
            if (ifl != nullptr)
                ifl->Release();
            return false;
        }
        bool const ok = ifl->SetInstanceValue((int)instID, value) >= 0;
        if (ifl != nullptr)
            ifl->Release();
        return ok;
    }

    // Retail: 0x00533930
    bool GetAppearanceOverrideMaterial(unsigned long index, void** out)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance, reinterpret_cast<void**>(&ifl)) < 0)
        {
            if (ifl != nullptr)
                ifl->Release();
            return false;
        }
        bool const ok = ifl->GetOverrideMaterial(index, out) >= 0;
        if (ifl != nullptr)
            ifl->Release();
        return ok;
    }

// Helpers local to this file.
namespace
{
    // Retail: 0x004f70c0
    double EffectPerfOneMinus()
    {
        return 1.0 - GetPerfGenericEffectPerf();
    }

    bool const LIGHT_GRID_STATIC_INIT = LightGridStaticInit();

} // namespace

// Helpers local to this file.
namespace
{
    unsigned long s_EffectsListKey = 0xffffffff;

    // Writes the nodes with a light and returns their number. outSlot must have room for all.
    // Retail: 0x00538200
    int LightTreeCollect(LightGridNode** outSlot, LightGridNode* node, int const* query)
    {
        if (node == nullptr)
            return 0;
        int count = 0;
        if (node->Payload != nullptr)
        {
            *outSlot = node;
            count = 1;
        }
        int const relX = query[2] - node->CellX;
        int const relZ = query[3] - node->CellZ;
        int const radius = query[4];
        if (relX < radius)
        {
            if (relZ < radius)
                count += LightTreeCollect(outSlot + count, node->Child[1], query);
            if (-relZ < radius)
                count += LightTreeCollect(outSlot + count, node->Child[3], query);
        }
        if (-relX >= radius)
            return count;

        if (relZ < radius)
            count += LightTreeCollect(outSlot + count, node->Child[0], query);
        if (-relZ < radius)
            count += LightTreeCollect(outSlot + count, node->Child[2], query);
        return count;
    }

    // Descending by range, each light once. With MAX_SORTED_LIGHTS in the list the light with the
    // shortest range drops out.
    void InsertLightByRange(LightGridPayload** sorted, int& sortedCount, LightGridPayload* pay)
    {
        for (int j = 0; j < sortedCount; ++j)
        {
            if (sorted[j]->Light == pay->Light)
                return;
        }

        int lo = 0;
        int hi = sortedCount;
        while (lo < hi)
        {
            int const mid = (lo + hi) / 2;
            if (pay->Range < sorted[mid]->Range)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (sortedCount < MAX_SORTED_LIGHTS)
            ++sortedCount;
        LightGridPayload* carry = pay;
        for (int k = hi; k < sortedCount; ++k)
        {
            LightGridPayload* const next = sorted[k];
            sorted[k] = carry;
            carry = next;
        }
    }

    // The lights with the longest range first. With more than maxSlots lights in reach, lights
    // that a later test removes still use up slots.
    // Retail: 0x00537f40
    int CollectNearbyLights(CEngineLight** outSlots, int maxSlots, float const* pos3, float radius,
                            bool includeDynamicLights)
    {
        // Elements 0 and 1 are not used.
        int const ix = (int)pos3[0];
        int const iz = (int)pos3[2];
        int const ir = (int)radius;
        int query[5] = {};
        query[2] = ix;
        query[3] = iz;
        query[4] = ir;

        LightGridNode* scratch[MAX_COLLECTED_LIGHT_NODES];
        int collected = 0;
        if (g_LightGridRoot.Payload != nullptr)
        {
            scratch[0] = &g_LightGridRoot;
            collected = 1;
        }
        int const relX = ix - g_LightGridRoot.CellX;
        int const relZ = iz - g_LightGridRoot.CellZ;
        if (relX < ir)
        {
            if (relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.Child[1], query);
            if (-relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.Child[3], query);
        }
        if (-relX < ir)
        {
            if (relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.Child[0], query);
            if (-relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.Child[2], query);
        }

        LightGridPayload* sorted[MAX_SORTED_LIGHTS];
        int sortedCount = 0;
        for (int i = 0; i < collected; ++i)
        {
            for (LightGridPayload* pay = scratch[i]->Payload; pay != nullptr; pay = pay->Next)
                InsertLightByRange(sorted, sortedCount, pay);
        }

        // The distance is measured in the xz plane.
        int filterCount = 0;
        for (int i = 0; i < sortedCount; ++i)
        {
            if (filterCount >= maxSlots)
                break;
            LightGridPayload* const pay = sorted[i];
            if (!includeDynamicLights && (pay->Light->GetFlags() & LIGHT_FLAG_DYNAMIC) != 0)
                continue;
            float const dx = pos3[0] - pay->Ix;
            float const dz = pos3[2] - pay->Iz;
            float const reach = pay->Range + radius;
            if (reach * reach > dx * dx + dz * dz)
            {
                outSlots[filterCount] = pay->Light;
                ++filterCount;
            }
        }

        int outCount = 0;
        for (int i = 0; i < filterCount; ++i)
        {
            CEngineLight* const light = outSlots[i];
            if (light->AffectsPoint(pos3, radius))
            {
                outSlots[outCount] = light;
                ++outCount;
            }
        }
        return outCount;
    }

    // The graphics device can lower the limit (DeviceLightLimit).
    constexpr int MAX_OBJECT_LIGHTS = 10;
    constexpr int USUAL_DEVICE_LIGHTS = 8;

    // [Lighting] object_light_count
    int s_ObjectLightCount = MAX_OBJECT_LIGHTS;

    const DecompExtended::Key LIGHTING_KEYS[] = {
        DecompExtended::Int("Lighting", "object_light_count", &s_ObjectLightCount,
                          MAX_OBJECT_LIGHTS, DecompExtended::SIDE_CLIENT, "lights",
                          "Maximum lights per object, at most what the graphics device supports "
                          "(8 on most). The client takes nearby system and effect lights by "
                          "range, longest first, so the light of shots and explosions is dropped "
                          "first.")
            .Range(1.0, (double)MAX_OBJECT_LIGHTS),
    };

    DecompExtended::Registration s_LightingKeysRegistration(LIGHTING_KEYS);

    int DeviceLightLimit()
    {
        static int s_Limit = 0;
        if (s_Limit != 0)
        {
            return s_Limit;
        }
        HMODULE const rp9 = GetModuleHandleA("RP9.dll");
        decltype(&Rp9GetMaxActiveLights) const query =
            rp9 != nullptr ? reinterpret_cast<decltype(&Rp9GetMaxActiveLights)>(
                                 GetProcAddress(rp9, "Rp9GetMaxActiveLights"))
                           : nullptr;
        if (query == nullptr)
        {
            s_Limit = USUAL_DEVICE_LIGHTS;
            return s_Limit;
        }
        unsigned long const deviceLights = query();
        if (deviceLights == 0)
        {
            return USUAL_DEVICE_LIGHTS;
        }
        s_Limit = deviceLights < (unsigned long)MAX_OBJECT_LIGHTS ? (int)deviceLights : MAX_OBJECT_LIGHTS;
        return s_Limit;
    }

    // fogFactor is the part of the nebula's ambient colour.
    // Retail: 0x005554d0
    void StarSysApplyObjectLighting(Vector const* pos, float radius, ICamera* camera,
                                    CNebulaEffect* nebula, float fogFactor,
                                    bool includeDynamicLights)
    {
        Win3DDisable(WIN3D_FOG);

        if (GetGameOption(GAME_OPT_LIGHTING) == 0)
        {
            CEngineLight::ClearRegisteredList();
            unsigned char white[3] = {0xff, 0xff, 0xff};
            EngineLightSetAmbientRGBBytes(white);
            return;
        }

        int const ambientOpt = GetGameOption(GAME_OPT_AMBIENT);
        for (int c = 0; c < 3; ++c)
        {
            int sum = (int)g_AmbientBaseRGB[c] + ambientOpt;
            if (sum > 0xff)
                sum = 0xff;
            g_AmbientWorkRGB[c] = (unsigned char)sum;
        }

        unsigned char const* ambientPtr = g_AmbientWorkRGB;
        if (nebula != nullptr)
        {

            unsigned char const* const src = nebula->GetAmbientBytes();
            if (src != nullptr)
            {
                // Not clamped: only the low byte is kept.
                for (int c = 0; c < 3; ++c)
                {
                    int const work = (int)g_AmbientWorkRGB[c];
                    int const diff = (int)src[c] - work;
                    s_AmbientLerpRGB[c] = (unsigned char)(int)(diff * fogFactor + work + 0.5f);
                }
                ambientPtr = s_AmbientLerpRGB;
            }

            // FogFactor returns the fog end for a position.
            float const fogEnd = nebula->FogFactor(pos);
            float const fogStart = nebula->GetFogStart();
            ColorRGB fogColor;
            float const* const fogRGB = nebula->CopyFogRGB(&fogColor.r);
            FogApplyColorAndRange(fogRGB, fogStart, fogEnd);
        }

        EngineLightSetAmbientRGBBytes(ambientPtr);

        CEngineLight* lightSlots[MAX_OBJECT_LIGHTS] = {};
        int const lightLimit = s_ObjectLightCount < DeviceLightLimit() ? s_ObjectLightCount : DeviceLightLimit();
        int const count = CollectNearbyLights(lightSlots, lightLimit, &pos->x, radius,
                                              includeDynamicLights);
        EngineLightApplyList(lightSlots,
                             (unsigned)count, camera, &pos->x);
    }

    // Beyond the draw range only solars outside of every nebula are drawn.
    void EnqueueDistantSolar(CClientGameobj* go, CSpaceCamera* cam, float distSq)
    {
        if (go->GetManagerKind() != ClientGameobjKind::SOLAR)
            return;
        if (s_FieldEnclosure == FIELD_ENCLOSURE_INSIDE)
            return;

        // The distant far plane counts for the LOD.
        cam->SetNearFar(AsCamera(cam)->GetZNear(), g_DistantFarPlane);
        unsigned lod = 0;
        go->PickLOD(&lod, cam, nullptr);
        cam->SetNearFar(AsCamera(cam)->GetZNear(), s_DrawCtxZFar);

        if ((unsigned short)lod < SPHERE_STRADDLING)
            return;
        if ((short)(lod >> 16) >= LOD_GROUP_CULLED)
            return;

        float fogFactor = 0.0f;
        if (go->GetNebula(&fogFactor) != nullptr)
            return;

        s_Buckets[DRAW_BUCKET_DISTANT].push_back(new CFZItemGameObject(distSq, go, lod));
    }

    // Picks the bucket by distance, nebula and the Nomad flag of the archetype.
    // Retail: 0x0051f2c0
    void EnqueueObject(CClientGameobj* go, CSpaceCamera* cam)
    {
        ICamera* const camera = AsCamera(cam);

        Vector const offset = go->GetPosition() - *camera->GetPosition();
        float distSq = Dot(offset, offset);
        if (distSq >= s_SpaceDrawRange * s_SpaceDrawRange)
        {
            EnqueueDistantSolar(go, cam, distSq);
            return;
        }

        // Measured from the surface.
        if (go->GetManagerKind() == ClientGameobjKind::SOLAR)
        {
            CObject* const obj = go->GetObject();
            CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
            if (((unsigned char)solar->GetType() & CELESTIAL_BODY_TYPES) != 0 &&
                static_cast<CClientSolarGameobj*>(go)->StarSphere == 0)
            {
                Vector center;
                const double radius = go->GetPhysicalRadiusAndCenter(center);
                distSq = (float)(distSq - radius * radius);
            }
        }

        // The fog of another nebula does not count for the tests below.
        unsigned bucket = DRAW_BUCKET_NEAR;
        if (s_FieldController != nullptr)
        {
            float enclose = 0.0f;
            CNebulaEffect* const nebula = go->GetNebula(&enclose);

            float controllerFogFactor;
            if (nebula != s_FieldController)
            {
                if (enclose > OTHER_NEBULA_MAX_FOG_FACTOR)
                    return;
                controllerFogFactor = 0.0f;
            }
            else
            {
                controllerFogFactor = enclose;
                if (enclose > 0.0f)
                    bucket = DRAW_BUCKET_IN_FIELD;
            }

            if (s_FieldEnclosure == FIELD_ENCLOSURE_INSIDE)
            {
                if (controllerFogFactor <= 0.0f)
                    return;
            }
            else if (s_FieldEnclosure == FIELD_ENCLOSURE_NONE)
            {
                if (controllerFogFactor >= 1.0f)
                    return;
            }
            else
            {
                if (controllerFogFactor >= 1.0f && distSq > s_FieldRadiusSq)
                    return;
            }
        }

        unsigned lod = 0;
        go->PickLOD(&lod, cam, nullptr);
        if ((unsigned short)lod < SPHERE_STRADDLING)
            return;
        if ((short)(lod >> 16) >= LOD_GROUP_CULLED)
            return;

        if (distSq < NEAR_BUCKET_DIST_SQ)
            bucket = (s_FieldEnclosure != FIELD_ENCLOSURE_NONE) ? DRAW_BUCKET_IN_FIELD : DRAW_BUCKET_NEAR;

        CObject* const obj = go->GetObject();
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        {
            Archetype::CEqObjArchetype const* const arch =
                static_cast<Archetype::CEqObjArchetype const*>(obj->GetArchetype());
            if (arch != nullptr && arch->Nomad)
                bucket += DRAW_BUCKET_NOMAD_OFFSET;
        }

        s_Buckets[bucket].push_back(new CFZItemGameObject(distSq, go, lod));
    }

    // Retail: 0x0051f7d0
    void EnqueueByManagerKind(ClientGameobjKind managerKind, CSpaceCamera* cam)
    {
        CClientGameobj* go = ClientObjDB_GetKindHead(&managerKind);
        for (; go != nullptr; go = go->GetListNext())
            EnqueueObject(go, cam);
    }

    constexpr int SORT_INSERT_THRESHOLD = 17;
    constexpr int SORT_GUARD_COUNT = SORT_INSERT_THRESHOLD - 1;

    float NodeKey(CFZItem* node)
    {
        return node->DistSq;
    }

    CFZItem* MedianOfThree(CFZItem* firstNode, CFZItem* midNode,
                                  CFZItem* lastNode)
    {
        float const kFirst = NodeKey(firstNode);
        float const kMid = NodeKey(midNode);
        float const kLast = NodeKey(lastNode);
        CFZItem* pivot = firstNode;
        if (kFirst <= kMid)
        {
            if (kFirst <= kLast)
            {
                pivot = midNode;
                if (kLast < kMid)
                    pivot = lastNode;
            }
        }
        else
        {
            pivot = midNode;
            if (kMid <= kLast)
            {
                pivot = firstNode;
                if (kLast < kFirst)
                    pivot = lastNode;
            }
        }
        return pivot;
    }

    // Descending by distance. Returns the start of the second part.
    // Retail: 0x0051fd90
    CFZItem** PartitionDescending(CFZItem** first, CFZItem** last,
                                         CFZItem* pivot)
    {
        float const pivotKey = NodeKey(pivot);
        while (true)
        {
            while (pivotKey < NodeKey(*first))
                ++first;
            do
            {
                --last;
            } while (NodeKey(*last) < pivotKey);
            if (last <= first)
                break;
            CFZItem* tmp = *first;
            *first = *last;
            *last = tmp;
            ++first;
        }
        return first;
    }

    // For [first, last), descending. *first can be moved.
    void InsertionSortGuarded(CFZItem** first, CFZItem** last)
    {
        if (first == last)
            return;
        CFZItem** next = first + 1;
        while (next != last)
        {
            CFZItem* key = *next;
            CFZItem** hole = next;
            if (NodeKey(*first) < NodeKey(key))
            {
                for (; first != hole; --hole)
                    *hole = *(hole - 1);
                *first = key;
            }
            else
            {
                while (true)
                {
                    if (!(NodeKey(*(hole - 1)) < NodeKey(key)))
                        break;
                    *hole = *(hole - 1);
                    --hole;
                }
                *hole = key;
            }
            ++next;
        }
    }

    // Needs a node before first that is not nearer than any in the range.
    void InsertionSortUnguarded(CFZItem** first, CFZItem** last)
    {
        for (CFZItem** next = first; next != last; ++next)
        {
            CFZItem* key = *next;
            CFZItem** hole = next;
            while (true)
            {
                if (!(NodeKey(*(hole - 1)) < NodeKey(key)))
                    break;
                *hole = *(hole - 1);
                --hole;
            }
            *hole = key;
        }
    }

    // Leaves runs shorter than SORT_INSERT_THRESHOLD unsorted.
    // Retail: 0x0051fc90
    void SortRangeIntrosort(CFZItem** first, CFZItem** last)
    {
        for (;;)
        {
            int const count = (int)(last - first);
            if (count < SORT_INSERT_THRESHOLD)
                return;

            CFZItem* pivot = MedianOfThree(*first, *(first + count / 2), *(last - 1));

            CFZItem** mid = last;
            CFZItem** left = first;
            float const pivotKey = NodeKey(pivot);
            while (true)
            {
                while (pivotKey < NodeKey(*left))
                    ++left;
                do
                {
                    --mid;
                } while (NodeKey(*mid) < pivotKey);
                if (mid <= left)
                    break;
                CFZItem* tmp = *left;
                *left = *mid;
                *mid = tmp;
                ++left;
            }

            // The smaller part by recursion.
            if ((left - first) < (last - left))
            {
                SortRangeIntrosort(first, left);
                first = left;
            }
            else
            {
                SortRangeIntrosort(left, last);
                last = left;
            }
        }
    }

    // From far to near. The first SORT_GUARD_COUNT nodes stop the final insertion pass.
    // Retail: 0x0051eda0
    void SortBucketNodes(std::vector<CFZItem*>& nodes)
    {
        CFZItem** first = nodes.empty() ? nullptr : &nodes[0];
        CFZItem** last = first + (int)nodes.size();
        int const count = (int)nodes.size();
        if (count < 2)
            return;

        if (count < SORT_INSERT_THRESHOLD)
        {
            InsertionSortGuarded(first, last);
            return;
        }

        CFZItem** lo = first;
        CFZItem** hi = last;
        while ((hi - lo) > SORT_GUARD_COUNT)
        {
            int const span = (int)(hi - lo);
            CFZItem* pivot = MedianOfThree(*lo, *(lo + span / 2), *(hi - 1));
            CFZItem** mid = PartitionDescending(lo, hi, pivot);
            if ((mid - lo) < (hi - mid))
            {
                SortRangeIntrosort(lo, mid);
                lo = mid;
            }
            else
            {
                SortRangeIntrosort(mid, hi);
                hi = mid;
            }
        }

        InsertionSortGuarded(first, first + SORT_GUARD_COUNT);
        InsertionSortUnguarded(first + SORT_GUARD_COUNT, last);
    }

    void SortBuckets()
    {
        for (std::vector<CFZItem*>& nodes : s_Buckets)
            SortBucketNodes(nodes);
    }

    // Retail: 0x00422910
    void CameraApplyPerspective(CSpaceCamera* cam)
    {
        float const zFar = cam->GetZFar();
        float const zNear = cam->GetZNear();
        float const aspect = cam->GetAspect();
        float const fovY = cam->GetFovYDeg();
        Win3DSetPerspective(fovY, aspect, zNear, zFar);
    }

    // The next link is saved first, because an effect can be released.
    // Retail: 0x004f7810
    void EffectTypeBucketWalk(CSpaceCamera* cam, float dt, int typeIndex)
    {
        EffectTypeLink* node = g_EffectTypeBuckets[typeIndex].Head;
        while (node != nullptr)
        {
            EffectTypeLink* const next = node->Next;
            CEffectBase* const effect = node->Owner;
            node = next;

            if ((effect->EffectFlags & EFFECT_FLAG_DEACTIVATED) != 0)
            {
                effect->UnlinkFromTypeListAndRelease();
                continue;
            }

            if (effect->EngineIndex == -1)
                effect->ApplyFrozenVelocity(dt);

            bool const updateOk = effect->UpdateVisibility(dt, cam);

            EffectTypeInfo const* const info =
                EffectTypeInfoByIndex(effect->EffectTypeID);
            if (!info->VisibilityOffscreen && !updateOk)
            {
                effect->LinkToTypeList();
                effect->FreezeToWorld();
                effect->EffectFlags |= (unsigned)EFFECT_FLAG_DEACTIVATED;
            }
            else
            {
                bool const drawOk =
                    effect->TickDraw(dt, cam);
                if (drawOk && updateOk)
                {
                    effect->BuildGeometry(cam);
                }
            }

            if ((effect->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
            {
                if (effect->IsAlive())
                    continue;
            }
            effect->UnlinkFromTypeListAndRelease();
        }
    }

    // Draws the effects of one type, or of all types with a negative typeIndex.
    // Retail: 0x004f7480
    void SpaceEffectsDrawFrame(CSpaceCamera* cam, float dt, int typeIndex)
    {
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
            return;

        CameraApplyPerspective(cam);

        IRenderPipeline* const pipe = DALib::g_Pipeline;
        int savedDepthFunc = 0;
        int savedDitherEnable = 0;
        pipe->GetRenderState(D3DRS_ZFUNC, &savedDepthFunc);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        pipe->GetRenderState(D3DRS_DITHERENABLE, &savedDitherEnable);
        pipe->SetRenderState(D3DRS_DITHERENABLE, 0);

        ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("effects"));

        IAlchemy* alchemy = DALib::g_Alchemy;
        if (alchemy != nullptr)
        {
            alchemy->SetUseMaterialBatcher(GetGameOption(GAME_OPT_BATCH_PARTICLES) != 0);

            AlchemyDrawFlags flags;
            flags.UseDynamicVB = GetGameOption(GAME_OPT_USE_DYN_VB) == 1;
            flags.CopyToDynamicVB = GetGameOption(GAME_OPT_COPY_TO_DYN_VB) == 1;
            alchemy->SetDrawFlags(&flags);
        }

        DALib::g_MaterialBatcher->SetBinOrder(1, -1);

        float clampedDt = dt;
        if (clampedDt > EFFECT_MAX_STEP_SECONDS)
            clampedDt = EFFECT_MAX_STEP_SECONDS;

        bool didBeamBatch = false;

        if (typeIndex < EFT_CUSTOM_EFFECTS && GetGameOption(GAME_OPT_PARTICLES) != 0 && alchemy != nullptr)
        {
            Genresult const beginHr = alchemy->BeginDraw();
            if ((long)beginHr >= 0)
            {
                if (typeIndex >= 0)
                {
                    EffectTypeBucketWalk(cam, clampedDt, typeIndex);
                }
                else
                {
                    for (int t = 0; t < EFT_CUSTOM_EFFECTS; ++t)
                        EffectTypeBucketWalk(cam, clampedDt, t);
                }
                alchemy->EndDraw();
            }
        }

        if (typeIndex < 0)
        {
            if (g_BeamEffectLiveCount != 0 && g_BeamEffectTexture != nullptr)
            {
                didBeamBatch = true;
                g_EffectVertexBatch.Reset();
            }
            for (int t = EFT_CODE_PROJ_EFFECT; t < EFFECT_TYPE_COUNT; ++t)
                EffectTypeBucketWalk(cam, clampedDt, t);
            if (didBeamBatch)
            {
                EffectVertexBatch::Flush(AsCamera(cam));
            }
        }

        int savedInnerDepthFunc = 0;
        pipe->GetRenderState(D3DRS_ZFUNC, &savedInnerDepthFunc);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        int savedDepthWrite = 0;
        pipe->GetRenderState(D3DRS_ZWRITEENABLE, &savedDepthWrite);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);

        ScreenQuadFlush(pipe, s_EffectsListKey);

        pipe->SetRenderState(D3DRS_ZWRITEENABLE, savedDepthWrite);
        pipe->SetRenderState(D3DRS_ZFUNC, savedInnerDepthFunc);

        DALib::g_MaterialBatcher->SetBinSortKind(
            1, reinterpret_cast<void*>((uintptr_t)BATCH_SORT_ASCENDING));

        pipe->SetRenderState(D3DRS_DITHERENABLE, savedDitherEnable);
        pipe->SetRenderState(D3DRS_ZFUNC, savedDepthFunc);
    }

    // Retail: 0x0051f7a0
    void CFZItemGameObject::Draw(CSpaceCamera* cam)
    {
        unsigned outLOD = 0;
        Gameobj()->SubmitDraw(&outLOD, cam, LODWord, nullptr, nullptr);
    }

    // Retail: 0x0051f780
    DrawCategory CFZItemGameObject::GetCategory()
    {
        ClientGameobjKind const managerKind =
            Gameobj()->GetManagerKind();
        if (managerKind == ClientGameobjKind::SHIP)
            return DRAW_CATEGORY_SHIP;
        return (managerKind != ClientGameobjKind::SOLAR) ? DRAW_CATEGORY_OTHER : DRAW_CATEGORY_SOLAR;
    }

    // Retail: 0x0051ba00
    void CFZItemNebula::Draw(CSpaceCamera* cam)
    {
        Nebula()->DrawFogShell(cam);
        Nebula()->DrawExteriorBitsPass(cam);
    }

    // Retail: 0x0051bdf0
    void CFZItemAsteroidField::Draw(CSpaceCamera* cam)
    {
        Field()->DrawFarPiece(cam, (int)LODWord);
    }

    // Retail: 0x0051c1e0
    void CFZItemPlanetRing::Draw(CSpaceCamera* cam)
    {
        Panels()->DrawPiece(cam, (int)LODWord);
    }

    // Retail: 0x0051f810
    void DrainBucket(CSpaceCamera* cam, unsigned bucket, bool toggleDepthRs)
    {
        CameraApplyPerspective(cam);

        for (CFZItem* const node : s_Buckets[bucket])
        {
            if (toggleDepthRs)
            {
                DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
                DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
            }
            node->Draw(cam);
            DALib::g_MaterialBatcher->FlushAll(true);
        }
        if (toggleDepthRs)
        {
            DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 1);
            DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        }
    }

    // Without depth test, at the distant far plane.
    // Retail: 0x0051f8d0
    void DrainBucket2Special(CSpaceCamera* cam)
    {
        if (s_Buckets[DRAW_BUCKET_DISTANT].empty())
            return;
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        pipe->SetRenderState(D3DRS_ZENABLE, 0);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        cam->SetNearFar(AsCamera(cam)->GetZNear(), g_DistantFarPlane);
        DrainBucket(cam, DRAW_BUCKET_DISTANT, true);
    }

    // Draws the buckets around the fog of the nebula. The fog and the parts outside of it use the
    // distant far plane.
    // Retail: 0x0051f950
    void DrainMeshAndAsteroids(CSpaceCamera* cam)
    {
        ICamera* const camera = AsCamera(cam);
        IRenderPipeline* const pipe = DALib::g_Pipeline;

        cam->SetNearFar(camera->GetZNear(), s_DrawCtxZFar);
        pipe->SetRenderState(D3DRS_ZENABLE, 1);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

        if (s_FieldEnclosure == FIELD_ENCLOSURE_NONE)
        {
            if (s_FieldController != nullptr)
            {
                cam->SetNearFar(camera->GetZNear(), g_DistantFarPlane);
                s_FieldController->DrawFogShell(cam);
                cam->SetNearFar(camera->GetZNear(), s_DrawCtxZFar);
                DrainBucket(cam, DRAW_BUCKET_IN_FIELD, false);
                cam->SetNearFar(camera->GetZNear(), g_DistantFarPlane);
                s_FieldController->DrawExteriorBitsPass(cam);
                cam->SetNearFar(camera->GetZNear(), s_DrawCtxZFar);
            }
            DrainBucket(cam, DRAW_BUCKET_NEAR, false);
            TexturePanelsDrawAll(cam);
            CliAsteroidTickFields(cam);
            DrainBucket(cam, DRAW_BUCKET_NEAR + DRAW_BUCKET_NOMAD_OFFSET, false);
            return;
        }

        DrainBucket(cam, DRAW_BUCKET_NEAR, false);
        DrainBucket(cam, DRAW_BUCKET_NEAR + DRAW_BUCKET_NOMAD_OFFSET, false);

        if (s_FieldEnclosure == FIELD_ENCLOSURE_PARTIAL)
        {
            cam->SetNearFar(camera->GetZNear(), g_DistantFarPlane);
            s_FieldController->DrawFogShell(cam);
            cam->SetNearFar(camera->GetZNear(), s_DrawCtxZFar);
        }

        s_FieldController->DrawFogOverlay(cam);

        // The suns shine through the fog.
        for (CStarSphere* const star : GetStarSphereList())
        {
            float const burnthroughScale = s_FieldController->GetSunBurnthroughScaler();
            float const burnthroughIntensity = s_FieldController->GetSunBurnthroughIntensity();
            float const insideFade = s_FieldController->GetInsideFade();
            star->DrawBillboard(cam, insideFade * burnthroughIntensity, burnthroughScale);
        }

        if (s_FieldEnclosure == FIELD_ENCLOSURE_PARTIAL)
        {
            cam->SetNearFar(camera->GetZNear(), g_DistantFarPlane);
            s_FieldController->DrawExteriorBitsPass(cam);
            cam->SetNearFar(camera->GetZNear(), s_DrawCtxZFar);
        }

        DrainBucket(cam, DRAW_BUCKET_IN_FIELD, false);
        s_FieldController->DrawExclusionShell(cam);
        CliAsteroidTickFields(cam);
        DrainBucket(cam, DRAW_BUCKET_IN_FIELD + DRAW_BUCKET_NOMAD_OFFSET, false);
        s_FieldController->DrawCloudsPanels(cam);
    }
} // namespace

// A field in one piece is sorted by the distance of its zone, else each visible piece is sorted
// by itself.
// Retail: 0x0051ba20
void CGameCamera::EnqueueAsteroidFarHelpers()
{
    float const rangeSq = s_SpaceDrawRange * s_SpaceDrawRange;
    float const nearRange = s_SpaceDrawRange * ASTEROID_NEAR_RANGE_FRACTION;
    float const nearThresh = nearRange * nearRange;

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_ASTEROID_EXT) == 0)
        return;

    struct Ctx
    {
        CSpaceCamera* Cam;
        float RangeSq;
        float NearThresh;
    } ctx = {this, rangeSq, nearThresh};

    CliAsteroidForEach(
        [](CliAsteroid* field, void* raw) {

            Ctx* const c = static_cast<Ctx*>(raw);
            CSpaceCamera* const localCam = c->Cam;
            Universe::IZone* const zone = field->Zone;

            int const pieces = field->PieceCount();
            if (pieces == 1)
            {
                float const score = ZoneSurfaceScore(zone, *localCam->GetPosition(), c->NearThresh);

                if (score < c->RangeSq)
                    s_Buckets[DRAW_BUCKET_NEAR].push_back(new CFZItemAsteroidField(score, field, 0));
                else
                    s_Buckets[DRAW_BUCKET_DISTANT].push_back(new CFZItemAsteroidField(score, field, 0));
                return;
            }

            Vector const* const camPos = localCam->GetPosition();
            Transform const* const viewXform =
                localCam->GetViewTransform();
            for (int piece = 0; piece < pieces; ++piece)
            {
                Vector piecePos = {};
                field->GetPiecePos(piece, &piecePos.x);

                Vector viewPoint = TransformPoint(*viewXform, piecePos);

                float const radius = field->GetPieceRadius(piece);
                unsigned short const classValue =
                    (unsigned short)localCam->ClassifySphere(&viewPoint, radius);
                if (classValue < SPHERE_STRADDLING)
                    continue;

                Vector const offset = piecePos - *camPos;
                float distSq = Dot(offset, offset);

                if (c->RangeSq < distSq)
                {
                    s_Buckets[DRAW_BUCKET_DISTANT].push_back(
                        new CFZItemAsteroidField(distSq, field, (unsigned)piece));
                    continue;
                }

                if (c->NearThresh > distSq)
                    distSq = c->NearThresh + (c->NearThresh - distSq) * ASTEROID_NEAR_SCORE_SCALE;
                s_Buckets[DRAW_BUCKET_NEAR].push_back(
                    new CFZItemAsteroidField(distSq, field, (unsigned)piece));
            }
        },
        &ctx);
}

// A ring in one piece is sorted by the distance of its zone, else each visible piece is sorted by
// itself.
// Retail: 0x0051be10
void CGameCamera::EnqueueTexturePanelPieces()
{
    float const nearRange = s_SpaceDrawRange - PLANET_RING_NEAR_MARGIN;
    float const thresh = nearRange * nearRange;

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;

    for (CTexturePanels* const panels : TexturePanelsList())
    {
        Universe::IZone const* const zone = panels->GetZone();
        int const pieces = panels->GetPieceCount();

        if (pieces == 1)
        {
            float const score = ZoneSurfaceScore(zone, *GetPosition(), PLANET_RING_MIN_SCORE);

            if (score < thresh)
                s_Buckets[DRAW_BUCKET_NEAR].push_back(new CFZItemPlanetRing(score, panels, 0));
            else
                s_Buckets[DRAW_BUCKET_DISTANT].push_back(new CFZItemPlanetRing(score, panels, 0));
            continue;
        }

        const Vector* const camPos = GetPosition();
        Transform const* const viewXform = GetViewTransform();
        for (int piece = 0; piece < pieces; ++piece)
        {
            float const radius = panels->GetPieceRadius(piece);
            Vector const* const center = panels->GetPieceCenter(piece);
            if (center == nullptr)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                      "ring piece returned null position pointer");
            }

            Vector viewCenter = TransformPoint(*viewXform, *center);
            unsigned short const classValue =
                (unsigned short)ClassifySphere(&viewCenter, radius);
            if (classValue < SPHERE_STRADDLING)
                continue;

            Vector const offset = *center - *camPos;
            float const distSq = Dot(offset, offset);

            if (distSq > thresh)
            {
                s_Buckets[DRAW_BUCKET_DISTANT].push_back(
                    new CFZItemPlanetRing(distSq, panels, (unsigned)piece));
                continue;
            }

            // Measured from the surface of the piece, 0 inside it.
            float const nearValue = std::max<float>(distSq - radius * radius, 0.0f);
            s_Buckets[DRAW_BUCKET_NEAR].push_back(
                new CFZItemPlanetRing(nearValue, panels, (unsigned)piece));
        }
    }
}

// Lights the object by its physical radius, but around its position and not the centre of the
// radius. Planets, suns and jump holes get no dynamic lights.
// Retail: 0x00539b40
void CClientGameobj::UpdateDrawLighting(CSpaceCamera* camera)
{
    Vector center;
    float const radius = GetPhysicalRadiusAndCenter(center);

    unsigned type;
    GetType(type);
    bool includeDynamicLights =
        (type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_JUMP_HOLE)) == 0;
    if (EffectPerfOneMinus() < FULL_EFFECT_PERF)
        includeDynamicLights = false;

    Vector const& pos = GetPosition();
    StarSysApplyObjectLighting(&pos, radius, camera, m_CurrentNebula, m_NebulaFogFactor,
                               includeDynamicLights);
}

double SpaceEffectPerfOneMinus()
{
    return EffectPerfOneMinus();
}

void SpaceApplyObjectLighting(Vector const* pos3, float radius, ICamera* camera, CNebulaEffect* nebula,
                              float fogFactor, bool includeDynamicLights)
{
    StarSysApplyObjectLighting(pos3, radius, camera, nebula, fogFactor, includeDynamicLights);
}

// Helpers local to this file.
namespace
{
    // Retail: 0x00504890
    void JumpShipEffectDrawTunnel(JumpShipEffect* jumpFX, CSpaceCamera* cam)
    {
        CGateTunnel* const tunnel = jumpFX->Tunnel;
        if (tunnel != nullptr)
            tunnel->Draw(cam);
    }

    // Retail: 0x00504880
    unsigned char const* JumpShipEffectColor(JumpShipEffect* jumpFX)
    {
        return jumpFX->Color;
    }

    void EnqueueNearbyObjects(CSpaceCamera* cam)
    {
        ISpatialPartition* const bucket =
            GetClientObjDB()->GetBucket(OBJ_DB_TYPE_MASK);
        if (bucket != nullptr)
        {
            Geometry::Sphere query;
            query.radius = s_ObjDBFillRange;
            Vector const* const camPos = AsCamera(cam)->GetPosition();
            query.center = {camPos->x, camPos->y, camPos->z};
            SpatialQueryResult result;
            result.Capacity = _countof(result.Items);
            result.Count = 0;
            if (SpatialFill(bucket, &query, &result) != 0 && result.Count != 0)
            {
                for (unsigned index = 0; index < result.Count; ++index)
                {
                    // EnqueueLargeSolars adds the large solars.
                    CClientGameobj* const go = dynamic_cast<CClientGameobj*>(
                        static_cast<IObjRW*>(result.Items[index]));
                    if (go != nullptr && !ClientObjDB_IsLargeSolar(go))
                        EnqueueObject(go, cam);
                }
            }
        }

        // The object of the waypoint can be outside of the query range.
        int const waypointObjects = CHUD_Waypoint::GetObjectCount();
        for (int index = 0; index < waypointObjects; ++index)
        {
            IObjRW* const waypointObj = CHUD_Waypoint::GetObjectAt(index);
            EnqueueObject(static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(waypointObj)),
                          cam);
        }
    }

    // Without celestial bodies when the option PLANETS is off.
    void EnqueueLargeSolars(CSpaceCamera* cam)
    {
        size_t it = 0;
        for (CClientGameobj* go = ClientObjDB_LargeSolarFirst(&it); go != nullptr;
             go = ClientObjDB_LargeSolarNext(&it))
        {
            if (GetGameOption(GAME_OPT_PLANETS) == 0)
            {
                CObject* const obj = go->GetObject();
                CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
                if (((unsigned char)solar->GetType() & CELESTIAL_BODY_TYPES) != 0)
                    continue;
            }
            EnqueueObject(go, cam);
        }
    }

    // Each kind needs its layer and its option.
    void EnqueueObjectKinds(unsigned layerFlags, CSpaceCamera* cam)
    {
        if ((layerFlags & SCENE_LAYER_SHIPS) != 0 && GetGameOption(GAME_OPT_SHIPS) != 0)
            EnqueueByManagerKind(ClientGameobjKind::SHIP, cam);
        const unsigned projectileLayer = layerFlags & SCENE_LAYER_PROJECTILES;
        if (projectileLayer != 0 && GetGameOption(GAME_OPT_PROJECTILES) != 0)
            EnqueueByManagerKind(ClientGameobjKind::GUIDED, cam);
        if (projectileLayer != 0)
        {
            if (GetGameOption(GAME_OPT_PROJECTILES) != 0)
                EnqueueByManagerKind(ClientGameobjKind::MINE, cam);
            if (GetGameOption(GAME_OPT_PROJECTILES) != 0)
                EnqueueByManagerKind(ClientGameobjKind::COUNTER_MEASURE, cam);
        }
        if ((layerFlags & SCENE_LAYER_LOOT) != 0 && GetGameOption(GAME_OPT_DEBRIS) != 0)
            EnqueueByManagerKind(ClientGameobjKind::LOOT, cam);
        if ((layerFlags & SCENE_LAYER_DEBRIS) != 0 && GetGameOption(GAME_OPT_DEBRIS) != 0)
            EnqueueByManagerKind(ClientGameobjKind::DEBRIS, cam);
    }

    void DrawEffectsLayer(CSpaceCamera* cam, float farValue)
    {
        CEngineLight::ClearRegisteredList();
        DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0)
        {
            if (s_FieldEnclosure != FIELD_ENCLOSURE_NONE)
            {
                ColorRGB rgb = {0.0f, 0.0f, 0.0f};
                const float fogEnd = s_FieldController->FogFactor(AsCamera(cam)->GetPosition());
                const float fogStart = s_FieldController->GetFogStart();
                FogApplyColorAndRange(&rgb.r, fogStart, fogEnd);
            }
            else
            {
                Win3DDisable(WIN3D_FOG);
            }
            cam->SetNearFar(AsCamera(cam)->GetZNear(), farValue);
            SpaceEffectsDrawFrame(cam, (float)GetClientFrameTimeCapped(), EFFECT_TYPE_ALL);
            Win3DDisable(WIN3D_FOG);
        }
    }
} // namespace

void CGameCamera::DrawJumpTunnel(CClientShipGameobj* ship)
{
    ICamera* const camera = AsCamera(this);
    s_FieldController = nullptr;
    SetNearFar(camera->GetZNear(), s_SpaceDrawFar);

    if (camera->GetHalfFovXDeg() != m_BaseHalfFovXDeg)
        SetHalfFovX(m_BaseHalfFovXDeg);

    JumpShipEffectDrawTunnel(ship->GetJumpEffect(), this);

    unsigned lod = MakeLodWord(0, LOD_GROUP_NONE);
    ship->SubmitDraw(&lod, this, lod, nullptr, nullptr);

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0)
    {
        SpaceEffectsDrawFrame(this, (float)GetClientFrameTimeCapped(), EFT_JUMP_EFFECTS);
        SpaceEffectsDrawFrame(this, (float)GetClientFrameTimeCapped(), EFT_ENGINE_FIRE);
    }

    unsigned char const* const rgb = JumpShipEffectColor(ship->GetJumpEffect());
    if (rgb != nullptr)
    {
        SetFlags(GAME_CAMERA_CLEAR_COLOUR);
        SetClearColor(rgb);
    }
}

void CGameCamera::UpdateClearColor()
{
    unsigned char const* const spaceColor = StarSysSpaceColor();
    unsigned char clearColor[3] = {spaceColor[0], spaceColor[1], spaceColor[2]};
    if (s_FieldController != nullptr && s_FieldController->GetInsideFade() >= 1.0f)
    {
        ColorRGB fog;
        s_FieldController->FillFogRGB(&fog);
        clearColor[0] = (unsigned char)(long)(fog.r * 255.0f);
        clearColor[1] = (unsigned char)(long)(fog.g * 255.0f);
        clearColor[2] = (unsigned char)(long)(fog.b * 255.0f);
    }
    SetFlags(GAME_CAMERA_CLEAR_COLOUR);
    SetClearColor(clearColor);
}

// During a jump only the tunnel and the player's ship are drawn.
// Retail: 0x0051c200
void CGameCamera::DrawScene(unsigned layerFlags, unsigned /*param2*/)
{
    CSpaceCamera* cam = this;
    ICamera* const camera = AsCamera(cam);
    IRenderPipeline* const pipe = DALib::g_Pipeline;

    IObjRW* const playerRW = GetPlayerObjRW();
    if (playerRW != nullptr)
    {
        CClientShipGameobj* const ship =
            static_cast<CClientShipGameobj*>(playerRW);
        if (ship->GetJumpState() == JUMP_STATE_JUMP_OUT_TUNNEL || ship->GetJumpState() == JUMP_STATE_JUMP_IN_TUNNEL)
        {
            DrawJumpTunnel(ship);
            cam->ClearCut();
            return;
        }
    }

    ClearBuckets();
    SelectFieldControllers();

    // Asteroid fields and rings are visible up to the distant far plane.
    if (s_FieldEnclosure != FIELD_ENCLOSURE_INSIDE)
    {
        cam->SetNearFar(camera->GetZNear(), g_DistantFarPlane);
        EnqueueAsteroidFarHelpers();
        EnqueueTexturePanelPieces();
        cam->SetNearFar(camera->GetZNear(), s_SpaceDrawFar);
    }

    // Inside a nebula its fog sets the far plane.
    float farValue;
    if (s_FieldEnclosure != FIELD_ENCLOSURE_INSIDE)
    {
        farValue = s_SpaceDrawFar;
    }
    else
    {
        farValue = s_FieldController->FogFarClamp(s_SpaceDrawFar);
        if (s_ClampFieldFarPlane && farValue > s_SpaceDrawFar)
            farValue = s_SpaceDrawFar;
    }

    cam->SetNearFar(camera->GetZNear(), farValue);
    s_DrawCtxZFar = farValue;

    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0 && GetGameOption(GAME_OPT_SOLAR) != 0)
        EnqueueNearbyObjects(cam);

    if ((layerFlags & SCENE_LAYER_SOLARS) != 0 && GetGameOption(GAME_OPT_SOLAR) != 0 &&
        GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0)
    {
        EnqueueLargeSolars(cam);
    }

    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0)
        EnqueueObjectKinds(layerFlags, cam);

    SortBuckets();
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);

    if (s_FieldEnclosure != FIELD_ENCLOSURE_INSIDE && GetGameOption(GAME_OPT_BACKGROUND_GROUP) != 0 && (layerFlags & SCENE_LAYER_BACKGROUND) != 0)
        StarSphereDraw(cam);

    DrainBucket2Special(cam);
    DrainMeshAndAsteroids(cam);

    if ((layerFlags & SCENE_LAYER_EFFECTS) != 0)
    {
        DrawEffectsLayer(cam, farValue);
        ScaleEnvironmentEffects();
    }

    pipe->SetRenderState(D3DRS_AMBIENT, -1);

    UpdateClearColor();
    cam->ClearCut();
}

// The HUD is drawn over the scene, so the depth is cleared first.
// Retail: 0x0051b250
void CHUDCamera::DrawSceneAndHUD(unsigned layerFlags, unsigned param2)
{
    if (!CameraHasWatchedObject(this))
        return;

    CGameCamera::DrawScene(layerFlags, param2);

    if (GetGameOption(GAME_OPT_HUD) != 0)
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);

    CHUDCamera::DrawScene(layerFlags, param2);
}

// Draws the suns before the cockpit. Inside a nebula they are hidden.
// Retail: 0x0051c970
void CSpaceCamera::EnvFXBeginCockpitPass()
{
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN_EFFECTS) == 0)
        return;

    for (CStarSphere* const star : GetStarSphereList())
    {
        if (s_FieldEnclosure == FIELD_ENCLOSURE_INSIDE && g_SunHiddenByNebula)
        {
            star->SetZoneOcclusion(1.0f);
        }
        else
        {
            star->Draw(this, 1.0f);
        }
    }
}

// Draws the flares after the cockpit.
// Retail: 0x0051c9e0
void CSpaceCamera::EnvFXEndCockpitPass()
{
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN_EFFECTS) == 0)
        return;

    for (CStarSphere* const star : GetStarSphereList())
    {
        star->DrawFlare(this, 1.0f);
    }
}

int SpaceCollectNearbyLights(CEngineLight** outSlots, int maxSlots, float const* pos3, float radius,
                             bool includeDynamicLights)
{
    return CollectNearbyLights(outSlots, maxSlots, pos3, radius, includeDynamicLights);
}

// Retail: 0x00410130
void SpaceResetFarClip()
{
    s_SpaceDrawRange = s_DefaultDrawRange;
    s_SpaceDrawFar = FAR_CLIP_MARGIN + s_DefaultDrawRange;
}

// Retail: 0x00410150
void SpaceSetFarClip(float farClip)
{
    if (farClip < FAR_CLIP_MARGIN)
        farClip = FAR_CLIP_MARGIN;
    s_SpaceDrawFar = farClip;
    s_SpaceDrawRange = farClip - FAR_CLIP_MARGIN;
}

CNebulaEffect* GetSpaceFieldController()
{
    return s_FieldController;
}

FieldEnclosure GetSpaceFieldEnclosure()
{
    return s_FieldEnclosure;
}

float GetSpaceFieldRadiusSq()
{
    return s_FieldRadiusSq;
}

// Retail: 0x0051fbc0
void SpaceDrawQueueRelease()
{
    ClearBuckets();
}
