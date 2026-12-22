// The dynamic asteroids of a field: the manager that places them around the camera, and the game
// object.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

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
    // To a random number from 0 to 1.
    constexpr float RAND_SCALE = 3.0517578125e-05f;
    // To a random number from 0 to 2.
    constexpr float RAND_SCALE2 = 6.103515625e-05f;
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

    // table: pairs of a state and a value up to a state of 0.
    void ApplyRsTable(IRenderPipeline* pipe, unsigned const* table)
    {
        unsigned state = table[0];
        do
        {
            pipe->SetRenderState((D3DRENDERSTATETYPE)state, (int)table[1]);
            state = table[2];
            table += 2;
        } while (state != 0);
    }
} // namespace

CCliDynamicAsteroidGameobj::CCliDynamicAsteroidGameobj(CliDynamicAsteroid* owner)
    : CClientGameobj(ClientGameobjKind::DYNAMIC_ASTEROID)
{
    SetOwner(owner);
    m_Companion.EffectArchetype = nullptr;
    m_Companion.Sound = nullptr;
    m_Companion.Effect = nullptr;
    m_Companion.Light = nullptr;
    m_Active = false;
    m_Placed = false;
    m_Object = nullptr;
}

// Retail: 0x00525140
CCliDynamicAsteroidGameobj::~CCliDynamicAsteroidGameobj()
{
    if (m_Companion.Effect != nullptr)
    {
        static_cast<CParticleEffect*>(m_Companion.Effect)->Release();
        m_Companion.Effect = nullptr;
    }
    if (m_Companion.Sound != nullptr)
    {
        m_Companion.Sound->Release();
        m_Companion.Sound = nullptr;
    }
    if (m_Companion.Light != nullptr)
    {
        m_Companion.Light->Release();
        m_Companion.Light = nullptr;
    }
    m_Companion.EffectArchetype = nullptr;
}

// Retail: 0x00525690
int CCliDynamicAsteroidGameobj::GetType(Uint& outType) const
{
    outType = OBJ_ASTEROID;
    return 0;
}

// Retail: 0x005251d0
void CCliDynamicAsteroidGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_DYNAMIC_ASTEROID, arch);
    m_Object->Open(arch);
}

// Retail: 0x0053f330
bool CCliDynamicAsteroidGameobj::Find(unsigned const&)
{
    return false;
}

// Only a shot of the player can release loot.
// Retail: 0x00525480
void CCliDynamicAsteroidGameobj::OnCollision(ClientCollisionRecord const* contact,
                                             void const*, CClientGameobj* other,
                                             void const* otherSubObjID)
{
    other->OnSurfaceCollisionHit(contact, otherSubObjID, this,
                   reinterpret_cast<void const*>((uintptr_t)SUBOBJ_ID_NONE));

    if (!m_Active)
        return;
    CObject* const otherObj = other->GetObject();
    if (otherObj == nullptr || !IsObjectClass(otherObj, CObject::CLASS_PROJECTILE))
        return;

    Explode(&contact->Point);

    if (static_cast<CProjectile const*>(otherObj)->GetOwner() != GetPlayerCharacterID())
        return;
    CliDynamicAsteroid* const owner = GetOwner();
    if (owner == nullptr)
        return;

    // The zone at the camera, not at the rock.
    Universe::IZone const* const zone = owner->GetCmnField()->GetLootableZone(owner->GetCameraPos());
    if (zone == nullptr)
        return;
    CmnAsteroid::LootableZoneEntry const* const loot =
        static_cast<CmnAsteroid::LootableZoneEntry const*>(zone->GetLootableInfo());
    if (loot == nullptr)
        return;

    // 1 of dynamic_loot_difficulty hits.
    double const roll = (double)rand() * RAND_SCALE;
    double const chance = 1.0 / (double)loot->DynamicLootDifficulty;
    if (!(chance > roll))
        return;

    float const minimum = (float)loot->DynamicLootCountMin;
    float const invDetail = owner->InvDetailScale;
    float const range = (float)loot->DynamicLootCountMax - minimum;
    double const scaled =
        (double)rand() * invDetail * range * RAND_SCALE + minimum + 0.5f;
    unsigned const quantity = (unsigned)(int)scaled;

    Vector const& pos = GetPosition();
    unsigned const systemID = StarSysGetActiveSystemID();
    // The connection has ended.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return;
    server->MineAsteroid(systemID, pos, loot->DynamicLootContainerID.ID,
                         loot->DynamicLootCommodityID.ID, quantity, GetPlayerConnectionID());
}

