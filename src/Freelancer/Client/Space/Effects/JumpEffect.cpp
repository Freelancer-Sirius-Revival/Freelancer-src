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
#include "Common/Graphics/EffectArch.h"

#include "DACOM/DACOM.h"
#include "SoundManager/SoundManager.h"

#include <algorithm>
#include <list>
#include <memory>

namespace
{
    // [JumpShipEffect], or a default without it. Null until it is needed.
    std::unique_ptr<JumpShipEffectDesc> s_JumpShipEffectDesc;

    // [JumpGateEffect]
    std::list<JumpEffectDesc> s_JumpEffectDescs;

    constexpr float DEFAULT_JUMP_SHAKE_AMPLITUDE = 0.015f;
    float s_JumpShakeAmplitude = DEFAULT_JUMP_SHAKE_AMPLITUDE;

    const DecompExtended::Key JUMP_EFFECT_KEYS[] = {
        DecompExtended::Float("Camera", "jump_shake", &s_JumpShakeAmplitude, DEFAULT_JUMP_SHAKE_AMPLITUDE,
                            DecompExtended::SIDE_CLIENT, "radians",
                            "Strength of camera shake during a jump. It rises to this value while "
                            "the ship jumps out, stays there in the tunnel and drops to 0 while "
                            "the ship jumps in.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_JumpEffectKeysRegistration(JUMP_EFFECT_KEYS);

} // namespace

namespace
{
    // Null for an unknown effect.
    JumpEffectDesc* FindJumpEffectDesc(const CClientSolarGameobj& solar)
    {
        // jump_effect_default for a solar without an effect of its own.
        IDString wanted = solar.JumpEffectID;
        if (wanted.IsEmpty())
            wanted.ID = CreateID("jump_effect_default");
        for (JumpEffectDesc& desc : s_JumpEffectDescs)
        {
            if (wanted.ID == desc.Nickname.ID)
                return &desc;
        }
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Missing jump effect: %s\n", __FILE__, __LINE__,
              wanted.GetLogString());
        return nullptr;
    }
} // namespace

// Retail: 0x00502ba0
JumpGateEffect::JumpGateEffect(CClientSolarGameobj* solar)
    : Desc(FindJumpEffectDesc(*solar))
    , Solar(solar)
{
    // A ring whose hardpoint is missing is at the last hardpoint that was found: that of an earlier
    // ring or jumpOutHP, else at the origin.
    const Archetype::CSolarArchetype* const arch =
        static_cast<const Archetype::CSolarArchetype*>(Solar->GetObject()->GetArchetype());
    HardpointInfo info = {};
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
    if (Desc != nullptr)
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
        if (Clock <= ringFX.CreateTime)
            continue;
        ringFX.Created = true;

        // At the hardpoint of the ring.
        const IDString& effect = Desc->Rings[ring].Effect;
        if (CLI_EFFECT_FACTORY_STANDARD.CreateEffectFromID(effect, Solar, (int)Solar->GetIndex(),
                                                           TranslationTransform(ringFX.Position),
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
        s_JumpShipEffectDesc = std::make_unique<JumpShipEffectDesc>();
    }
    return s_JumpShipEffectDesc.get();
}

namespace
{
    // Replaces the descriptor of an earlier section.
    void ReadJumpShipEffectSection(INIReader& reader)
    {
        s_JumpShipEffectDesc = std::make_unique<JumpShipEffectDesc>();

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
        }
    }

    // Calls readValue(index) for every ring whose value is not empty. Returns the number of the last
    // one, or count when all are empty.
    template <class ReadValue>
    int ReadRingValues(INIReader& reader, int count, const ReadValue& readValue)
    {
        for (int index = 0; index < JUMP_GATE_RING_COUNT; ++index)
        {
            if (reader.IsValueEmpty((unsigned)index))
                continue;
            readValue(index);
            count = index + 1;
        }
        return count;
    }

    void ReadByteColor(INIReader& reader, unsigned char (&outColor)[3])
    {
        for (unsigned index = 0; index < 3; ++index)
            outColor[index] = (unsigned char)(int)reader.GetValueFloat(index);
    }

    // Reads the sections [JumpGateEffect] of a file. A key that is missing in a section keeps the
    // value of the section before. Only the ids and the hardpoints are cleared for every section.
    struct JumpGateSection
    {
        JumpEffectDesc Record;
        int EffectCount = 0;
        int HPCount = 0;
        int TimeCount = 0;

        void Read(INIReader& reader);

    private:
        void ReadKey(INIReader& reader);
    };

    void JumpGateSection::Read(INIReader& reader)
    {
        Record.Nickname.Clear();
        for (JumpGateGlowRing& ring : Record.Rings)
        {
            ring.Effect.Clear();
            ring.HP.Clear();
        }
        Record.JumpTunnelEffect.Clear();
        Record.JumpTunnel.Clear();

        while (reader.ReadValue())
            ReadKey(reader);

        // Rings that lack one of the three keys are left out.
        Record.RingCount = std::min<int>({EffectCount, HPCount, TimeCount});
    }

    void JumpGateSection::ReadKey(INIReader& reader)
    {
        if (reader.IsValue("nickname"))
        {
            Record.Nickname.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("glow_ring_effect"))
        {
            EffectCount = ReadRingValues(reader, EffectCount, [&](int index)
            {
                Record.Rings[index].Effect.ID = CreateID(reader.GetValueString((unsigned)index));
            });
        }
        else if (reader.IsValue("glow_ring_hp"))
        {
            HPCount = ReadRingValues(reader, HPCount, [&](int index)
            {
                Record.Rings[index].HP.Value =
                    StringAlloc(reader.GetValueString((unsigned)index), false);
            });
        }
        else if (reader.IsValue("glow_create_time"))
        {
            TimeCount = ReadRingValues(reader, TimeCount, [&](int index)
            {
                Record.Rings[index].CreateTime = reader.GetValueFloat((unsigned)index);
            });
        }
        else if (reader.IsValue("jump_out_time"))
        {
            Record.JumpOutTime = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("jump_out_tunnel_time"))
        {
            Record.JumpOutTunnelTime = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("jump_in_tunnel_time"))
        {
            Record.JumpInTunnelTime = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("jump_in_time"))
        {
            Record.JumpInTime = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("kill_time_before_done"))
        {
            Record.KillTimeBeforeDone = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("jump_tunnel_effect"))
        {
            Record.JumpTunnelEffect.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("jump_tunnel"))
        {
            Record.JumpTunnel.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("jump_ambient"))
        {
            ReadByteColor(reader, Record.JumpAmbient);
        }
        else if (reader.IsValue("jump_background_color"))
        {
            ReadByteColor(reader, Record.JumpBackgroundColor);
        }
    }
} // namespace

// See JumpEffect.h.
// Retail: 0x005020a0
void JumpEffectINILoad()
{
    s_JumpShipEffectDesc.reset();

    INIReader reader;
    char path[MAX_PATH];
    GetFileSysPath(path, g_Display.JumpEffect.Text, nullptr);
    if (!reader.Open(path, false))
        return;
    reader.WarnUnknownNames();

    JumpGateSection section;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("JumpGateEffect"))
        {
            section.Read(reader);
            // The copies share the hardpoint names.
            s_JumpEffectDescs.push_back(section.Record);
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
    s_JumpShipEffectDesc.reset();
}

// Retail: 0x005038c0
JumpShipEffect::JumpShipEffect(CClientShipGameobj* ship)
    : Desc(JumpShipEffectDescGet())
    , Ship(ship)
{
    TunnelEffect.Clear();
    MatrixSetIdentity(JumpInOrientation);
    TransformSetIdentity(GateHardpointFrame);
}

// The times come from the gate. Only the player's ship flies through the tunnel.
// Retail: 0x00503440
JumpShipEffect::JumpShipEffect(CClientShipGameobj* ship, const CClientSolarGameobj* gateSolar)
    : JumpShipEffect(ship)
{
    // An unknown gate effect ends the jump without a delay.
    JumpInTime = 0.0f;

    const JumpEffectDesc* const gateDesc = FindJumpEffectDesc(*gateSolar);
    if (gateDesc != nullptr)
    {
        // A jump hole has no jump-out time.
        unsigned type = 0;
        gateSolar->GetType(type);
        JumpOutTime = (type & OBJ_JUMP_HOLE) != 0 ? 0.0f : gateDesc->JumpOutTime;
        JumpOutTunnelTime = gateDesc->JumpOutTunnelTime;
        JumpInTunnelTime = gateDesc->JumpInTunnelTime;
        JumpInTime = gateDesc->JumpInTime;
        KillTimeBeforeDone = gateDesc->KillTimeBeforeDone;
        TunnelEffect = gateDesc->JumpTunnelEffect;
        Ambient = gateDesc->JumpAmbient;
        Color = gateDesc->JumpBackgroundColor;
    }

    // The hardpoint jumpOutHP of the gate.
    const CSolar* const solarObj = static_cast<const CSolar*>(gateSolar->Cobject());
    const long instance = solarObj->GetIndex();
    const Archetype::CSolarArchetype* const arch = static_cast<const Archetype::CSolarArchetype*>(solarObj->GetArchetype());
    HardpointInfo info;
    long hpHandle = 0;
    if (FindHardpointPS(instance, arch->JumpOutHP.Value, hpHandle, info))
    {
        HardpointToWorld(instance, info);
        GateHardpointFrame = info.GetTransform();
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
}

// Retail: 0x00503a80
JumpShipEffect::~JumpShipEffect()
{
    // The effect list of the ship keeps JumpDoneFX.
    JumpOutFX.StopAndClear();
    JumpInFX.StopAndClear();
    Ship->RemoveEffect(&JumpDoneFX);
    TunnelFX.StopAndClear();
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

// The effect moves with the ship from now on.
void JumpShipEffect::AttachToShip(EffectCompanion& fx) const
{
    const int index = (int)Ship->GetIndex();
    const Transform local = IdentityTransform();
    if (fx.Effect != nullptr)
        fx.Effect->Attach(Ship, index, &local);
    if (fx.Sound != nullptr)
        fx.Sound->SetPose(index, &local);
    if (fx.Light != nullptr)
        fx.Light->AttachLocalXform(index, &local);
}

bool JumpShipEffect::StartAtShip(const IDString& effectID, EffectCompanion& outFX) const
{
    if (!CLI_EFFECT_FACTORY_JUMP.CreateWorldEffectFromID(effectID, TranslationTransform(Ship->GetPosition()),
                                                         {0.0f, 0.0f, 0.0f}, &outFX))
        return false;
    AttachToShip(outFX);
    return true;
}

// Retail: 0x00503ea0
void JumpShipEffect::StartJumpOut()
{
    if (Tunnel == nullptr)
        return;

    Tunnel->SetState(GATE_TUNNEL_STATE_JUMP_OUT);

    // At the hardpoint of the gate.
    if (!CLI_EFFECT_FACTORY_JUMP.CreateWorldEffectFromID(TunnelEffect, GateHardpointFrame,
                                                         {0.0f, 0.0f, 0.0f}, &TunnelFX))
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

    AttachToShip(TunnelFX);

    const IDString& jumpOutEffect = Desc->IDs[JUMP_EFFECT_OUT];
    if (!StartAtShip(jumpOutEffect, JumpOutFX))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump out effect (%s) did not create.",
              __FILE__, __LINE__, jumpOutEffect.GetLogString());
    }
}

// Retail: 0x00504470
void JumpShipEffect::StartJumpIn()
{
    if (Tunnel != nullptr)
        Tunnel->SetState(GATE_TUNNEL_STATE_JUMP_IN);

    const IDString& jumpInEffect = Desc->IDs[JUMP_EFFECT_IN];
    if (!StartAtShip(jumpInEffect, JumpInFX))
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

    const bool player = static_cast<IObjRW*>(Ship) == GetPlayerObjRW();
    const IDString& doneEffect = player ? Desc->IDs[JUMP_EFFECT_DONE_PLAYER]
                                        : Desc->IDs[JUMP_EFFECT_DONE_NONPLAYER];

    if (doneEffect.IsEmpty())
        return;

    if (CLI_EFFECT_FACTORY_STANDARD.CreateEffectFromID(doneEffect, Ship, (int)Ship->GetIndex(),
                                                       IdentityTransform(), &JumpDoneFX))
        return;

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s jump done effect (%s) did not create.",
          __FILE__, __LINE__, player ? "player" : "non-player", doneEffect.GetLogString());
}

// Retail: 0x00503cd0
void JumpShipEffect::Update(float dt)
{
    // The owner advances Clock.
    const JumpState state = Ship->GetJumpState();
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
    if (Clock <= JumpInTime - KillTimeBeforeDone)
        return;

    TunnelFX.StopAndClear();
    TunnelEffectKilled = true;
}
