// The JumpShipEffect, the object a client ship keeps while it jumps
// (CClientShipGameobj::m_JumpEffect), and the JumpGateEffect a gate solar keeps.
//
// The ship's jump code builds it (the gate constructor for a jump through a gate, the no-gate
// constructor otherwise) and deletes it (SetJumpState's idle case, the jump code and the ship's
// destructor). Also declares the [JumpGateEffect] / [JumpShipEffect] loader and the
// descriptor records it builds.
//
// Retail: freelancer.exe, Client\Space\JumpEffect.cpp.

#pragma once

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/Archetype.h"
#include "EffectBase.h"

#include <cstddef>

struct ISoundSource;          // SoundManager.h
struct CParticleEffect;       // ParticleEffect.h
struct CGameLight;            // GameLight.h
struct CGateTunnel;           // GateTunnel.h
class CClientShipGameobj;     // Objects/ClientShipGameobj.h

// One glow ring of a [JumpGateEffect] section (five of them). The constructor clears both
// strings. Keys: glow_ring_effect (Effect, CreateID), glow_ring_hp (HP, StringAlloc),
// glow_create_time (CreateTime).
struct JumpGateGlowRing
{
    IDString Effect;
    CacheString HP;
    float CreateTime;

    JumpGateGlowRing()
    {
        Effect.Clear();
        HP.Clear();
    }
};

// The payload of one s_JumpEffectDescs node, filled by JumpEffectINILoad from a
// [JumpGateEffect] section and copied in memberwise.
struct JumpEffectDesc
{
    IDString Nickname;               // nickname
    JumpGateGlowRing Rings[5];
    int RingCount;                    // min of the three per-ring key counts
    float JumpOutTime;                // jump_out_time
    float JumpOutTunnelTime;          // jump_out_tunnel_time
    float JumpInTunnelTime;           // jump_in_tunnel_time
    float JumpInTime;                 // jump_in_time
    float KillTimeBeforeDone;         // kill_time_before_done
    IDString JumpTunnelEffect;       // jump_tunnel_effect
    IDString JumpTunnel;             // jump_tunnel (a CGateTunnel id)
    unsigned char JumpAmbient[3];     // jump_ambient (three truncated floats)
    unsigned char JumpBackgroundColor[3]; // jump_background_color
};

// Slots in the [JumpShipEffect] descriptor. The constructor also clears the unused first ID.
enum JumpShipEffectSlot
{
    JUMP_EFFECT_OUT = 1,
    JUMP_EFFECT_IN,
    JUMP_EFFECT_DONE_PLAYER,
    JUMP_EFFECT_DONE_NONPLAYER,
    JUMP_EFFECT_SLOT_COUNT
};

struct JumpShipEffectDesc
{
    IDString IDs[JUMP_EFFECT_SLOT_COUNT];

    // The original's lazy default construction clears all 5 ids explicitly rather than
    // relying on IDString's (trivial) default state.
    JumpShipEffectDesc()
    {
        for (int index = 0; index < JUMP_EFFECT_SLOT_COUNT; ++index)
            IDs[index].Clear();
    }
};

// The effect companion {arch, sound source, particle, light}. Its destructor is
// EffectCompanion::Clear.
struct JumpFXCompanion : EffectCompanion
{
    JumpFXCompanion()
    {
        EffectArchetype = nullptr;
        Sound = nullptr;
        Effect = nullptr;
        Light = nullptr;
    }
    ~JumpFXCompanion();

    JumpFXCompanion(JumpFXCompanion const&) = delete;
    JumpFXCompanion& operator=(JumpFXCompanion const&) = delete;
};

// One glow ring of a JumpGateEffect (five per gate); its destructor is the companion's.
struct JumpGateRingFX
{
    unsigned char Created;  // set before the single attempt to start the ring's effect
    float CreateTime;        // the descriptor ring's CreateTime
    Vector Position;         // the ring hardpoint (FindHardpointPS, parent space)
    JumpFXCompanion FX;

    JumpGateRingFX();
};

class CClientSolarGameobj; // Objects/ClientSolarGameobj.h

// The GateEffect a jump gate / hole solar keeps: built by the solar notify or, as a
// temporary, by the JumpShipEffect gate constructor.
struct JumpGateEffect
{
    // Looks up its descriptor by the solar's jump effect id (default "jump_effect_default") in
    // the list JumpEffectINILoad builds, then resolves the hardpoints via FindHardpointPS.
    explicit JumpGateEffect(CClientSolarGameobj* solar);
    // Callers: the solar destructor and notify, and the JumpShipEffect gate constructor.
    ~JumpGateEffect();

    JumpGateEffect(JumpGateEffect const&) = delete;
    JumpGateEffect& operator=(JumpGateEffect const&) = delete;

    // The per-frame update. Caller: the solar update when the solar has one. The clock runs
    // until fire; each ring whose create time the clock has passed starts its effect once, at
    // its hardpoint.
    void Update(float dt);

