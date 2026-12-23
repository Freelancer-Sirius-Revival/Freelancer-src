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
#include "Common/Graphics/EffectArch.h"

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

#include <algorithm>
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
                           "true: muzzle light of guns (light_anim) on the player ship is "
                           "visible in every camera, together with the flash particle. false: "
                           "only in the cockpit camera, where it replaces the particle."),
    };

    DecompExtended::Registration s_LauncherFxKeysRegistration(LAUNCHER_FX_KEYS);
} // namespace

// Retail: 0x0052dde0
void CCliLauncherFX::FireProjectiles(const Vector* target)
{
    const CELauncher* const launch = LaunchEquip();
    std::vector<ProjLaunchInfo> infos;
    launch->ComputeLaunchInfo(infos, *target);
    const unsigned barrelCount = (unsigned)infos.size();

    for (unsigned barrel = 0; barrel < barrelCount; ++barrel)
    {
        const ProjLaunchInfo& info = infos[barrel];
        CClientBeamGameobj* const beam = new CClientBeamGameobj();

        Archetype::CEquipmentArchetype* const projArch = launch->GetProjectile();
        projArch->Load();
        beam->Create(projArch);
        projArch->Release();

        // The place, direction and speed of the barrel.
        CProjectile* const beamObj = ObjectCast<CProjectile>(beam->GetObject(), CObject::CLASS_BEAM);
        CProjectile::CreateParms parms;
        parms.ID = NO_OBJECT_ID;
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
bool CCliLauncherFX::TryFire(const Vector* target)
{
    CELauncher* const launch = LaunchEquip();
    const FireResult result = launch->Fire(*target);
    if (result == FIRE_OK)
    {
        PlayMuzzleFX();
        launch->ConsumeFireResources();
        // The server does the same for its own copy of the inventory.
        if (IsPlayerShipID(m_Host->GetID()))
        {
            const Archetype::CProjectileArchetype* const munition =
                launch->ProjectileArch();
            if (munition->RequiresAmmo)
            {
                const EquipDesc* const item = FindPlayerNonMissionEquip(munition->GetID());
                if (item != nullptr)
                {
                    const int perFire = (int)launch->GetProjectilesPerFire();
                    RemovePlayerEquip(item->GetID(), perFire);
                }
            }
        }
        StarSysNoteTargetChange(m_Host->GetID());
        return true;
    }
    if (result == FIRE_NO_AMMO)
    {
        // A refused shot does not restart the refire timer, so a held fire key gets here in every
        // frame. The sound plays once per refire delay.
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW() &&
            IsFirstPersonCameraCurrent() && m_DryFireCooldown <= 0.0f)
        {
            m_DryFireCooldown = launch->LauncherArch()->RefireDelay;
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
bool CCliGunFX::TryFire(const Vector* target)
{
    const bool fired = CCliLauncherFX::TryFire(target);
    if (fired)
    {
        // The server starts guided missiles.
        const CEGun* const gun = static_cast<const CEGun*>(m_Equip);
        if (gun->MunitionArch()->Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
            FireProjectiles(target);
    }
    return fired;
}

// Retail: 0x0052d510
void CCliLauncherFX::FireDirect(const Vector*)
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
void CCliGunFX::FireDirect(const Vector* target)
{
    if (m_Equip == nullptr)
        return;
    CCliLauncherFX::FireDirect(target);

    // Only for a ship that belongs to a player.
    CEGun* const gun = static_cast<CEGun*>(m_Equip);
    if (m_Host->GetOwnerPlayer() != NO_CLIENT_ID)
        gun->SetTargetPoint(*target);
    if (gun->MunitionArch()->Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
        FireProjectiles(target);
}

// Retail: 0x0052d280
bool CCliLauncherFX::FireBarrelAim()
{
    const CELauncher* const launch = LaunchEquip();
    const Vector pos = launch->GetAvgBarrelPosWS();
    Vector dir = launch->GetAvgBarrelDirWS();
    const double length = std::sqrt(((double)dir.y * dir.y +
                                     (double)dir.z * dir.z) +
                                    (double)dir.x * dir.x);
    const double scale = BARREL_AIM_DISTANCE / length;
    dir.x = (float)(dir.x * scale);
    dir.y = (float)(dir.y * scale);
    dir.z = (float)(dir.z * scale);
    Vector aim = pos + dir;
    const bool fired = TryFire(&aim);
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
void CCliLauncherFX::PlayFireSound(const Vector* pos, int shotCount)
{
    if (m_OneShotSoundArch == nullptr)
        return;
    // On the first shot.
    if (m_FireVoice == nullptr)
        m_FireVoice = CreateClientSoundSource3D();
    m_FireVoice->SetPosition(const_cast<Vector*>(pos));
    // Several guns together are less loud than their sum.
    Archetype::ISound* const arch = m_OneShotSoundArch;
    const int attenuation = -(arch->GetAttenuation() * (shotCount - 1));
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
        const CBase* const base = static_cast<IObjInspectImpl*>(playerRw);
        if (base == nullptr)
            return nullptr;
        CObject* nested = base->Cobject();
        if (nested == nullptr ||
            (!IsObjectClass(nested, CObject::CLASS_SHIP)))
            return nullptr;
        return nested;
    }

    // A white light that moves with the ship. Nothing without light_anim.
    void PlayMuzzleLight(const Archetype::CCliLauncherArchetype* companion, const CELauncher* launch,
                         const Vector& barrelWs, const CClientGameobj* host)
    {
        if (companion->LightAnim.Length == 0)
            return;

        const Light::CAnimationArch* const anim = GameLightFindAnimByName(companion->LightAnim.Data);
        if (anim == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: light animation (%s) is not defined\n",
                  __FILE__, __LINE__, companion->LightAnim.Data);
            return;
        }

        Vector pos3 = barrelWs;
        const unsigned char rgba[4] = {0xff, 0xff, 0xff, 0xff};
        CGameLight* const light = CGameLight::CreatePoint(&pos3, rgba, companion->FlashRadius);
        if (light == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Light creation for gun failed: %s\n",
                  __FILE__, __LINE__, launch->EquipArch()->Nickname.GetLogString());
            return;
        }

        light->SetVelocity(host->GetVelocity());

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
    const CELauncher* const launch = LaunchEquip();
    if (launch->IsDestroyed())
        return;

    const Archetype::CCliLauncherArchetype* const companion =
        ClientArch<Archetype::CCliLauncherArchetype>();
    const Vector barrelWs = launch->GetBarrelPosWS(0);

    // use_animation
    if (m_AnimJointIndex.Value != LAUNCHER_ANIM_HANDLE_NONE)
    {
        DALib::g_Anim->StartPlayback(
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

    if (!companion->FlashParticle.IsEmpty())
        PlayMuzzleFlashes(companion->FlashParticle);
}

// Retail: 0x0052ca50
void LauncherAnimHandle::Stop()
{
    if (Value == LAUNCHER_ANIM_HANDLE_NONE)
        return;

    AnimDB::Rem(Value);
    DALib::g_Anim->StopPlayback((unsigned long)Value);
    DALib::g_Anim->DestroyPlayback(Value);
    Value = LAUNCHER_ANIM_HANDLE_NONE;
}

namespace
{
    // Voice messages for the player's own equipment.
    const VoiceLineID MINE_DROPPER_DESTROYED_ID = (VoiceLineID)CreateID("mine_dropper_destroyed");
    const VoiceLineID CM_DROPPER_DESTROYED_ID =
        (VoiceLineID)CreateID("countermeasure_dropper_destroyed");
    const VoiceLineID GUN_DESTROYED_ID = (VoiceLineID)CreateID("gun_destroyed");
    const VoiceLineID LAUNCHER_DESTROYED_ID = (VoiceLineID)CreateID("launcher_destroyed");
    const VoiceLineID TURRET_DESTROYED_ID = (VoiceLineID)CreateID("turret_destroyed");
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
    ReleaseMuzzleFlashes(true);
    if (m_MunitionExplosion != nullptr)
        ExplosionArchRelease(m_MunitionExplosion);
    if (m_ConstEffectArch != nullptr)
        m_ConstEffectArch->Release();
    if (m_OneShotSoundArch != nullptr)
        ReleaseClientSoundArch(m_OneShotSoundArch);
    if (m_DryFireSoundArch != nullptr)
        ReleaseClientSoundArch(m_DryFireSoundArch);
    if (m_DefaultEffectArch != nullptr)
        m_DefaultEffectArch->Release();
}

void CCliLauncherFX::DropOnDestroying()
{
    m_AnimJointIndex.Stop();
    m_Host->RemoveEffect(&m_Companion);
    ReleaseMuzzleFlashes(false);
}

void CCliLauncherFX::PlayMuzzleFlashes(const IDString& flashParticle)
{
    const CELauncher* const launch = LaunchEquip();
    const unsigned barrels = std::max<unsigned>(launch->GetProjectilesPerFire(), 1);
    if (m_MuzzleFlashes.size() < barrels)
        m_MuzzleFlashes.resize(barrels, nullptr);

    for (unsigned index = 0; index < barrels; ++index)
    {
        CParticleEffect*& flash = m_MuzzleFlashes[index];
        if (flash != nullptr)
        {
            flash->CleanupAlchemy();
            flash->Kill();
            flash->Release();
            flash = nullptr;
        }

        // A launcher without the hardpoint of the barrel. CELauncher::Connect logs it.
        const CELauncher::Barrel* const barrel = launch->GetBarrelInfo(index);
        if (barrel == nullptr || barrel->EngineIndex == INVALID_INSTANCE_INDEX)
            continue;

        flash = new CParticleEffect(0);
        const Transform barrelXform = barrel->GetTransform();
        flash->Attach(m_Host, barrel->EngineIndex, &barrelXform);
        if (!flash->Start(FindEffectArch(&flashParticle.ID)))
        {
            flash->Release();
            flash = nullptr;
        }
    }
}

void CCliLauncherFX::ReleaseMuzzleFlashes(bool detach)
{
    for (CParticleEffect*& flash : m_MuzzleFlashes)
    {
        if (flash == nullptr)
            continue;
        if (detach)
        {
            const Transform identity = IdentityTransform();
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
    if (m_DryFireCooldown > 0.0f)
        m_DryFireCooldown -= dt;

    if (!SinglePlayer() && m_Equip != nullptr)
    {
        CELauncher* const launch = LaunchEquip();
        if (launch->IsConnected() && launch->IsDisabled())
        {
            if (!m_Companion.IsAlive())
            {
                IDString sparksID;
                sparksID.ID = CreateID("multi_sparks02");
                CLI_EFFECT_FACTORY_STANDARD.CreateEffectFromID(sparksID, m_Host, (int)launch->GetRootIndex(),
                                                               IdentityTransform(), &m_Companion);
            }
        }
        else
        {
            // The launcher works again.
            if (m_Companion.IsAlive())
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
        if (HostIsLivePlayer(CObject::CLASS_EQ_OBJ))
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
        if (HostIsLivePlayer(CObject::CLASS_EQ_OBJ))
            NNVoiceEnqueue(CM_DROPPER_DESTROYED_ID, false);
        DropOnDestroying();
    }
    else if (code == INCOMING_MISSILE_DETECTED)
    {
        if (m_Host->BelongsToThisClient())
        {
            const unsigned short equipID = m_Equip->GetID();
            static_cast<IObjAffect*>(m_Host)->FireWeapons(&equipID, 1, nullptr,
                                                    GetPlayerConnectionID());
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
        if (HostIsLivePlayer(CObject::CLASS_EQ_OBJ))
        {
            const CEGun* const gun = static_cast<const CEGun*>(m_Equip);
            VoiceLineID msgID = NO_LINE_ID;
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
            const Transform identity = IdentityTransform();
            voice->SetPose(INVALID_INSTANCE_INDEX, &identity);
            const IDString* const motionSound =
                &ClientArch<Archetype::CCliGunArchetype>()->GetTurretSound();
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
        const CEGun* const gun = static_cast<const CEGun*>(m_Equip);
        ISoundSource* const voice = TurretVoice;
        if (gun->IsJointInMotion())
        {
            // The voice starts the companion's turret sound at the gun.
            if (!voice->IsActive())
            {
                const IDString* const motionSound =
                    &ClientArch<Archetype::CCliGunArchetype>()->GetTurretSound();
                const Transform identity = IdentityTransform();
                voice->SetPose((int)gun->GetRootIndex(), &identity);
                voice->Start(LookupClientSoundArch(motionSound), 0);
            }
        }
        else
        {
            // Leaves the ship.
            voice->Stop();
            const Transform identity = IdentityTransform();
            voice->SetPose(INVALID_INSTANCE_INDEX, &identity);
        }
    }
    return CCliLauncherFX::Update(dt);
}

namespace
{
    const unsigned MULTI_SPARKS02_ID = CreateID("multi_sparks02");

} // namespace

// Retail: 0x0052c830
CCliLauncherFX::CCliLauncherFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
    , m_AnimJointIndex{LAUNCHER_ANIM_HANDLE_NONE}
    , m_DryFireSoundArch(nullptr)
    , m_DryFireCooldown(0.0f)
    , m_OneShotSoundArch(nullptr)
    , m_FireVoice(nullptr)
    , m_ConstEffectArch(nullptr)
    , m_MunitionExplosion(nullptr)
    , m_DefaultEffectArch(nullptr)
{
    // use_animation. A name with a leading underscore is an animation of the ship or station, for guns
    // that are a part of its model.
    const CELauncher* const launch = LaunchEquip();
    const Archetype::CLauncherArchetype* const launchArch =
        static_cast<const Archetype::CLauncherArchetype*>(launch->EquipArch());
    const char* const useAnimation = launchArch->UseAnimation.Value;
    if (useAnimation[0] != '\0')
    {
        if (useAnimation[0] == '_')
        {
            const CEqObj* const owner = launch->GetOwner();
            m_AnimJointIndex.Value = (int)DALib::g_Anim->CreatePlayback(
                AsOpaqueDword(owner->GetArchetype()->GetScriptIndex()), owner->GetIndex(),
                useAnimation + 1, nullptr, nullptr);
        }
        else
        {
            m_AnimJointIndex.Value = (int)DALib::g_Anim->CreatePlayback(
                AsOpaqueDword(launchArch->AnimIndex), launch->GetRootIndex(),
                useAnimation, nullptr, nullptr);
        }
    }

    // dry_fire_sound
    const Archetype::CCliLauncherArchetype* const launcherComp =
        ClientArch<Archetype::CCliLauncherArchetype>();
    const IDString* const dryFireSound = &launcherComp->DryFireSound;
    if (!dryFireSound->IsEmpty())
    {
        m_DryFireSoundArch = LookupClientSoundArch(dryFireSound);
        if (m_DryFireSoundArch != nullptr)
            AcquireClientSoundArch(m_DryFireSoundArch);
    }

    // one_shot_sound of the projectile
    const Archetype::CEquipmentArchetype* const munition = launch->GetProjectile();
    const Archetype::CCliProjArchetype* const munitionComp =
        static_cast<const Archetype::CCliProjArchetype*>(munition->Companion);
    const IDString* const oneShotSound = &munitionComp->GetOneShotSound();
    if (!oneShotSound->IsEmpty())
    {
        m_OneShotSoundArch = LookupClientSoundArch(oneShotSound);
        if (m_OneShotSoundArch != nullptr)
            AcquireClientSoundArch(m_OneShotSoundArch);
    }

    // const_effect of the projectile
    const IDString* const constEffect = &munitionComp->GetConstEffect();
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
    const IDString* const turretSound =
        &ClientArch<Archetype::CCliGunArchetype>()->GetTurretSound();
    if (turretSound->IsEmpty() || DALib::g_Sound == nullptr)
        return;

    PreloadClientSoundArch(turretSound);
    TurretVoice = CreateClientSoundSource3D();
    // At the turret.
    TurretVoice->SetLooping(true);
    const long rootIndex = LaunchEquip()->GetRootIndex();
    const Transform identity = IdentityTransform();
    TurretVoice->SetPose((int)rootIndex, &identity);
}
