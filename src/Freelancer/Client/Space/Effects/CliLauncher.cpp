// Guns, mine droppers and countermeasure droppers on the client.
//
// Retail: freelancer.exe, Client\Space\CliLauncher.cpp.

#include "CliLauncher.h"
#include "Common/Projectile.h"

// Must come before any use of std::vector<unsigned short>: Common.dll exports that instantiation,
// and a second one gives the linker error LNK2005.
#include "Common/Fuse.h"

#include "Space/Objects/ClientShipGameobj.h"
#include "Space/Objects/Munition.h"
#include "Space/Objects/ClientObjDB.h"
#include "EffectBase.h"
#include "EffectVertexBatch.h"
#include "Common/CliArch.h"
#include "Common/Graphics/GameLight.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNMessaging.h"
#include "ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Environment/StarSys.h"
#include "Core/Player.h"
#include "Common/Graphics/VisEffectArch.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/AnimDB.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "EngBase/EngBase.h"
#include "SoundManager/SoundManager.h"

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{
    // [Effects] gun_light_every_camera: the muzzle light also in the views from outside.
    bool s_MuzzleLightInEveryCamera = false;

    const DecompExtended::Key LAUNCHER_FX_KEYS[] = {
        DecompExtended::Bool("Effects", "gun_light_every_camera", &s_MuzzleLightInEveryCamera, false,
                           DecompExtended::SIDE_CLIENT,
                           "The muzzle light of a gun's light_anim on the player's own ship "
                           "shows in every camera, together with the gun's flash particle. "
                           "Off: the light only from the cockpit camera, in place of the "
                           "particle."),
    };

    DecompExtended::Registration s_LauncherFxKeysRegistration(LAUNCHER_FX_KEYS);
} // namespace

// Retail: 0x0052dde0
void CCliLauncherFX::FireProjectiles(Vector const* target)
{
    CELauncher* const launch = LaunchEquip();
    std::vector<ProjLaunchInfo> infos;
    launch->ComputeLaunchInfo(infos, *target);
    unsigned const barrelCount = (unsigned)infos.size();

    for (unsigned barrel = 0; barrel < barrelCount; ++barrel)
    {
        ProjLaunchInfo const& info = infos[barrel];
        CClientBeamGameobj* const beam = new CClientBeamGameobj();

        Archetype::CEquipmentArchetype* const projArch = launch->GetProjectile();
        projArch->Load();
        beam->Create(projArch);
        projArch->Release();

        // The place, direction and speed of the barrel.
        CProjectile* const beamObj = ObjectCast<CProjectile>(beam->GetObject(), CObject::CLASS_BEAM);
        CProjectile::CreateParms parms;
        parms.ID = 0;
        parms.ObjDB = GetClientObjDB();
        parms.OwnerPlayer = GetPlayerConnectionID();
        parms.Pos = info.Pos;
        parms.Orient = info.Orient;
        parms.Velocity = info.Velocity;
        parms.OwnerID = static_cast<CSimple*>(launch->GetOwner())->GetID();
        beamObj->Init(parms);

        // The shots of the player's ship fly along the direction that includes the movement of the
        // ship, so they are turned that way.
        Vector lookDir = info.Velocity;
        bool useLook = false;
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW())
        {
            Vector pos;
            useLook = true;
            launch->ComputeProjectilePosAndVelocityOneBarrel(pos, lookDir,
                                                              (int)barrel, *target);
        }

        beam->ActivateEffects(&lookDir, useLook);

        projArch->Companion->Load(1);
        ClientObjDB_RegisterGameobj(beam, false);
    }
}

// Retail: 0x0052d410
bool CCliLauncherFX::TryFire(Vector const* target)
{
    CELauncher* const launch = LaunchEquip();
    FireResult const result = launch->Fire(*target);
    if (result == FIRE_OK)
    {
        PlayMuzzleFX();
        launch->ConsumeFireResources();
        // The server does the same for its own copy of the inventory.
        if (IsPlayerShipID(m_Host->GetID()))
        {
            Archetype::CProjectileArchetype const* const munition =
                launch->ProjectileArch();
            if (munition->RequiresAmmo)
            {
                EquipDesc* const item = FindPlayerNonMissionEquip(munition->GetID());
                if (item != nullptr)
                {
                    int const perFire = (int)launch->GetProjectilesPerFire();
                    RemovePlayerEquip(item->GetID(), perFire);
                }
            }
        }
        StarSysNoteTargetChange(m_Host->GetID());
        return true;
    }
    if (result == FIRE_NO_AMMO)
    {
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW() &&
            IsFirstPersonCameraCurrent())
        {
            PlayClientSoundArch(m_DryFireSoundArch, nullptr, nullptr, false);
        }
        return false;
    }
    if (result > FIRE_MUZZLE_CONE && result <= FIRE_CLOAK_ACTIVE)
    {
        // The player hears why the gun does not fire: cruise, trade lane or cloak.
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW())
            static_cast<CClientShipGameobj*>(m_Host)->PlayFireFailedSound();
    }
    return false;
}