// Also without an explosion archetype.
// Retail: 0x005255e0
void CCliDynamicAsteroidGameobj::Explode(Vector const* pos)
{
    m_Active = false;
    if (m_Object != nullptr)
        PhySys::SetCollisionState(m_Object, false);
    m_EffectList.Remove(&m_Companion);
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    Vector const copy = *where;

    if (m_ExplosionArch == nullptr)
        return;
    if (m_ExplosionArch->Process != Archetype::Explosion::PROCESS_NONE)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "Explosion process for dynamic asteroid should be set to NONE");
        return;
    }
    m_Actions.Add(CAction_Explode::Create(m_ExplosionArch, this, &copy));
}

// At pos, with a random movement and spin.
// Retail: 0x00525200
void CCliDynamicAsteroidGameobj::Place(Vector const* pos, float maxVelocity,
                                       float maxAngularVelocity)
{
    Matrix const identity(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    _control87(0, 0);
    PhySys::BeamR(m_Object, *pos, identity, true);

    float const x = (float)rand() * RAND_SCALE2 - 1.0f;
    float const y = (float)rand() * RAND_SCALE2 - 1.0f;
    float const z = (float)rand() * RAND_SCALE2 - 1.0f;
    // The square with the sign kept makes slow movements more frequent.
    float signedX = x * x;
    if (!(x > 0.0f))
        signedX = -signedX;
    float signedY = y * y;
    if (!(y > 0.0f))
        signedY = -signedY;
    float signedZ = z * z;
    if (!(z > 0.0f))
        signedZ = -signedZ;

    Vector const target = Vector{signedX, signedY, signedZ} * maxVelocity;
    PhySys::AddToVelocity(m_Object, target - PhySys::GetVelocity(m_Object));

    Vector const angCurrent = PhySys::GetAngularVelocityOS(m_Object);
    float const r1 = (float)rand() * RAND_SCALE;
    float const r2Scaled = (float)rand() * RAND_SCALE * maxAngularVelocity;
    float const angX = (r2Scaled + r2Scaled) - maxAngularVelocity;
    float const r1Scaled = r1 * maxAngularVelocity;
    float const angY = (r1Scaled + r1Scaled) - maxAngularVelocity;
    float const angZ =
        (float)rand() * maxAngularVelocity * RAND_SCALE2 - maxAngularVelocity;
    PhySys::AddToAngularVelocityOS(m_Object, Vector{angX, angY, angZ} - angCurrent);

    if (m_Companion.Effect != nullptr)
        static_cast<CParticleEffect*>(m_Companion.Effect)->SetIntensity(0.0f);
}

CliDynamicAsteroid* CCliDynamicAsteroidGameobj::GetOwner() const
{
    return m_DynamicAsteroidOwner;
}

void CCliDynamicAsteroidGameobj::SetOwner(CliDynamicAsteroid* owner)
{
    m_DynamicAsteroidOwner = owner;
}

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
    if (m_Material != nullptr)
        m_Material->Release();
}

void CliDynamicAsteroid::AllocateSlots()
{
    int const slotCount = (int)(
        (double)m_CountINI * m_DetailScale + 0.5f);
    m_Slots.assign((size_t)(slotCount > 0 ? slotCount : 0), nullptr);
}

