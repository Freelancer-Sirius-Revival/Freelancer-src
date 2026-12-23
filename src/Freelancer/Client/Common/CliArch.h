// The client's part of an archetype (its companion): materials, detail levels, sounds and effects.
// There is one class for each kind of archetype that has keys of its own; the others use
// CCliObjArchetype. Common.dll creates them through ICliObjFactory.
//
// Retail: freelancer.exe, Client\cmn\CliArch.cpp.

#pragma once

#include "Common/ICliObjFactory.h"
#include "ColorRGB.h"
#include "Common/Graphics/ArchLod.h"
#include "Common/Graphics/MaterialLib.h"

#include <cstddef>
#include <vector>

struct EffectArch;
struct EquipDescVector;

namespace Archetype
{
    char const* CliObjEnvmapMaterial(ICliObj* companion);
    std::vector<CliMaterialPathPair> const* CliObjMaterialPaths(ICliObj* companion);
    // companion must belong to a solar archetype.
    char const* CliSolarShapeName(ICliObj* companion);
    void CliObjRecomputeLODPickExplicit(ICliObj* companion, long engineIndex,
                                        float const* blendSource, bool solarOrShip);
    // Without a blend source. Does nothing for engineIndex -1.
    void CliObjRecomputeInstanceLODPick(ICliObj* companion, long engineIndex);
    // Keeps the old value while the archetype is not loaded.
    void CliObjRecomputeLODPick(ICliObj* companion, float const* blendSource);

    // One line of surface_hit_effects or shield_hit_effects: the effects from this distance on.
    // LiveEffects has a reference on each effect, but a copy of the record does not have its own.
    struct CliDistanceRecord
    {
        float DistanceThreshold;
        std::vector<unsigned> EffectIDs;
        std::vector<EffectArch*> LiveEffects;

        // Null when there is none.
        EffectArch* Activate();
        void ClearLiveEffects();
        void Apply();
    };

    // The base class, also used for archetypes without keys of their own.
    // Retail: freelancer.exe, class Archetype::CliRoot.
    class CCliObjArchetype : public ICliObj
    {
    public:
        CCliObjArchetype();
        ~CCliObjArchetype();

        void AddRef() override;
        void Release() override;
        bool Read(INIReader* reader) override;
        void ReadLODSection(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Bind(CRootArchetype* record) override;
        void FreeResources() override;
        void Inherit(ICliObj* donor) override;
        unsigned long Load(int loadMode) override;
        void RealizeMaterials() override;
        void ReleaseResources() override;
        void LoadHitEffects() override;
        void ReleaseHitEffects() override;

        bool PreloadMaterials(bool applyNow) { return BuildMaterialCache(applyNow); }

        // An effect for a hit at this distance, or null.
        EffectArch* PickDistanceRecord(float distance);

        // Keeps the old value while the archetype is not loaded.
        void RecomputeLODPick(float const* blendSource);
        void RecomputeLODPickExplicit(long engineIndex, float const* blendSource,
                                      bool solarOrShip);

        float GetDistanceRender() const { return m_DistanceRender; }
        float GetLODPick() const { return m_LODPick; }
        CacheString const& GetEnvmapMaterial() const { return m_EnvmapMaterial; }
        std::vector<CliMaterialPathPair> const& GetMaterialPaths() const { return m_MaterialPaths; }

    protected:
        LODNode* m_LODHead;
        float m_DistanceRender;           // -1 without a key

    private:
        float m_LODPick;                  // -1 without detail levels
        CacheString m_EnvmapMaterial;

    protected:
        CRootArchetype* m_BoundRoot;
        int m_RefCount;

    private:
        std::vector<CliMaterialPathPair> m_MaterialPaths;
        std::vector<CliMaterialEntry*> m_ResolvedEntries;
        std::vector<CliDistanceRecord> m_DistanceRecords;

    protected:
        bool m_CacheBuilt;
        bool m_MaterialsRealized;
        bool m_MaterialsHookedUp;
        bool m_HitEffectsLoaded;
        bool m_LODPickDone;

        // Copies every member. m_LODHead gets its own copy of the list.
        void AssignRootMembers(CCliObjArchetype const* src);
        bool BuildMaterialCache(bool applyNow);
    };

    // Retail: freelancer.exe, class Archetype::CliShip.
    class CCliShipArchetype : public CCliObjArchetype
    {
    public:
        CCliShipArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString BayDoorsOpenSnd;   // bay_doors_open_snd
        IDString BayDoorsCloseSnd;  // bay_doors_close_snd
        CacheString CockpitINI;      // shiparch cockpit
        IDString PilotMesh;         // pilot_mesh
        float CameraOffsetX;
        float CameraOffsetY;
        float CamAngularAccel;
        float CamAngularSlerp;
        float CamHorizontalTurnAngle;   // camera_horizontal_turn_angle, in radians
        float CamVerticalTurnUpAngle;   // camera_vertical_turn_up_angle
        float CamVerticalTurnDownAngle; // camera_vertical_turn_down_angle
        float CamTurnLookAhead;
    };

