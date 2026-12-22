// The player's ship as a room object in the base view: model rebuild from the ship's loadout,
// equipment mounting, engine effects and sound, launch and landing scripts. The class is
// declared in ObjectShip.h.
//
// Retail: freelancer.exe, Client\Gf\ObjectShip.cpp.

#include "ObjectShip.h"

#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Core/GameOptions.h"
#include "GF.h"
#include "GameFlow/Thorn/Script.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/MiscUtil.h"
#include "Common/Graphics/VisEffectArch.h"

#include "DALib/DALib.h"
#include "Alchemy/Alchemy.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "SoundManager/SoundManager.h"
#include "X86Math/X86Math.h"
#include "Decomp/BitCast.h"

#include <list>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Constants local to this file.
namespace
{
    // The light group whose room lights light the ships (GFLightsSelectNearest's filter).
    constexpr unsigned char SHIP_LIGHT_GROUP = 3;
    // An engine effect lifetime that never runs out (ObjectShipEngineFX::Update).
    constexpr float ENGINE_FX_ENDLESS = -1.0f;
    // The distance a dealer ship's floor lies below its placement height.
    constexpr float DEALER_SHIP_FLOOR_DROP = 1.6f;
} // namespace

// Helpers local to this file.
namespace
{
    // The CObjectShip singleton. Written by RebuildModel, cleared by the destructor.
    CObjectShip* s_GFObjectShip = nullptr;

    // ObjectShip.cpp's 3DMathEngine, acquired on first use.
    CI3DMathEngine* s_ObjectShipMath = nullptr;
    // The second one, GFShipPlaceOnMount's.
    CI3DMathEngine* s_ObjectShipMountMath = nullptr;

    CI3DMathEngine* ObjectShipMath()
    {
        return MathEngineCached(s_ObjectShipMath);
    }

    CI3DMathEngine* ObjectShipMountMath()
    {
        return MathEngineCached(s_ObjectShipMountMath);
    }

    // The inverse frame the ObjectShip functions build inline: R^T P negated as the
    // translation, R transposed as the rotation.
    void ShipInverseFrame(Transform& out, Matrix const& r, Vector const& p)
    {
        Vector rotated;
        ShipTransposeRotate(rotated, r, p);
        Vector negated;
        negated.x = -rotated.x;
        negated.y = -rotated.y;
        negated.z = -rotated.z;
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                out.rotation.e[row][col] = r.e[col][row];
        }
        out.translation = negated;
    }

    // vsprintf into a 0x100-byte local, then out->Value = StringAlloc(buffer, false). The
    // previous value is not freed.
    // Retail: 0x00447ec0
    void FormatHardpointName(CacheString* out, char const* format, ...)
    {
        char buffer[0x100];
        va_list args;
        va_start(args, format);
        vsprintf(buffer, format, args);
        va_end(args);
        out->Value = StringAlloc(buffer, false);
    }
} // namespace

// Retail: 0x00447be0
void ShipTransposeRotate(Vector& out, Matrix const& m, Vector const& v)
{
    Vector scratch;
    ObjectShipMath()->TransposeTransform(scratch, m, v);
    out = scratch;
}

// ---------------------------------------------------------------------------------------
// The description
// ---------------------------------------------------------------------------------------

// Retail: 0x00446bf0
ObjectShipDesc::ObjectShipDesc()
    : Ship(nullptr), LaunchScript(nullptr), Shadow(false), FloorHeight(0.0f), Equipment(nullptr)
{
    Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(Orient);
}

// Retail: 0x00446c50
ObjectShipDesc::~ObjectShipDesc()
{
    MallocStrfree(&LaunchScript);
}

// ---------------------------------------------------------------------------------------
// Engine flame effects
// ---------------------------------------------------------------------------------------

// Retail: 0x00446c60
ObjectShipEngineFX::ObjectShipEngineFX()
    : Instance(ROOM_OBJECT_NO_INSTANCE), Stopping(false), Lifetime(0.0f)
{
    // The frame (Pos, Orient) is not written.
    Particles.Clear();
}

// Retail: 0x00446c80
ObjectShipEngineFX::~ObjectShipEngineFX()
{
    Particles.Destroy();
}

