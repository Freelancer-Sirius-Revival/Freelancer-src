// The base classes of the game objects in the client, the references that an explosion archetype
// holds, and the watch list of the HUD.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#include "GameObj.h"
#include "Common/Projectile.h"
#include "EquippedObj.h"
#include "Decomp/BitCast.h"

#include "GameObjInternal.h"

#include "DALib/DALib.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"
#include "Debris.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Effects/ClientFuse.h"
#include "ClientObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/PhySys.h"
#include "Space/Effects/EffectTypes.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/PerfOptions.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUD_DamageIndicator.h"
#include "Space/HUD/HUD_Status.h"
#include "Space/Effects/JumpEffect.h"
#include "Space/Effects/GateTunnel.h"
#include "Common/Graphics/PartCache.h"
#include "Render/IFLAppearance.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Space/ActionLand.h"
#include "Space/Effects/ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Network/ServerConnect.h"
#include "SoundManager/SoundManager.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Space/SpaceApp.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Environment/PlanetRing.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Common/Graphics/EffectArch.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <windows.h>

// Retail: 0x00539bc0
void CClientGameobj::CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype const* arch)
{
    m_Object = CObject::Alloc(objectClass);
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));
    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, 0.0f);
}

void CreateOpenConnect(CClientEquippedObj* self, CObject::Class objectClass,
                       Archetype::CRootArchetype* arch)
{
    self->CreateOfClass(objectClass, arch);
    ObjectCast<CObject>(self->GetObject(), objectClass)->Open(arch);
    ObjectCast<CEqObj>(self->GetObject(), objectClass)->Connect(static_cast<INotify*>(self));
}

// False when the server has removed the ship or solar already.
bool FindAndConnect(CClientEquippedObj* self, CObject::Class objectClass, WorldObjectID const& id)
{
    self->CBase::Cobject(CObject::Find(id, objectClass));
    CEqObj* const eqObj = ObjectCast<CEqObj>(self->GetObject(), objectClass);
    if (eqObj == nullptr)
        return false;
    eqObj->Connect(static_cast<INotify*>(self));
    return true;
}

// Helpers local to this file.
namespace
{
    constexpr int HIT_EFFECT_SLOT_COUNT = 3;
    constexpr float HIT_EFFECT_REPLACE_CEILING = 100.0f;
    constexpr int ATTITUDE_COUNTDOWN_UNSET = -1;
    // So many calls use the attitude again after a refresh. The first result is used once more
    // only.
    constexpr int ATTITUDE_REUSE_CALLS = 8;
    constexpr int ATTITUDE_FIRST_REUSE_CALLS = 1;
    // Above every refresh period, so the next update looks the nebula up again.
    constexpr float NEBULA_TIMER_EXPIRED = 10.0f;
    constexpr double PLAYER_KEEP_MESH_LOD_SCALE = 0.75;
    static_assert(sizeof(CClientGameobj::m_HitEffects) / sizeof(CClientGameobj::m_HitEffects[0]) ==
                      HIT_EFFECT_SLOT_COUNT,
                  "m_HitEffects must match HIT_EFFECT_SLOT_COUNT");

    Archetype::ICliObj* CompanionOfObjectArchetype(CObject const* obj)
    {
        if (obj == nullptr || obj->GetArchetype() == nullptr)
            return nullptr;
        return obj->GetArchetype()->Companion;
    }

    // Places a hit effect so that it points along direction. Both vectors are in the space of the
    // object.
    void BuildHitEffectTransform(Transform* out, CObject const* obj, Vector const& direction,
                                 Vector const& localPos)
    {
        Transform basis;
        basis.rotation = obj->GetOrientation();
        basis.translation = {0.0f, 0.0f, 0.0f};
        Vector target = direction;
        Matrix const facing = GetDirectionMatrix(basis, target);
        for (int row = 0; row < 3; ++row)
        {
            out->rotation.e[row][0] = facing.e[row][0];
            out->rotation.e[row][1] = -facing.e[row][2];
            out->rotation.e[row][2] = facing.e[row][1];
        }
        out->translation = localPos;
    }
} // namespace

