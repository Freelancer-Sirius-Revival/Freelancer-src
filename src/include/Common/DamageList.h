// The damage of a hit or an explosion.
//
// Retail: Common.dll, classes DamageEntry and DamageList.

#pragma once

#include "Common/Exports.h"
#include "Common/IDTypes.h"

#include <list>

// The cause of damage. Causes below DAMAGE_CAUSE_WORLD_END are hits: a burning death fuse and the
// invincibility of an object block only these.
//   GUIDED_HIT        a missile hits
//   MISSILE_TORPEDO   the explosion of a missile
//   CRUISE_DISRUPTER  the explosion of a cruise disruptor; ends cruise
//   EXPLOSION         of a counter-measure, a fuse or loot
//   ZONE_DAMAGE       a zone that damages ships
//   SHIELD_BATTERY    raises the hit points of a shield
//   LOOT_DECAY        the lifetime of loot or equipment ends
//   INITIAL_SYNC      the state of an object for a player who enters the system
//   WEAPON_RECOVERY   disabled weapons work again after 60 seconds
enum class DamageCause : int
{
    UNKNOWN = 0,
    COLLISION = 1,
    GUN = 2,
    GUIDED_HIT = 3,
    EXPLOSION = 4,
    MISSILE_TORPEDO = 5,
    CRUISE_DISRUPTER = 6,
    MINE = 7,
    ZONE_DAMAGE = 8,
    REPAIR_DROID = 0x11,
    REPAIR_KIT = 0x12,
    SHIELD_BATTERY = 0x13,
    LOOT_DECAY = 0x14,
    FUSE = 0x15,
    CARGO_POD_JETTISON = 0x16,
    DRAIN_SHIELDS = 0x17,
    PENDING = 0x18,
    INITIAL_SYNC = 0x19,
    WEAPON_RECOVERY = 0x1a,
    DUMMY_DISRUPTER = 0xC0,
};

const int DAMAGE_CAUSE_WORLD_END = 0x10;

// The hit points left and the fate of one part. operator< and operator> compare only SubObjID.
struct COMMON_API DamageEntry
{
    enum class SubObjFate : int
    {
        NONE = 0,
        DESTROYED = 1,
        SEPARATED = 2,
        DISAPPEAR = 3,
        LOOT = 4,
        // "fate = loot" of a destroy_hp_attachment fuse: as LOOT, but without the message
        // EQUIP_DROP_LOOT.
        FUSE_LOOT = 5,
    };

    DamageEntry();

    bool operator==(const DamageEntry& other) const;
    bool operator!=(const DamageEntry& other) const;
    bool operator<(const DamageEntry& other) const;
    bool operator>(const DamageEntry& other) const;

    unsigned short SubObjID;
    float HitPts;              // -1 by default
    SubObjFate Fate;
};

// Exported by Common.dll (DamageList.cpp). This must come before the first use of the class.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<DamageEntry>;
#endif

// One entry for each part. AddDamageEntry keeps the lower hit points and the higher fate of two
// entries. Destroyed is true if the hull has no hit points left.
struct COMMON_API DamageList
{
    DamageList();
    ~DamageList();

    // retail: add_damage_entry
    void AddDamageEntry(unsigned short subObjID, float hitPts, DamageEntry::SubObjFate fate);
    // Stores the hit points of a repaired part, also over a lower value of the list.
    void AddRepairEntry(unsigned short subObjID, float hitPts);
    // -1 without an entry.
    float GetHitPtsLeft(unsigned short subObjID) const;  // retail: get_hit_pts_left
    DamageCause GetCause() const;  // retail: get_cause
    void SetCause(DamageCause cause);  // retail: set_cause
    WorldObjectID GetInflictorID() const;  // retail: get_inflictor_id
    void SetInflictorID(WorldObjectID id);  // retail: set_inflictor_id
    GameClientID GetInflictorOwnerPlayer() const;  // retail: get_inflictor_owner_player
    void SetInflictorOwnerPlayer(GameClientID player);  // retail: set_inflictor_owner_player
    bool IsDestroyed() const;  // retail: is_destroyed
    void SetDestroyed(bool destroyed);  // retail: set_destroyed
    bool IsInflictorAPlayer() const;  // retail: is_inflictor_a_player

    static const char* DmgCauseToString(DamageCause cause);

    std::list<DamageEntry> Entries;
    int Count;
    bool Destroyed;
    DamageCause Cause;
    WorldObjectID InflictorID;
    GameClientID InflictorOwner;
};