// Retail: 0x0052dd00
bool CCliGunFX::TryFire(Vector const* target)
{
    bool const fired = CCliLauncherFX::TryFire(target);
    if (fired)
    {
        // The server starts guided missiles.
        CEGun const* const gun = static_cast<CEGun const*>(m_Equip);
        if (gun->MunitionArch()->Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
            FireProjectiles(target);
    }
    return fired;
}

// Retail: 0x0052d510
void CCliLauncherFX::FireDirect(Vector const*)
{
    if (m_Equip == nullptr)
        return;
    // In single player the local server consumes them.
    PlayMuzzleFX();
    if (!SinglePlayer())
        LaunchEquip()->ConsumeFireResources();
    StarSysNoteTargetChange(m_Host->GetID());
}

// Retail: 0x0052dd40
void CCliGunFX::FireDirect(Vector const* target)
{
    // Begins like CCliLauncherFX::FireDirect.
    if (m_Equip == nullptr)
        return;
    PlayMuzzleFX();
    if (!SinglePlayer())
        LaunchEquip()->ConsumeFireResources();
    StarSysNoteTargetChange(m_Host->GetID());

    // Only for a ship that belongs to a player.
    unsigned owner = 0;
    CObject* const object = m_Host->GetObject();
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
        owner = static_cast<CSimple*>(object)->GetOwnerPlayer();
    else
        owner = GetPlayerConnectionID();
    CEGun* const gun = static_cast<CEGun*>(m_Equip);
    if (owner != 0)
        gun->SetTargetPoint(*target);
    if (gun->MunitionArch()->Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
        FireProjectiles(target);
}

// Retail: 0x0052d280
bool CCliLauncherFX::FireBarrelAim()
{
    CELauncher* const launch = LaunchEquip();
    Vector const pos = launch->GetAvgBarrelPosWS();
    Vector dir = launch->GetAvgBarrelDirWS();
    double const length = std::sqrt(((double)dir.y * dir.y +
                                     (double)dir.z * dir.z) +
                                    (double)dir.x * dir.x);
    double const scale = BARREL_AIM_DISTANCE / length;
    dir.x = (float)(dir.x * scale);
    dir.y = (float)(dir.y * scale);
    dir.z = (float)(dir.z * scale);
    Vector aim;
    aim.x = pos.x + dir.x;
    aim.y = pos.y + dir.y;
    aim.z = pos.z + dir.z;
    bool const fired = TryFire(&aim);
    if (!fired)
        return fired;

    // The connection has ended.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return fired;
    FireWeaponInfo info;
    info.ObjectID = m_Host->GetID();
    info.Hardpoints.insert(info.Hardpoints.end(), 1u, m_Equip->GetID());
    info.TargetPos = aim;
    server->FireWeapon(GetPlayerConnectionID(), info);
    return fired;
}

// Retail: 0x0052cf80
IDString CCliLauncherFX::OneShotSoundID() const
{
    IDString result;
    result.Clear();
    if (m_OneShotSoundArch != nullptr)
    {
        Archetype::ISound* const linked = GetClientSoundArchLinked(m_OneShotSoundArch);
        if (linked != nullptr)
            result.ID = GetClientSoundArchID(linked);
    }
    return result;
}

// Retail: 0x0052ced0
void CCliLauncherFX::PlayFireSound(Vector const* pos, int shotCount)
{
    if (m_OneShotSoundArch == nullptr)
        return;
    // On the first shot.
    if (m_FireVoice == nullptr)
        m_FireVoice = CreateClientSoundSource3D();
    m_FireVoice->SetPosition(const_cast<Vector*>(pos));
    // Several guns together are less loud than their sum.
    Archetype::ISound* const arch = m_OneShotSoundArch;
    int const attenuation = -(arch->GetAttenuation() * (shotCount - 1));
    m_FireVoice->SetAttenuation((float)attenuation);
    m_FireVoice->SetPitch(arch->GetRandomPitch());
    // A sound that is still playing starts again.
    if (!m_FireVoice->IsActive())
        m_FireVoice->Start(m_OneShotSoundArch, 0);
    else
        m_FireVoice->SetStartOffset(0);
}

namespace
{
    CObject* ResolvePlayerShipObject()
    {
        IObjRW* const playerRw = GetPlayerObjRW();
        CBase* const base = static_cast<IObjInspectImpl*>(playerRw);
        if (base == nullptr)
            return nullptr;
        CObject* nested = base->Cobject();
        if (nested == nullptr ||
            (!IsObjectClass(nested, CObject::CLASS_SHIP)))
            return nullptr;
        return nested;
    }

    Archetype::CCliLauncherArchetype* GunCompanionFX(CELauncher* launch)
    {
        if (launch == nullptr || launch->EquipArch() == nullptr)
            return nullptr;
        Archetype::CRootArchetype* root = launch->GetArch();
        if (root->Companion == nullptr)
            return nullptr;
        return static_cast<Archetype::CCliLauncherArchetype*>(root->Companion);
    }

    // A white light that moves with the ship. Nothing without light_anim.
    void PlayMuzzleLight(Archetype::CCliLauncherArchetype* companion, CELauncher* launch,
                         Vector const& barrelWs, CClientGameobj* host)
    {
        if (companion->LightAnim.Length == 0)
            return;

        Light::CAnimationArch* const anim = GameLightFindAnimByName(companion->LightAnim.Data);
        if (anim == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: light animation (%s) is not defined\n",
                  __FILE__, __LINE__, companion->LightAnim.Data);
            return;
        }

        Vector pos3 = barrelWs;
        unsigned char const rgba[4] = {0xff, 0xff, 0xff, 0xff};
        CGameLight* const light = CGameLight::CreatePoint(&pos3, rgba, companion->FlashRadius);
        if (light == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Light creation for gun failed: %s\n",
                  __FILE__, __LINE__, launch->EquipArch()->Nickname.GetLogString());
            return;
        }

        Vector const hostVelocity = host->GetVelocity();
        light->SetFreeMotionOffset(&hostVelocity.x);

        // The archetype of the animation is not valid. The registered light keeps its own
        // reference.
        if (!light->AttachAnim(anim, 1.0f, 1.0f, 0.0f))
        {
            light->Disable();
        }
        light->Release();
    }
} // namespace

