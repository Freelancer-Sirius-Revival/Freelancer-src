// The effects of a jump, on the ship and on the jump gate, and the sections [JumpGateEffect] and
// [JumpShipEffect].

#include "JumpEffect.h"

#include "CliLauncher.h"
#include "Common/Solar.h"
#include "Common/Graphics/GameLight.h"
#include "Space/Objects/ClientSolarGameobj.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Object.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "GateTunnel.h"
#include "Core/Globals.h"
#include "ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Common/Graphics/VisEffectArch.h"

#include "DACOM/DACOM.h"
#include "SoundManager/SoundManager.h"

#include <list>
#include <new>

namespace
{
    // [JumpShipEffect], or a default without it. Null until it is needed.
    JumpShipEffectDesc* s_JumpShipEffectDesc = nullptr;

    // [JumpGateEffect]
    std::list<JumpEffectDesc> s_JumpEffectDescs;

    constexpr float DEFAULT_JUMP_SHAKE_AMPLITUDE = 0.015f;
    float s_JumpShakeAmplitude = DEFAULT_JUMP_SHAKE_AMPLITUDE;

    // For a jump without a gate.
    constexpr float DEFAULT_TUNNEL_TIME = 5.0f;
    constexpr float DEFAULT_KILL_TIME_BEFORE_DONE = 0.5f;

    const DecompExtended::Key JUMP_EFFECT_KEYS[] = {
        DecompExtended::Float("Camera", "jump_shake", &s_JumpShakeAmplitude, DEFAULT_JUMP_SHAKE_AMPLITUDE,
                            DecompExtended::SIDE_CLIENT, "radians",
                            "Camera shake amplitude in a jump: it grows to this while the ship "
                            "jumps out, holds it in the tunnel and falls to 0 while the ship "
                            "jumps in.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_JumpEffectKeysRegistration(JUMP_EFFECT_KEYS);

    CSolar const* AsSolar(CObject const* obj)
    {
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SOLAR))
            return nullptr;
        return static_cast<CSolar const*>(obj);
    }
} // namespace

JumpFXCompanion::~JumpFXCompanion()
{
    Clear();
}

// Retail: 0x00502de0
JumpGateRingFX::JumpGateRingFX()
{
    Created = false;
    CreateTime = 0.0f;
    Position = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x00502ba0
JumpGateEffect::JumpGateEffect(CClientSolarGameobj* solar)
{
    Solar = solar;
    if (solar == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "null solar passed to JumpGateEffect constructor");
    }

    // jump_effect_default for a solar without an effect of its own.
    Desc = nullptr;
    IDString wanted = Solar->JumpEffectID;
    if (wanted.IsEmpty())
        wanted.ID = CreateID("jump_effect_default");
    for (JumpEffectDesc& desc : s_JumpEffectDescs)
    {
        if (wanted.ID == desc.Nickname.ID)
        {
            Desc = &desc;
            break;
        }
    }
    if (Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Missing jump effect: %s\n", __FILE__, __LINE__,
              wanted.GetLogString());
    }

    Clock = 0.0f;
    Firing = false;

    // A ring whose hardpoint is missing is at the hardpoint jumpOutHP.
    CSolar const* const solarObj = AsSolar(Solar != nullptr ? Solar->GetObject() : nullptr);
    Archetype::CSolarArchetype const* const arch = static_cast<Archetype::CSolarArchetype const*>(solarObj->GetArchetype());
    HardpointInfo info;
    long hpHandle = 0;
    FindHardpointPS(Solar->GetIndex(), arch->JumpOutHP.Value, hpHandle, info);

    // Without a descriptor the gate has no rings.
    for (int ring = 0; Desc != nullptr && ring < Desc->RingCount; ++ring)
    {
        FindHardpointPS(Solar->GetIndex(), Desc->Rings[ring].HP.Value, hpHandle, info);
        Rings[ring].Position = info.Position;
        Rings[ring].CreateTime = Desc->Rings[ring].CreateTime;
    }
}

// Retail: 0x00502e40
JumpGateEffect::~JumpGateEffect()
{
    if (Solar != nullptr && Desc != nullptr)
    {
        for (int ring = 0; ring < Desc->RingCount; ++ring)
            Solar->RemoveEffect(&Rings[ring].FX);
    }
}

