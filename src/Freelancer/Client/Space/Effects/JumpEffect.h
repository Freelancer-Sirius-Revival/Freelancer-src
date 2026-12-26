// The effects of a jump: JumpShipEffect of the ship and JumpGateEffect of the jump gate, with the
// records of the sections [JumpShipEffect] and [JumpGateEffect].

#pragma once

#include "EffectCompanion.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/Archetype.h"
#include "EffectBase.h"

#include <cstddef>

struct ISoundSource;
struct CParticleEffect;
struct CGameLight;
struct CGateTunnel;
class CClientShipGameobj;

// The most rings of a jump gate.
constexpr int JUMP_GATE_RING_COUNT = 5;

// One ring of a [JumpGateEffect] section: glow_ring_effect, glow_ring_hp and glow_create_time.
struct JumpGateGlowRing
{
    IDString Effect;
    CacheString HP;
    float CreateTime = 0.0f;

    JumpGateGlowRing()
    {
        Effect.Clear();
        HP.Clear();
    }
};

// [JumpGateEffect]. Times are in seconds.
struct JumpEffectDesc
{
    IDString Nickname;               // nickname
    JumpGateGlowRing Rings[JUMP_GATE_RING_COUNT];
    int RingCount = 0;                // rings with all three keys
    float JumpOutTime = 0.0f;         // jump_out_time
    float JumpOutTunnelTime = 0.0f;   // jump_out_tunnel_time
    float JumpInTunnelTime = 0.0f;    // jump_in_tunnel_time
    float JumpInTime = 0.0f;          // jump_in_time
    float KillTimeBeforeDone = 0.0f;  // kill_time_before_done
    IDString JumpTunnelEffect;       // jump_tunnel_effect
    IDString JumpTunnel;             // id of a CGateTunnel
    unsigned char JumpAmbient[3] = {}; // jump_ambient, red, green, blue
    unsigned char JumpBackgroundColor[3] = {}; // jump_background_color
};

// The index 0 is not used.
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

    JumpShipEffectDesc()
    {
        for (int index = 0; index < JUMP_EFFECT_SLOT_COUNT; ++index)
            IDs[index].Clear();
    }
};

// One ring of a jump gate.
struct JumpGateRingFX
{
    bool Created = false;    // the effect was tried
    float CreateTime = 0.0f; // seconds of JumpGateEffect::Clock
    Vector Position = {0.0f, 0.0f, 0.0f}; // in the frame of the gate
    OwnedEffectCompanion FX;
};

class CClientSolarGameobj;

// The effect of a jump gate or jump hole: its rings start one after the other.
struct JumpGateEffect
{
    // The effect that the solar names, or jump_effect_default.
    explicit JumpGateEffect(CClientSolarGameobj* solar);
    ~JumpGateEffect();

    JumpGateEffect(const JumpGateEffect&) = delete;
    JumpGateEffect& operator=(const JumpGateEffect&) = delete;

    // Starts the rings whose time has come.
    void Update(float dt);

    JumpEffectDesc* Desc;             // null for an unknown effect
    CClientSolarGameobj* Solar;
    float Clock = 0.0f;                // seconds
    bool Firing = false;               // the clock has stopped
    OwnedEffectCompanion FX;
    JumpGateRingFX Rings[JUMP_GATE_RING_COUNT];

    // Stops the clock, so no more rings start.
    void Fire();
};

struct JumpShipEffect
{
    // A jump without a gate.
    explicit JumpShipEffect(CClientShipGameobj* ship);
    // A jump through a gate or jump hole. Neither can be null.
    JumpShipEffect(CClientShipGameobj* ship, const CClientSolarGameobj* gateSolar);
    ~JumpShipEffect();

    JumpShipEffect(const JumpShipEffect&) = delete;
    JumpShipEffect& operator=(const JumpShipEffect&) = delete;

    // How far the camera shakes in the state of the jump that the ship is in.
    float ShakeAmplitude() const;

    // Called when the ship changes its jump state. Starts the tunnel and its effect at the gate;
    // nothing without a tunnel.
    void StartJumpOut();
    // The tunnel effect moves to the ship, and jump_out_effect starts.
    void EnterTunnel();
    // Starts jump_in_effect.
    void StartJumpIn();
    // Ends the tunnel and starts jump_done_effect_player or jump_done_effect_nonplayer.
    void FinishJump();

    // dt is in seconds. Moves the ship through the tunnel, and ends the tunnel effect shortly
    // before the end of the jump.
    void Update(float dt);

    JumpShipEffectDesc* Desc;
    // In seconds. The gate sets these times; the jump-out time of a jump hole is 0.
    float JumpOutTime = 0.0f;
    float JumpOutTunnelTime = 5.0f;
    float JumpInTunnelTime = 5.0f;
    float JumpInTime = 0.5f;
    float KillTimeBeforeDone = 0.5f;
    IDString TunnelEffect;            // jump_tunnel_effect
    const unsigned char* Ambient = nullptr; // jump_ambient; null without a gate
    const unsigned char* Color = nullptr;   // jump_background_color; null without a gate
    CGateTunnel* Tunnel = nullptr;     // null for other ships than the player's
    OwnedEffectCompanion JumpOutFX;
    OwnedEffectCompanion TunnelFX;
    OwnedEffectCompanion JumpInFX;
    OwnedEffectCompanion JumpDoneFX;              // also in the effect list of the ship
    CClientShipGameobj* Ship;
    bool TunnelEffectKilled = false;
    float Clock = 0.0f;           // seconds in the current jump state
    // Where the ship comes out of the jump. The server sends it.
    Vector JumpInPosition = {0.0f, 0.0f, 0.0f};
    Matrix JumpInOrientation;
    StarSystemID DestSystem = NO_SYSTEM_ID;    // of the player's ship
    Transform GateHardpointFrame;              // the hardpoint of the gate, in the world
    bool SkipFirstJumpInTick = false;

private:
    void AttachToShip(EffectCompanion& fx) const;
    // Starts at the place of the ship and moves with it. False when the effect does not start.
    bool StartAtShip(const IDString& effectID, EffectCompanion& outFX) const;
};

// The section [JumpShipEffect]. Without one: a default without effects, with a warning.
// Never null.
JumpShipEffectDesc* JumpShipEffectDescGet();

// Reads the file jump_effect of [Data] in freelancer.ini.
void JumpEffectINILoad();

// Frees what JumpEffectINILoad has read.
void JumpEffectDescsClear();
