// The game objects of shots, mines, countermeasures, missiles and loot, and the watch list of the
// HUD.
//
// Retail: freelancer.exe, Client\Space\Munition.cpp and Loot.cpp.

#include "Munition.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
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
#include "Core/GameOptions.h"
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
#include "Network/ServerConnect.h"
#include "SoundManager/SoundManager.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Space/SpaceApp.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Environment/TexturePanels.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Graphics/GameLight.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <windows.h>

// Constants local to this file.
namespace
{
    // No effect is waiting.
    constexpr float CONST_EFFECT_NOT_ARMED = -1.0f;
    constexpr float NEBULA_LOOKUP_DONE = 1.0f;
} // namespace

// Retail: 0x00542550
CClientProjectileGameobj::CClientProjectileGameobj(ClientGameobjKind kind)
    : CClientSimpleGameobj(kind)
{
    m_ConstEffectDelay = CONST_EFFECT_NOT_ARMED;
    m_OneShotCompanion.EffectArchetype = nullptr;
    m_OneShotCompanion.Sound = nullptr;
    m_OneShotCompanion.Effect = nullptr;
    m_OneShotCompanion.Light = nullptr;
}

// Retail: 0x005425f0
CClientProjectileGameobj::~CClientProjectileGameobj()
{
    m_OneShotCompanion.Clear();
}

void CClientProjectileGameobj::StartConstEffect(IDString const* effect, long engineIndex,
                                                Transform const& xform)
{
    if (effect->IsEmpty())
        return;
    CliCreateEffectOneShot(FindEffectArch(&effect->ID), this, engineIndex,
                           &xform,
                           &m_OneShotCompanion);
}

// Without a delay the effect starts at once.
// Retail: 0x005426e0
void CClientProjectileGameobj::PostCreateInit()
{
    CClientGameobj::PostCreateInit();
    Archetype::ICliObj* const companion = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion;
    IDString const* const effect = Archetype::CliProjConstEffect(companion);
    if (effect->IsEmpty())
        return;
    float const delay = Archetype::CliProjConstEffectDelay(companion);
    if (!(delay == 0.0f))
    {
        m_ConstEffectDelay = delay;
        return;
    }
    Transform xform;
    GetConstEffectTransform(&xform);
    long const engineIndex = GetIndex();
    StartConstEffect(effect, engineIndex, xform);
}

// The countdown of the delay.
// Retail: 0x00542790
void CClientProjectileGameobj::Update(float dt)
{
    if (IsDead())
        return;
    CClientGameobj::Update(dt);
    if (!(m_ConstEffectDelay >= 0.0f))
        return;
    m_ConstEffectDelay = m_ConstEffectDelay - dt;
    if (!(m_ConstEffectDelay <= 0.0f))
        return;
    m_ConstEffectDelay = CONST_EFFECT_NOT_ARMED;
    Transform xform;
    GetConstEffectTransform(&xform);
    Archetype::ICliObj* const companion = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion;
    long const engineIndex = GetIndex();
    StartConstEffect(Archetype::CliProjConstEffect(companion), engineIndex, xform);
}

// Retail: 0x0053d4f0
void CClientProjectileGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const*,
                                                     void const*, CClientGameobj*,
                                                     void const*)
{
}

// Retail: 0x00542870
void CClientProjectileGameobj::Explode(Vector const* pos)
{
    m_EffectList.Remove(&m_OneShotCompanion);
    CClientGameobj::Explode(pos);
}

// Retail: 0x005428a0
void CClientProjectileGameobj::GetConstEffectTransform(Transform* out)
{
    TransformSetIdentity(*out);
}

// Retail: 0x0052e100
CClientMunitionGameobj::CClientMunitionGameobj(ClientGameobjKind kind)
    : CClientProjectileGameobj(kind)
{
}

// Retail: 0x0053d470
CClientMunitionGameobj::~CClientMunitionGameobj()
{
}

// Retail: 0x0053ed80
void CClientMunitionGameobj::OnCollision(ClientCollisionRecord const* contact, void const* subObjID,
                                         CClientGameobj* other, void const* otherSubObjID)
{
    other->OnMunitionHit(contact, otherSubObjID, this);
    ReportCollisionToServer(contact, subObjID, other, otherSubObjID);
}