// Every ring is tried once, even when its effect does not start.
// Retail: 0x00502f00
void JumpGateEffect::Update(float dt)
{
    if (!Firing)
        Clock = Clock + dt;

    for (int ring = 0; Desc != nullptr && ring < Desc->RingCount; ++ring)
    {
        JumpGateRingFX& ringFX = Rings[ring];
        if (ringFX.Created)
            continue;
        if (!(Clock > ringFX.CreateTime))
            continue;
        ringFX.Created = true;

        // At the hardpoint of the ring.
        Transform local;
        MatrixSetIdentity(local.rotation);
        local.translation = ringFX.Position;
        int const index = (int)Solar->GetIndex();

        IDString const& effect = Desc->Rings[ring].Effect;
        if (!effect.IsEmpty() &&
            CliCreateEffectOneShot(FindEffectArch(&effect.ID), Solar, index, &local,
                                   &ringFX.FX))
            continue;

        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: jump gate effect number (%d) named (%s) did not create.",
              __FILE__, __LINE__, ring, effect.GetLogString());
    }
}

// Rings that have not started yet stay off.
// Retail: 0x00503380
void JumpGateEffect::Fire()
{
    Firing = true;
}

// Retail: 0x00502b00
JumpShipEffectDesc* JumpShipEffectDescGet()
{
    if (s_JumpShipEffectDesc == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "no JumpShipEffectDesc was loaded, creating a default");
        s_JumpShipEffectDesc = new (std::nothrow) JumpShipEffectDesc();
    }
    return s_JumpShipEffectDesc;
}

namespace
{
    // Replaces the descriptor of an earlier section.
    void ReadJumpShipEffectSection(INIReader& reader)
    {
        if (s_JumpShipEffectDesc != nullptr)
        {
            delete s_JumpShipEffectDesc;
            s_JumpShipEffectDesc = nullptr;
        }
        s_JumpShipEffectDesc = new (std::nothrow) JumpShipEffectDesc();

        while (reader.ReadValue())
        {
            if (reader.IsValue("jump_out_effect"))
            {
                s_JumpShipEffectDesc->IDs[JUMP_EFFECT_OUT].ID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("jump_in_effect"))
            {
                s_JumpShipEffectDesc->IDs[JUMP_EFFECT_IN].ID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("jump_done_effect_player"))
            {
                s_JumpShipEffectDesc->IDs[JUMP_EFFECT_DONE_PLAYER].ID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("jump_done_effect_nonplayer"))
            {
                s_JumpShipEffectDesc->IDs[JUMP_EFFECT_DONE_NONPLAYER].ID = CreateID(reader.GetValueString());
            }
            else
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                      "UNKNOWN jump ship effect parameter");
            }
        }
    }
} // namespace

// See JumpEffect.h.
// Retail: 0x005020a0
void JumpEffectINILoad()
{
    INIReader reader;
    char path[MAX_PATH];
    GetFileSysPath(path, g_Display.JumpEffect.Text, nullptr);
    bool const opened = reader.Open(path, false);

    if (s_JumpShipEffectDesc != nullptr)
        delete s_JumpShipEffectDesc;
    s_JumpShipEffectDesc = nullptr;

    // record is kept for the whole file: a key that is missing in a section keeps the value of the
    // section before. Only the ids are cleared for every section.
    int effectCount = 0;
    int hpCount = 0;
    int timeCount = 0;
    JumpEffectDesc record = JumpEffectDesc();

    if (!opened)
        return;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("JumpGateEffect"))
        {
            record.Nickname.Clear();
            for (int ring = 0; ring < JUMP_GATE_RING_COUNT; ++ring)
            {
                record.Rings[ring].Effect.Clear();
                record.Rings[ring].HP.Clear();
            }
            record.JumpTunnelEffect.Clear();
            record.JumpTunnel.Clear();

            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    record.Nickname.ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("glow_ring_effect"))
                {
                    // The number of the last value that is not empty.
                    for (int index = 0; index < JUMP_GATE_RING_COUNT; ++index)
                    {
                        if (!reader.IsValueEmpty((unsigned)index))
                        {
                            effectCount = index + 1;
                            record.Rings[index].Effect.ID =
                                CreateID(reader.GetValueString((unsigned)index));
                        }
                    }
                }
                else if (reader.IsValue("glow_ring_hp"))
                {
                    for (int index = 0; index < JUMP_GATE_RING_COUNT; ++index)
                    {
                        if (!reader.IsValueEmpty((unsigned)index))
                        {
                            hpCount = index + 1;
                            record.Rings[index].HP.Value = StringAlloc(
                                reader.GetValueString((unsigned)index), false);
                        }
                    }
                }
                else if (reader.IsValue("glow_create_time"))
                {
                    for (int index = 0; index < JUMP_GATE_RING_COUNT; ++index)
                    {
                        if (!reader.IsValueEmpty((unsigned)index))
                        {
                            timeCount = index + 1;
                            record.Rings[index].CreateTime =
                                reader.GetValueFloat((unsigned)index);
                        }
                    }
                }
                else if (reader.IsValue("jump_out_time"))
                {
                    record.JumpOutTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_out_tunnel_time"))
                {
                    record.JumpOutTunnelTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_in_tunnel_time"))
                {
                    record.JumpInTunnelTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_in_time"))
                {
                    record.JumpInTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("kill_time_before_done"))
                {
                    record.KillTimeBeforeDone = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_tunnel_effect"))
                {
                    record.JumpTunnelEffect.ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_tunnel"))
                {
                    record.JumpTunnel.ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_ambient"))
                {
                    for (int index = 0; index < 3; ++index)
                    {
                        record.JumpAmbient[index] = (unsigned char)(
                            (int)reader.GetValueFloat((unsigned)index));
                    }
                }
                else if (reader.IsValue("jump_background_color"))
                {
                    for (int index = 0; index < 3; ++index)
                    {
                        record.JumpBackgroundColor[index] = (unsigned char)(
                            (int)reader.GetValueFloat((unsigned)index));
                    }
                }
                else
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                          "UNKNOWN jumpeffect parameter");
                }
            }

            // Rings that lack one of the three keys are left out.
            int count = (timeCount < hpCount) ? timeCount : hpCount;
            if (effectCount < count)
                count = effectCount;
            record.RingCount = count;

            // The copies share the hardpoint names.
            s_JumpEffectDescs.push_back(record);
        }
        else if (reader.IsHeader("JumpShipEffect"))
        {
            ReadJumpShipEffectSection(reader);
        }
    }
}

