// Guns, mine droppers and countermeasure droppers on the client: muzzle effects, sounds, shots and
// what happens when they are destroyed.
//
// Retail: freelancer.exe, Client\Space\CliLauncher.cpp.

#pragma once

#include "BeamEffect.h"
#include "EffectBase.h"
#include "ClientEquipFX.h"
#include "Common/ELauncher.h"
#include "Common/Graphics/VisEffectArch.h"
#include "X86Math/X86Math.h"

#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/Graphics/EngineLight.h"

#include <cstddef>
#include <vector>

class CClientGameobj;
struct IObjAffect;
class CClientBeamGameobj;
struct CParticleEffect;
struct ISoundSource;
namespace Archetype
{
    class CCliLauncherArchetype;
}

// The base class of guns, mine droppers and countermeasure droppers. m_Equip is always a
// CELauncher.

// LauncherAnimHandle::Value without an animation.
constexpr int LAUNCHER_ANIM_HANDLE_NONE = -1;

// use_animation
struct LauncherAnimHandle
{
    int Value; // from IAnimation
    // Stops the animation. AnimDB::Rem must have run before.
    ~LauncherAnimHandle();
};

// The sparks of a disabled launcher.
struct LauncherEffectCompanion : EffectCompanion
{
    ~LauncherEffectCompanion();
};

struct CCliLauncherFX : CClientEquip
{
    CELauncher* LaunchEquip() const { return static_cast<CELauncher*>(m_Equip); }

private:
    LauncherAnimHandle m_AnimJointIndex;
    Archetype::ISound* m_DryFireSoundArch;       // dry_fire_sound, holds a reference
    Archetype::ISound* m_OneShotSoundArch;       // one_shot_sound of the projectile, holds a
                                                 // reference
    ISoundSource* m_FireVoice;                   // null until the first shot
    EffectArch* m_ConstEffectArch;              // const_effect of the projectile, holds a reference
    Archetype::Explosion* m_MunitionExplosion;   // explosion_arch of the projectile, holds a
                                                 // reference
    CParticleEffect* m_MuzzleEffect;             // at barrel 0; null without a flash
    // At the other barrels (CB-142); null without a flash.
    std::vector<CParticleEffect*> m_BarrelFlashes;
    EffectArch* m_DefaultEffectArch;            // the sparks of a disabled launcher
    LauncherEffectCompanion m_Companion;

public:
    CCliLauncherFX(CEquip* equip, CClientGameobj* host);
    ~CCliLauncherFX() override;

    // EQUIP_DESTROYING ends the animation and the effects.
    void Notify(Event code, void* param) override;
    bool Update(float dt) override;

    // Fires at target when energy, ammunition and refire time allow it. Consumes them, or tells the
    // player why the gun does not fire.
    virtual bool TryFire(Vector const* target);
    // Fires straight ahead and tells the server.
    virtual bool FireBarrelAim();
    // A shot that the server has decided. In multiplayer it consumes the ammunition.
    virtual void FireDirect(Vector const* target);

    // Guns with the same id share one sound (CClientEquippedObj).
    IDString OneShotSoundID() const;
    // shotCount: the number of guns that fire together. The sound is quieter the more there are.
    void PlayFireSound(Vector const* pos, int shotCount);

protected:
    // Ends the animation and the effects of a launcher that is destroyed.
    void DropOnDestroying();

public:
    // One for every barrel.
    void FireProjectiles(Vector const* target);

    // The use animation and the muzzle flash.
    void PlayMuzzleFX();

private:
    // At the barrels after the first (CB-142). Replaces a flash that is still running.
    void PlayBarrelFlashes(Archetype::CCliLauncherArchetype* companion);
    // detach: the flashes leave the ship first.
    void ReleaseBarrelFlashes(bool detach);
};

struct CCliMineDropperFX : CCliLauncherFX
{
    CCliMineDropperFX(CEquip* equip, CClientGameobj* host);
    void Notify(Event code, void* param) override;
};

struct CCliCmDropperFX : CCliLauncherFX
{
    CCliCmDropperFX(CEquip* equip, CClientGameobj* host);
    void Notify(Event code, void* param) override;
};

// A gun or a turret.
struct CCliGunFX : CCliLauncherFX
{
    CCliGunFX(CEquip* equip, CClientGameobj* host);
    ~CCliGunFX() override;
    void Notify(Event code, void* param) override;
    bool Update(float dt) override;
    // The server starts guided missiles.
    bool TryFire(Vector const* target) override;
    // The server starts guided missiles. A gun of a player also takes the target point.
    void FireDirect(Vector const* target) override;

    // The sound of a turret that turns; null without one.
    ISoundSource* TurretVoice;
};

class CClientEquippedObj;

// Ends the effect, the sound and the light. companion keeps its references.
void CliEffectCompanionArmStop(EffectCompanion* companion);