// Retail: 0x005392d0
CClientGameobj::CClientGameobj(ClientGameobjKind kind)
    : m_ManagerKind(kind)
    , m_CachedAttitude(ATTITUDE_NEUTRAL)
    , m_AttitudeCountdown(ATTITUDE_COUNTDOWN_UNSET)
{
}

// Retail: 0x005394b0
CClientGameobj::~CClientGameobj()
{
    m_HUDLabel.ClearContents();

    for (GameobjSound const& sound : m_Sounds)
    {
        if (sound.Source == nullptr)
            continue;
        sound.Source->Stop();
        sound.Source->Release();
    }

    for (int index = 0; index < HIT_EFFECT_SLOT_COUNT; ++index)
    {
        CParticleEffect* const effect = m_HitEffects[index];
        if (effect == nullptr)
            continue;
        effect->Kill();
        m_HitEffects[index]->Release();
        m_HitEffects[index] = nullptr;
    }

    m_EffectList.Clear();
    m_Actions.Free();
    if (m_ExplosionArch != nullptr)
        ExplosionArchRelease(m_ExplosionArch);
    if (m_Object != nullptr)
    {
        // The light of an effect can live longer than the object. It must be detached before the
        // engine instance goes.
        CGameLight::DetachInstance(m_Object->GetIndex());
        m_Object->Release();
    }
}

// Retail: 0x00524e70
WorldObjectID const CClientGameobj::GetID() const
{
    CObject const* const obj = ObjectCast<CObject>(m_Object, CObject::CLASS_SIMPLE);
    if (obj == nullptr)
        return NO_OBJECT_ID;
    return static_cast<CSimple const*>(obj)->GetID();
}

CEqObj* CClientGameobj::GetEqObject() const
{
    return ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
}

// Retail: 0x00524e20
bool CClientGameobj::IsExploding() const
{
    return (m_Flags & GAMEOBJ_FLAG_EXPLODING) != 0;
}

// Retail: 0x00524e30
bool CClientGameobj::IsDead() const
{
    return (m_Flags & GAMEOBJ_FLAG_DEAD) != 0;
}

// Collisions are switched off for false, too.
// Retail: 0x00539c10
void CClientGameobj::MarkForRemoval(bool value)
{
    m_Flags = (unsigned char)((m_Flags & ~(unsigned)GAMEOBJ_FLAG_DEAD) | ((unsigned)value & GAMEOBJ_FLAG_DEAD));
    if (m_Object != nullptr)
        m_Object->EnableCollisionsR(false);
}

// Retail: 0x005396f0
void CClientGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_OBJECT, arch);
}

Archetype::Explosion* AcquireExplosion(IDString const& explosionID,
                                       Archetype::CRootArchetype const& owner, char const* key)
{
    Archetype::Explosion* const explosion = Archetype::GetExplosion(explosionID);
    if (explosion == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Archtype(%s) %s(%s) not found.",
                __FILE__, __LINE__, owner.Nickname.GetLogString(), key, explosionID.GetLogString());
        return nullptr;
    }
    ExplosionArchAddRef(explosion);
    return explosion;
}

// Retail: 0x00539740
void CClientGameobj::PostCreateInit()
{
    Archetype::CRootArchetype const& arch = *m_Object->GetArchetype();
    if (!arch.ExplosionArch.IsEmpty())
        m_ExplosionArch = AcquireExplosion(arch.ExplosionArch, arch, "explosion_arch");
}

// Retail: 0x00539c60
void CClientGameobj::Update(float dt)
{
    m_Actions.Update(dt);
    UpdateNebula(dt);
}

// Retail: 0x00539810
float CClientGameobj::GetPhysicalRadiusAndCenter(Vector& center)
{
    return m_Object->GetPhysicalRadiusR(center);
}