// Retail: 0x00502aa0
void JumpEffectDescsClear()
{
    // The hardpoint names are not freed.
    s_JumpEffectDescs.clear();
    if (s_JumpShipEffectDesc != nullptr)
    {
        delete s_JumpShipEffectDesc;
        s_JumpShipEffectDesc = nullptr;
    }
}

// Retail: 0x005038c0
JumpShipEffect::JumpShipEffect(CClientShipGameobj* ship)
{
    TunnelEffect.Clear();

    TransformSetIdentity(GateHardpointFrame);

    Desc = JumpShipEffectDescGet();
    if (Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "no JumpShipEffect descriptor found");
    }

    JumpOutTunnelTime = DEFAULT_TUNNEL_TIME;
    JumpInTunnelTime = DEFAULT_TUNNEL_TIME;
    KillTimeBeforeDone = DEFAULT_KILL_TIME_BEFORE_DONE;
    JumpInTime = 0.5f;
    Tunnel = nullptr;
    TunnelEffectKilled = false;
    Clock = 0.0f;
    SkipFirstJumpInTick = false;
    JumpOutTime = 0.0f;
    Ambient = nullptr;
    Color = nullptr;
    Ship = ship;
}

// The times come from the gate. Only the player's ship flies through the tunnel.
// Retail: 0x00503440
JumpShipEffect::JumpShipEffect(CClientShipGameobj* ship, CClientSolarGameobj* gateSolar)
{
    TunnelEffect.Clear();
    TransformSetIdentity(GateHardpointFrame);

    if (gateSolar == nullptr || ship == nullptr)
        return;

    Desc = JumpShipEffectDescGet();
    if (Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "no JumpShipEffect descriptor found");
    }

    Ship = ship;
    Tunnel = nullptr;
    TunnelEffectKilled = false;
    Clock = 0.0f;
    SkipFirstJumpInTick = false;
    JumpOutTime = 0.0f;
    JumpOutTunnelTime = DEFAULT_TUNNEL_TIME;
    JumpInTunnelTime = DEFAULT_TUNNEL_TIME;
    JumpInTime = 0.0f;
    KillTimeBeforeDone = DEFAULT_KILL_TIME_BEFORE_DONE;
    Ambient = nullptr;
    Color = nullptr;

    // A gate that does not have its effect yet gets one for a moment, for the descriptor.
    JumpGateEffect* gate = gateSolar->GateEffect;
    JumpGateEffect* temp = nullptr;
    JumpEffectDesc* gateDesc = nullptr;
    bool haveGate = true;
    if (gate == nullptr)
    {
        gate = new (std::nothrow) JumpGateEffect(gateSolar);
        temp = gate;
        haveGate = gate != nullptr;
    }

    if (haveGate)
    {
        // A jump hole has no jump-out time.
        unsigned type = 0;
        gateSolar->GetType(type);
        bool const noJumpOut = (type & OBJ_JUMP_HOLE) != 0;
        gateDesc = gate->Desc;
        if (gateDesc != nullptr)
        {
            JumpOutTime = noJumpOut ? 0.0f : gateDesc->JumpOutTime;
            JumpOutTunnelTime = gateDesc->JumpOutTunnelTime;
            JumpInTunnelTime = gateDesc->JumpInTunnelTime;
            JumpInTime = gateDesc->JumpInTime;
            KillTimeBeforeDone = gateDesc->KillTimeBeforeDone;
            TunnelEffect = gateDesc->JumpTunnelEffect;
            Ambient = gateDesc->JumpAmbient;
            Color = gateDesc->JumpBackgroundColor;
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                  "no jump descriptor in JumpGateEffect");
        }
    }

    // The hardpoint jumpOutHP of the gate.
    CSolar const* const solarObj = AsSolar(gateSolar->Cobject());
    long const instance = solarObj->GetIndex();
    Archetype::CSolarArchetype const* const arch = static_cast<Archetype::CSolarArchetype const*>(solarObj->GetArchetype());
    HardpointInfo info;
    long hpHandle = 0;
    if (FindHardpointPS(instance, arch->JumpOutHP.Value, hpHandle, info))
    {
        HardpointToWorld(instance, info);
        GateHardpointFrame.rotation = info.Orient;
        GateHardpointFrame.translation = info.Position;
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Hardpoint (%s) not found on jumpgate",
              __FILE__, __LINE__, arch->JumpOutHP.Value);
    }

    if (static_cast<IObjRW*>(Ship) == GetPlayerObjRW())
    {
        CGateTunnel* found = nullptr;
        if (gateDesc != nullptr)
        {
            found = GateTunnelFind(&gateDesc->JumpTunnel);
            if (found == nullptr)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: gate tunnel '%s' not found.",
                      __FILE__, __LINE__, gateDesc->JumpTunnel.GetLogString());
            }
        }
        Tunnel = found;
        if (found != nullptr)
        {
            found->SetShip(Ship);
            found->SetFrame(GateHardpointFrame);
        }
        DestSystem = solarObj->GetDestSystem();
    }

    delete temp;
}