// Retail: 0x00446ca0
void ObjectShipEngineFX::Start(unsigned archID, float lifetime, InstanceIndex instance,
                                Vector const& pos, Matrix const& orient)
{
    Particles.Destroy();
    Orient = orient;
    Instance = instance;
    Pos = pos;
    Stopping = false;
    Lifetime = 0.0f;

    Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
    if (equip->GetClassType() == Archetype::A_CLASS_ENGINE)
    {
        // The companion's flame_effect.
        IDString const* const flame = Archetype::CliEngineFlameEffect(equip->Companion);
        if (!flame->IsEmpty())
        {
            EffectArch* const arch = FindEffectArch(&flame->ID);
            if (arch != nullptr)
            {
                if (Particles.Create(arch->VisEffect))
                {
                    Stopping = false;
                    Lifetime = lifetime;
                    Update(0.0f);
                    return;
                }
            }
            else
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Cannot load engine flame effect ID=%u, name=%s\n",
                      __FILE__, __LINE__, flame->ID, flame->GetLogString());
            }
        }
    }
    Update(0.0f);
}

// After expiry, keep updating the particles until the effect reports completion.
// Retail: 0x00446d90
void ObjectShipEngineFX::Update(float delta)
{
    if (Particles.GetEffect() == nullptr)
        return;

    // The effect's frame = the instance's transform times the local frame.
    Transform local;
    local.rotation = Orient;
    local.translation = Pos;
    Transform const* const instanceXform =
        DALib::g_Engine->GetInstanceTransform(Instance);
    Transform product;
    ObjectShipMath()->MulTransform(product, *instanceXform, local);
    Transform xform = product;

    Particles.GetEffect()->SetTransform(FX_TRANSFORM_WORLD, &xform);
    // ComposeTransforms and Update take the float delta as a pointer-sized argument.
    Particles.GetEffect()->ComposeTransforms(BitCast<void*>(delta));
    Particles.GetEffect()->Update(BitCast<void*>(delta));

    if (!Stopping)
    {
        // x87 compare: a negative or NaN Lifetime is endless.
        if (!((double)Lifetime >= 0.0))
            return;
        // The float is stored, the unrounded difference compared; a NaN keeps counting.
        double const remaining = (double)Lifetime - (double)delta;
        Lifetime = (float)remaining;
        if (remaining > 0.0 || remaining != remaining)
            return;
        if (Particles.GetEffect() != nullptr)
            Particles.GetEffect()->DestroyNodes(FX_NODE_CLASS_EMITTER);
        Stopping = true;
        Lifetime = 0.0f;
        return;
    }

    // Keep the remaining particles visible until the last appearance expires.
    if (Particles.GetEffect()->IsFinished(FX_NODE_CLASS_APPEARANCE) != 0)
        Particles.Destroy();
}

// ---------------------------------------------------------------------------------------
// Engine sounds
// ---------------------------------------------------------------------------------------

// Retail: 0x00446eb0
ObjectShipEngineSound::ObjectShipEngineSound()
    : Instance(ROOM_OBJECT_NO_INSTANCE), Source(nullptr)
{
}

// Retail: 0x00446ec0
ObjectShipEngineSound::~ObjectShipEngineSound()
{
    // The loop ends at its current pass; the handle's reference is released, the playing list
    // keeps its own until the sound ends.
    if (Source != nullptr)
    {
        Source->SetLooping(false);
        Source->Release();
    }
}

// ---------------------------------------------------------------------------------------
// ObjectShip
// ---------------------------------------------------------------------------------------

// Retail: 0x00446be0
CObjectShip* GFObjectShip()
{
    return s_GFObjectShip;
}

// Retail: 0x00446ef0
CObjectShip::CObjectShip(CRoomRuntime* owner, ObjectShipDesc const& desc)
    : CRoomObject(owner),
      m_Ship(nullptr),
      m_LaunchScript(nullptr),
      m_Shadow(false),
      m_Equipment(nullptr),
      m_Instance(ROOM_OBJECT_NO_INSTANCE),
      m_EngineFX(nullptr),
      m_LoopSounds(nullptr),
      m_RumbleSounds(nullptr),
      m_ScriptState(SHIP_SCRIPT_NONE)
{
    m_Visuals.ResetFields();
    Load(desc);
}