CClientBeamGameobj::CClientBeamGameobj()
    : CClientMunitionGameobj(ClientGameobjKind::BEAM)
{
    m_Companion.EffectArchetype = nullptr;
    m_Companion.Sound = nullptr;
    m_Companion.Effect = nullptr;
    m_Companion.Light = nullptr;
    m_BeamAlloc = nullptr;
}

// Retail: 0x0053f1e0
CClientBeamGameobj::~CClientBeamGameobj()
{
    m_Companion.Clear();
    if (m_BeamAlloc != nullptr)
    {
        m_BeamAlloc->Release();
        m_BeamAlloc = nullptr;
    }
}

// Retail: 0x0053f2f0
void CClientBeamGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_BEAM, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_BEAM)->Open(arch);
}

// Retail: 0x0053f330
bool CClientBeamGameobj::Find(unsigned const&)
{
    return false;
}

// Retail: 0x0053f610
void CClientBeamGameobj::Update(float dt)
{
    CClientProjectileGameobj::Update(dt);
    ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->Update(dt, CObject::UPDATE_DEFAULT);
    if (IsExploding())
        return;
    CProjectile const* const projectile = ObjectCast<CProjectile>(m_Object, CObject::CLASS_PROJECTILE);
    if (!(projectile->GetLifetime() >= 0.0f))
        MarkForRemoval(true);
}

// The hit is reported before the beam stops and explodes at the contact point.
// Retail: 0x0053f690
void CClientBeamGameobj::OnCollision(ClientCollisionRecord const* contact, void const* subObjID,
                                     CClientGameobj* other, void const* otherSubObjID)
{
    if (IsExploding())
        return;
    other->OnMunitionHit(contact, otherSubObjID, this);
    ReportCollisionToServer(contact, subObjID, other, otherSubObjID);
    bool const otherIsPlayer = static_cast<IObjRW*>(other) == GetPlayerObjRW();
    CBeam* const beamObj = ObjectCast<CBeam>(m_Object, CObject::CLASS_BEAM);
    beamObj->SetVelocity({0.0f, 0.0f, 0.0f});
    if (m_BeamAlloc != nullptr)
    {
        m_BeamAlloc->SetHitFlags(true, otherIsPlayer);
        m_BeamAlloc->Release();
        m_BeamAlloc = nullptr;
    }
    m_EffectList.Remove(&m_Companion);
    CClientProjectileGameobj::Explode(&contact->Point);
}

// Retail: 0x0053f780
void CClientBeamGameobj::OnMunitionHit(ClientCollisionRecord const*, void const*,
                                       CClientGameobj*)
{
}

// In multiplayer only the client of the shooter reports the hit. The owner of a shot is the
// character id.
// Retail: 0x0053f790
void CClientBeamGameobj::ReportCollisionToServer(ClientCollisionRecord const* contact,
                                                 void const*, CClientGameobj* other,
                                                 void const* otherSubObjID)
{
    if (!SinglePlayer())
    {
        CProjectile const* const shot = ObjectCast<CProjectile>(m_Object, CObject::CLASS_PROJECTILE);
        if (shot->GetOwner() != GetPlayerCharacterID())
            return;
    }
    CObject* const obj = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE);
    SPMunitionCollisionInfo info;
    info.ProjectileArchID = obj->GetArchetype()->Nickname.ID;
    info.AttackerID = static_cast<CProjectile const*>(obj)->GetOwner();
    info.ObjectID = other->GetID();
    info.SubObjID = (unsigned short)reinterpret_cast<uintptr_t>(otherSubObjID);
    BitCopy(info.HitPos, contact->Point);
    GetLocalServerInterface()->SPMunitionCollision(info, GetPlayerConnectionID());
}

// Retail: 0x0052e130
unsigned CClientBeamGameobj::GetTypeBits() const
{
    return OBJ_BULLET;
}

// Helpers local to this file.
namespace
{
    void MatrixStore9(Matrix* dst, float a0, float a1, float a2, float a3, float a4, float a5,
                      float a6, float a7, float a8)
    {
        dst->e[0][0] = a0;
        dst->e[0][1] = a1;
        dst->e[0][2] = a2;
        dst->e[1][0] = a3;
        dst->e[1][1] = a4;
        dst->e[1][2] = a5;
        dst->e[2][0] = a6;
        dst->e[2][1] = a7;
        dst->e[2][2] = a8;
    }