// Retail: 0x0052cfd0
void CCliLauncherFX::PlayMuzzleFX()
{
    CELauncher* const launch = LaunchEquip();

    Archetype::CCliLauncherArchetype* const companion = GunCompanionFX(launch);

    Vector const barrelWs = launch->GetBarrelPosWS(0);
    if (launch == nullptr || launch->IsDestroyed() || companion == nullptr)
        return;

    // use_animation
    if (m_AnimJointIndex.Value != LAUNCHER_ANIM_HANDLE_NONE)
    {
        DALib::g_Anim->EvalPlayback(
            (unsigned long)m_AnimJointIndex.Value, 0, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, nullptr);
        AnimDB::Add(m_AnimJointIndex.Value);
    }

    if (s_MuzzleLightInEveryCamera)
    {
        // Only for the player's ship.
        if (ResolvePlayerShipObject() == launch->GetOwner())
            PlayMuzzleLight(companion, launch, barrelWs, m_Host);
    }
    else if (IsFirstPersonCameraCurrent() && ResolvePlayerShipObject() == launch->GetOwner())
    {
        // In the cockpit a light replaces the particle effect.
        PlayMuzzleLight(companion, launch, barrelWs, m_Host);
        return;
    }

    if (companion->FlashParticle.IsEmpty())
        return;

    PlayBarrelFlashes(companion);

    if (m_MuzzleEffect != nullptr)
    {
        CParticleEffect* const prior = m_MuzzleEffect;
        prior->CleanupAlchemy();
        prior->Kill();
        prior->Release();
        m_MuzzleEffect = nullptr;
    }

    // A launcher without the hardpoint HpFire01. CELauncher::Connect logs it.
    CELauncher::Barrel const* const barrel = launch->GetBarrelInfo(0);
    if (barrel == nullptr || barrel->EngineIndex == INVALID_INSTANCE_INDEX)
        return;

    EffectArch* const effectArch = FindEffectArch(&companion->FlashParticle.ID);
    CParticleEffect* const effect = new CParticleEffect(0);
    m_MuzzleEffect = effect;

    // At the barrel.
    Transform barrelXform;
    barrelXform.rotation = barrel->Orient;
    barrelXform.translation = barrel->Position;
    effect->Attach(m_Host, barrel->EngineIndex, &barrelXform);

    if (!effect->Start(effectArch))
    {
        effect->Release();
        m_MuzzleEffect = nullptr;
    }
}

