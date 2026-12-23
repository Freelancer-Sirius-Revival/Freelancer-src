// The dynamic asteroids of a field: places them around the camera and draws them.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#include "CliDynamicAsteroid.h"

#include "AsteroidBillboardBatch.h"
#include "CliAsteroid.h"
#include "CliDynamicAsteroidGameobj.h"
#include "Common/Asteroid.h"
#include "Common/Projectile.h"

#include "DALib/DALib.h"
#include "CliAsteroidMed.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/GameLight.h"
#include "Common/INIColor.h"
#include "Core/GameOptions.h"
#include "Space/Effects/ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Render/IMaterial.h"
#include "Render/IRenderPipeline.h"
#include "Render/IMesh.h"
#include "RendComp/RendComp.h"
#include "Render/Slots.h"
#include "Network/ServerConnect.h"
#include "SoundManager/SoundManager.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "StarSys.h"
#include "Common/Graphics/VisEffectArch.h"
#include "X86Math/X86Math.h"

#include <cstdint>
#include <cstdlib>
#include <float.h>

namespace
{
    // A more transparent asteroid is not drawn.
    constexpr float VISIBLE_ALPHA = 0.005f;
    // A lower immersion counts as outside the zone.
    constexpr float SPAWN_IMMERSION = 0.001f;
    // Times the squared placement radius: beyond it a rock gets a new place.
    constexpr float FAR_FACTOR = 1.05f;
    // Times the squared placement radius: the width of the fade.
    constexpr float FADE_FACTOR = 0.35f;
    // Times the placement radius: how far ahead of the camera the rocks are placed.
    constexpr double PLACEMENT_INNER_FACTOR = 0.7;
} // namespace

// Retail: 0x005256a0
CliDynamicAsteroid::CliDynamicAsteroid(CmnAsteroid::AsteroidField* cmnField)
    : m_CmnField(cmnField)
{
    if (this->m_CmnField == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "NULL common field passed to dynamic asteroid manager");
    }
}

// The object database deletes the rocks later.
// Retail: 0x005267b0
void CliDynamicAsteroid::ReleaseSlots()
{
    for (CCliDynamicAsteroidGameobj*& rock : m_Slots)
    {
        if (rock == nullptr)
            continue;
        rock->MarkForRemoval(true);
        rock = nullptr;
    }
}

// Retail: 0x00525760
CliDynamicAsteroid::~CliDynamicAsteroid()
{
    if (m_Arch != nullptr)
        m_Arch->Release();
    ReleaseSlots();
}

void CliDynamicAsteroid::AllocateSlots()
{
    int const slotCount = (int)(
        (double)m_CountINI * m_DetailScale + 0.5f);
    m_Slots.assign((size_t)(slotCount > 0 ? slotCount : 0), nullptr);
}

void CliDynamicAsteroid::ResizeSlots(float detailScale, float invDetailScale)
{
    m_DetailScale = detailScale;
    InvDetailScale = invDetailScale;
    AllocateSlots();
}

// Without an archetype there is no mesh.
void CliDynamicAsteroid::LoadMesh()
{
    m_Mesh.Clear();

    if (m_Arch == nullptr)
        return;

    IMeshRead* mesh = nullptr;
    IRenderableMesh* rMesh = nullptr;
    int const engineIndex = (int)m_Arch->EngineIndex;
    if (DALib::g_Engine->QueryEngineComponent(engineIndex, IID_IMeshRead,
                                            reinterpret_cast<void**>(&mesh)) < 0)
        return;
    m_Mesh.TakeMaterial(mesh);
    DALib::g_Renderer->SetArchetypeLOD((intptr_t)engineIndex, 0);
    if (DALib::g_Engine->QueryEngineComponent(engineIndex, IID_IRenderableMesh,
                                            reinterpret_cast<void**>(&rMesh)) >= 0)
    {
        Matrix const identity(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        m_Mesh.Append(rMesh, identity, {0.0f, 0.0f, 0.0f});
        rMesh->Release();
    }
    mesh->Release();
}

// Retail: 0x00525800
void CliDynamicAsteroid::ParseINI(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("asteroid"))
        {
            char const* const name = reader.GetValueString(0);
            IDString id;
            id.ID = CreateID(name);
            m_Arch = Archetype::GetDynamicAsteroid(Archetype::GetDynamicAsteroidID(id));
            if (m_Arch == nullptr)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: dynamic asteroid archetype (%s) not found",
                      __FILE__, __LINE__, name);
            }
            if (m_Arch != nullptr)
            {
                m_Arch->Load();
                if (m_Arch->Companion != nullptr)
                    m_Arch->Companion->Load(0);
            }
        }
        else if (reader.IsValue("count"))
        {
            m_CountINI = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("placement_radius"))
        {
            float const radius = reader.GetValueFloat(0);
            m_PlacementRadius = radius;
            m_PlacementRadiusInner = (float)(radius * PLACEMENT_INNER_FACTOR);
        }
        else if (reader.IsValue("max_velocity"))
        {
            m_MaxVelocity = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_angular_velocity"))
        {
            m_MaxAngularVelocity = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color_shift"))
        {
            m_ColorShift = ReadColor(reader);
        }
    }

    ReleaseSlots();
    AllocateSlots();

    LoadMesh();
}

