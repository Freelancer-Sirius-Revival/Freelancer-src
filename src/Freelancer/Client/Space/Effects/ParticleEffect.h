// The particle effects of space (CParticleEffect and its variants), the white flash
// CCameraParticles, and the factories that create an effect with its sound and light.

#pragma once

#include "BeamEffect.h"
#include "EffectBase.h"
#include "Common/Graphics/VisEffectArch.h"
#include "X86Math/X86Math.h"

#include "Alchemy/Alchemy.h"
#include "Common/FLIDMaker.h"

#include <cstddef>

struct CGameLight;
class CClientGameobj;

// CParticleEffect::m_ParticleFlags.
enum ParticleEffectFlag
{
    PARTICLE_FLAG_VISIBLE = 0x1,   // in this frame
    // CreateAlchemyNodes has worked.
    PARTICLE_FLAG_FX_CREATED = 0x4,
    PARTICLE_FLAG_ARCH_REF = 0x8,   // holds a reference to Vis
    PARTICLE_FLAG_STARTED = 0x10   // Start has worked
};

// A particle effect of Alchemy. It ends after the run time of its effect type.
struct CParticleEffect : CEffectBase
{
    // 0: Start takes the effect type of the archetype.
    explicit CParticleEffect(unsigned typeID);
    bool Start(EffectArch* effectArch) override;
    void Kill() override;
    float GetWorldPos(Vector* out) override;
    void SetIntensity(float intensity) override;
    bool IsAlive() override { return true; }
    bool UpdateVisibility(float dt, CSpaceCamera* cam) override;
    bool TickDraw(float dt, CSpaceCamera* cam) override;
    bool BuildGeometry(CSpaceCamera* cam) override;
    ~CParticleEffect() override;
    virtual void SetLOD(float lod);

    float GetRunTime() const { return m_RunTime; }

protected:
    IFxEffect* m_FXEffect;

private:
    IDAComponent* m_FXNode;

    // A step of UpdateVisibility.
    bool HiddenWithWatchedObject(ICamera* camera) const;

protected:
    float m_Radius;              // metres

private:
    float m_RunTime;               // seconds that are left; negative: until Kill

protected:
    unsigned char m_ParticleFlags;   // ParticleEffectFlag
    // The level of detail, 0 to 1.
    float m_LOD;

public:
    // Releases the effect and its node.
    void CleanupAlchemy();

    // Creates the effect when it does not exist yet. False when it cannot be created.
    bool CreateAlchemyNodes();
};

// The exhaust of the ships of others. It fades out when it is hidden.
struct CParticleEffectCruise : CParticleEffect
{
    CParticleEffectCruise();
    float GetWorldPos(Vector* out) override;
    void SetIntensity(float scale) override;
    bool UpdateVisibility(float dt, CSpaceCamera* cam) override;

private:
    float m_CruiseScale;         // the last intensity
};

// The effect of a jump. It is always visible.
struct CJumpParticleEffect : CParticleEffect
{
    CJumpParticleEffect() : CParticleEffect(EFT_JUMP_EFFECTS) {}
    bool UpdateVisibility(float dt, CSpaceCamera* cam) override;
};

// The tunnel around the player's ship in a trade lane. It stays at the camera and is only visible
// in the cockpit, chase and turret views.
struct CParticleTunnel : CParticleEffect
{
    CParticleTunnel() : CParticleEffect(0) {}
    bool UpdateVisibility(float dt, CSpaceCamera* cam) override;
    bool TickDraw(float dt, CSpaceCamera* cam) override;
};

struct CSpaceCamera;

// A white flash over the whole screen, without particles. Farther than 3000 metres from the camera
// there is none.
struct CCameraParticles : CEffectBase
{
    CCameraParticles();
    bool Start(EffectArch* arch) override;
    float GetWorldPos(Vector* out) override;
    bool IsAlive() override { return true; }
    bool UpdateVisibility(float dt, CSpaceCamera* cam) override { return true; }
    bool TickDraw(float dt, CSpaceCamera* cam) override;
    bool BuildGeometry(CSpaceCamera* cam) override { return true; }

private:
    float m_Timer;                   // seconds until the screen fades back
    bool m_StartOpaque;              // the camera is within 2000 metres
    CSpaceCamera* m_Camera;          // null: no camera in space at Start
};

// The effect, the sound or the light still runs. A light without an animation runs until it is
// released.
bool CreateEffectCompanionAlive(EffectCompanion const* companion);

// Starts effect, sound and light at a part of listOwner, which keeps them in its effect list.
// listOwner can be null. companionOut can be null.
bool CliCreateEffectOneShot(EffectArch* effectArch, CClientGameobj* listOwner,
                            int engineIndex, Transform const* localXform,
                            EffectCompanion* companionOut);

struct CCliEffectFactory;

// The factories differ in the class of the particle effect.
struct ISoundSource;
struct IDString;
struct CCliEffectFactory
{
    virtual CEffectBase* CreateParticle() const = 0;
    virtual ISoundSource* CreateSound() const = 0;
    virtual CGameLight* CreateLight() const = 0;

    // Like CliCreateEffectOneShot.
    bool CreateEffectOneShotOn(EffectArch* effectArch, CClientGameobj* listOwner, int engineIndex,
                               Transform const* localXform, EffectCompanion* companionOut) const;

    // Starts effect, sound and light at a place in the world, moving with velocity. companionOut
    // can be null.
    bool CreateEffectWorldOneShotOn(EffectArch* effectArch, Transform const* localXform,
                                    Vector const* velocity, EffectCompanion* companionOut) const;

    // False for an empty id.
    bool CreateEffectFromID(IDString const* id, CClientGameobj* listOwner, int engineIndex,
                            Transform const* xform, EffectCompanion* companionOut) const;
    // False for an empty id.
    bool CreateWorldEffectFromID(IDString const* id, Transform const* xform,
                                 Vector const* velocity, EffectCompanion* companionOut) const;

private:
    void CreateParts(EffectArch const* effectArch, CEffectBase*& outParticle,
                     ISoundSource*& outSound, CGameLight*& outLight) const;
};

struct CStandardCliEffectFactory : CCliEffectFactory
{
    CEffectBase* CreateParticle() const override;
    ISoundSource* CreateSound() const override;
    CGameLight* CreateLight() const override;
};

struct CJumpCliEffectFactory : CCliEffectFactory
{
    CEffectBase* CreateParticle() const override;
    ISoundSource* CreateSound() const override;
    CGameLight* CreateLight() const override;
};

struct CCameraCliEffectFactory : CCliEffectFactory
{
    CEffectBase* CreateParticle() const override;
    ISoundSource* CreateSound() const override;
    CGameLight* CreateLight() const override;
};

struct CTunnelCliEffectFactory : CCliEffectFactory
{
    CEffectBase* CreateParticle() const override;
    ISoundSource* CreateSound() const override;
    CGameLight* CreateLight() const override;
};

extern CStandardCliEffectFactory const CLI_EFFECT_FACTORY_STANDARD;
extern CJumpCliEffectFactory const CLI_EFFECT_FACTORY_JUMP;
extern CCameraCliEffectFactory const CLI_EFFECT_FACTORY_CAMERA_PARTICLES;
extern CTunnelCliEffectFactory const CLI_EFFECT_FACTORY_TUNNEL;

// CreateEffectWorldOneShotOn with CLI_EFFECT_FACTORY_STANDARD.
bool CliCreateEffectWorldOneShot(EffectArch* effectArch, Transform const* localXform,
                                 Vector const* velocity, EffectCompanion* companionOut);