// Retail: 0x00539820
LodResult CClientGameobj::PickLOD(CSpaceCamera* camera, LodResult cached)
{
    if (cached.Sphere != 0)
        return cached;

    Vector center;
    const float radius = GetPhysicalRadiusAndCenter(center);

    Transform const* const view = camera->GetViewTransform();
    const Vector viewPoint = TransformPoint(*view, center);

    LodResult lod;
    lod.Sphere = (unsigned short)camera->ClassifySphere(&viewPoint, radius);
    if (lod.Sphere >= SPHERE_STRADDLING)
    {
        lod.Group = LOD_GROUP_NEAR;
        const float distSq = Dot(viewPoint, viewPoint);

        auto const* const companion =
            static_cast<Archetype::CCliObjArchetype const*>(m_Object->GetArchetype()->Companion);
        const float distRender = companion->GetDistanceRender();
        const float distLOD = companion->GetLODPick();

        bool done = false;
        if (distRender > 0.0f)
        {
            if (distSq < distRender * distRender)
                done = true;
            else
                lod.Group = LOD_GROUP_FAR;
        }
        if (!done && distLOD > 0.0f)
        {
            if (distSq > distLOD * distLOD)
                lod.Group = LOD_GROUP_CULLED;
        }
    }

    return lod;
}

// Retail: 0x00539980
LodResult CClientGameobj::SubmitDraw(CSpaceCamera* camera, LodResult cached, Transform const* xform,
                                     void* extra)
{
    PreSubmitDraw();

    LodResult const lod = PickLOD(camera, cached);
    if (!lod.IsDrawn())
        return lod;

    if (lod.Group < LOD_GROUP_FAR)
        m_EffectList.Sweep();

    UpdateDrawLighting(camera);

    // The player's ship keeps its mesh at a low LOD scale. The other objects switch meshes by
    // distance.
    unsigned long flags = 0;
    if (!IsPlayerShip())
    {
        flags = DRAW_PICK_SWITCH;
    }
    else
    {
        float scale = 0.0f;
        Archetype::GetArchLODGlobals(&scale);
        if (scale > PLAYER_KEEP_MESH_LOD_SCALE)
        {
            flags = 0;
        }
        else
        {
            BindRendererLods((intptr_t)GetIndex(), 1,
                             nullptr);
            flags = DRAW_KEEP_CURRENT;
        }
    }

    if (lod.Sphere == SPHERE_INSIDE && lod.Group <= LOD_GROUP_NEAR)
        flags |= DRAW_NO_CULL;

    Transform const* submitXform = nullptr;
    if (xform != nullptr)
    {
        submitXform = xform;
        flags |= DRAW_NO_CULL | DRAW_CONJUGATE;
    }

    long const inst = GetIndex();

    // The environment map of the archetype, when the option is on and the object is near.
    if (GetPerfOptionSlot(PERF_SLOT_USE_ENVIRONMENT_MAPS) > 0.0f && lod.Group < LOD_GROUP_FAR &&
        extra == nullptr)
    {
        Archetype::ICliObj* companion = nullptr;
        if (m_Object != nullptr && m_Object->GetArchetype() != nullptr)
            companion = m_Object->GetArchetype()->Companion;
        if (Archetype::CliObjEnvmapMaterial(companion)[0] != '\0')
        {
            Archetype::ICliObj* nameCompanion = nullptr;
            if (m_Object != nullptr && m_Object->GetArchetype() != nullptr)
                nameCompanion = m_Object->GetArchetype()->Companion;
            char const* const envmap = Archetype::CliObjEnvmapMaterial(nameCompanion);

            if (GetAppearanceOverrideMaterial(4, &extra))
                SetAppearanceInstanceValue((intptr_t)inst,
                                   const_cast<char*>(envmap));
        }
    }

    int const result = DALib::g_Renderer->RenderInstance(camera, (intptr_t)inst,
                                              1.0f, flags, submitXform, extra);

    if (result >= SPHERE_STRADDLING)
        DALib::g_MaterialBatcher->FlushAll(true);

    return {(unsigned short)result, LOD_GROUP_NONE};
}

// Retail: 0x00401e90
void CClientGameobj::PreSubmitDraw()
{
}

// Retail: 0x00524e50
CNebulaEffect* CClientGameobj::GetNebula(float* outFogFactor)
{
    *outFogFactor = m_NebulaFogFactor;
    return m_CurrentNebula;
}

