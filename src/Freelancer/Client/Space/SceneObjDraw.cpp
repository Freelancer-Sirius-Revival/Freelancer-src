// Draws the scene in space: lights the objects, sorts them from far to near and draws them, the
// nebula and the effects.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp (scene draw) and Gameobj.cpp (object draw).

#include "SceneObjDraw.h"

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
#include "Space/Environment/PlanetRing.h"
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
#include <cstdint>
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
                            "Original: 20000. Multiplayer advantage: ships drawn farther away.")
            .AtLeast(0.0),
        DecompExtended::Float("Space", "object_query_range", &s_ObjDBFillRange,
                            DEFAULT_OBJECT_QUERY_RANGE,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Search radius around the camera for small solars to draw each frame. "
                            "Ships, projectiles, loot and debris are not limited by it. Original: "
                            "10000.")
            .AtLeast(0.0),
        DecompExtended::Float("Space", "distant_far_plane", &g_DistantFarPlane,
                            DEFAULT_DISTANT_FAR_PLANE,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Far plane for distant solars, the star sphere, asteroid bands and "
                            "the outside of nebulae, also used to pick the detail level of "
                            "distant solars. The far clip still limits other objects. "
                            "Multiplayer advantage: these are drawn farther away.")
            .AtLeast(1000.0),
        DecompExtended::Bool("Space", "clamp_field_far_plane", &s_ClampFieldFarPlane, true,
                           DecompExtended::SIDE_CLIENT,
                           "Inside a nebula, objects are drawn at most as far as elsewhere in the "
                           "system. Off, the end of the nebula's fog sets the distance, which can "
                           "be farther. Multiplayer advantage when off: a farther view inside "
                           "nebulae."),
    };

    DecompExtended::Registration s_SceneDrawKeysRegistration(SCENE_DRAW_KEYS);

    struct CFZItem
    {
        explicit CFZItem(float distSq) : DistSq(distSq) {}
        virtual ~CFZItem() = default;
        virtual void Draw(CSpaceCamera* cam) = 0;
        virtual DrawCategory GetCategory() const = 0;
        float DistSq;           // squared distance
    };

    struct CFZItemNebula final : CFZItem
    {
        CFZItemNebula(float distSq, CNebulaEffect* nebula) : CFZItem(distSq), Nebula(nebula) {}
        void Draw(CSpaceCamera* cam) override;
        // Retail: 0x00517320
        DrawCategory GetCategory() const override { return DRAW_CATEGORY_OTHER; }
        CNebulaEffect* Nebula;
    };

    struct CFZItemGameObject final : CFZItem
    {
        CFZItemGameObject(float distSq, CClientGameobj* gameobj, LodResult lod)
            : CFZItem(distSq), Gameobj(gameobj), LOD(lod)
        {
        }
        void Draw(CSpaceCamera* cam) override;
        DrawCategory GetCategory() const override;
        CClientGameobj* Gameobj;
        LodResult LOD;
    };

    struct CFZItemAsteroidField final : CFZItem
    {
        CFZItemAsteroidField(float distSq, CliAsteroid* field, unsigned piece)
            : CFZItem(distSq), Field(field), Piece(piece)
        {
        }
        void Draw(CSpaceCamera* cam) override;
        // Retail: 0x00517320
        DrawCategory GetCategory() const override { return DRAW_CATEGORY_OTHER; }
        CliAsteroid* Field;
        unsigned Piece;
    };

    struct CFZItemPlanetRing final : CFZItem
    {
        CFZItemPlanetRing(float distSq, CPlanetRing* ring, unsigned piece)
            : CFZItem(distSq), Ring(ring), Piece(piece)
        {
        }
        void Draw(CSpaceCamera* cam) override;
        // Retail: 0x00517320
        DrawCategory GetCategory() const override { return DRAW_CATEGORY_OTHER; }
        CPlanetRing* Ring;
        unsigned Piece;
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

    void SetFarPlane(CSpaceCamera* cam, float zFar)
    {
        cam->SetNearFar(AsCamera(cam)->GetZNear(), zFar);
    }

    bool CameraHasWatchedObject(CSpaceCamera* cam)
    {
        CGameCamera const* gc = static_cast<CGameCamera*>(cam);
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

    ICamera const* const camera = AsCamera(this);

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
        if (score >= s_FieldBestScore)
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

// Helpers local to this file.
namespace
{
    // The caller releases it. Null when the engine has none.
    IFLAppearance* QueryAppearance()
    {
        IFLAppearance* appearance = nullptr;
        if (DALib::g_Engine->QueryInterface(IID_IFLAppearance, reinterpret_cast<void**>(&appearance)) < 0)
            return nullptr;
        return appearance;
    }
} // namespace

// False also when the engine has no IFLAppearance.
// Retail: 0x00533880
bool SetAppearanceInstanceValue(InstanceIndex instID, void* value)
{
    IFLAppearance* const appearance = QueryAppearance();
    if (appearance == nullptr)
        return false;
    bool const ok = appearance->SetInstanceValue((int)instID, value) >= 0;
    appearance->Release();
    return ok;
}

// Retail: 0x00533930
bool GetAppearanceOverrideMaterial(unsigned long index, void** out)
{
    IFLAppearance* const appearance = QueryAppearance();
    if (appearance == nullptr)
        return false;
    bool const ok = appearance->GetOverrideMaterial(index, out) >= 0;
    appearance->Release();
    return ok;
}

// Helpers local to this file.
namespace
{
    unsigned long s_EffectsListKey = 0xffffffff;
} // namespace

// Helpers local to this file.
namespace
{
    // Beyond the draw range only solars outside of every nebula are drawn.
    void EnqueueDistantSolar(CClientGameobj* go, CSpaceCamera* cam, float distSq)
    {
        if (go->GetManagerKind() != ClientGameobjKind::SOLAR)
            return;
        if (s_FieldEnclosure == FIELD_ENCLOSURE_INSIDE)
            return;

        // The distant far plane counts for the LOD.
        SetFarPlane(cam, g_DistantFarPlane);
        LodResult const lod = go->PickLOD(cam, {});
        SetFarPlane(cam, s_DrawCtxZFar);

        if (!lod.IsDrawn())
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
        ICamera const* const camera = AsCamera(cam);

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
            CObject const* const obj = go->GetObject();
            CSolar const* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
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
            CNebulaEffect const* const nebula = go->GetNebula(&enclose);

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

        LodResult const lod = go->PickLOD(cam, {});
        if (!lod.IsDrawn())
            return;

        if (distSq < NEAR_BUCKET_DIST_SQ)
            bucket = (s_FieldEnclosure != FIELD_ENCLOSURE_NONE) ? DRAW_BUCKET_IN_FIELD : DRAW_BUCKET_NEAR;

        CObject const* const obj = go->GetObject();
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
        CClientGameobj* go = ClientObjDB_GetKindHead(managerKind);
        for (; go != nullptr; go = go->GetListNext())
            EnqueueObject(go, cam);
    }

    // From far to near.
    // Retail: 0x0051eda0
    void SortBuckets()
    {
        for (std::vector<CFZItem*>& nodes : s_Buckets)
        {
            std::sort(nodes.begin(), nodes.end(),
                      [](CFZItem const* a, CFZItem const* b) { return a->DistSq > b->DistSq; });
        }
    }

    // Retail: 0x00422910
    void CameraApplyPerspective(CSpaceCamera const* cam)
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
        EffectTypeLink const* node = g_EffectTypeBuckets[typeIndex].Head;
        while (node != nullptr)
        {
            EffectTypeLink const* const next = node->Next;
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
            bool const drawBeams = BeamBatchBegin();
            for (int t = EFT_CODE_PROJ_EFFECT; t < EFFECT_TYPE_COUNT; ++t)
                EffectTypeBucketWalk(cam, clampedDt, t);
            if (drawBeams)
                BeamBatchDraw(AsCamera(cam));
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
        Gameobj->SubmitDraw(cam, LOD, nullptr, nullptr);
    }

    // Retail: 0x0051f780
    DrawCategory CFZItemGameObject::GetCategory() const
    {
        ClientGameobjKind const managerKind =
            Gameobj->GetManagerKind();
        if (managerKind == ClientGameobjKind::SHIP)
            return DRAW_CATEGORY_SHIP;
        return (managerKind != ClientGameobjKind::SOLAR) ? DRAW_CATEGORY_OTHER : DRAW_CATEGORY_SOLAR;
    }

    // Retail: 0x0051ba00
    void CFZItemNebula::Draw(CSpaceCamera* cam)
    {
        Nebula->DrawFogShell(cam);
        Nebula->DrawExteriorBitsPass(cam);
    }

    // Retail: 0x0051bdf0
    void CFZItemAsteroidField::Draw(CSpaceCamera* cam)
    {
        Field->DrawFarPiece(cam, (int)Piece);
    }

    // Retail: 0x0051c1e0
    void CFZItemPlanetRing::Draw(CSpaceCamera* cam)
    {
        Ring->DrawPiece(cam, (int)Piece);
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
    void DrawDistantBucket(CSpaceCamera* cam)
    {
        if (s_Buckets[DRAW_BUCKET_DISTANT].empty())
            return;
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        pipe->SetRenderState(D3DRS_ZENABLE, 0);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        SetFarPlane(cam, g_DistantFarPlane);
        DrainBucket(cam, DRAW_BUCKET_DISTANT, true);
    }

    // Draws the buckets around the fog of the nebula. The fog and the parts outside of it use the
    // distant far plane.
    // Retail: 0x0051f950
    void DrawNearBuckets(CSpaceCamera* cam)
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;

        SetFarPlane(cam, s_DrawCtxZFar);
        pipe->SetRenderState(D3DRS_ZENABLE, 1);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

        if (s_FieldEnclosure == FIELD_ENCLOSURE_NONE)
        {
            if (s_FieldController != nullptr)
            {
                SetFarPlane(cam, g_DistantFarPlane);
                s_FieldController->DrawFogShell(cam);
                SetFarPlane(cam, s_DrawCtxZFar);
                DrainBucket(cam, DRAW_BUCKET_IN_FIELD, false);
                SetFarPlane(cam, g_DistantFarPlane);
                s_FieldController->DrawExteriorBitsPass(cam);
                SetFarPlane(cam, s_DrawCtxZFar);
            }
            DrainBucket(cam, DRAW_BUCKET_NEAR, false);
            PlanetRingsDrawClouds(cam);
            CliAsteroidTickFields(cam);
            DrainBucket(cam, DRAW_BUCKET_NEAR + DRAW_BUCKET_NOMAD_OFFSET, false);
            return;
        }

        DrainBucket(cam, DRAW_BUCKET_NEAR, false);
        DrainBucket(cam, DRAW_BUCKET_NEAR + DRAW_BUCKET_NOMAD_OFFSET, false);

        if (s_FieldEnclosure == FIELD_ENCLOSURE_PARTIAL)
        {
            SetFarPlane(cam, g_DistantFarPlane);
            s_FieldController->DrawFogShell(cam);
            SetFarPlane(cam, s_DrawCtxZFar);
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
            SetFarPlane(cam, g_DistantFarPlane);
            s_FieldController->DrawExteriorBitsPass(cam);
            SetFarPlane(cam, s_DrawCtxZFar);
        }

        DrainBucket(cam, DRAW_BUCKET_IN_FIELD, false);
        s_FieldController->DrawExclusionShell(cam);
        CliAsteroidTickFields(cam);
        DrainBucket(cam, DRAW_BUCKET_IN_FIELD + DRAW_BUCKET_NOMAD_OFFSET, false);
        s_FieldController->DrawCloudsPanels(cam);
    }
} // namespace

// Helpers local to this file.
namespace
{
    bool IsSphereInView(CSpaceCamera& cam, Vector const& center, float radius)
    {
        Vector const viewCenter = TransformPoint(*cam.GetViewTransform(), center);
        return (unsigned short)cam.ClassifySphere(&viewCenter, radius) >= SPHERE_STRADDLING;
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

    for (CliAsteroid* const field : GetAsteroidFields())
    {
        Universe::IZone const* const zone = field->Zone;

        int const pieces = field->PieceCount();
        if (pieces == 1)
        {
            float const score = ZoneSurfaceScore(zone, *GetPosition(), nearThresh);

            if (score < rangeSq)
                s_Buckets[DRAW_BUCKET_NEAR].push_back(new CFZItemAsteroidField(score, field, 0));
            else
                s_Buckets[DRAW_BUCKET_DISTANT].push_back(new CFZItemAsteroidField(score, field, 0));
            continue;
        }

        Vector const* const camPos = GetPosition();
        for (int piece = 0; piece < pieces; ++piece)
        {
            Vector piecePos = {};
            field->GetPiecePos(piece, &piecePos.x);

            if (!IsSphereInView(*this, piecePos, field->GetPieceRadius(piece)))
                continue;

            Vector const offset = piecePos - *camPos;
            float distSq = Dot(offset, offset);

            if (rangeSq < distSq)
            {
                s_Buckets[DRAW_BUCKET_DISTANT].push_back(
                    new CFZItemAsteroidField(distSq, field, (unsigned)piece));
                continue;
            }

            if (nearThresh > distSq)
                distSq = nearThresh + (nearThresh - distSq) * ASTEROID_NEAR_SCORE_SCALE;
            s_Buckets[DRAW_BUCKET_NEAR].push_back(
                new CFZItemAsteroidField(distSq, field, (unsigned)piece));
        }
    }
}

// A ring in one piece is sorted by the distance of its zone, else each visible piece is sorted by
// itself.
// Retail: 0x0051be10
void CGameCamera::EnqueuePlanetRingPieces()
{
    float const nearRange = s_SpaceDrawRange - PLANET_RING_NEAR_MARGIN;
    float const thresh = nearRange * nearRange;

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;

    for (CPlanetRing* const ring : PlanetRingList())
    {
        Universe::IZone const* const zone = ring->GetZone();
        int const pieces = ring->GetPieceCount();

        if (pieces == 1)
        {
            float const score = ZoneSurfaceScore(zone, *GetPosition(), PLANET_RING_MIN_SCORE);

            if (score < thresh)
                s_Buckets[DRAW_BUCKET_NEAR].push_back(new CFZItemPlanetRing(score, ring, 0));
            else
                s_Buckets[DRAW_BUCKET_DISTANT].push_back(new CFZItemPlanetRing(score, ring, 0));
            continue;
        }

        const Vector* const camPos = GetPosition();
        for (int piece = 0; piece < pieces; ++piece)
        {
            float const radius = ring->GetPieceRadius(piece);
            Vector const* const center = ring->GetPieceCenter(piece);
            if (center == nullptr)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                      "ring piece returned null position pointer");
                continue;
            }

            if (!IsSphereInView(*this, *center, radius))
                continue;

            Vector const offset = *center - *camPos;
            float const distSq = Dot(offset, offset);

            if (distSq > thresh)
            {
                s_Buckets[DRAW_BUCKET_DISTANT].push_back(
                    new CFZItemPlanetRing(distSq, ring, (unsigned)piece));
                continue;
            }

            // Measured from the surface of the piece, 0 inside it.
            float const nearValue = std::max<float>(distSq - radius * radius, 0.0f);
            s_Buckets[DRAW_BUCKET_NEAR].push_back(
                new CFZItemPlanetRing(nearValue, ring, (unsigned)piece));
        }
    }
}

// Helpers local to this file.
namespace
{
    // Retail: 0x00504890
    void JumpShipEffectDrawTunnel(JumpShipEffect const* jumpFX, CSpaceCamera* cam)
    {
        CGateTunnel* const tunnel = jumpFX->Tunnel;
        if (tunnel != nullptr)
            tunnel->Draw(cam);
    }

    // Retail: 0x00504880
    unsigned char const* JumpShipEffectColor(JumpShipEffect const* jumpFX)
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
                CObject const* const obj = go->GetObject();
                CSolar const* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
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
        if ((layerFlags & SCENE_LAYER_PROJECTILES) != 0 && GetGameOption(GAME_OPT_PROJECTILES) != 0)
        {
            EnqueueByManagerKind(ClientGameobjKind::GUIDED, cam);
            EnqueueByManagerKind(ClientGameobjKind::MINE, cam);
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
            SetFarPlane(cam, farValue);
            SpaceEffectsDrawFrame(cam, (float)GetClientFrameTimeCapped(), EFFECT_TYPE_ALL);
            Win3DDisable(WIN3D_FOG);
        }
    }
} // namespace