// Retail: 0x00446fb0
CObjectShip::~CObjectShip()
{
    delete m_Equipment;
    MallocStrfree(&m_LaunchScript);
    for (int index = 0; index < m_Visuals.GetCount(); ++index)
        m_Visuals.Detach(index);
    delete[] m_EngineFX;
    delete[] m_LoopSounds;
    delete[] m_RumbleSounds;
    m_Visuals.Clear();
    // m_Instance keeps its value after the model is destroyed.
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
        DALib::g_Engine->DestroyInstance(m_Instance);
    // Cleared whichever ship this is.
    s_GFObjectShip = nullptr;
}

// Retail: 0x0044fd00
bool CObjectShip::UsesRoomAmbient()
{
    return false;
}

// Retail: 0x00447120
void CObjectShip::Load(ObjectShipDesc const& desc)
{
    m_Ship = desc.Ship;
    m_Pos = desc.Pos;
    m_Orient = desc.Orient;
    MallocStrcpy(&m_LaunchScript, desc.LaunchScript);
    m_Shadow = desc.Shadow;
    SetFloorHeight(desc.FloorHeight);
    m_Equipment = new EquipDescList();
    *m_Equipment = *desc.Equipment;
    m_ScriptState = SHIP_SCRIPT_NONE;
    RebuildModel();
    RenderMode = ROOM_RENDER_MESH;
    LightGroup = SHIP_LIGHT_GROUP;
    Layer = 0;
    RunningLights = false;
}

// Replace the model and its hardpoint resources, then apply the player's damage and loadout.
// Retail: 0x00447210
void CObjectShip::RebuildModel()
{
    s_GFObjectShip = this;
    for (int index = 0; index < m_Visuals.GetCount(); ++index)
        m_Visuals.Detach(index);
    delete[] m_EngineFX;
    delete[] m_LoopSounds;
    delete[] m_RumbleSounds;
    m_EngineFX = nullptr;
    m_LoopSounds = nullptr;
    m_RumbleSounds = nullptr;
    m_Visuals.Clear();
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        DALib::g_Engine->DestroyInstance(m_Instance);
        m_Instance = ROOM_OBJECT_NO_INSTANCE;
    }

    // Without a ship archetype (the player has no ship) the model stays empty, as after a failed
    // instance load.
    if (m_Ship == nullptr)
        return;

    // The material entries go into the room object's MaterialEntries.
    Archetype::ICliObj* const companion = m_Ship->Companion;
    long handle = -1;
    m_Instance = MiscUtilLoadEngineInstance(m_Ship->DAArchetype.Value, nullptr,
                                            Archetype::CliObjMaterialPaths(companion),
                                            &MaterialEntries, &handle);
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        GFShipApplyCollisionDamage(m_Instance);
        Csys frame;
        frame.Pos = m_Pos;
        frame.Orient = m_Orient;
        GFShipPlaceOnMount(m_Instance, &frame);
        EnvMap = Archetype::CliObjEnvmapMaterial(companion)[0] != '\0';
        m_Visuals.Populate(m_Instance);
        if (RtcSlider::IsEnabled("ship_loadouts"))
        {
            m_Visuals.AttachAll(m_Equipment);
            m_Visuals.AddFlashLights(m_Equipment);
        }
        BuildHardpointArrays();
    }
    // On both paths.
    Archetype::CliObjRecomputeInstanceLODPick(companion, handle);
}

// Retail: 0x00447690
void CObjectShip::BuildHardpointArrays()
{
    int const hpCount = m_Visuals.GetCount();
    m_EngineFX = new ObjectShipEngineFX[hpCount];
    m_LoopSounds = new ObjectShipEngineSound[hpCount];
    m_RumbleSounds = new ObjectShipEngineSound[hpCount];
    // GetInstance is called once per array.
    for (int index = 0; index < hpCount; ++index)
    {
        m_LoopSounds[index].Instance =
            m_Visuals.GetSummary()->GetInstance(index);
        m_RumbleSounds[index].Instance =
            m_Visuals.GetSummary()->GetInstance(index);
    }
}