// Retail: 0x00524e60
void CClientGameobj::ResetNebula()
{
    m_CurrentNebula = nullptr;
    m_NebulaFogFactor = 0.0f;
    m_NebulaUpdateTimer = NEBULA_TIMER_EXPIRED;
}

// The other object handles the hit before the server hears of it.
// Retail: 0x00539c90
void CClientGameobj::OnCollision(ClientCollisionRecord const* contact, unsigned short subObjID,
                                 CClientGameobj* other, unsigned short otherSubObjID)
{
    other->OnSurfaceCollisionHit(contact, otherSubObjID, this, subObjID);
    ReportCollisionToServer(contact, subObjID, other, otherSubObjID);
}

// Retail: 0x0053e4a0
void CClientGameobj::ApplyDamageList(DamageList const&)
{
}

// Retail: 0x0053a820
void CClientGameobj::Destroy(DestroyType destroyType)
{
    if (destroyType == DESTROY_VANISH)
    {
        MarkForRemoval(true);
        return;
    }
    if (destroyType == DESTROY_FUSE)
    {
        m_Flags = (unsigned char)(m_Flags | GAMEOBJ_FLAG_EXPLODING);
        Explode(nullptr);
        return;
    }
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, "Invalid DestroyType!");
}

// The damage only selects the effect and its sound.
// Retail: 0x00539cd0
void CClientGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact,
                                           unsigned short, CClientGameobj const* other,
                                           unsigned short)
{
    float const speed = Length(contact->RelativeVelocity);
    float const otherMass = other->GetMass();
    float const myMass = GetMass();
    float const damage = Collision::CalcCollisionDamage(speed, myMass, otherMass);
    EffectArch const* const effect =
        Archetype::CliObjPickDistanceRecord(CompanionOfObjectArchetype(m_Object), damage);
    SpawnSurfaceHitEffect(other->GetID(), effect, &contact->Point, &contact->SurfaceNormal);
}

