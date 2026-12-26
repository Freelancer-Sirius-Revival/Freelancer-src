// The player's ship in a room, and the ships that a dealer sells.
//
// Retail: freelancer.exe, Client\Gf\ObjectShip.cpp, class ShipObject.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "Common/EquipDesc.h"
#include "Space/Effects/EquipVisualSet.h"
#include "Space/Effects/LightsCameraParticles.h"
#include "RoomControl.h"

#include <string>
#include <deque>

class CHardpointSummary;
struct CacheString;
struct ICamera;
struct IDString;
struct ISoundSource;

namespace Archetype
{
    struct CShipArchetype;
}

struct ObjectShipDesc
{
    ObjectShipDesc();

    Archetype::CShipArchetype* Ship;
    Vector Pos;
    Matrix Orient;
    std::string LaunchScript;          // launching_script of the pad, empty for none
    bool Shadow;
    float FloorHeight;
    const EquipDescList* Equipment;    // copied by the ship

private:
    ObjectShipDesc(const ObjectShipDesc&) = delete;
    ObjectShipDesc& operator=(const ObjectShipDesc&) = delete;
};

// The flame of one engine hardpoint.
struct ObjectShipEngineFX
{
    ObjectShipEngineFX();
    ~ObjectShipEngineFX();

    // Shows the flame_effect of the engine archID for lifetime seconds. A negative lifetime never
    // ends.
    void Start(GameArchetypeID archID, float lifetime, InstanceIndex instance, const Vector& pos,
               const Matrix& orient);
    // Moves the flame with the ship. After its lifetime the remaining particles fade out.
    void Update(float delta);

    LightsCameraParticles Particles;
    InstanceIndex Instance;            // part with the hardpoint
    Vector Pos{};                      // relative to Instance
    Matrix Orient{};                   // relative to Instance
    bool Stopping;
    float Lifetime;                    // seconds left, negative = endless

private:
    ObjectShipEngineFX(const ObjectShipEngineFX&) = delete;
    ObjectShipEngineFX& operator=(const ObjectShipEngineFX&) = delete;
};

// The sound of one engine hardpoint.
struct ObjectShipEngineSound
{
    ObjectShipEngineSound();
    // The sound ends after its current pass.
    ~ObjectShipEngineSound();

    // Plays the sound with this nickname in a loop at the hardpoint. An earlier sound plays on.
    void Start(const IDString* soundName);
    // The sound ends after its current pass.
    void EndLoop();
    void FollowInstance();
    // In dB.
    void SetAttenuation(float attenuation);

    InstanceIndex Instance;            // part with the hardpoint
    ISoundSource* Source;

private:
    ObjectShipEngineSound(const ObjectShipEngineSound&) = delete;
    ObjectShipEngineSound& operator=(const ObjectShipEngineSound&) = delete;
};

enum ShipScriptState : int
{
    SHIP_SCRIPT_NONE = 0,
    SHIP_SCRIPT_LAUNCHING = 1,
    SHIP_SCRIPT_LANDING = 2,
};

class CObjectShip : public CRoomObject
{
public:
    CObjectShip(CRoomRuntime* owner, const ObjectShipDesc& desc);
    ~CObjectShip() override;

    bool UsesRoomAmbient() const override;
    void Update(double deltaSeconds) override;
    InstanceIndex GetEngineInstance() const override;
    void DrawOpaque(ICamera* camera) override;
    void DrawTranslucent(ICamera* camera) override;
    void DrawEffects(ICamera* camera) override;

    const CHardpointSummary* GetHardpointSummary() const { return m_Visuals.GetSummary(); }

    // Shows the flame of the first engine in the player's equipment at each hardpoint HpEngine01,
    // HpEngine02, ...
    void StartEngineEffects();
    // The remaining particles fade out.
    void StopEngineEffects();
    // Sets the parameter of every flame that stands for the throttle.
    void SetEngineSparam(float sparam);