// Retail: 0x00503a80
JumpShipEffect::~JumpShipEffect()
{
    // The effect list of the ship keeps JumpDoneFX.
    CliEffectCompanionArmStop(&JumpOutFX);
    JumpOutFX.Clear();
    CliEffectCompanionArmStop(&JumpInFX);
    JumpInFX.Clear();
    Ship->RemoveEffect(&JumpDoneFX);
    CliEffectCompanionArmStop(&TunnelFX);
    TunnelFX.Clear();
}

// Retail: 0x00503e20
float JumpShipEffect::ShakeAmplitude() const
{
    switch (Ship->GetJumpState())
    {
    case JUMP_STATE_JUMP_OUT:
        // Grows while the ship jumps out.
        if (JumpOutTime > 0.0f)
            return s_JumpShakeAmplitude * Clock / JumpOutTime;
        return s_JumpShakeAmplitude;
    case JUMP_STATE_JUMP_OUT_TUNNEL:
    case JUMP_STATE_JUMP_IN_TUNNEL:
        return s_JumpShakeAmplitude;
    case JUMP_STATE_JUMP_IN:
        // Falls while the ship jumps in.
        if (JumpInTime > 0.0f)
            return s_JumpShakeAmplitude * (1.0f - Clock / JumpInTime);
        return 0.0f;
    default:
        return 0.0f;
    }
}

namespace
{
    // Without a rotation.
    Transform MakeLocalXform(float x, float y, float z)
    {
        Transform xform;
        MatrixSetIdentity(xform.rotation);
        xform.translation = {x, y, z};
        return xform;
    }

    // The effect moves with the ship from now on.
    void AttachCompanionToShip(JumpFXCompanion& fx, CClientShipGameobj* ship, int index,
                               Transform const& xform)
    {
        if (fx.Effect != nullptr)
            fx.Effect->Attach(ship, index, &xform);
        if (fx.Sound != nullptr)
            fx.Sound->SetPose(index, &xform);
        if (fx.Light != nullptr)
            fx.Light->AttachLocalXform(index, &xform);
    }
} // namespace