// The effect on the surface depends on the hull damage. The splash is a random effect of the
// munition.
// Retail: 0x00539d80
void CClientGameobj::OnMunitionHit(ClientCollisionRecord const* contact, unsigned short,
                                   CClientGameobj const* munition)
{
    Vector const* const hit = &contact->Point;
    Archetype::CMunitionArchetype const* const munArch =
        static_cast<Archetype::CMunitionArchetype const*>(ObjectCast<CObject>(munition->m_Object, CObject::CLASS_PROJECTILE)->GetArchetype());
    EffectArch const* const hullEffect =
        Archetype::CliObjPickDistanceRecord(CompanionOfObjectArchetype(m_Object), munArch->HullDamage);
    CProjectile const* const shot = ObjectCast<CProjectile>(munition->m_Object, CObject::CLASS_MUNITION);
    SpawnSurfaceHitEffect(shot->GetOwner(), hullEffect, hit, &contact->SurfaceNormal);
    EffectArch* const liveEffect = Archetype::CliMunitionPickLiveEffect(
        ObjectCast<CObject>(munition->m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion);
    Vector const velocity = ObjectCast<CObject>(munition->m_Object, CObject::CLASS_OBJECT)->GetVelocity();
    SpawnSplashHitEffect(liveEffect, hit, &contact->SurfaceNormal, &velocity, nullptr);
}

// Retail: 0x0053f780
void CClientGameobj::SetSubTarget(unsigned short, WorldObjectID, unsigned short)
{
}

// The damage comes from the relative velocity. In multiplayer only the client that owns the
// target reports it.
// Retail: 0x00539e70
void CClientGameobj::ReportCollisionToServer(ClientCollisionRecord const*,
                                             unsigned short subObjID, CClientGameobj const* other,
                                             unsigned short otherSubObjID)
{
    if (other->GetID() == NO_OBJECT_ID)
        return;
    if (!SinglePlayer() && !other->BelongsToThisClient())
        return;
    Vector const otherVelocity = other->GetVelocity();
    Vector const myVelocity = GetVelocity();
    Vector relative = myVelocity - otherVelocity;
    // The masses are in the opposite order of OnSurfaceCollisionHit.
    float const myMass = GetMass();
    float const otherMass = other->GetMass();
    float const speed =
        sqrtf(relative.x * relative.x + relative.z * relative.z + relative.y * relative.y);
    float const damage = Collision::CalcCollisionDamage(speed, otherMass, myMass);
    SPObjCollisionInfo info;
    info.SourceID = GetID();
    info.SourceSubObjID = subObjID;
    info.TargetID = other->GetID();
    info.TargetSubObjID = otherSubObjID;
    BitCopy(info.Damage, damage);
    GetLocalServerInterface()->SPObjCollision(info, GetPlayerConnectionID());
}

// Without an explosion the object is removed at once.
// Retail: 0x0053a880
void CClientGameobj::Explode(Vector const* pos)
{
    if (m_ExplosionArch == nullptr)
    {
        MarkForRemoval(true);
        return;
    }
    m_EffectList.Clear();
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    Vector const copy = *where;
    m_Actions.Add(CAction_Explode::Create(m_ExplosionArch, this, &copy));
}

// The same source and sound use the same voice again, then an idle voice is taken, then a new one
// is made.
// Retail: 0x0053a4c0
void CClientGameobj::PlayHitSound(WorldObjectID sourceID, Archetype::ISound* soundArch, Vector const* pos)
{
    if (soundArch == nullptr || GetClientSoundArchLinked(soundArch) == nullptr)
        return;

    ISoundSource* voice = nullptr;

    for (GameobjSound const& entry : m_Sounds)
    {
        if (entry.SourceID != sourceID)
            continue;
        Archetype::ISound* const voiceArch = GetClientSoundSourceArch(entry.Source);
        Archetype::ISound* const linked = GetClientSoundArchLinked(soundArch);
        if (GetClientSoundArchID(voiceArch) == GetClientSoundArchID(linked))
        {
            voice = entry.Source;
            break;
        }
    }

    if (voice == nullptr)
    {
        for (GameobjSound& entry : m_Sounds)
        {
            if (!entry.Source->IsActive())
            {
                voice = entry.Source;
                entry.SourceID = sourceID;
                break;
            }
        }
    }

    if (voice == nullptr)
    {
        voice = CreateClientSoundSource3D();
        Transform pose;
        TransformSetIdentity(pose);
        int const attach = (int)GetIndex();
        voice->SetPose(attach, &pose);

        GameobjSound added;
        added.SourceID = sourceID;
        added.Source = voice;
        m_Sounds.push_back(added);
    }

    // A voice that plays already starts again from the beginning.
    voice->SetPosition(const_cast<Vector*>(pos));
    voice->SetPitch(GetClientSoundArchRandomPitch(soundArch));
    if (voice->IsActive())
        voice->SetStartOffset(0);
    else
        voice->Start(soundArch, 0);
}

// The sound also plays when the particle does not start.
// Retail: 0x00539f90
void CClientGameobj::SpawnSurfaceHitEffect(WorldObjectID sourceID, EffectArch const* effectArch,
                                           Vector const* pos, Vector const* normal)
{
    if (IsPlayerShip() &&
        GetGameOption(GAME_OPT_SURFACE_HIT_EFFECTS) == 0)
        return;
    if (effectArch == nullptr)
        return;

    if (effectArch->VisEffect != nullptr)
    {
        CParticleEffect* const effect = new CParticleEffect(0);
        if (effect->Start(effectArch) == 0)
        {
            effect->Release();
        }
        else
        {
            // Takes an empty or ended slot, otherwise the one with the lowest run time.
            int chosen = 0;
            float best = HIT_EFFECT_REPLACE_CEILING;
            for (int index = 0; index < HIT_EFFECT_SLOT_COUNT; ++index)
            {
                CParticleEffect const* const slot = m_HitEffects[index];
                if (slot == nullptr || (slot->EffectFlags & EFFECT_FLAG_DEACTIVATED) != 0)
                {
                    chosen = index;
                    break;
                }
                if (slot->GetRunTime() < best)
                {
                    best = slot->GetRunTime();
                    chosen = index;
                }
            }
            if (m_HitEffects[chosen] != nullptr)
            {
                m_HitEffects[chosen]->CleanupAlchemy();
                m_HitEffects[chosen]->Kill();
                m_HitEffects[chosen]->Release();
                m_HitEffects[chosen] = nullptr;
            }
            m_HitEffects[chosen] = effect;

            Transform const& objXform = m_Object->GetTransform();
            Vector const localPos = InverseTransformPoint(objXform, *pos);
            Vector const localNormal = InverseRotateVector(objXform.rotation, *normal);
            Transform attachXform;
            BuildHitEffectTransform(&attachXform, m_Object, localNormal, localPos);
            effect->Attach(this, (int)GetIndex(), &attachXform);
        }
    }

    if (effectArch->SndEffect != nullptr)
        PlayHitSound(sourceID, effectArch->SndEffect, pos);
}

// The world velocity is reflected at a normal in the space of the object. The two spaces are
// mixed.
// Retail: 0x0053a230
void CClientGameobj::SpawnSplashHitEffect(EffectArch* effectArch, Vector const* pos,
                                          Vector const* normal, Vector const* velocity,
                                          EffectCompanion* companionOut)
{
    if (IsPlayerShip() &&
        GetGameOption(GAME_OPT_SPLASH_HIT_EFFECTS) == 0)
        return;
    if (effectArch == nullptr)
        return;
    if (!EffectTypeWithinPerf(effectArch->EffectType))
        return;

    Transform const& objXform = m_Object->GetTransform();
    Vector const localPos = InverseTransformPoint(objXform, *pos);
    Vector const localNormal = InverseRotateVector(objXform.rotation, *normal);

    Vector incoming = -*velocity;
    float const scale = (localNormal.z * incoming.z + localNormal.y * incoming.y +
                         localNormal.x * incoming.x) * 2.0f;
    Vector direction;
    direction.x = localNormal.x * scale - incoming.x;
    direction.y = localNormal.y * scale - incoming.y;
    direction.z = localNormal.z * scale - incoming.z;

    Transform effectXform;
    BuildHitEffectTransform(&effectXform, m_Object, direction, localPos);
    CLI_EFFECT_FACTORY_STANDARD.CreateEffect(effectArch, this, (int)GetIndex(), effectXform,
                                             companionOut);
}

// Retail: 0x0053e4a0
void CClientGameobj::UpdateNebula(float)
{
}

// Retail: 0x0053a960
AttitudeClass CClientGameobj::GetCachedAttitude()
{
    int const countdown = m_AttitudeCountdown;
    if (countdown > 0)
    {
        m_AttitudeCountdown = countdown - 1;
        return m_CachedAttitude;
    }
    m_AttitudeCountdown = (countdown >= 0) ? ATTITUDE_REUSE_CALLS : ATTITUDE_FIRST_REUSE_CALLS;
    IObjRW const* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        m_CachedAttitude = ATTITUDE_NEUTRAL;
        return m_CachedAttitude;
    }
    m_CachedAttitude = GetAttitudeClass(player, this);
    return m_CachedAttitude;
}