    void CopyOwnerOrientation(Matrix* out, CObject* ownerObj)
    {
        *out = ownerObj->GetOrientation();
    }

    float OwnerVelocityLength(CObject* ownerObj)
    {
        Vector vel = ownerObj->GetVelocity();
        return sqrtf(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
    }

    std::set<unsigned> s_ReportedBeamEffects;

    // One line per effect.
    void LogMissingBeamEffect(unsigned munitionID, unsigned effectID)
    {
        if (!s_ReportedBeamEffects.insert(effectID).second)
            return;
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Munition 0x%08x names const_effect 0x%08x, which is in no "
              "effects file; its shots have no effect\n",
              __FILE__, __LINE__, munitionID, effectID);
    }
} // namespace

// Attaches the beam and starts it with the speed of the shot.
// Retail: 0x0053f340
void CClientBeamGameobj::ActivateEffects(Vector const* lookDir, bool useLookDir)
{
    Archetype::CRootArchetype const* const projectileArch =
        ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->GetArchetype();
    Archetype::ICliObj* const companion = projectileArch->Companion;
    if (companion != nullptr)
    {
        Transform localXform;
        if (!useLookDir)
        {
            MatrixSetIdentity(localXform.rotation);
        }
        else
        {
            Matrix const look = LookMatrix(*lookDir);
            Matrix ownerOri;
            CopyOwnerOrientation(&ownerOri, ObjectCast<CObject>(m_Object, CObject::CLASS_BEAM));
            Matrix ownerT;
            MatrixStore9(&ownerT, ownerOri.e[0][0], ownerOri.e[1][0], ownerOri.e[2][0],
                         ownerOri.e[0][1], ownerOri.e[1][1], ownerOri.e[2][1], ownerOri.e[0][2],
                         ownerOri.e[1][2], ownerOri.e[2][2]);
            Matrix const lookM = look;
            localXform.rotation = MultiplyMatrices(ownerT, lookM);
        }
        localXform.translation = {0.0f, 0.0f, 0.0f};

        // An effect that is in no effects file counts as none and is logged.
        IDString const* const constEffect = Archetype::CliProjConstEffect(companion);
        EffectArch* effectArch = nullptr;
        if (!constEffect->IsEmpty())
        {
            effectArch = FindEffectArch(&constEffect->ID);
            if (effectArch == nullptr)
                LogMissingBeamEffect(projectileArch->Nickname.ID, constEffect->ID);
        }
        if (effectArch != nullptr)
        {
            if (effectArch->VisBeam != nullptr && effectArch->VisBeam->Nickname[0] != '\0')
            {
                CBeamEffect* const beam = new CBeamEffect(0);
                m_BeamAlloc = beam;
                beam->SetUseLookDir(useLookDir);
                this->m_Companion.Effect = m_BeamAlloc;
                m_BeamAlloc->AddRef();
            }

            int const engineIndex = (int)GetIndex();
            CBeamEffect* const liveBeam = static_cast<CBeamEffect*>(this->m_Companion.Effect);
            if (liveBeam != nullptr)
                liveBeam->Attach(this, engineIndex, &localXform);
            ISoundSource* const sound = this->m_Companion.Sound;
            if (sound != nullptr)
                sound->SetPose(engineIndex, &localXform);
            if (this->m_Companion.Light != nullptr)
                this->m_Companion.Light->AttachLocalXform(engineIndex, &localXform);

            if (this->m_Companion.Effect != nullptr)
            {
                CBeamEffect* const startBeam = static_cast<CBeamEffect*>(this->m_Companion.Effect);
                if (startBeam->Start(effectArch) != 0)
                {
                    float const speed = OwnerVelocityLength(ObjectCast<CObject>(m_Object, CObject::CLASS_BEAM));
                    m_BeamAlloc->SetProgressFromSpeed(speed);
                }
                else
                {
                    startBeam->Release();
                    this->m_Companion.Effect = nullptr;
                }
            }

            m_EffectList.Insert(m_Companion);
        }
    }

    CClientProjectileGameobj::PostCreateInit();
}