// Retail: 0x00503ea0
void JumpShipEffect::StartJumpOut()
{
    if (Tunnel == nullptr)
        return;

    Tunnel->SetState(GATE_TUNNEL_STATE_JUMP_OUT);

    // At the hardpoint of the gate.
    Vector const velocity = {0.0f, 0.0f, 0.0f};
    bool started = false;
    if (!TunnelEffect.IsEmpty())
    {
        started = CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&TunnelEffect.ID),
                       &GateHardpointFrame, &velocity, &TunnelFX);
    }
    if (!started)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump out effect (%s) did not create.",
              __FILE__, __LINE__, TunnelEffect.GetLogString());
    }

    TunnelEffectKilled = false;
}

// The tunnel effect moves from the gate to the ship.
// Retail: 0x00504210
void JumpShipEffect::EnterTunnel()
{
    if (Tunnel != nullptr)
        Tunnel->SetState(GATE_TUNNEL_STATE_IN_TUNNEL);

    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)Ship->GetIndex();
        AttachCompanionToShip(TunnelFX, Ship, index, local);
    }

    Vector const& shipPos = Ship->GetPosition();
    Transform const world = MakeLocalXform(shipPos.x, shipPos.y, shipPos.z);
    Vector const velocity = {0.0f, 0.0f, 0.0f};

    IDString const& jumpOutEffect = Desc->IDs[JUMP_EFFECT_OUT];
    if (!jumpOutEffect.IsEmpty() &&
        CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&jumpOutEffect.ID),
                                                          &world, &velocity, &JumpOutFX))
    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)Ship->GetIndex();
        AttachCompanionToShip(JumpOutFX, Ship, index, local);
        return;
    }

    // The text names the tunnel effect instead of the one that failed.
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump out effect (%s) did not create.",
          __FILE__, __LINE__, TunnelEffect.GetLogString());
}

// Retail: 0x00504470
void JumpShipEffect::StartJumpIn()
{
    if (Tunnel != nullptr)
        Tunnel->SetState(GATE_TUNNEL_STATE_JUMP_IN);

    Vector const& shipPos = Ship->GetPosition();
    Transform const world = MakeLocalXform(shipPos.x, shipPos.y, shipPos.z);
    Vector const velocity = {0.0f, 0.0f, 0.0f};

    IDString const& jumpInEffect = Desc->IDs[JUMP_EFFECT_IN];
    if (!jumpInEffect.IsEmpty() &&
        CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&jumpInEffect.ID),
                                                          &world, &velocity, &JumpInFX))
    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)Ship->GetIndex();
        AttachCompanionToShip(JumpInFX, Ship, index, local);
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump in effect (%s) did not create.",
              __FILE__, __LINE__, jumpInEffect.GetLogString());
    }

    SkipFirstJumpInTick = true;
}

// Retail: 0x00504640
void JumpShipEffect::FinishJump()
{
    if (Tunnel != nullptr)
        Tunnel->SetState(GATE_TUNNEL_STATE_IDLE);

    bool const player = static_cast<IObjRW*>(Ship) == GetPlayerObjRW();
    IDString const& doneEffect = player ? Desc->IDs[JUMP_EFFECT_DONE_PLAYER]
                                        : Desc->IDs[JUMP_EFFECT_DONE_NONPLAYER];

    if (doneEffect.IsEmpty())
        return;

    Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
    int const index = (int)Ship->GetIndex();
    if (CliCreateEffectOneShot(FindEffectArch(&doneEffect.ID), Ship, index, &local, &JumpDoneFX))
        return;

    if (player)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: player jump done effect (%s) did not create.",
              __FILE__, __LINE__, doneEffect.GetLogString());
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: non-player jump done effect (%s) did not create.",
              __FILE__, __LINE__, doneEffect.GetLogString());
    }
}

// Retail: 0x00503cd0
void JumpShipEffect::Update(float dt)
{
    // The owner advances Clock.
    JumpState const state = Ship->GetJumpState();
    if ((state == JUMP_STATE_JUMP_OUT_TUNNEL || state == JUMP_STATE_JUMP_IN_TUNNEL) && Tunnel != nullptr)
        Tunnel->Update(dt);

    if (Ship->GetJumpState() != JUMP_STATE_JUMP_IN)
        return;

    if (SkipFirstJumpInTick)
    {
        SkipFirstJumpInTick = false;
        return;
    }

    // KillTimeBeforeDone seconds before the end of the jump.
    if (TunnelEffectKilled)
        return;
    if (!(Clock > JumpInTime - KillTimeBeforeDone))
        return;

    CliEffectCompanionArmStop(&TunnelFX);
    TunnelFX.Clear();
    TunnelEffectKilled = true;
}