// Without collisions until it is placed.
// Retail: 0x00526650
CCliDynamicAsteroidGameobj* CliDynamicAsteroid::Spawn()
{
    CCliDynamicAsteroidGameobj* const go = new CCliDynamicAsteroidGameobj(this);
    go->Create(m_Arch);
    CObject* const obj = go->GetObject();
    CDynamicAsteroid* const dynamic =
        ObjectCast<CDynamicAsteroid>(obj, CObject::CLASS_DYNAMIC_ASTEROID);
    CDynamicAsteroid::CreateParms parms;
    parms.Velocity = {0.0f, 0.0f, 0.0f};
    parms.AngularVelocity = {0.0f, 0.0f, 0.0f};
    parms.SystemID = StarSysGetActiveSystemID();
    dynamic->Init(parms);
    if (go->GetObject() != nullptr)
        PhySys::SetCollisionState(go->GetObject(), false);
    go->PostCreateInit();
    ClientObjDB_RegisterGameobj(go, false);
    go->m_Active = false;
    go->m_Placed = false;
    return go;
}

void CliDynamicAsteroid::UpdateSpawnAllowed(Vector const& centre,
                                            Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr)
{
    // No new rocks while the player's ship is in a trade lane or the centre is outside the zone.
    CClientGameobj* const playerGo =
        static_cast<CClientGameobj*>(GetPlayerObjRW());
    CObject* const playerObj = (playerGo != nullptr) ? playerGo->GetObject() : nullptr;
    if (playerObj != nullptr &&
        IsObjectClass(playerObj, CObject::CLASS_SHIP) &&
        static_cast<CShip*>(playerObj)->IsUsingTradelane())
    {
        m_SpawnAllowed = false;
    }
    else if (m_Zone != nullptr && !(m_Zone->GetImmersion(centre) > SPAWN_IMMERSION))
    {
        m_SpawnAllowed = false;
    }
    else
    {
        m_SpawnAllowed = true;
    }
    if (m_SpawnAllowed && exclusionMgr != nullptr)
    {
        m_SpawnAllowed =
            !exclusionMgr->IsExcluded(centre, Exclusion::EOT_DYNAMIC_ASTEROID, nullptr);
    }
}

// The particle effect of the archetype.
void CliDynamicAsteroid::StartEffect(CCliDynamicAsteroidGameobj* go)
{
    // The effect of the last explosion can still run.
    Archetype::CDynamicAsteroidArchetype* const arch = this->m_Arch;
    CParticleEffect* const particle = static_cast<CParticleEffect*>(go->m_Companion.Effect);
    ISoundSource* const sound = go->m_Companion.Sound;
    CGameLight* const light = go->m_Companion.Light;
    bool live = false;
    if (particle != nullptr && (particle->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
        live = true;
    else if (sound != nullptr && sound->IsActive())
        live = true;
    else if (light != nullptr && light->GetAnim().Keys == nullptr)
        live = true;
    if (live)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "dynamic asteroid effect already created");
        go->RemoveEffect(&go->m_Companion);
    }

    Archetype::ICliObj* const cliComp = arch->Companion;
    if (cliComp != nullptr && Archetype::CliDynamicAsteroidHasParticleEffect(cliComp))
    {
        Transform frame;
        TransformSetIdentity(frame);
        int const engineIndex = (int)go->GetIndex();
        IDString const* const effectID = Archetype::CliDynamicAsteroidParticleEffect(cliComp);
        if (!effectID->IsEmpty())
        {
            CliCreateEffectOneShot(FindEffectArch(&effectID->ID), go, engineIndex, &frame,
                                   &go->m_Companion);
        }
    }
}

// At a random point of the sphere around the centre. An empty slot gets a new rock.
void CliDynamicAsteroid::PlaceInSlot(int index, Vector const& centre)
{
    if (m_Slots[index] == nullptr)
        m_Slots[index] = Spawn();
    if (m_Slots[index] == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "dynamic asteroid not created");
    }
    if (m_Slots[index]->m_Placed)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "dynamic asteroid should be flagged as !valid_pos");
    }

    float const placeRadius = m_PlacementRadius;
    Vector const unit = RandomOnUnitSphere();
    Vector const place = unit * placeRadius + centre;

    CCliDynamicAsteroidGameobj* const go = m_Slots[index];
    go->RemoveEffect(&go->m_Companion);
    if (m_Slots[index]->GetObject() != nullptr)
        PhySys::SetCollisionState(m_Slots[index]->GetObject(), false);
    m_Slots[index]->Place(&place, m_MaxVelocity, m_MaxAngularVelocity);
    if (m_Slots[index]->GetObject() != nullptr)
        PhySys::SetCollisionState(m_Slots[index]->GetObject(), true);

    StartEffect(m_Slots[index]);

    m_Slots[index]->m_Placed = true;
    m_Slots[index]->m_Active = true;
}