// Helpers local to this file.
namespace
{
    // The objects of this client get the full update. In multiplayer the others follow the
    // server.
    void GameobjOwnerUpdate(CClientGameobj* self, CObject::Class mask, float dt)
    {
        CObject* const owned = ObjectCast<CObject>(self->GetObject(), CObject::CLASS_SIMPLE);
        unsigned const owner = (owned != nullptr) ? static_cast<CSimple const*>(owned)->GetOwnerPlayer()
                                                  : GetPlayerConnectionID();
        if (owner == GetPlayerConnectionID())
        {
            ObjectCast<CObject>(self->GetObject(), mask)->Update(dt, CObject::UPDATE_DEFAULT);
            return;
        }
        if (SinglePlayer())
            return;
        ObjectCast<CObject>(self->GetObject(), mask)->Update(dt, CObject::UPDATE_DUMB);
    }

    // Mines and missiles only show the hits of beams.
    bool IsBeamMunition(CClientGameobj const* munition)
    {
        if (munition == nullptr)
            return false;
        return ObjectCast<CObject>(munition->GetObject(), CObject::CLASS_BEAM) != nullptr;
    }
} // namespace

// Looks the nebula up once.
void CClientProjectileGameobj::ProjectileLazyNebula()
{
    if (!(m_NebulaUpdateTimer == 0.0f))
        return;
    CNebulaEffect* const nebula = StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
    m_NebulaUpdateTimer = NEBULA_LOOKUP_DONE;
}

CClientMineGameobj::CClientMineGameobj()
    : CClientProjectileGameobj(ClientGameobjKind::MINE)
{
}

CClientMineGameobj::~CClientMineGameobj()
{
}

// Retail: 0x0053eae0
Vector CClientMineGameobj::GetVelocity() const
{
    if ((m_Flags & GAMEOBJ_FLAG_EXPLODING) != 0)
    {
        Vector zero = {0.0f, 0.0f, 0.0f};
        return zero;
    }
    return IObjInspectImpl::GetVelocity();
}

// Retail: 0x0053e930
void CClientMineGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_MINE, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_MINE)->Open(arch);
}

// Retail: 0x0053e970
bool CClientMineGameobj::Find(unsigned const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_MINE);
    return m_Object != nullptr;
}

// Retail: 0x0053e9a0
void CClientMineGameobj::Update(float dt)
{
    CClientProjectileGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_MINE, dt);
}

// Retail: 0x0053eaa0
void CClientMineGameobj::OnMunitionHit(ClientCollisionRecord const* contact, void const* subObjID,
                                       CClientGameobj* munition)
{
    if (!IsBeamMunition(munition))
        return;
    CClientGameobj::OnMunitionHit(contact, subObjID, munition);
}

// Retail: 0x0053ea60
void CClientMineGameobj::UpdateNebula(float)
{
    ProjectileLazyNebula();
}

CClientCounterMeasureGameobj::CClientCounterMeasureGameobj()
    : CClientProjectileGameobj(ClientGameobjKind::COUNTER_MEASURE)
{
}

CClientCounterMeasureGameobj::~CClientCounterMeasureGameobj()
{
}

// Retail: 0x0052ff90
void CClientCounterMeasureGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_COUNTER_MEASURE, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_COUNTER_MEASURE)->Open(arch);
}

// Retail: 0x0052ffd0
bool CClientCounterMeasureGameobj::Find(unsigned const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_COUNTER_MEASURE);
    return m_Object != nullptr;
}

// Retail: 0x00530000
void CClientCounterMeasureGameobj::Update(float dt)
{
    CClientProjectileGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_COUNTER_MEASURE, dt);
}

// Retail: 0x0053f780
void CClientCounterMeasureGameobj::OnMunitionHit(ClientCollisionRecord const*,
                                                 void const*, CClientGameobj*)
{
}

// Retail: 0x0053ea60
void CClientCounterMeasureGameobj::UpdateNebula(float)
{
    ProjectileLazyNebula();
}

CClientGuidedGameobj::CClientGuidedGameobj()
    : CClientMunitionGameobj(ClientGameobjKind::GUIDED)
{
}

CClientGuidedGameobj::~CClientGuidedGameobj()
{
}

// Retail: 0x0053ec30
void CClientGuidedGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_GUIDED, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_GUIDED)->Open(arch);
}

// Retail: 0x0053ec70
bool CClientGuidedGameobj::Find(unsigned const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_GUIDED);
    return m_Object != nullptr;
}

// Retail: 0x0053ecb0
void CClientGuidedGameobj::Update(float dt)
{
    CClientProjectileGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_GUIDED, dt);
}