    // Retail: freelancer.exe, class Archetype::CliSolar.
    class CCliSolarArchetype : public CCliObjArchetype
    {
    public:
        CCliSolarArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const* DoorSound(bool open) const
        {
            return open ? &m_OpenSound : &m_CloseSound;
        }

        // The icon of the nav map.
        char const* ShapeName() const
        {
            return m_ShapeNameText;
        }

    private:
        IDString m_OpenSound;        // open_sound
        IDString m_CloseSound;       // close_sound
        char m_ShapeNameText[32];     // shape_name
        unsigned m_IDsInfo;           // infocard_ids / ids_info
        bool m_AnimatedTextures; // animated_textures
    };

    // The projectile keys. Mines and countermeasures use this class itself.
    // Retail: freelancer.exe, class Archetype::CliProj.
    class CCliProjArchetype : public CCliObjArchetype
    {
    public:
        CCliProjArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        float GetConstEffectDelay() const { return m_ConstEffectDelay; }
        IDString const& GetConstEffect() const { return m_ConstEffect; }
        IDString const& GetOneShotSound() const { return m_OneShotSound; }

    protected:
        float m_ConstEffectDelay;     // const_effect_delay
        IDString m_ConstEffect;
        IDString m_OneShotSound;
    };

    // Retail: freelancer.exe, class Archetype::CliEQAttachedFX.
    class CCliEQAttachedFXArchetype : public CCliObjArchetype
    {
    public:
        CCliEQAttachedFXArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetParticles() const { return m_Particles; }
        bool IsThrottleUsed() const { return m_UseThrottle; }

    private:
        IDString m_Particles;         // "particles"
        bool m_UseThrottle;           // "use_throttle"
    };

    // Inherit keeps the detail levels, which the base class drops.
    // Retail: freelancer.exe, class Archetype::CliAsteroid.
    class CCliAsteroidArchetype : public CCliObjArchetype
    {
    public:
        void Inherit(ICliObj* donor) override;
    };

    // Retail: freelancer.exe, class Archetype::CliDynamicAsteroid.
    class CCliDynamicAsteroidArchetype : public CCliObjArchetype
    {
    public:
        CCliDynamicAsteroidArchetype();

        bool Read(INIReader* reader) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetParticleEffect() const { return m_ParticleEffect; }
        bool HasParticleEffect() const { return m_HasParticleEffect; }

    private:
        IDString m_ParticleEffect;   // "particle_effect"
        bool m_HasParticleEffect;
    };

    // Retail: freelancer.exe, class Archetype::CliEQTractor.
    class CCliTractorArchetype : public CCliObjArchetype
    {
    public:
        CCliTractorArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetOperatingEffect() const { return m_OperatingEffect; }
        IDString const& GetCompleteSound() const { return m_CompleteSound; }
        // Red, green and blue.
        unsigned char const* GetColor() const { return m_Color; }

    private:
        unsigned char m_Color[3];     // "color"
        IDString m_OperatingEffect;   // "operating_effect"
        IDString m_CompleteSound;     // "tractor_complete_snd"
    };

    // Retail: freelancer.exe, class Archetype::CliEQThruster.
    class CCliEQThrusterArchetype : public CCliObjArchetype
    {
    public:
        CCliEQThrusterArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetParticles() const { return m_Particles; }
        CacheString const& GetHPParticles() const { return m_HPParticles; }

    private:
        IDString m_Particles;        // "particles"
        CacheString m_HPParticles;    // "hp_particles"
    };

    // Retail: freelancer.exe, class Archetype::CliEQInternalFX.
    class CCliInternalFXArchetype : public CCliObjArchetype
    {
    public:
        CCliInternalFXArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetUseSound() const { return m_UseSound; }

    private:
        IDString m_UseSound;             // "use_sound"
        float m_InsideSoundCone;           // "inside_sound_cone"
        float m_OutsideSoundCone;          // "outside_sound_cone"
        float m_OutsideConeAttenuation;    // "outside_cone_attenuation"
    };

    // Retail: freelancer.exe, class Archetype::CliEQLight.
    class CCliEQLightArchetype : public CCliObjArchetype
    {
    public:
        CCliEQLightArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        ColorRGB Color;         // "color" / 255
        ColorRGB GlowColor;      // "glow_color" / 255; "color" when the key is missing
        ColorRGB MinColor;       // "min_color" / 255
        float BulbSize;          // "bulb_size"
        float GlowSize;          // "glow_size"
        float AvgDelay;          // "avg_delay"
        float BlinkDuration;     // "blink_duration"
        float Intensity;         // "intensity"
        float FlareConeCos[2];   // "flare_cone": the cosines of value 1 and value 0
        float LightsourceCone;   // "lightsource_cone"
    };