// Move sounds and flames with their hardpoints before advancing the model animation.
// Retail: 0x004473a0
void CObjectShip::Update(double deltaSeconds)
{
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;

    float const delta = deltaSeconds;
    for (int index = 0; index < m_Visuals.GetCount(); ++index)
    {
        // A bound sound follows its instance.
        ObjectShipEngineSound& loop = m_LoopSounds[index];
        if (loop.Instance != ROOM_OBJECT_NO_INSTANCE && loop.Source != nullptr)
        {
            Vector const* const at = DALib::g_Engine->GetInstancePosition(loop.Instance);
            Vector where = {at->x, at->y, at->z};
            loop.Source->SetPosition(&where);
        }
        ObjectShipEngineSound& rumble = m_RumbleSounds[index];
        if (rumble.Instance != ROOM_OBJECT_NO_INSTANCE && rumble.Source != nullptr)
        {
            const Vector* const at = DALib::g_Engine->GetInstancePosition(rumble.Instance);
            Vector where = {at->x, at->y, at->z};
            rumble.Source->SetPosition(&where);
        }
        m_EngineFX[index].Update(delta);
    }

    DALib::g_Anim->MixerWalk((unsigned long)m_Instance, delta);
    DALib::g_Engine->UpdateInstance(m_Instance, 0, delta);
    if (RunningLights)
        m_Visuals.UpdateFlashLights(delta);
}

// Retail: 0x00451360
InstanceIndex CObjectShip::GetEngineInstance()
{
    return m_Instance;
}

// Retail: 0x00447500
void CObjectShip::DrawOpaque(ICamera* camera)
{
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;
    if (GetGameOption(GAME_OPT_LIKE_PETAL) != 0)
        return;
    if (m_Instance == ROOM_OBJECT_NO_INSTANCE)
        return;
    if (camera == nullptr)
        return;
    if (m_Shadow)
    {
        float const height = GetFloorHeight();
        Owner->DrawShadow((unsigned long)m_Instance, height, false);
    }
    Owner->DrawObject(this);
}

// Retail: 0x00447570
void CObjectShip::DrawTranslucent(ICamera* camera)
{
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;
    if (!RunningLights)
        return;
    m_Visuals.DrawFlashLights(camera);
}

// Retail: 0x004475b0
void CObjectShip::DrawEffects(ICamera* camera)
{
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return;
    for (int index = 0; index < m_Visuals.GetCount(); ++index)
        m_EngineFX[index].Particles.Draw(camera);
}

// Retail: 0x00447d70
void CObjectShip::StartEngineEffects()
{
    // Only the first engine in the player's list is used.
    EquipDescList& list = GetPlayerEquipDescList();
    std::list<EquipDesc>::iterator it = list.begin();
    for (; it != list.end(); ++it)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(it->GetArchID());
        if (equip != nullptr && equip->GetClassType() == Archetype::A_CLASS_ENGINE)
            break;
    }
    if (it == list.end())
        return;

    unsigned const archID = it->GetArchID();
    int const nozzles = m_Ship->NumExhaustNozzles;
    CacheString hpName;
    for (int number = 1; number <= nozzles; ++number)
    {
        FormatHardpointName(&hpName, "HpEngine0%d", number);
        int const index = m_Visuals.GetSummary()->FindName(hpName.Value);
        if (index == NO_HARDPOINT)
            continue;
        HardpointInfo const& info = m_Visuals.GetSummary()->GetInfo(index);
        const InstanceIndex hpInstance =
            m_Visuals.GetSummary()->GetInstance(index);
        m_EngineFX[index].Start(archID, ENGINE_FX_ENDLESS, hpInstance, info.Position, info.Orient);
    }
}

// Stop emission now. Update releases each effect once its remaining particles finish.
// Retail: 0x00447f00
void CObjectShip::StopEngineEffects()
{
    for (int index = 0; index < m_Visuals.GetCount(); ++index)
    {
        ObjectShipEngineFX& fx = m_EngineFX[index];
        if (fx.Particles.GetEffect() != nullptr)
            fx.Particles.GetEffect()->DestroyNodes(FX_NODE_CLASS_EMITTER);
        fx.Stopping = true;
        fx.Lifetime = 0.0f;
    }
}

// Each engine effect takes the value as its outer time.
// Retail: 0x00447f50
void CObjectShip::SetEngineSparam(float sparam)
{
    for (int index = 0; index < m_Visuals.GetCount(); ++index)
    {
        IFxEffect* const effect = m_EngineFX[index].Particles.GetEffect();
        if (effect != nullptr)
            effect->SetOuterTime(sparam);
    }
}