// Retail: 0x0053eaa0
void CClientGuidedGameobj::OnMunitionHit(ClientCollisionRecord const* contact, void const* subObjID,
                                         CClientGameobj* munition)
{
    if (!IsBeamMunition(munition))
        return;
    CClientGameobj::OnMunitionHit(contact, subObjID, munition);
}

// In multiplayer the client that owns the hit object reports the hit.
// Retail: 0x0053ee00
void CClientGuidedGameobj::ReportCollisionToServer(ClientCollisionRecord const* contact,
                                                   void const*, CClientGameobj* other,
                                                   void const* otherSubObjID)
{
    if (!SinglePlayer())
    {
        CObject* const otherObj = ObjectCast<CObject>(other->GetObject(), CObject::CLASS_SIMPLE);
        unsigned const owner = (otherObj != nullptr)
                                   ? static_cast<CSimple const*>(otherObj)->GetOwnerPlayer()
                                   : GetPlayerConnectionID();
        if (owner != GetPlayerConnectionID())
            return;
    }
    CObject* const obj = ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE);
    SPMunitionCollisionInfo info;
    info.AttackerID = static_cast<CProjectile const*>(obj)->GetOwner();
    info.ProjectileArchID = obj->GetArchetype()->Nickname.ID;
    info.ObjectID = other->GetID();
    info.SubObjID = (unsigned short)reinterpret_cast<uintptr_t>(otherSubObjID);
    BitCopy(info.HitPos, contact->Point);
    GetLocalServerInterface()->SPMunitionCollision(info, GetPlayerConnectionID());
}

// The trail stays in space at the last place of the missile.
// Retail: 0x0053edc0
void CClientGuidedGameobj::Explode(Vector const* pos)
{
    CEffectBase* const particle = GetOneShotCompanion().Effect;
    if (particle != nullptr)
    {
        Transform const& frame = GetTransform();
        particle->Attach(nullptr, INVALID_INSTANCE_INDEX, &frame);
    }
    CClientProjectileGameobj::Explode(pos);
}

// Retail: 0x0053ea60
void CClientGuidedGameobj::UpdateNebula(float)
{
    ProjectileLazyNebula();
}

// Retail: 0x0053d430
unsigned CClientGuidedGameobj::GetTypeBits() const
{
    return OBJ_GUIDED;
}

// The trail starts at the hardpoint HP_trail_parent, or at the end of the mesh.
// Retail: 0x0053f030
void CClientGuidedGameobj::GetConstEffectTransform(Transform* out)
{
    Transform local;
    TransformSetIdentity(local);

    char const* const trailParent =
        Archetype::CliMunitionHPTrailParent(ObjectCast<CObject>(m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion);
    if (trailParent[0] != '\0')
    {
        long handle = -1;
        HardpointInfo hp;
        if (FindHardpointPS(GetIndex(), trailParent, handle, hp))
        {
            local.translation = hp.Position;
            local.rotation = hp.Orient;
            *out = local;
            return;
        }
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: Missing HP_trail_parent(%s).",
              __FILE__, __LINE__, m_Object->GetArchetype()->Nickname.GetLogString(),
              trailParent);
    }

    // The middle of the mesh, at its largest z.
    float extents[6];
    const ArchetypeIndex meshID =
        (m_Object->GetArchetype()->EngineIndex);
    if (DALib::g_Renderer->GetBounds(meshID, 1.0f, extents) != 0)
    {
        Vector center;
        if (DALib::g_Renderer->GetCentroid(meshID, 1.0f, &center) != 0)
        {
            local.translation.x = center.x;
            local.translation.y = center.y;
            local.translation.z = extents[4];
        }
    }
    *out = local;
}

