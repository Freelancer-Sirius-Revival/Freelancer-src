// The JumpShipEffect and JumpGateEffect: the effects a ship and a jump gate play during a jump,
// and the loader of their ini sections.
//
// The classes and the descriptors are declared in JumpEffect.h.
//
// Retail: freelancer.exe, Client\Space\JumpEffect.cpp.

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

// Helpers local to this file.
namespace
{
    // The loaded (or lazily defaulted) JumpShipEffectDesc. Freed by JumpEffectDescsClear at
    // space teardown.
    JumpShipEffectDesc* s_JumpShipEffectDesc = nullptr;

    // The [JumpGateEffect] records, appended by JumpEffectINILoad and emptied by
    // JumpEffectDescsClear.
    std::list<JumpEffectDesc> s_JumpEffectDescs;

    // The camera shake amplitude of a jump, and its default.
    constexpr float DEFAULT_JUMP_SHAKE_AMPLITUDE = 0.015f;
    float s_JumpShakeAmplitude = DEFAULT_JUMP_SHAKE_AMPLITUDE;

    // The ship effect timings both constructors start from (a gate descriptor replaces them).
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

    // The CSolar fetch: the object when it is of CLASS_SOLAR, else null.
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
    Created = 0;
    CreateTime = 0.0f;
    Position = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x00502ba0
JumpGateEffect::JumpGateEffect(CClientSolarGameobj* solar)
{
    // A null solar is reported but used.
    Solar = solar;
    if (solar == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "null solar passed to JumpGateEffect constructor");
    }

    // The solar's JumpEffectID, or "jump_effect_default" when it is empty.
    Desc = nullptr;
    IDString wanted = Solar->JumpEffectID;
    if (wanted.IsEmpty())
        wanted.ID = CreateID("jump_effect_default");
    for (std::list<JumpEffectDesc>::iterator it = s_JumpEffectDescs.begin();
         it != s_JumpEffectDescs.end(); ++it)
    {
        if (wanted.ID == it->Nickname.ID)
        {
            Desc = &*it;
            break;
        }
    }
    if (Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Missing jump effect: %s\n", __FILE__, __LINE__,
              wanted.GetLogString());
    }

    Clock = 0.0f;
    Firing = 0;

    // The position is copied whether or not the jumpOutHP lookup succeeds. A non-solar crashes
    // at the archetype read.
    CSolar const* const solarObj = AsSolar(Solar != nullptr ? Solar->GetObject() : nullptr);
    Archetype::CSolarArchetype const* const arch = static_cast<Archetype::CSolarArchetype const*>(solarObj->GetArchetype());
    HardpointInfo info;
    long hpHandle = 0;
    FindHardpointPS(Solar->GetIndex(), arch->JumpOutHP.Value, hpHandle, info);
    JumpOutPosition = info.Position;

    // Each descriptor ring (count re-read every lap). Without a descriptor the gate has no rings.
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
    // The rings and companions follow as member destruction.
    if (Solar != nullptr && Desc != nullptr)
    {
        for (int ring = 0; ring < Desc->RingCount; ++ring)
            Solar->RemoveEffect(&Rings[ring].FX);
    }
}

// Attempt each ring only once, even if its effect fails to start.
// Retail: 0x00502f00
void JumpGateEffect::Update(float dt)
{
    // The clock stops once fired.
    if (Firing == 0)
        Clock = Clock + dt;

    // The count is re-read after each lap. Without a descriptor there are no rings.
    for (int ring = 0; Desc != nullptr && ring < Desc->RingCount; ++ring)
    {
        JumpGateRingFX& ringFX = Rings[ring];
        // Once only, and only when the clock is above the ring's create time (NaN skips).
        if (ringFX.Created != 0)
            continue;
        if (!(Clock > ringFX.CreateTime))
            continue;
        ringFX.Created = 1;

        // Identity orientation at the ring's hardpoint position, on the solar's own instance.
        Transform local;
        MatrixSetIdentity(local.rotation);
        local.translation = ringFX.Position;
        int const index = (int)Solar->GetIndex();

        // The solar is the list owner.
        IDString const& effect = Desc->Rings[ring].Effect;
        if (!effect.IsEmpty() &&
            CliCreateEffectOneShot(FindEffectArch(&effect.ID), Solar, index, &local,
                                   &ringFX.FX) != 0)
            continue;

        // An empty name or a failed start warns.
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: jump gate effect number (%d) named (%s) did not create.",
              __FILE__, __LINE__, ring, effect.GetLogString());
    }
}

// Freeze the clock so rings scheduled for later never start.
// Retail: 0x00503380
void JumpGateEffect::Fire()
{
    Firing = 1;
}

// Retail: 0x00502b00
JumpShipEffectDesc* JumpShipEffectDescGet()
{
    // The loaded descriptor when set; otherwise a warning and a default; a failed new stores
    // and returns null.
    if (s_JumpShipEffectDesc == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "no JumpShipEffectDesc was loaded, creating a default");
        s_JumpShipEffectDesc = new (std::nothrow) JumpShipEffectDesc();
    }
    return s_JumpShipEffectDesc;
}