// Retail: 0x00447f90
void CObjectShip::StartEngineSound()
{
    // Unlike StartEngineEffects, every engine of the player's list is walked; a later engine
    // takes over the sources of an earlier one.
    EquipDescList& list = GetPlayerEquipDescList();
    std::list<EquipDesc>::iterator it = list.begin();
    for (; it != list.end(); ++it)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(it->GetArchID());
        if (equip == nullptr)
            continue;
        if (equip->GetClassType() != Archetype::A_CLASS_ENGINE)
            continue;

        Archetype::ICliObj* const companion = equip->Companion;
        int const nozzles = m_Ship->NumExhaustNozzles;
        CacheString hpName;
        for (int number = 1; number <= nozzles; ++number)
        {
            FormatHardpointName(&hpName, "HpEngine0%d", number);
            int const index = m_Visuals.GetSummary()->FindName(hpName.Value);
            if (index == NO_HARDPOINT)
                continue;

            // character_loop_sound, the element's source as the handle. Bits 3..7 of the flag
            // byte start at zero.
            ObjectShipEngineSound& loop = m_LoopSounds[index];
            const Vector* const loopAt = DALib::g_Engine->GetInstancePosition(loop.Instance);
            SoundPlayKey loopKey;
            loopKey.Offset = 0;
            loopKey.Flags = MakeSoundKeyFlags(0, 1, 1);
            loopKey.Position = *loopAt;
            loopKey.AttenuationDB = 0.0f;
            // A source the slot still holds (a repeated start, or an earlier engine) is
            // released first; it plays on as before.
            if (loop.Source != nullptr)
            {
                loop.Source->Release();
                loop.Source = nullptr;
            }
            PlayClientSoundArch(LookupClientSoundArch(Archetype::CliEngineCharacterLoopSound(companion)),
                                &loopKey, &loop.Source, false);

            // rumble_sound, the same way.
            ObjectShipEngineSound& rumble = m_RumbleSounds[index];
            const Vector* const rumbleAt = DALib::g_Engine->GetInstancePosition(rumble.Instance);
            SoundPlayKey rumbleKey;
            rumbleKey.Offset = 0;
            rumbleKey.Flags = MakeSoundKeyFlags(0, 1, 1);
            rumbleKey.Position = *rumbleAt;
            rumbleKey.AttenuationDB = 0.0f;
            if (rumble.Source != nullptr)
            {
                rumble.Source->Release();
                rumble.Source = nullptr;
            }
            PlayClientSoundArch(LookupClientSoundArch(Archetype::CliEngineRumbleSound(companion)),
                                &rumbleKey, &rumble.Source, false);
        }
    }
}

// Let each source finish its current pass. The hardpoint retains its reference.
// Retail: 0x004481b0
void CObjectShip::StopEngineSound()
{
    for (int index = 0; index < m_Visuals.GetCount(); ++index)
    {
        if (m_LoopSounds[index].Source != nullptr)
            m_LoopSounds[index].Source->SetLooping(false);
        if (m_RumbleSounds[index].Source != nullptr)
            m_RumbleSounds[index].Source->SetLooping(false);
    }
}

// Retail: 0x00448210
void CObjectShip::SetEngineSoundAttenuation(float attenuation)
{
    for (int index = 0; index < m_Visuals.GetCount(); ++index)
    {
        if (m_LoopSounds[index].Source != nullptr)
            m_LoopSounds[index].Source->SetAttenuation(attenuation);
        if (m_RumbleSounds[index].Source != nullptr)
            m_RumbleSounds[index].Source->SetAttenuation(attenuation);
    }
}

// Retail: 0x00448540
void CObjectShip::SetEquipment(EquipDescList const* list)
{
    delete m_Equipment;
    m_Equipment = new EquipDescList();
    *m_Equipment = *list;
}

// Retail: 0x00448680
void CObjectShip::SetShipArchetype(unsigned archID)
{
    m_Ship = Archetype::GetShip(archID);
}