    // Plays character_loop_sound and rumble_sound of the engines at the same hardpoints.
    void StartEngineSound();
    // The sounds end after their current pass.
    void StopEngineSound();
    // In dB.
    void SetEngineSoundAttenuation(float attenuation);

    // Copies the list. RebuildModel shows it.
    void SetEquipment(const EquipDescList* list);
    void SetShipArchetype(GameArchetypeID archID);
    void RebuildModel();
    // Shows an item that was added, unless it is in the cargo bay or was combined with an existing
    // one.
    void MountEquipment(int combined, GameArchetypeID archID, unsigned short id,
                        const CacheString* hardpoint, int count, float health);
    // Hides an item when removeResult is 0, which means that nothing of it is left.
    void UnmountEquipment(int removeResult, GameArchetypeID archID, unsigned id,
                          const CacheString* hardpoint, unsigned count);

    // Starts the launch. Without a launch script the mission briefing follows at once.
    void PlayLaunchScript();
    void PlayLandingScript(const char* script);

private:
    Archetype::CShipArchetype* m_Ship;
    Vector m_Pos;
    Matrix m_Orient;
    std::string m_LaunchScript;           // empty for none
    bool m_Shadow;
    EquipDescList m_Equipment;
    InstanceIndex m_Instance;             // -1 = none
    EquipVisualSet m_Visuals;
    // By hardpoint index of m_Visuals.
    std::deque<ObjectShipEngineFX> m_EngineFX;
    std::deque<ObjectShipEngineSound> m_LoopSounds;   // character_loop_sound
    std::deque<ObjectShipEngineSound> m_RumbleSounds; // rumble_sound
    ShipScriptState m_ScriptState;

    void Load(const ObjectShipDesc& desc);
    // Also the effects and sounds.
    void DestroyModel();
    // Creates one entry per hardpoint.
    void BuildHardpointArrays();
    // After a launch script the mission briefing follows.
    static void __cdecl OnScriptStopped(void* shipPtr, bool aborted);

    CObjectShip(const CObjectShip&) = delete;
    CObjectShip& operator=(const CObjectShip&) = delete;
};

// The ship in the current room, or null.
CObjectShip* GFObjectShip();

struct DealerShipDesc
{
    DealerShipDesc();

    Archetype::CShipArchetype* Ship;
    Vector Pos;
    Matrix Orient;
    bool Shadow;
    float Height;                      // of the pad
    const EquipDescList* Loadout;      // equipment of the ship package

private:
    DealerShipDesc(const DealerShipDesc&) = delete;
    DealerShipDesc& operator=(const DealerShipDesc&) = delete;
};

// The room creates one for each ship package that the dealer sells.
class CDealerShipObject : public CRoomObject  // retail: DealerShipObject
{
public:
    CDealerShipObject(CRoomRuntime* owner, const DealerShipDesc& desc);
    ~CDealerShipObject() override;

    bool UsesRoomAmbient() const override;
    void Update(double deltaSeconds) override;
    InstanceIndex GetEngineInstance() const override;
    void DrawOpaque(ICamera* camera) override;

private:
    InstanceIndex m_Instance;            // -1 = none
    bool m_Shadow;
    EquipVisualSet m_Visuals;

    void Load(const DealerShipDesc& desc);

    CDealerShipObject(const CDealerShipObject&) = delete;
    CDealerShipObject& operator=(const CDealerShipObject&) = delete;
};

// Shows the damage of the player's ship: removes the parts of the destroyed collision groups and
// connects their dmg_obj meshes to the dmg_hp hardpoints.
void GFShipApplyCollisionDamage(InstanceIndex instance);

// Puts the hardpoint HpMount of the ship at frame, or its origin when it has none.
void GFShipPlaceOnMount(InstanceIndex instance, const Csys* frame);

// The frame of the ship relative to its hardpoint hpName; the identity when it does not have it.
Csys GFShipMountOffset(const CHardpointSummary* summary, const char* hpName, InstanceIndex rootInstance);