// Rocks fade with the distance from the centre. A rock too far away gets a new place while new
// rocks are allowed.
// Retail: 0x00525c80
void CliDynamicAsteroid::Update(CSpaceCamera* cam, float,
                                 Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr)
{

    if (GetGameOption(GAME_OPT_DYN_ASTEROIDS) == 0)
    {
        ReleaseSlots();
        m_Slots.clear();
        return;
    }

    // Without a mesh no rocks are placed.
    if (m_Arch == nullptr || m_Mesh.IsEmpty())
        return;

    if (m_Slots.empty())
        AllocateSlots();

    ICamera* const camera = AsCamera(cam);
    Vector const forward = -GetMatrixColumn(*camera->GetOrientation(), 2);
    Vector const centre = forward * m_PlacementRadiusInner + *camera->GetPosition();

    UpdateSpawnAllowed(centre, exclusionMgr);

    float const radius = m_PlacementRadius;
    double const radiusSq = (double)radius * radius;
    double const farSq = FAR_FACTOR * radiusSq;
    double const fadeSq = radiusSq * FADE_FACTOR;
    double const bandStart = farSq - fadeSq;
    m_AnyVisible = false;

    for (int index = 0; index < (int)m_Slots.size(); ++index)
    {
        CCliDynamicAsteroidGameobj* const go = m_Slots[index];
        float distSq = 0.0f;
        bool fade = false;
        if (go != nullptr && go->m_Placed)
        {
            Vector const& pos = go->GetPosition();
            Vector const offset = pos - centre;
            distSq = (offset.z * offset.z + offset.y * offset.y) + offset.x * offset.x;
            if (!(distSq > farSq))
                fade = true;
            else
                go->m_Placed = false;
        }

        if (fade)
        {
            if (!m_Slots[index]->m_Active)
                continue;
            double alpha = 1.0;
            if (distSq > bandStart)
                alpha = (farSq - distSq) / fadeSq;
            m_Slots[index]->m_Alpha = (float)alpha;
            if (alpha > VISIBLE_ALPHA)
                m_AnyVisible = true;
            continue;
        }

        if (!m_SpawnAllowed)
        {
            if (m_Slots[index] != nullptr)
            {
                m_Slots[index]->MarkForRemoval(true);
                m_Slots[index] = nullptr;
            }
            continue;
        }

        PlaceInSlot(index, centre);
        m_AnyVisible = true;
    }
}

// The mesh is uploaded once for all rocks.
// Retail: 0x005261b0
void CliDynamicAsteroid::Draw(CSpaceCamera* cam, bool* ambientDone, CliAsteroid* field)
{
    if (GetGameOption(GAME_OPT_DYN_ASTEROIDS) == 0)
        return;
    if (m_Slots.empty())
        return;
    if (cam == nullptr)
        return;

    // For the loot.
    ICamera* const camera = AsCamera(cam);
    const Vector* const camPos = camera->GetPosition();
    m_CameraPos = *camPos;
    if (!m_AnyVisible)
        return;

    VertexMemoryLock lock;
    if (!m_Mesh.Upload(lock))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "could not lock the vertex buffer for dynamic asteroids");
        return;
    }
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    BillboardApplyRenderStates(pipe, RS_ASTEROID_OPAQUE);
    int savedAlphaRef = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    pipe->SetRenderState(D3DRS_ALPHAREF, ASTEROID_ALPHA_REF_BLEND);

    bool blending = false;
    D3DMATERIAL8 material = AsteroidMaterial(m_TintedDiffuse, m_TintedAmbient,
                                             GetGameOption(GAME_OPT_LIGHTING) != 0);

    Transform view = *camera->GetViewTransform();

    for (CCliDynamicAsteroidGameobj* const go : m_Slots)
    {
        if (go == nullptr || !go->m_Active)
            continue;
        if (go->m_Alpha <= VISIBLE_ALPHA)
            continue;

        // Once per frame for the whole field.
        if (!*ambientDone)
        {
            field->LightAround(cam, ASTEROID_LIGHT_BEHIND);
            *ambientDone = true;
        }

        SetAsteroidTransform(go->GetTransform(), view);
        material.Diffuse.a = go->m_Alpha;
        m_Mesh.Draw(lock, material, blending);

        // The effect fades with the rock.
        if (go->m_Companion.Effect != nullptr)
        {
            static_cast<CParticleEffect*>(go->m_Companion.Effect)
                ->SetIntensity(material.Diffuse.a);
        }
        go->SweepEffects();
    }

    pipe->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    BillboardApplyRenderStates(pipe, RS_ASTEROID_OPAQUE);
}

// From the colours of the field.
void CliDynamicAsteroid::ApplyParentTints(CliAsteroid* parent)
{
    m_TintedDiffuse = CapAtOne(m_ColorShift * parent->GetDiffuseColor());
    m_TintedAmbient = CapAtOne(m_ColorShift * parent->GetAmbientColor());
}