// Append gate descriptors and replace the ship descriptor on each ship section.
// Retail: 0x005020a0
void JumpEffectINILoad()
{
    // The [Data] m_JumpEffect path.
    INIReader reader;
    char path[MAX_PATH];
    GetFileSysPath(path, g_Display.JumpEffect.Text, nullptr);
    bool const opened = reader.Open(path, false);

    // The previous JumpShipEffectDesc is freed whether or not the file opened.
    if (s_JumpShipEffectDesc != nullptr)
        delete s_JumpShipEffectDesc;
    s_JumpShipEffectDesc = nullptr;

    // The three per-ring key counts are zeroed ONCE, and the record lives for the whole
    // function: a later [JumpGateEffect] section that omits a key inherits the previous
    // section's value. Only the ids are re-cleared per section. The first section's unset
    // fields start at zero.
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
                    // Every non-empty value i of the ring values sets the count to i + 1.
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
                    // Each float truncated, low byte stored.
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

            // The ring count is the smallest of the three key counts (signed).
            int count = (timeCount < hpCount) ? timeCount : hpCount;
            if (effectCount < count)
                count = effectCount;
            record.RingCount = count;

            // A plain memberwise copy: the CacheString pointers are shared, not duplicated.
            s_JumpEffectDescs.push_back(record);
        }
        else if (reader.IsHeader("JumpShipEffect"))
        {
            if (s_JumpShipEffectDesc != nullptr)
            {
                delete s_JumpShipEffectDesc;
                s_JumpShipEffectDesc = nullptr;
            }
            s_JumpShipEffectDesc = new (std::nothrow) JumpShipEffectDesc();

            // Each key stores with no test of the descriptor; IDs[0] is never written here.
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
    }
}

// Retail: 0x00502aa0
void JumpEffectDescsClear()
{
    // No record destructor runs: the glow_ring_hp strings are not freed.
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
    // The four companions are zeroed by their constructors.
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
    TunnelEffectKilled = 0;
    Clock = 0.0f;
    SkipFirstJumpInTick = 0;
    JumpOutTime = 0.0f;
    Ambient = nullptr;
    Color = nullptr;
    Ship = ship;
}

// Take timings from the gate and bind the tunnel to the player's ship only.
// Retail: 0x00503440
JumpShipEffect::JumpShipEffect(CClientShipGameobj* ship, CClientSolarGameobj* gateSolar)
{
    TunnelEffect.Clear();
    TransformSetIdentity(GateHardpointFrame);

    // A null gate solar or ship returns at once, everything else as the member constructors
    // left it.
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
    TunnelEffectKilled = 0;
    Clock = 0.0f;
    SkipFirstJumpInTick = 0;
    JumpOutTime = 0.0f;
    JumpOutTunnelTime = DEFAULT_TUNNEL_TIME;
    JumpInTunnelTime = DEFAULT_TUNNEL_TIME;
    JumpInTime = 0.0f;
    KillTimeBeforeDone = DEFAULT_KILL_TIME_BEFORE_DONE;
    Ambient = nullptr;
    Color = nullptr;

    // The solar's GateEffect; without one a temporary is built, and a failed new skips to the
    // hardpoint.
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
        // With the gate's descriptor, copy its ship parameters (JumpOutTime 0 when the solar's
        // type includes OBJ_JUMP_HOLE).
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

    // The gate solar's CSolar is used with no test; its archetype's jumpOutHP is looked up on
    // its engine instance.
    CSolar const* const solarObj = AsSolar(gateSolar->Cobject());
    long const instance = solarObj->GetIndex();
    Archetype::CSolarArchetype const* const arch = static_cast<Archetype::CSolarArchetype const*>(solarObj->GetArchetype());
    TransformSetIdentity(GateHardpointFrame);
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
        TransformSetIdentity(GateHardpointFrame);
    }

    // For the player's ship, the gate descriptor's jump_tunnel.
    if (static_cast<IObjRW*>(Ship) == GetPlayerObjRW())
    {
        CGateTunnel* found = nullptr;
        if (gateDesc != nullptr)
        {
            found = GateTunnelFind(&gateDesc->JumpTunnel);
            if (found == nullptr)
            {
                // IDString::GetString ("0x" + hex) is passed for this %s, as the sound archetype
                // warnings do. The original passes the id's hash, which the formatter reads as a
                // pointer.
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
    // Only the completion effect is on the ship's effect list.
    CliEffectCompanionArmStop(&JumpOutFX);
    JumpOutFX.Clear();
    CliEffectCompanionArmStop(&JumpInFX);
    JumpInFX.Clear();
    Ship->RemoveEffect(&JumpDoneFX);
    CliEffectCompanionArmStop(&TunnelFX);
    TunnelFX.Clear();
}

// Retail: 0x00503e20
double JumpShipEffect::ShakeAmplitude() const
{
    // On the ship's jump state.
    switch (Ship->GetJumpState())
    {
    case JUMP_STATE_JUMP_OUT:
        // A JumpOutTime not above 0 (NaN included) returns the amplitude itself.
        if (JumpOutTime > 0.0f)
            return (double)s_JumpShakeAmplitude / JumpOutTime * Clock;
        return s_JumpShakeAmplitude;
    case JUMP_STATE_JUMP_OUT_TUNNEL:
    case JUMP_STATE_JUMP_IN_TUNNEL:
        return s_JumpShakeAmplitude;
    case JUMP_STATE_JUMP_IN:
        // A JumpInTime not above 0 (NaN included) gives 0.
        if (JumpInTime > 0.0f)
            return (1.0 - (double)Clock / JumpInTime) * s_JumpShakeAmplitude;
        return 0.0;
    default:
        return 0.0;
    }
}

// Helpers local to this file.
namespace
{
    // The identity-rotation local transform the four state hooks build.
    Transform MakeLocalXform(float x, float y, float z)
    {
        Transform xform;
        MatrixSetIdentity(xform.rotation);
        xform.translation = {x, y, z};
        return xform;
    }

    // One companion moved onto the ship (each part only when present).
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
    // Nothing without a tunnel.
    if (Tunnel == nullptr)
        return;

    Tunnel->SetState(GATE_TUNNEL_STATE_JUMP_OUT);

    // The tunnel effect starts at the gate hardpoint through the jump-effect factory
    // CLI_EFFECT_FACTORY_JUMP. An empty name, or a start that fails, warns.
    Vector const velocity = {0.0f, 0.0f, 0.0f};
    bool started = false;
    if (!TunnelEffect.IsEmpty())
    {
        started = CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&TunnelEffect.ID),
                       &GateHardpointFrame, &velocity, &TunnelFX) != 0;
    }
    if (!started)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump out effect (%s) did not create.",
              __FILE__, __LINE__, TunnelEffect.GetLogString());
    }

    TunnelEffectKilled = 0;
}