// Retail: 0x004477d0
void CObjectShip::MountEquipment(int combined, unsigned archID, unsigned short /*Id*/,
                                 CacheString const* hardpoint, int /*Count*/, float /*Health*/)
{
    // The cargo bay is compared by pointer.
    if (hardpoint->Value == EquipDesc::CARGO_BAY_HP_NAME.Value)
        return;
    int const index = m_Visuals.GetSummary()->FindName(hardpoint->Value);
    if (index == NO_HARDPOINT)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing hardpoint (%s)", __FILE__, __LINE__,
              hardpoint->Value);
        return;
    }
    // Only an item that was not folded into an existing one.
    if (combined == 0)
        m_Visuals.Attach(index, EquipVisualSet::FindEquipment(archID, hardpoint->Value));
}

// Retail: 0x00447850
void CObjectShip::UnmountEquipment(int removeResult, unsigned /*ArchId*/, unsigned /*Id*/,
                                   CacheString const* hardpoint, unsigned /*Count*/)
{
    if (hardpoint->Value == EquipDesc::CARGO_BAY_HP_NAME.Value)
        return;
    int const index = m_Visuals.GetSummary()->FindName(hardpoint->Value);
    if (index == NO_HARDPOINT)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing hardpoint (%s)", __FILE__, __LINE__,
              hardpoint->Value);
        return;
    }
    // Only when the item was erased.
    if (removeResult == 0)
        m_Visuals.Detach(index);
}