    // Also the effects of munition_hit_effect.
    // Retail: freelancer.exe, class Archetype::CliMunition.
    class CCliMunitionArchetype : public CCliProjArchetype
    {
    public:
        CCliMunitionArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;
        unsigned long Load(int loadMode) override;
        void ReleaseResources() override;

        // An effect of munition_hit_effect, or null.
        EffectArch* PickLiveEffect();

        CacheString const& GetHPTrailParent() const { return m_HPTrailParent; }

    protected:
        void ReleaseLiveEffects();
        void RebuildLiveEffects();

    private:
        CacheString m_HPTrailParent;
        std::vector<unsigned> m_HitEffectIDs;
        std::vector<EffectArch*> m_LiveEffects;
    };

    // Its materials are never applied to the engine.
    // Retail: freelancer.exe, class Archetype::CliEQShield.
    class CCliEQShieldArchetype : public CCliObjArchetype
    {
    public:
        void RealizeMaterials() override;
    };

    // Retail: freelancer.exe, class Archetype::CliEQRepairDroid.
    class CCliRepairDroidArchetype : public CCliObjArchetype
    {
    public:
        CCliRepairDroidArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetActiveEffect() const { return m_ActiveEffect; }

    private:
        IDString m_ActiveEffect;     // "active_effect"
    };

    // Retail: freelancer.exe, class Archetype::CliEQShieldGenerator.
    class CCliShieldGeneratorArchetype : public CCliObjArchetype
    {
    public:
        CCliShieldGeneratorArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;
        void LoadHitEffects() override;
        void ReleaseHitEffects() override;

        // An effect of shield_hit_effects for a hit at this distance, or null.
        EffectArch* PickShieldHitEffect(float distance);

        IDString const& GetCollapseParticle() const { return m_CollapseParticle; }
        IDString const& GetCollapseSound() const { return m_CollapseSound; }
        IDString const& GetRebuiltSound() const { return m_RebuiltSound; }

    private:
        IDString m_CollapseParticle;                       // "shield_collapse_particle"
        IDString m_CollapseSound;                           // "shield_collapse_sound"
        IDString m_RebuiltSound;                            // "shield_rebuilt_sound"
        std::vector<CliDistanceRecord> m_ShieldHitEffects;  // "shield_hit_effects"
    };

    // Mine and countermeasure droppers use this class itself.
    // Retail: freelancer.exe, class Archetype::CliEQLauncher.
    class CCliLauncherArchetype : public CCliObjArchetype
    {
    public:
        CCliLauncherArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;
        unsigned long Load(int loadMode) override;

        IDString FlashParticle;     // "flash_particle_name"
        float FlashRadius;           // "flash_radius"

        unsigned LightAnimLength;

        char LightAnim[0x20];       // "light_anim"
        IDString DryFireSound;      // "dry_fire_sound"

    protected:
        // Cuts a name that is too long; null empties it.
        void AssignLightAnim(char const* text);
    };

    // Retail: freelancer.exe, class Archetype::CliEQGun.
    class CCliGunArchetype : public CCliLauncherArchetype
    {
    public:
        CCliGunArchetype();

        bool Read(INIReader* reader) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetTurretSound() const { return m_TurretSound; }

    private:
        IDString m_TurretSound;      // "turret_sound"
    };

    // Retail: freelancer.exe, class Archetype::CliEQEngine.
    class CCliEngineArchetype : public CCliObjArchetype
    {
    public:
        CCliEngineArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        unsigned GetInsideSoundCone() const { return m_InsideSoundCone; }
        unsigned GetOutsideSoundCone() const { return m_OutsideSoundCone; }
        float GetOutsideConeAttenuation() const { return m_OutsideConeAttenuation; }
        IDString const& GetRumbleSound() const { return m_RumbleSound; }
        int const* GetRumblePitchRange() const { return m_RumblePitchRange; }
        int const* GetRumbleAttenRange() const { return m_RumbleAttenRange; }
        IDString const& GetCharacterLoopSound() const { return m_CharacterLoopSound; }
        int const* GetCharacterPitchRange() const { return m_CharacterPitchRange; }
        IDString const& GetFlameEffect() const { return m_FlameEffect; }
        IDString const& GetTrailEffect() const { return m_TrailEffect; }
        IDString const& GetTrailEffectPlayer() const { return m_TrailEffectPlayer; }
        IDString const& GetCruiseDisruptEffect() const { return m_CruiseDisruptEffect; }

        // In the order of the engine's sound emitter slots.
        static IDString CCliEngineArchetype::* const SOUND_CUES[];