// Retail: 0x0052ca50
LauncherAnimHandle::~LauncherAnimHandle()
{
    if (Value == LAUNCHER_ANIM_HANDLE_NONE)
        return;

    DALib::g_Anim->StopPlayback((unsigned long)Value);
    DALib::g_Anim->DestroyScript(Value);
    Value = LAUNCHER_ANIM_HANDLE_NONE;
}

LauncherEffectCompanion::~LauncherEffectCompanion()
{
    // The second call at the end of ~CCliLauncherFX finds nothing to release.
    Clear();
}

namespace
{
    // Voice messages for the player's own equipment.
    unsigned const MINE_DROPPER_DESTROYED_ID = CreateID("mine_dropper_destroyed");
    unsigned const CM_DROPPER_DESTROYED_ID =
        CreateID("countermeasure_dropper_destroyed");
    unsigned const GUN_DESTROYED_ID = CreateID("gun_destroyed");
    unsigned const LAUNCHER_DESTROYED_ID = CreateID("launcher_destroyed");
    unsigned const TURRET_DESTROYED_ID = CreateID("turret_destroyed");

    // The player's ship exists and has hit points left.
    bool IsLivePlayerHost(CClientGameobj* host)
    {
        if (static_cast<IObjRW*>(host) != GetPlayerObjRW())
            return false;
        if (host->IsDead())
            return false;
        CSimple* simple = nullptr;
        if (host != nullptr && host->GetObject() != nullptr &&
            IsObjectClass(host->GetObject(), CObject::CLASS_EQ_OBJ))
        {
            simple = static_cast<CSimple*>(host->GetObject());
        }
        return simple->GetHitPts() > 0.0f;
    }

    Transform IdentityTransform()
    {
        Transform xform;
        TransformSetIdentity(xform);
        return xform;
    }