// Only a change by this client goes to the server.
// Retail: 0x0053eed0
int CClientGuidedGameobj::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    CGuided* const guided = ObjectCast<CGuided>(m_Object, CObject::CLASS_GUIDED);
    // Only a munition with a seeker has a target.
    Archetype::CMunitionArchetype const* const munArch =
        static_cast<Archetype::CMunitionArchetype const*>(guided->GetArchetype());
    if (!munArch->IsGuided())
        return OBJ_RESULT_NOT_SUPPORTED;

    IObjRW const* const current = WatchedObject(guided->GetTargetWatch());
    if (current == target && guided->GetSubTarget() == subTarget)
        return 0;

    bool const ownRequest =
        (sourceClient == NO_SOURCE_CLIENT) || ((unsigned)sourceClient == GetPlayerConnectionID());
    if (SinglePlayer() && !ownRequest)
        return 0;

    guided->WatchTarget(target);
    guided->StoreSubTarget(subTarget);

    if (!ownRequest)
        return 0;

    SetTargetInfo info;
    info.ObjectID = GetID();
    info.SubObjID = SUBOBJ_ID_NONE;
    info.TargetObjectID = (target != nullptr) ? target->GetID() : 0;
    info.TargetSubObjID = subTarget;
    GetLocalServerInterface()->SetTarget(GetPlayerConnectionID(), info);
    return 0;
}

// Retail: 0x0053e470
CClientLootGameobj::CClientLootGameobj()
    : CClientSimpleGameobj(ClientGameobjKind::LOOT)
{
    m_TractoredExplosionArch = nullptr;
}

// Retail: 0x0053e4e0
CClientLootGameobj::~CClientLootGameobj()
{
    if (m_TractoredExplosionArch != nullptr)
        ExplosionArchRelease(m_TractoredExplosionArch);
}

// Retail: 0x0053e550
void CClientLootGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_LOOT, arch);
    ObjectCast<CObject>(m_Object, CObject::CLASS_LOOT)->Open(arch);
}

// Retail: 0x0053e5a0
bool CClientLootGameobj::Find(unsigned const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_LOOT);
    return m_Object != nullptr;
}

// Retail: 0x0053e5e0
void CClientLootGameobj::PostCreateInit()
{
    CClientGameobj::PostCreateInit();
    Archetype::CEquipmentArchetype const* const crate =
        static_cast<Archetype::CEquipmentArchetype const*>(ObjectCast<CObject>(m_Object, CObject::CLASS_LOOT)->GetArchetype());
    IDString const* const explosionID = &crate->TractoredExplosion;
    if (!explosionID->IsEmpty())
    {
        m_TractoredExplosionArch = Archetype::GetExplosion(*explosionID);
        if (m_TractoredExplosionArch != nullptr)
        {
            ExplosionArchAddRef(m_TractoredExplosionArch);
        }
        else
        {
            char const* const explName = explosionID->GetLogString();
            char const* const archName = m_Object->GetArchetype()->Nickname.GetLogString();
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Archtype(%s) tractored_explosion(%s) not found.",
                  __FILE__, __LINE__, archName, explName);
        }
    }
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

// Retail: 0x0053e6a0
void CClientLootGameobj::Update(float dt)
{
    CClientGameobj::Update(dt);
    GameobjOwnerUpdate(this, CObject::CLASS_LOOT, dt);
}

// Only in multiplayer. The root entry damages the crate, the others its contents.
// Retail: 0x0053e770
void CClientLootGameobj::ApplyDamageList(DamageList const& damage)
{
    if (SinglePlayer())
        return;
    for (DamageEntry const& entry : damage.Entries)
    {
        if (entry.SubObjID == SUBOBJ_ID_ROOT)
        {
            ObjectCast<CSimple>(m_Object, CObject::CLASS_LOOT)->SetHitPts(entry.HitPts);
            continue;
        }
        // Contents without hit points lose one unit, and the next one has full hit points.
        CLoot* const loot = ObjectCast<CLoot>(m_Object, CObject::CLASS_LOOT);
        if (entry.HitPts > 0.0f)
        {
            loot->SetContentsHitPts(entry.HitPts);
        }
        else
        {
            loot->RemoveUnits(1);
            loot->SetContentsHitPts(loot->ContentsArch()->HitPts);
        }
    }
}

// A crate that is tractored in has an explosion of its own.
// Retail: 0x0053e8a0
void CClientLootGameobj::Destroy(DestroyType destroyType)
{
    if (destroyType != DESTROY_TRACTORED)
    {
        CClientSimpleGameobj::Destroy(destroyType);
        return;
    }
    if (m_TractoredExplosionArch == nullptr)
    {
        MarkForRemoval(true);
        return;
    }
    m_Actions.Add(CAction_Explode::Create(m_TractoredExplosionArch, this, &GetPosition()));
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
void GameobjWatchListAdd(IObjRW* obj)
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
void GameobjWatchListRemove(IObjRW* obj)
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