// A label is only valid for the render width it was made for.
// Retail: 0x0053a9f0
bool CClientGameobj::HasValidHUDLabel() const
{
    if ((unsigned)m_HUDLabelSurfaceWidth != g_RenderSurfaceWidth)
        return false;
    return (m_Flags & GAMEOBJ_FLAG_HUD_LABEL_VALID) != 0;
}

// Retail: 0x0053aa10
void CClientGameobj::SetHUDLabelValid(bool value)
{
    m_Flags = (unsigned char)((m_Flags & ~(unsigned)GAMEOBJ_FLAG_HUD_LABEL_VALID) |
                              (value ? GAMEOBJ_FLAG_HUD_LABEL_VALID : 0));
    if ((m_Flags & GAMEOBJ_FLAG_HUD_LABEL_VALID) != 0)
        m_HUDLabelSurfaceWidth = (int)g_RenderSurfaceWidth;
}

// The base class supports none of the IObjAffect calls.
// Retail: 0x0053a950
int CClientGameobj::SetThrottle(float) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a950
int CClientGameobj::SetAxisThrottle(Vector const&) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a950
int CClientGameobj::SetNudgeVec(Vector const&) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a950
int CClientGameobj::SetStrafeDir(StrafeDir) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a900
FormationRtype CClientGameobj::SetFormationLeader(IObjRW const*) { return FORMATION_RTYPE_REFUSED; }
// Retail: 0x0053a900
FormationRtype CClientGameobj::SetFormationOffset(Vector const&) { return FORMATION_RTYPE_REFUSED; }
// Retail: 0x0053a900
FormationRtype CClientGameobj::AddFormationFollower(IObjRW*) { return FORMATION_RTYPE_REFUSED; }
// Retail: 0x0053a900
FormationRtype CClientGameobj::RemoveFormationFollower(IObjRW const*) { return FORMATION_RTYPE_REFUSED; }
// Retail: 0x004b5010
int CClientGameobj::GetFormationFollowerCount() const { return 0; }
// Retail: 0x0053a900
FormationRtype CClientGameobj::SetFollowLeader(IObjRW*) { return FORMATION_RTYPE_REFUSED; }
// Retail: 0x0053a900
FormationRtype CClientGameobj::SetFollowOffset(Vector const&) { return FORMATION_RTYPE_REFUSED; }
// Retail: 0x0053a900
FormationRtype CClientGameobj::AddFollowFollower(IObjRW*) { return FORMATION_RTYPE_REFUSED; }
// Retail: 0x0053a900
FormationRtype CClientGameobj::RemoveFollowFollower(IObjRW const*) { return FORMATION_RTYPE_REFUSED; }
// Retail: 0x0053a920
int CClientGameobj::FireWeapons(unsigned short const*, unsigned, Vector const*, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}
// Retail: 0x0053a910
int CClientGameobj::JettisonCargo(unsigned short, int, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a910
int CClientGameobj::TractorAll(unsigned short const*, std::vector<IObjRW*> const&, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}
// Retail: 0x0053a910
int CClientGameobj::TractorSingle(unsigned short const*, IObjRW const*, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}
// Retail: 0x0053a920
int CClientGameobj::SetGunTarget(unsigned short const*, IObjRW*, unsigned short, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}
// Retail: 0x0053a910
int CClientGameobj::SetTarget(IObjRW*, unsigned short, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a910
int CClientGameobj::ToggleItem(unsigned short const*, bool, GameClientID)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}
// Retail: 0x0053a910
int CClientGameobj::ToggleCruise(bool, bool, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a940
int CClientGameobj::ToggleThrusters(bool, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a910
int CClientGameobj::UseItem(unsigned short, unsigned, GameClientID) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a8f0
int CClientGameobj::RequestEvent(RequestEventType, WorldObjectID const*, WorldObjectID const*, bool, CRequestCB*)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}
// Retail: 0x0053a910
int CClientGameobj::RequestCancel(RequestEventType, WorldObjectID const*, int) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a920
int CClientGameobj::GoTradelane(IObjInspect const*, IObjInspect const*, bool, float)
{
    return OBJ_RESULT_NOT_SUPPORTED;
}
// Retail: 0x0053a930
int CClientGameobj::StopTradelane() { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a940
int CClientGameobj::PlayShipVoice(int) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a950
int CClientGameobj::LaunchComplete(WorldObjectID) { return OBJ_RESULT_NOT_SUPPORTED; }
// Retail: 0x0053a950
int CClientGameobj::JumpInComplete(StarSystemID) { return OBJ_RESULT_NOT_SUPPORTED; }

// Retail: 0x00547440
CClientSimpleGameobj::CClientSimpleGameobj(ClientGameobjKind kind)
    : CClientGameobj(kind)
{
}

// Retail: 0x00547470
CClientSimpleGameobj::~CClientSimpleGameobj()
{
}

// Retail: 0x005474a0
void CClientSimpleGameobj::ApplyDamageList(DamageList const& damage)
{
    if (SinglePlayer())
        return;
    for (DamageEntry const& entry : damage.Entries)
    {
        if (entry.SubObjID != SUBOBJ_ID_ROOT)
            continue;
        ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->SetHitPts(entry.HitPts);
    }
}

// Retail: 0x00547500
void CClientSimpleGameobj::Destroy(DestroyType destroyType)
{
    ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->SetHitPts(0.0f);
    CClientGameobj::Destroy(destroyType);
}

// Retail: 0x00547530
unsigned CClientSimpleGameobj::GetTypeBits() const
{
    return ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->GetType();
}

// Retail: 0x00547550
void CClientSimpleGameobj::SetWatchListed(GameClientID, bool watch)
{
    m_WatchListed = watch;
    if (watch)
        GameobjWatchListAdd(this);
    else
        GameobjWatchListRemove(this);
}

// Helpers local to this file.
namespace
{
    std::list<BaseWatcher> s_GameobjWatchList;

    // Retail: 0x0045aa10
    std::list<BaseWatcher>::iterator FindWatchedGameobj(IObjRW const* obj)
    {
        std::list<BaseWatcher>::iterator it = s_GameobjWatchList.begin();
        for (; it != s_GameobjWatchList.end(); ++it)
        {
            if (WatchedObject(*it) == obj)
                break;
        }
        return it;
    }
} // namespace

// Retail: 0x0045a890
void GameobjWatchListAdd(IObjRW const* obj)
{
    if (FindWatchedGameobj(obj) != s_GameobjWatchList.end())
        return;
    // Common does not export the constructor of BaseWatcher that takes an object, so the object
    // is set afterwards.
    s_GameobjWatchList.emplace_back();
    if (obj != nullptr)
        s_GameobjWatchList.back().Set(static_cast<CWatchable const*>(obj));
}

// With null the first watcher goes whose object no longer exists.
// Retail: 0x0045a990
void GameobjWatchListRemove(IObjRW const* obj)
{
    std::list<BaseWatcher>::iterator const it = FindWatchedGameobj(obj);
    if (it == s_GameobjWatchList.end())
        return;
    s_GameobjWatchList.erase(it);
}

std::list<BaseWatcher> const& GameobjWatchList()
{
    return s_GameobjWatchList;
}

// Also loads the archetypes of the debris.
// Retail: 0x00536100
void ExplosionArchAddRef(Archetype::Explosion const* expl)
{
    if (expl == nullptr)
        return;
    for (Archetype::ExplosionEffect const& effect : expl->Effects)
    {
        EffectArch* const fx = FindEffectArch(&effect.FX.ID);
        if (fx != nullptr)
            fx->AddRef();
    }
    for (GameArchetypeID const debrisID : expl->InnardsDebrisObjects)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(debrisID);
        if (simple != nullptr)
            simple->Load();
    }
}

// Retail: 0x00536170
void ExplosionArchRelease(Archetype::Explosion const* expl)
{
    if (expl == nullptr)
        return;
    for (Archetype::ExplosionEffect const& effect : expl->Effects)
    {
        EffectArch* const fx = FindEffectArch(&effect.FX.ID);
        if (fx != nullptr)
            fx->Release();
    }
    for (GameArchetypeID const debrisID : expl->InnardsDebrisObjects)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(debrisID);
        if (simple != nullptr)
            simple->Release();
    }
}

// Retail: 0x005397f0
void CClientGameobj::SetOwnerPlayer(GameClientID playerID)
{
    ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->SetOwnerPlayer(playerID);
}

GameClientID CClientGameobj::GetOwnerPlayer() const
{
    CSimple const* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE);
    return simple != nullptr ? simple->GetOwnerPlayer() : GetPlayerConnectionID();
}

bool CClientGameobj::BelongsToThisClient() const
{
    return GetOwnerPlayer() == GetPlayerConnectionID();
}

bool CClientGameobj::IsPlayerShip() const
{
    return static_cast<IObjRW const*>(this) == GetPlayerObjRW();
}

void CClientGameobj::SendTargetToServer(unsigned short subObjID, IObjRW const* target,
                                        unsigned short targetSubObjID) const
{
    // Null after the connection has ended.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return;

    SetTargetInfo info{};
    info.ObjectID = GetID();
    info.SubObjID = subObjID;
    info.TargetObjectID = target != nullptr ? target->GetID() : NO_OBJECT_ID;
    info.TargetSubObjID = targetSubObjID;
    server->SetTarget(GetPlayerConnectionID(), info);
}