    // An effect or a sound is still running.
    bool LauncherCompanionAlive(EffectCompanion const* companion)
    {
        CEffectBase const* const effect = companion->Effect;
        if (effect != nullptr && (effect->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
            return true;
        ISoundSource* const sound = companion->Sound;
        if (sound != nullptr && sound->IsActive() != 0)
            return true;
        CGameLight const* const light = companion->Light;
        return light != nullptr && light->GetAnim().Keys == nullptr;
    }
} // namespace

// Retail: 0x0052caa0
CCliLauncherFX::~CCliLauncherFX()
{
    if (m_FireVoice != nullptr)
    {
        m_FireVoice->Stop();
        m_FireVoice->Release();
        m_FireVoice = nullptr;
    }
    // Leaves the ship and ends.
    if (m_MuzzleEffect != nullptr)
    {
        CEffectBase* const effect = m_MuzzleEffect;
        Transform const identity = IdentityTransform();
        effect->Attach(nullptr, INVALID_INSTANCE_INDEX, &identity);
        effect->Kill();
        effect->Release();
        m_MuzzleEffect = nullptr;
    }
    ReleaseBarrelFlashes(true);
    if (m_MunitionExplosion != nullptr)
        ExplosionArchRelease(m_MunitionExplosion);
    if (m_ConstEffectArch != nullptr)
        m_ConstEffectArch->Release();
    if (m_OneShotSoundArch != nullptr)
        ReleaseClientSoundArch(m_OneShotSoundArch);
    if (m_DryFireSoundArch != nullptr)
        ReleaseClientSoundArch(m_DryFireSoundArch);
    // Also without an animation.
    AnimDB::Rem(m_AnimJointIndex.Value);
    if (m_AnimJointIndex.Value != LAUNCHER_ANIM_HANDLE_NONE)
    {
        DALib::g_Anim->StopPlayback((unsigned long)m_AnimJointIndex.Value);
        DALib::g_Anim->DestroyScript(m_AnimJointIndex.Value);
        m_AnimJointIndex.Value = LAUNCHER_ANIM_HANDLE_NONE;
    }
    if (m_DefaultEffectArch != nullptr)
        m_DefaultEffectArch->Release();
    // Released before the member is destroyed.
    m_Companion.Clear();
}

void CCliLauncherFX::DropOnDestroying()
{
    // Also without an animation.
    AnimDB::Rem(m_AnimJointIndex.Value);
    if (m_AnimJointIndex.Value != LAUNCHER_ANIM_HANDLE_NONE)
    {
        DALib::g_Anim->StopPlayback((unsigned long)m_AnimJointIndex.Value);
        DALib::g_Anim->DestroyScript(m_AnimJointIndex.Value);
        m_AnimJointIndex.Value = LAUNCHER_ANIM_HANDLE_NONE;
    }
    m_Host->RemoveEffect(&m_Companion);
    ReleaseBarrelFlashes(false);
    if (m_MuzzleEffect == nullptr)
        return;

    CEffectBase* const effect = m_MuzzleEffect;
    effect->Kill();
    effect->Release();
    m_MuzzleEffect = nullptr;
}

void CCliLauncherFX::PlayBarrelFlashes(Archetype::CCliLauncherArchetype* companion)
{
    CELauncher* const launch = LaunchEquip();
    unsigned const barrels = launch->GetProjectilesPerFire();
    if (barrels > 1 && m_BarrelFlashes.size() < barrels - 1)
        m_BarrelFlashes.resize(barrels - 1, nullptr);

    for (unsigned index = 1; index < barrels; ++index)
    {
        CParticleEffect*& flash = m_BarrelFlashes[index - 1];
        if (flash != nullptr)
        {
            flash->CleanupAlchemy();
            flash->Kill();
            flash->Release();
            flash = nullptr;
        }

        CELauncher::Barrel const* const barrel = launch->GetBarrelInfo(index);
        if (barrel == nullptr || barrel->EngineIndex == INVALID_INSTANCE_INDEX)
            continue;

        EffectArch* const effectArch = FindEffectArch(&companion->FlashParticle.ID);
        CParticleEffect* const effect = new CParticleEffect(0);
        Transform barrelXform;
        barrelXform.rotation = barrel->Orient;
        barrelXform.translation = barrel->Position;
        effect->Attach(m_Host, barrel->EngineIndex, &barrelXform);
        if (!effect->Start(effectArch))
        {
            effect->Release();
            continue;
        }
        flash = effect;
    }
}

void CCliLauncherFX::ReleaseBarrelFlashes(bool detach)
{
    for (CParticleEffect*& flash : m_BarrelFlashes)
    {
        if (flash == nullptr)
            continue;
        if (detach)
        {
            Transform const identity = IdentityTransform();
            flash->Attach(nullptr, INVALID_INSTANCE_INDEX, &identity);
        }
        flash->Kill();
        flash->Release();
        flash = nullptr;
    }
}

// Retail: 0x0052ccb0
void CCliLauncherFX::Notify(Event code, void* param)
{
    if (code == EQUIP_DESTROYING)
        DropOnDestroying();
    CClientEquip::Notify(code, param);
}

// In multiplayer a disabled launcher gives off sparks, one effect after the other.
// Retail: 0x0052cd40
bool CCliLauncherFX::Update(float dt)
{
    if (!SinglePlayer() && m_Equip != nullptr)
    {
        CELauncher* const launch = LaunchEquip();
        if (launch->IsConnected() && launch->IsDisabled())
        {
            if (!LauncherCompanionAlive(&m_Companion))
            {
                IDString sparksID;
                sparksID.ID = CreateID("multi_sparks02");
                Transform const local = IdentityTransform();
                long const part = static_cast<CAttachedEquip*>(launch)->GetRootIndex();
                if (!sparksID.IsEmpty())
                {
                    CliCreateEffectOneShot(FindEffectArch(&sparksID.ID), m_Host,
                                           (int)part, &local, &m_Companion);
                }
            }
        }
        else
        {
            // The launcher works again.
            if (LauncherCompanionAlive(&m_Companion))
                m_Host->RemoveEffect(&m_Companion);
        }
    }
    return CClientEquip::Update(dt);
}

// Retail: 0x0052d5c0
void CCliMineDropperFX::Notify(Event code, void* param)
{
    // The player's launcher reports its loss.
    if (code == EQUIP_DESTROYING)
    {
        if (IsLivePlayerHost(m_Host))
            NNVoiceEnqueue(MINE_DROPPER_DESTROYED_ID, false);
        DropOnDestroying();
    }
    CClientEquip::Notify(code, param);
}

// A missile flies toward the ship: the countermeasure dropper of the local player fires by itself.
// Retail: 0x0052d700
void CCliCmDropperFX::Notify(Event code, void* param)
{
    if (code == EQUIP_DESTROYING)
    {
        if (IsLivePlayerHost(m_Host))
            NNVoiceEnqueue(CM_DROPPER_DESTROYED_ID, false);
        DropOnDestroying();
    }
    else if (code == INCOMING_MISSILE_DETECTED)
    {
        // Only for a ship of this client.
        unsigned owner = 0;
        CObject* const object = m_Host->GetObject();
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
            owner = static_cast<CSimple*>(object)->GetOwnerPlayer();
        else
            owner = GetPlayerConnectionID();
        if (owner == GetPlayerConnectionID())
        {
            unsigned short const equipID = m_Equip->GetID();
            static_cast<IObjAffect*>(m_Host)->FireWeapons(&equipID, 1, nullptr,
                                                    (int)GetPlayerConnectionID());
        }
    }
    CClientEquip::Notify(code, param);
}

CCliGunFX::~CCliGunFX()
{
    // Otherwise the sound stays in its pool.
    if (TurretVoice != nullptr)
    {
        TurretVoice->Stop();
        TurretVoice->Release();
        TurretVoice = nullptr;
    }
}

// Retail: 0x0052da00
void CCliGunFX::Notify(Event code, void* param)
{
    if (code == EQUIP_DESTROYING)
    {
        // The message names a turret, a missile launcher or a gun.
        if (IsLivePlayerHost(m_Host))
        {
            CEGun const* const gun = static_cast<CEGun const*>(m_Equip);
            unsigned msgID = 0;
            if (gun->GunArch()->AutoTurret)
                msgID = TURRET_DESTROYED_ID;
            else if (gun->MunitionArch()->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
                msgID = LAUNCHER_DESTROYED_ID;
            else
                msgID = GUN_DESTROYED_ID;
            NNVoiceEnqueue(msgID, false);
        }

        // The sound leaves the ship before its archetype is released.
        ISoundSource* const voice = TurretVoice;
        if (voice != nullptr)
        {
            voice->Stop();
            Transform const identity = IdentityTransform();
            voice->SetPose(INVALID_INSTANCE_INDEX, &identity);
            IDString const* const motionSound =
                &static_cast<Archetype::CCliGunArchetype const*>(m_Equip->EquipArch()->Companion)->GetTurretSound();
            if (!motionSound->IsEmpty())
                UnloadClientSoundArch(motionSound);
        }
        DropOnDestroying();
    }
    CClientEquip::Notify(code, param);
}

// The turret sound plays while a joint moves.
// Retail: 0x0052dbf0
bool CCliGunFX::Update(float dt)
{
    if (m_Equip != nullptr && TurretVoice != nullptr)
    {
        CEGun const* const gun = static_cast<CEGun const*>(m_Equip);
        ISoundSource* const voice = TurretVoice;
        if (gun->IsJointInMotion())
        {
            // The voice starts the companion's turret sound at the gun.
            if (!voice->IsActive())
            {
                IDString const* const motionSound =
                    &static_cast<Archetype::CCliGunArchetype const*>(m_Equip->EquipArch()->Companion)->GetTurretSound();
                Transform const identity = IdentityTransform();
                voice->SetPose((int)gun->GetRootIndex(), &identity);
                voice->Start(LookupClientSoundArch(motionSound), 0);
            }
        }
        else
        {
            // Leaves the ship.
            voice->Stop();
            Transform const identity = IdentityTransform();
            voice->SetPose(INVALID_INSTANCE_INDEX, &identity);
        }
    }
    return CCliLauncherFX::Update(dt);
}

namespace
{
    unsigned const MULTI_SPARKS02_ID = CreateID("multi_sparks02");

} // namespace

// Retail: 0x0052c830
CCliLauncherFX::CCliLauncherFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
    , m_AnimJointIndex{LAUNCHER_ANIM_HANDLE_NONE}
    , m_DryFireSoundArch(nullptr)
    , m_OneShotSoundArch(nullptr)
    , m_FireVoice(nullptr)
    , m_ConstEffectArch(nullptr)
    , m_MunitionExplosion(nullptr)
    , m_MuzzleEffect(nullptr)
    , m_DefaultEffectArch(nullptr)
    , m_Companion{}
{
    // use_animation
    CELauncher* const launch = LaunchEquip();
    Archetype::CLauncherArchetype const* const launchArch =
        static_cast<Archetype::CLauncherArchetype const*>(launch->EquipArch());
    char const* const useAnimation = launchArch->UseAnimation.Value;
    if (useAnimation[0] != '\0')
    {
        int const scriptIndex = launchArch->AnimIndex;
        long const rootIndex = launch->GetRootIndex();
        m_AnimJointIndex.Value = (int)DALib::g_Anim->PlayScript(
            AsOpaqueDword(scriptIndex), rootIndex,
            useAnimation, nullptr, nullptr);
    }

    // dry_fire_sound
    Archetype::CCliLauncherArchetype const* const launcherComp =
        static_cast<Archetype::CCliLauncherArchetype const*>(launch->EquipArch()->Companion);
    IDString const* const dryFireSound = &launcherComp->DryFireSound;
    if (!dryFireSound->IsEmpty())
    {
        m_DryFireSoundArch = LookupClientSoundArch(dryFireSound);
        if (m_DryFireSoundArch != nullptr)
            AcquireClientSoundArch(m_DryFireSoundArch);
    }

    // one_shot_sound of the projectile
    Archetype::CEquipmentArchetype* const munition = launch->GetProjectile();
    Archetype::CCliProjArchetype const* const munitionComp =
        static_cast<Archetype::CCliProjArchetype const*>(munition->Companion);
    IDString const* const oneShotSound = &munitionComp->GetOneShotSound();
    if (!oneShotSound->IsEmpty())
    {
        m_OneShotSoundArch = LookupClientSoundArch(oneShotSound);
        if (m_OneShotSoundArch != nullptr)
            AcquireClientSoundArch(m_OneShotSoundArch);
    }

    // const_effect of the projectile
    IDString const* const constEffect = &munitionComp->GetConstEffect();
    if (!constEffect->IsEmpty())
    {
        m_ConstEffectArch = FindEffectArch(&constEffect->ID);
        if (m_ConstEffectArch != nullptr)
        {
            m_ConstEffectArch->AddRef();
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Effect] const_effect_name %s is missing from "
                  "effects.ini.",
                  __FILE__, __LINE__,
                  munition->Nickname.GetLogString(), constEffect->GetLogString());
        }
    }

    // explosion_arch of the projectile
    if (!munition->ExplosionArch.IsEmpty())
    {
        m_MunitionExplosion = Archetype::GetExplosion(munition->ExplosionArch);
        if (m_MunitionExplosion != nullptr)
            ExplosionArchAddRef(m_MunitionExplosion);
    }

    // The sparks of a disabled launcher.
    m_DefaultEffectArch = FindEffectArch(&MULTI_SPARKS02_ID);
    if (m_DefaultEffectArch != nullptr)
        m_DefaultEffectArch->AddRef();
}

// Retail: 0x0052d570
CCliMineDropperFX::CCliMineDropperFX(CEquip* equip, CClientGameobj* host)
    : CCliLauncherFX(equip, host)
{
}

// Retail: 0x0052d6e0
CCliCmDropperFX::CCliCmDropperFX(CEquip* equip, CClientGameobj* host)
    : CCliLauncherFX(equip, host)
{
}

// Retail: 0x0052d880
CCliGunFX::CCliGunFX(CEquip* equip, CClientGameobj* host)
    : CCliLauncherFX(equip, host)
    , TurretVoice(nullptr)
{
    // A gun without a turret sound.
    IDString const* const turretSound =
        &static_cast<Archetype::CCliGunArchetype const*>(m_Equip->EquipArch()->Companion)->GetTurretSound();
    if (turretSound->IsEmpty() || DALib::g_Sound == nullptr)
        return;

    PreloadClientSoundArch(turretSound);
    TurretVoice = CreateClientSoundSource3D();
    // At the turret.
    TurretVoice->SetLooping(true);
    long const rootIndex = LaunchEquip()->GetRootIndex();
    Transform const identity = IdentityTransform();
    TurretVoice->SetPose((int)rootIndex, &identity);
}