// Move the tunnel effect from the gate to the ship before starting the ship's jump-out effect.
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
                                                          &world, &velocity, &JumpOutFX) != 0)
    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)Ship->GetIndex();
        AttachCompanionToShip(JumpOutFX, Ship, index, local);
        return;
    }

    // The warning names the tunnel effect, not the one that failed.
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump out effect (%s) did not create.",
          __FILE__, __LINE__, TunnelEffect.GetLogString());
}

// Skip the first jump-in tick even if the arrival effect fails.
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
                                                          &world, &velocity, &JumpInFX) != 0)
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

    // On every path.
    SkipFirstJumpInTick = 1;
}

// Retail: 0x00504640
void JumpShipEffect::FinishJump()
{
    if (Tunnel != nullptr)
        Tunnel->SetState(GATE_TUNNEL_STATE_IDLE);

    // The player's ship takes jump_done_effect_player, any other jump_done_effect_nonplayer.
    bool const player = static_cast<IObjRW*>(Ship) == GetPlayerObjRW();
    IDString const& doneEffect = player ? Desc->IDs[JUMP_EFFECT_DONE_PLAYER]
                                        : Desc->IDs[JUMP_EFFECT_DONE_NONPLAYER];

    // An empty name returns quietly.
    if (doneEffect.IsEmpty())
        return;

    // The name is tested a second time; the ship is the list owner.
    Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
    int const index = (int)Ship->GetIndex();
    if (!doneEffect.IsEmpty() &&
        CliCreateEffectOneShot(FindEffectArch(&doneEffect.ID), Ship, index, &local, &JumpDoneFX) != 0)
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

// Advance the tunnel in transit and stop its effect shortly before arrival.
// Retail: 0x00503cd0
void JumpShipEffect::Update(float dt)
{
    // The effect's Clock is not advanced here.
    int const state = Ship->GetJumpState();
    if ((state == JUMP_STATE_JUMP_OUT_TUNNEL || state == JUMP_STATE_JUMP_IN_TUNNEL) && Tunnel != nullptr)
        Tunnel->Update(dt);

    // Everything else only in state 4 (jump in), re-read from the ship.
    if (Ship->GetJumpState() != JUMP_STATE_JUMP_IN)
        return;

    // The first update after StartJumpIn only clears the flag.
    if (SkipFirstJumpInTick != 0)
    {
        SkipFirstJumpInTick = 0;
        return;
    }

    // Once only, and only when JumpInTime - KillTimeBeforeDone < clock (ordered). The
    // difference is unrounded, hence the double arithmetic.
    if (TunnelEffectKilled != 0)
        return;
    if (!((double)JumpInTime - (double)KillTimeBeforeDone <
          (double)Clock))
        return;

    // The tunnel effect companion is stopped and released.
    CliEffectCompanionArmStop(&TunnelFX);
    TunnelFX.Clear();
    TunnelEffectKilled = 1;
}