// Without an archetype there is no mesh.
void CliDynamicAsteroid::LoadMesh()
{
    if (m_Material != nullptr)
    {
        m_Material->Release();
        m_Material = nullptr;
    }
    m_MeshVertices.clear();
    m_MeshIndices.clear();

    if (m_Arch == nullptr)
        return;

    IMeshRead* mesh = nullptr;
    IRenderableMesh* rMesh = nullptr;
    int const engineIndex = (int)m_Arch->EngineIndex;
    if (DALib::g_Engine->QueryEngineComponent(engineIndex, IID_IMeshRead,
                                            reinterpret_cast<void**>(&mesh)) < 0)
    {
        if (rMesh != nullptr)
            rMesh->Release();
        if (mesh != nullptr)
            mesh->Release();
        return;
    }
    mesh->OpenFaceGroup(0);
    if (m_Material == nullptr)
        mesh->GetFaceGroupMaterial(&m_Material);
    mesh->GetFaceGroupPrimitiveType(&m_PrimitiveType);
    mesh->CloseFaceGroup();
    DALib::g_Renderer->SetArchetypeLOD((intptr_t)engineIndex, 0);
    DALib::g_Engine->QueryEngineComponent(engineIndex,
                                        IID_IRenderableMesh,
                                        reinterpret_cast<void**>(&rMesh));
    int vertCount = 0;
    rMesh->GetVertexCount(&vertCount);
    m_MeshVertices.resize((unsigned)vertCount);
    rMesh->CopyVertexData(m_MeshVertices.data(), D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2,
                 0, vertCount);
    int indexCount = 0;
    rMesh->GetIndexCount(&indexCount);
    m_MeshIndices.resize((unsigned)indexCount);
    unsigned short* indices = m_MeshIndices.data();
    rMesh->CopyIndices(&indices, indexCount);
    if (rMesh != nullptr)
        rMesh->Release();
    if (mesh != nullptr)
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

    // Update then places no rocks.
    if (m_MeshVertices.empty())
        return;
    CliAsteroidFillVertexSource(&m_MeshDesc, m_MeshVertices.data(),
                                (unsigned short)m_MeshVertices.size());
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

    if (m_Arch == nullptr || m_MeshVertices.empty())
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

    IVertexBufferManager* const vbMgr = DALib::g_VertexBuffer;
    VertexMemoryLock lock;
    if (vbMgr->LockVertexMemory((unsigned int)m_MeshDesc.SrcFvf,
                                (unsigned int)m_MeshDesc.SrcCount, &lock) < 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "could not lock the vertex buffer for dynamic asteroids");
        return;
    }
    vbMgr->CopyVertexData(lock.Vertices, lock.Listing.Fvf, &m_MeshDesc, 0, m_MeshDesc.SrcCount);
    vbMgr->UnlockVertexMemory(&lock);

    if (m_Material != nullptr)
        m_Material->Bind(nullptr);

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    ApplyRsTable(pipe, RS_ASTEROID_OPAQUE);
    int savedAlphaRef = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    pipe->SetRenderState(D3DRS_ALPHAREF, ASTEROID_ALPHA_REF_BLEND);

    // Without lighting the ambient colour shows the diffuse one.
    bool blending = false;
    D3DMATERIAL8 material = {};
    int const lighting = GetGameOption(GAME_OPT_LIGHTING);
    material.Diffuse.r = m_TintedDiffuse.r;
    material.Diffuse.g = m_TintedDiffuse.g;
    material.Diffuse.b = m_TintedDiffuse.b;
    if (lighting != 0)
    {
        material.Ambient.r = m_TintedAmbient.r;
        material.Ambient.g = m_TintedAmbient.g;
        material.Ambient.b = m_TintedAmbient.b;
    }
    else
    {
        material.Ambient.r = material.Diffuse.r;
        material.Ambient.a = material.Diffuse.a;
        material.Ambient.g = material.Diffuse.g;
        material.Ambient.b = material.Diffuse.b;
    }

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

        // The renderer lights either in view space or in world space.
        Transform world = go->GetTransform();
        int modelviewFlag = 1;
        pipe->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &modelviewFlag);
        if (modelviewFlag != 0)
        {
            Transform modelview = MultiplyTransforms(view, world);
            pipe->SetModelview(&modelview);
        }
        else
        {
            pipe->SetWorld(&world);
            pipe->SetView(&view);
        }

        // The opaque states are set for every rock, the blend states once.
        material.Diffuse.a = go->m_Alpha;
        if (!(material.Diffuse.a < 1.0f))
        {
            ApplyRsTable(pipe, RS_ASTEROID_OPAQUE);
            pipe->SetRenderState(D3DRS_ALPHAREF, ASTEROID_ALPHA_REF_OPAQUE);
            blending = false;
        }
        else if (!blending)
        {
            ApplyRsTable(pipe, RS_ASTEROID_BLEND);
            pipe->SetRenderState(D3DRS_ALPHAREF, ASTEROID_ALPHA_REF_BLEND);
            blending = true;
        }

        pipe->SetMaterial(&material);
        pipe->DrawIndexedPrimitiveVB(m_PrimitiveType, lock.Listing.VertexBuffer,
                                     (unsigned int)lock.Listing.BaseVertex,
                                     (unsigned int)m_MeshDesc.SrcCount,
                                     m_MeshIndices.data(),
                                     (unsigned int)m_MeshIndices.size(), 0);

        // The effect fades with the rock.
        if (go->m_Companion.Effect != nullptr)
        {
            static_cast<CParticleEffect*>(go->m_Companion.Effect)
                ->SetIntensity(material.Diffuse.a);
        }
        go->SweepEffects();
    }

    pipe->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    ApplyRsTable(pipe, RS_ASTEROID_OPAQUE);
}

// From the colours of the field.
void CliDynamicAsteroid::ApplyParentTints(CliAsteroid* parent)
{
    m_TintedDiffuse = CapAtOne(m_ColorShift * parent->GetDiffuseColor());
    m_TintedAmbient = CapAtOne(m_ColorShift * parent->GetAmbientColor());
}