void CGameCamera::DrawJumpTunnel(CClientShipGameobj* ship)
{
    ICamera const* const camera = AsCamera(this);
    s_FieldController = nullptr;
    SetFarPlane(this, s_SpaceDrawFar);

    if (camera->GetHalfFovXDeg() != m_BaseHalfFovXDeg)
        SetHalfFovX(m_BaseHalfFovXDeg);

    JumpShipEffectDrawTunnel(ship->GetJumpEffect(), this);

    ship->SubmitDraw(this, {}, nullptr, nullptr);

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
void CGameCamera::DrawScene(unsigned layerFlags, unsigned /*unused*/)
{
    CSpaceCamera* const cam = this;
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
        SetFarPlane(cam, g_DistantFarPlane);
        EnqueueAsteroidFarHelpers();
        EnqueuePlanetRingPieces();
        SetFarPlane(cam, s_SpaceDrawFar);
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

    SetFarPlane(cam, farValue);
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

    DrawDistantBucket(cam);
    DrawNearBuckets(cam);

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
void CHUDCamera::DrawSceneAndHUD(unsigned layerFlags, unsigned unused)
{
    if (!CameraHasWatchedObject(this))
        return;

    CGameCamera::DrawScene(layerFlags, unused);

    if (GetGameOption(GAME_OPT_HUD) != 0)
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);

    CHUDCamera::DrawScene(layerFlags, unused);
}

// Helpers local to this file.
namespace
{
    bool SunEffectsShown()
    {
        return GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 && GetGameOption(GAME_OPT_SUN) != 0 &&
               GetGameOption(GAME_OPT_SUN_EFFECTS) != 0;
    }
} // namespace

// Draws the suns before the cockpit. Inside a nebula they are hidden.
// Retail: 0x0051c970
void CSpaceCamera::EnvFXBeginCockpitPass()
{
    if (!SunEffectsShown())
        return;

    for (CStarSphere* const star : GetStarSphereList())
        star->Draw(this, 1.0f, s_FieldEnclosure == FIELD_ENCLOSURE_INSIDE);
}

// Draws the flares after the cockpit.
// Retail: 0x0051c9e0
void CSpaceCamera::EnvFXEndCockpitPass()
{
    if (!SunEffectsShown())
        return;

    for (CStarSphere* const star : GetStarSphereList())
    {
        star->DrawFlare(this, 1.0f);
    }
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