// With a launch sequence, defer the mission briefing until the stop callback.
// Retail: 0x00447cd0
void CObjectShip::PlayLaunchScript()
{
    if (m_LaunchScript == nullptr)
    {
        RequestGameflowMissionBriefing();
        return;
    }
    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(Owner, false);
    Csys frame;
    frame.SetIdentity();
    sequence->AddScript(m_LaunchScript, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
    sequence->SetBindMode(SCRIPT_BIND_SEQUENCE);
    sequence->SetLetterbox(true);
    sequence->SetFade(true);
    sequence->SetApplySpatial(true);
    sequence->SetRestoreCamera(false);
    sequence->SetPriority(1);
    sequence->SetTransition(true);
    sequence->SetCallback(&CObjectShip::OnScriptStopped);
    sequence->SetCallbackContext(this);
    sequence->SetCallbackB(nullptr);
    sequence->Play();
    m_ScriptState = SHIP_SCRIPT_LAUNCHING;
    RequestGameflowLaunch();
}

// Retail: 0x00447c30
void CObjectShip::PlayLandingScript(char const* script)
{
    SetFadeImmediate(FADE_LEVEL_COVERED);
    // 1.0 / the fade duration divided in double, then rounded to float.
    SetFadeTarget(FADE_LEVEL_CLEAR, static_cast<float>(1.0 / (double)GetFadeDuration()));
    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(Owner, false);
    Csys frame;
    frame.SetIdentity();
    sequence->AddScript(script, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
    sequence->SetBindMode(SCRIPT_BIND_SEQUENCE);
    sequence->SetLetterbox(true);
    sequence->SetApplySpatial(true);
    sequence->SetRestoreCamera(true);
    sequence->SetPriority(1);
    sequence->SetCallback(&CObjectShip::OnScriptStopped);
    sequence->SetCallbackContext(this);
    sequence->SetCallbackB(nullptr);
    sequence->SetPropsToRoom(true);
    sequence->Play();
    m_ScriptState = SHIP_SCRIPT_LANDING;
}

// Retail: 0x00448270
void __cdecl CObjectShip::OnScriptStopped(void* shipPtr, void* /*param2*/, bool /*param3*/)
{
    CObjectShip* const ship = static_cast<CObjectShip*>(shipPtr);
    if (ship->m_ScriptState == SHIP_SCRIPT_NONE)
        return;
    if (ship->m_ScriptState == SHIP_SCRIPT_LAUNCHING)
    {
        // m_ScriptState is left at SHIP_SCRIPT_LAUNCHING.
        RequestGameflowMissionBriefing();
        return;
    }
    if (ship->m_ScriptState == SHIP_SCRIPT_LANDING)
        ship->m_ScriptState = SHIP_SCRIPT_NONE;
}

// ---------------------------------------------------------------------------------------
// DealerShipObject
// ---------------------------------------------------------------------------------------

// Retail: 0x00443770
DealerShipDesc::DealerShipDesc()
    : Ship(nullptr), Shadow(false), Height(0.0f), Loadout(nullptr)
{
    Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(Orient);
}

// Retail: 0x004437d0
CDealerShipObject::CDealerShipObject(CRoomRuntime* owner, DealerShipDesc const& desc)
    : CRoomObject(owner), m_Instance(ROOM_OBJECT_NO_INSTANCE), m_Shadow(false)
{
    m_Visuals.ResetFields();
    Load(desc);
}

// Retail: 0x004438a0
CDealerShipObject::~CDealerShipObject()
{
    m_Visuals.Clear();
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
        DALib::g_Engine->DestroyInstance(m_Instance);
}

// Retail: 0x0044fd00
bool CDealerShipObject::UsesRoomAmbient()
{
    return false;
}

// Retail: 0x00443920
void CDealerShipObject::Load(DealerShipDesc const& desc)
{
    m_Shadow = desc.Shadow;
    SetFloorHeight((float)((double)desc.Height - (double)DEALER_SHIP_FLOOR_DROP));

    // The material entries go into the room object's MaterialEntries.
    Archetype::ICliObj* const companion = desc.Ship->Companion;
    long handle = -1;
    m_Instance = MiscUtilLoadEngineInstance(desc.Ship->DAArchetype.Value, nullptr,
                                            Archetype::CliObjMaterialPaths(companion),
                                            &MaterialEntries, &handle);
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        Csys frame;
        frame.Pos = desc.Pos;
        frame.Orient = desc.Orient;
        GFShipPlaceOnMount(m_Instance, &frame);
        EnvMap = Archetype::CliObjEnvmapMaterial(companion)[0] != '\0';
        // No "ship_loadouts" test and no flashlights here, unlike the player's ship.
        m_Visuals.Populate(m_Instance);
        m_Visuals.AttachAll(desc.Loadout);
    }
    // On both paths.
    LightGroup = SHIP_LIGHT_GROUP;
    Layer = 0;
    RenderMode = ROOM_RENDER_MESH;
    Archetype::CliObjRecomputeInstanceLODPick(companion, handle);
}

// Retail: 0x00443a10
void CDealerShipObject::Update(double deltaSeconds)
{
    // No option test.
    DALib::g_Engine->UpdateInstance(m_Instance, 0, (float)deltaSeconds);
}

// Retail: 0x00443870
InstanceIndex CDealerShipObject::GetEngineInstance()
{
    return m_Instance;
}

// Retail: 0x00443a30
void CDealerShipObject::DrawOpaque(ICamera* /*Camera*/)
{
    // No option, model or camera test.
    if (m_Shadow)
    {
        float const height = GetFloorHeight();
        Owner->DrawShadow((unsigned long)m_Instance, height, false);
    }
    Owner->DrawObject(this);
}

// ---------------------------------------------------------------------------------------
// Free functions
// ---------------------------------------------------------------------------------------

// Remove destroyed parts before finding the surviving hardpoints for damage meshes.
// Retail: 0x004482b0
void GFShipApplyCollisionDamage(InstanceIndex instancePtr)
{
    // Always the player's ship archetype and collision groups.
    long const instance = instancePtr;
    Archetype::CShipArchetype* const ship = Archetype::GetShip(GetPlayerShipArchetypeID());
    std::list<CollisionGroupDesc>& groups = GetPlayerCollisionGroupList();
    int partCount = 0;
    long* parts = nullptr;
    CompoundInstanceList(instance, &partCount, &parts);

    // A destroyed group (health exactly 0; a NaN does not count) removes every part whose
    // engine name is the group's obj.
    std::list<CollisionGroupDesc>::iterator it = groups.begin();
    for (; it != groups.end(); ++it)
    {
        if (!(it->Health == 0.0f))
            continue;
        for (int partIndex = 0; partIndex < partCount; ++partIndex)
        {
            const InstanceIndex part = parts[partIndex];
            NameKey nameOut;
            char const* name = DALib::g_Engine->GetInstanceName(&nameOut, part)->Name;
            if (name == nullptr)
                name = "";
            Archetype::CollisionGroup const* const group = ship->GetGroupByID(it->ID);
            // The name is tested again after being forced to "".
            if (name == nullptr || group == nullptr)
                continue;
            if (_stricmp(name, group->ObjName.Value) != 0) // DACOM stricmp
                continue;
            DALib::g_Engine->DestroyInstance(part);
            parts[partIndex] = -1;
        }
    }

    CHardpointSummary summary;
    summary.AnalyzeInstance(instance);
    // Each destroyed group's dmg_obj meshes hang by "DpConnect" on the dmg_hp hardpoint.
    for (it = groups.begin(); it != groups.end(); ++it)
    {
        if (!(it->Health == 0.0f))
            continue;
        // A group id the ship archetype does not have is skipped, as the loop above does.
        Archetype::CollisionGroup const* const group = ship->GetGroupByID(it->ID);
        if (group == nullptr)
            continue;
        std::vector<Archetype::DamageObjInfo>::const_iterator dmg = group->DmgObjs.Items->begin();
        for (; dmg != group->DmgObjs.Items->end(); ++dmg)
        {
            char const* const hpName = dmg->Hardpoint.Value;
            Archetype::CRootArchetype* const arch = Archetype::GetSimple(dmg->Arch.ID);
            const InstanceIndex child = MiscUtilLoadEngineInstance(
                arch->DAArchetype.Value, nullptr, Archetype::CliObjMaterialPaths(arch->Companion),
                nullptr, nullptr);
            NameKey childKey;
            childKey.Name = "DpConnect";
            childKey.CRC = DACOM_CRC::GetCRC32("DpConnect");
            NameKey parentKey;
            parentKey.Name = hpName;
            parentKey.CRC = DACOM_CRC::GetCRC32(hpName);
            long const parent = summary.FindNameInstance(hpName);
            DALib::g_Hardpoint->ConnectHardpoints((intptr_t)parent,
                                                &parentKey, child, &childKey);
        }
    }

    summary.Destroy();
    ::operator delete(parts);
}

// Retail: 0x00448c40
void GFShipPlaceOnMount(InstanceIndex instance, Csys const* frame)
{
    // Only the low byte of GetHardpoint's result is tested.
    const ArchetypeIndex archHandle = DALib::g_Engine->GetInstanceArchetype(instance);
    NameKey key;
    key.Name = "HpMount";
    key.CRC = DACOM_CRC::GetCRC32("HpMount");
    HardpointInfo mount;
    if (!DALib::g_Hardpoint->GetHardpoint(archHandle, &key, &mount))
    {
        mount.Position = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(mount.Orient);
    }
    DALib::g_Engine->ReleaseHandle(archHandle);

    Matrix const mountRotation = mount.Orient;
    Vector const mountPos = mount.Position;
    Transform inverse;
    ShipInverseFrame(inverse, mountRotation, mountPos);

    // This function's own math engine.
    Transform frameXform;
    frameXform.rotation = frame->Orient;
    frameXform.translation = frame->Pos;
    Transform placed;
    ObjectShipMountMath()->MulTransform(placed, frameXform, inverse);

    Transform copy = placed;
    DALib::g_Engine->SetInstanceMatrix(instance, &copy);
    DALib::g_Engine->UpdateInstance(instance, 0, 0.0f);
}

// Express the ship root in hardpoint coordinates. A missing hardpoint gives the identity.
// Retail: 0x004478c0
Csys GFShipMountOffset(CHardpointSummary const* summary, char const* hpName, InstanceIndex rootInstance)
{
    Csys out;
    int const index = summary->FindName(hpName);
    if (index == NO_HARDPOINT)
    {
        out.Pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(out.Orient);
        return out;
    }

    const InstanceIndex hpInstance =
        summary->GetInstance(index);
    HardpointInfo const info = summary->GetInfo(index);
    Matrix const localRotation = info.Orient;
    Vector const localPos = info.Position;

    Transform const* const hpXform =
        DALib::g_Engine->GetInstanceTransform(hpInstance);
    Transform const* const rootXform =
        DALib::g_Engine->GetInstanceTransform(rootInstance);

    Transform hpInverse;
    ShipInverseFrame(hpInverse, hpXform->rotation, hpXform->translation);
    Transform relative;
    ObjectShipMath()->MulTransform(relative, hpInverse, *rootXform);
    Transform relativeCopy = relative;

    Transform localInverse;
    ShipInverseFrame(localInverse, localRotation, localPos);
    Transform result;
    ObjectShipMath()->MulTransform(result, localInverse, relativeCopy);

    out.Pos = result.translation;
    out.Orient = result.rotation;
    return out;
}