    JumpEffectDesc* Desc;             // the s_JumpEffectDescs record, or null
    CClientSolarGameobj* Solar;
    float Clock;                       // Update advances it
    Vector JumpOutPosition;            // the archetype's jumpOutHP (parent space)
    unsigned char Firing;               // Fire sets it
    JumpFXCompanion FX;
    JumpGateRingFX Rings[5];

    // Freeze the ring creation clock when the solar fires.
    void Fire();
};

struct JumpShipEffect
{
    // The no-gate constructor.
    explicit JumpShipEffect(CClientShipGameobj* ship);
    // The constructor for a jump through gateSolar (a jump gate / hole solar gameobj).
    // Caller: the ship's jump code (GameObj.cpp).
    JumpShipEffect(CClientShipGameobj* ship, CClientSolarGameobj* gateSolar);
    ~JumpShipEffect();

    JumpShipEffect(JumpShipEffect const&) = delete;
    JumpShipEffect& operator=(JumpShipEffect const&) = delete;

    // The camera-shake amplitude for the ship's jump state, unrounded. Caller:
    // CHUDCamera::UpdateShake.
    double ShakeAmplitude() const;

    // The four state hooks CClientShipGameobj::SetJumpState calls. Its case 3 has nothing to
    // do here.
    // State 1: with a tunnel, tunnel state 1 and the tunnel effect (TunnelEffect) started at
    // GateHardpointFrame into TunnelFX.
    void StartJumpOut();
    // State 2: tunnel state 2; TunnelFX moved onto the ship, and the
    // descriptor's jump_out_effect started at the ship into JumpOutFX and moved onto the ship too.
    void EnterTunnel();
    // State 4: tunnel state 3; the descriptor's jump_in_effect
    // started at the ship into JumpInFX and moved onto it; SkipFirstJumpInTick = 1.
    void StartJumpIn();
    // State 5: tunnel state 0; the descriptor's jump done
    // effect (player or non-player) started on the ship into JumpDoneFX.
    void FinishJump();

    // The per-frame update. Caller: the ship update (CClientShipGameobj::Update), with its
    // clamped step. States 2/3 advance the tunnel; in state 4, once the clock passes
    // JumpInTime - KillTimeBeforeDone, the tunnel effect TunnelFX is stopped and released and
    // TunnelEffectKilled latches.
    void Update(float dt);

    // The original has one more member, noted below, that nothing reads.
    JumpShipEffectDesc* Desc;
    // The gate constructor copies these from the gate's JumpEffectDesc (JumpOutTime is 0 when
    // the gate's type includes OBJ_JUMP_HOLE). ShakeAmplitude divides by JumpOutTime in state 1 and by
    // JumpInTime in state 4, against Clock.
    float JumpOutTime;                 // constructor 0
    float JumpOutTunnelTime;           // constructor 5.0f
    float JumpInTunnelTime;            // constructor 5.0f
    float JumpInTime;
    float KillTimeBeforeDone;          // constructor 0.5f
    IDString TunnelEffect;            // cleared; the gate constructor: jump_tunnel_effect
    unsigned char const* Ambient;      // &desc jump_ambient (the gate constructor), else null
    unsigned char const* Color;        // &desc jump_background_color, else null
    CGateTunnel* Tunnel;               // the CGateTunnel (GateTunnelFind), player only
    JumpFXCompanion JumpOutFX;
    JumpFXCompanion TunnelFX;
    JumpFXCompanion JumpInFX;
    JumpFXCompanion JumpDoneFX;              // also linked into the ship's effect list
    CClientShipGameobj* Ship;
    // The original has a byte here that both constructors zero; nothing reads it.
    unsigned char TunnelEffectKilled;          // constructor 0; Update sets 1, StartJumpOut 0
    float Clock;                  // constructor 0; the effect's clock (ShakeAmplitude)
    // Where the ship comes out of the jump: the ship's no-gate jump code copies its Vector and
    // Matrix arguments here; SetJumpState's jump-in case hands both to CShip::JumpIn /
    // CObject::BeamObject.
    Vector JumpInPosition;
    Matrix JumpInOrientation;
    unsigned DestSystem;               // the gate constructor: the gate CSolar's destination (player)
    Transform GateHardpointFrame;              // identity; the gate constructor: the gate hardpoint
    unsigned char SkipFirstJumpInTick;          // constructor 0; Update clears it
};

// The JumpShipEffectDesc the [JumpShipEffect] section of the jump-effect INI
// (JumpEffectINILoad) loads; the first call without one warns and news a default (five
// cleared ids).
JumpShipEffectDesc* JumpShipEffectDescGet();

// Reads the [Data] m_JumpEffect INI (caller: the space init): every [JumpGateEffect] section
// is appended to the s_JumpEffectDescs record list, a [JumpShipEffect] section replaces the
// JumpShipEffectDesc.
void JumpEffectINILoad();

// Empties the s_JumpEffectDescs list and frees the JumpShipEffectDesc (caller: the space
// teardown).
void JumpEffectDescsClear();