    private:
        unsigned m_InsideSoundCone;
        unsigned m_OutsideSoundCone;        // in degrees
        float m_OutsideConeAttenuation;
        IDString m_RumbleSound;
        int m_RumblePitchRange[2];
        int m_RumbleAttenRange[2];
        IDString m_CharacterStartSound;
        IDString m_CharacterLoopSound;
        int m_CharacterPitchRange[2];
        IDString m_EngineKillSound;
        IDString m_CruiseStartSound;
        IDString m_CruiseLoopSound;
        IDString m_CruiseStopSound;
        IDString m_CruiseDisruptSound;
        IDString m_CruiseBackfireSound;
        IDString m_FlameEffect;
        IDString m_TrailEffect;
        IDString m_TrailEffectPlayer;
        IDString m_CruiseDisruptEffect;
    };

    // Retail: freelancer.exe, class Archetype::CliEQTradeLane.
    class CCliTradeLaneArchetype : public CCliObjArchetype
    {
    public:
        CCliTradeLaneArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        void AddEffectRef();
        int ReleaseEffectRef();


        IDString PlayerEnter;        // "tl_player_enter"
        IDString PlayerTravel;       // "tl_player_travel"
        IDString PlayerSplash;       // "tl_player_splash"
        IDString PlayerExit;         // "tl_player_exit"
        IDString PlayerDisrupt;      // "tl_player_disrupt"
        IDString ShipEnter;          // "tl_ship_enter"
        IDString ShipTravel;         // "tl_ship_travel"
        IDString ShipSplash;         // "tl_ship_splash"
        IDString ShipExit;           // "tl_ship_exit"
        IDString ShipDisrupt;        // "tl_ship_disrupt"
        IDString RingActive;         // "tl_ring_active"
        IDString RingShield;         // "tl_ring_shield"
        IDString RingTube;           // "tl_ring_tube"
        IDString RingActiveStart;    // "tl_ring_active_start"
        IDString RingActiveLoop;     // "tl_ring_active_loop"
        IDString RingActiveEnd;      // "tl_ring_active_end"
        float SecsBeforeEnter;
        float SecsBeforeExit;
        float SecsBeforeSplash;
        float ActivationStart;
        float ActivationEnd;
        float SpinAccel;
        float SpinMax;
        int EffectRefCount;
        enum { EFFECT_COUNT = 5 };
        EffectArch* Effects[EFFECT_COUNT];      // from AddEffectRef: the player's effect, else the ship's
    };

    class CCliObjFactoryArchetype final : public ICliObjFactory
    {
    public:
        void Create(int typeID, ICliObj** out) override;
    };

    extern CCliObjFactoryArchetype g_CliObjFactory;

    // deferApply leaves the materials to RealizeMaterials.
    bool CliObjPreloadMaterials(ICliObj* companion, bool deferApply);

    // For a trade lane. The first reference finds the five effects.
    void CliTradeLaneAddEffectRef(ICliObj* companion);
    // The last release drops the effects. Returns the remaining count.
    int CliTradeLaneReleaseEffectRef(ICliObj* companion);

    // An effect of surface_hit_effects for a hit at this distance, or null.
    EffectArch* CliObjPickDistanceRecord(ICliObj* companion, float distance);
    // An effect of shield_hit_effects for a hit at this distance, or null.
    EffectArch* CliShieldGeneratorPickHitEffect(ICliObj* companion, float distance);
    // An effect of munition_hit_effect, or null.
    EffectArch* CliMunitionPickLiveEffect(ICliObj* companion);
    // companion must belong to a ship.
    IDString const* CliShipBayDoorSound(ICliObj* companion, bool open);
    // companion must belong to a solar.
    IDString const* CliSolarDoorSound(ICliObj* companion, bool open);
    // companion must belong to an engine.
    IDString const* CliEngineFlameEffect(ICliObj* companion);
    IDString const* CliEngineRumbleSound(ICliObj* companion);
    IDString const* CliEngineCharacterLoopSound(ICliObj* companion);

    // companion must belong to a projectile, mine or countermeasure.
    IDString const* CliProjConstEffect(ICliObj* companion);
    float CliProjConstEffectDelay(ICliObj* companion);
    // companion must belong to a munition. "" without the key.
    char const* CliMunitionHPTrailParent(ICliObj* companion);
    // companion must belong to a dynamic asteroid.
    bool CliDynamicAsteroidHasParticleEffect(ICliObj* companion);
    IDString const* CliDynamicAsteroidParticleEffect(ICliObj* companion);

    // Loads the companions of the mounted external equipment.
    void LoadMountedEquipmentCompanions(EquipDescVector const* items, int loadMode);
    // Also the materials of its direct children.
    void HookUpInstanceTreeMaterials(long engineIndex);
}
