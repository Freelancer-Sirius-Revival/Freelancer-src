// CSolar: a station, planet, sun, gate or ring.
//
// Retail: Common.dll, class CSolar.

#pragma once

#include "Common/EqObj.h"

struct COMMON_API CSolar : public CEqObj
{
public:
    explicit CSolar(Class objectClass = CLASS_SOLAR);
    virtual ~CSolar();

    CSolar& operator=(CSolar const&) = delete;

    Archetype::CSolarArchetype const* Solararch() const;  // retail: solararch

    // "anim": the names of animations that always run, from the StringCache.
    struct CreateParms : public CEqObj::CreateParms
    {
        std::list<char const*> ContinualAnims;
    };

    // Hides CEqObj::Init.
    void Init(CreateParms const& parms);  // retail: init

    virtual void CachePhysicalProps() override;  // retail: cache_physical_props
    virtual float GetMass() const override;  // retail: get_mass
    // The spin of a planet, moon or sun, in world space.
    virtual Vector GetAngularVelocity() const override;  // retail: get_angular_velocity
    // Always 0.
    virtual Vector GetVelocity() const override;  // retail: get_velocity
    virtual void FlushAnimations() override;  // retail: flush_animations

    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // on opens or closes a gate; the index must be 0. A ring always reports a change.
    virtual ObjActivateResult Activate(bool on, unsigned dockIndex) override;  // retail: activate
    // One value for a gate; false for a ring.
    // retail: get_activate_state
    virtual bool GetActivateState(std::vector<bool>& outStates) override;

    // Reads an [Object] section. Returns false if it is not valid.
    static bool __cdecl ReadObj(INIReader& reader, Archetype::CSolarArchetype*& outArch, CreateParms& outParms);

    // 1 inside the atmosphere, 0 at its edge and outside.
    float GetAtmosphereImmersion(Vector const& pos) const;  // retail: get_atmosphere_immersion

    bool IsPlanetary() const;  // retail: is_planetary
    // Also true for an object without type bits.
    bool IsSystemGate() const;  // retail: is_system_gate
    bool IsWaypoint() const;  // retail: is_waypoint
    bool IsLaneRing() const;  // retail: is_lane_ring
    bool IsDestructible() const;  // retail: is_destructible
    bool IsDynamic() const;  // retail: is_dynamic

    float GetAtmosphereRange() const;  // retail: get_atmosphere_range
    IDString const& GetLoadout() const;  // retail: get_loadout
    WorldObjectID GetPrevTradeRing() const;  // retail: get_prev_trade_ring
    WorldObjectID GetNextTradeRing() const;  // retail: get_next_trade_ring
    IDString const& GetParentNickname() const;
    StarSystemID GetDestSystem() const;  // retail: get_dest_system
    IDString const& GetDestGate() const;  // retail: get_dest_gate
    unsigned char GetVisitValue() const;
    void SetVisitValue(unsigned char newValue);
    unsigned int GetTradelaneSpaceName() const;  // retail: get_tradelane_space_name
    IDString const& GetNickname() const { return m_Nickname; }

private:
    // The nickname of the object, not of the archetype.
    IDString m_Nickname;
    bool m_Destructible;
    bool m_Dynamic;
    float m_AtmosphereRange;
    IDString m_Loadout;
    StarSystemID m_DestSystem;
    IDString m_DestGate;

    // The gate moves 4 -> 0 -> 1 to open and 1 -> 2 -> 3 -> 4 to close. See UpdateSystemGate.
    unsigned char m_GateAnimDirection; // 1 for opening
    AnimScriptRef m_GateAnim;
    int m_GateAnimState;                // 4 is closed
    float m_GateAnimTimer;             // seconds, up while it opens, down before it closes
    std::list<AnimScriptRef> m_ContinualAnims;

    WorldObjectID m_PrevRing;
    WorldObjectID m_NextRing;
    unsigned m_TradelaneSpaceNameID;
    unsigned char m_VisitValue;
    IDString m_ParentNickname;

protected:
    // Only the angular velocity is applied: solars do not move.
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity) override;
    // Starts the animation of a gate.
    void ConfigureSystemGate(char const* animName);  // retail: configure_system_gate
    void UpdateSystemGate(float dt);  // retail: update_system_gate
    // Also makes trade lane equipment, but no engine.
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype const* arch,
                                bool missionFlag) override;

    // Starts an animation that always runs.
    void InitContinualAnim(char const* animName);  // retail: init_continual_anim
};
