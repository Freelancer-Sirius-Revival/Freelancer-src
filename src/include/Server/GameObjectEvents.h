// The arguments of the virtual functions of CSrvGameObject and CSrvEqObj, and the controller
// messages about objects.
//
// Retail: Server.dll.

#pragma once

#include <cstddef>
#include <list>
#include <vector>

#include "Common/Equip.h"
#include "Common/Explosion.h"
#include "Common/Archetype.h"
// Uses the instantiation of std::vector<unsigned short> in Common.dll.
#include "Common/Fuse.h"
#include "Server/SpaceObjInfo.h"

class CSrvGameObject;
enum InvincibilityReason : int;  // IServerTypes.h

// The argument of SetInvincible. An object keeps one entry for each reason and is as invincible
// as all of them together; the smallest MaxHPLoss counts.
struct Invincibility
{
    InvincibilityReason Type;   // the key of the entry
    bool Protect;               // against damage by NPCs and the world
    bool FromPlayers;           // against damage by players
    float MaxHPLoss;            // the part of the maximum hit points that can still be lost
};

// The argument of DamageSubObj.
struct SubObjDamage
{
    unsigned int InflictorID;
    unsigned short SubObjID;
    float Damage;
};

// The argument of MunitionHit.
struct MunitionImpact
{
    Archetype::CMunitionArchetype const* Munition;
    unsigned short SubObjID;
    Vector HitPos;
};

// The argument of ExplosionHit.
struct ExplosionDamageEvent
{
    unsigned int ExplodingObjID;
    unsigned int InflictorID;
    DamageCause Cause;
    Vector Position;
    Archetype::Explosion const* ExplosionArch;
    // Objects of this PhySys collision group are left out, without regard to case. Can be null.
    char const* SkipCollisionGroup;
};

// The argument of OnCollision. Each of the two objects gets its own record.
struct CollisionEvent
{
    unsigned short SubObjID;
    CSrvGameObject* Other;
    unsigned short OtherSubObjID;
    Vector Point;                            // the same for both objects
    Vector SurfaceNormal;                    // opposite signs for the two objects
    Vector RelativeVelocity;                 // opposite signs for the two objects
};

// One loot object to create, for CStarSystem::CreateLoot.
struct FLootRecord
{
    unsigned int ID;                                 // without the flag bits
    Archetype::CEquipmentArchetype const* Arch;                // of the loot object
    float HitPts;
    Archetype::CEquipmentArchetype const* ContentsArch;        // of the contents; Arch itself unless it is
                                                               // a cargo pod
    float ContentsHitPts;
    int Count;
    unsigned int MarkForPlayer;                      // the player for whom it is marked, 0 for none
    // Replaces the name of the loot. 0 for none.
    unsigned int NameID;
    Vector Velocity;
    Vector Position;
    Matrix Orientation;
    Vector AngularVelocity;
    bool CanAITractor;                               // AI ships may tractor it in
    bool Mission;                                    // mission cargo
};

// OBJECT_DESTROYED. SpaceSupport can change DroppedEquip; the object then drops what is left in
// it. In a jump only ObjID is set.
struct ObjectDestroyedMessage
{
    unsigned int ObjID;
    unsigned int KillerID;
    unsigned int SystemID;                   // 0 during a jump
    unsigned int OwnerPlayer;                // 0 for loot
    DestroyType Kind;
    Vector Position;
    // Only filled for DESTROY_FUSE; empty for loot.
    std::vector<EquipDesc> DroppedEquip;
};

// OBJECT_DAMAGED: the hit points of a part have changed. An indestructible solar that is hit
// sends it with no damage and RelativeHealth 1.
struct ObjectDamagedMessage
{
    unsigned int ObjID;
    unsigned int SystemID;
    unsigned int InflictorID;
    EquipType DamagedEquipType;                    // EQUIP_TYPE_POWER for the power plant, EQUIP_TYPE_NONE
                                                   // when the part is not equipment
    // GROUP_TYPE_NONE when the part is not a collision group.
    Archetype::CollisionGroup::GroupType CollisionGroupType;
    DamageCause Cause;
    float Damage;                            // the hit points lost
    float RelativeDamage;                    // the part of the maximum hit points
    float RelativeHealth;                    // the part of the maximum hit points that is left
};

// EQUIP_DROP_LOOT: equipment is about to become loot. The receiver can change Desc; the changed
// equipment is dropped.
struct EquipDropLootMessage
{
    unsigned int SystemID;
    unsigned int InflictorID;
    unsigned int ObjID;
    DamageCause Cause;
    EquipDesc Desc;
};

// DEATH_FUSE_LIT: the first death fuse of an object is lit. The receiver can set Lifetime.
struct DeathFuseLitMessage
{
    unsigned int SystemID;
    unsigned int ObjID;
    unsigned int ObjType;
    float Lifetime;                          // 0 when sent
};

// LOOT_ACQUIRED: a ship has tractored in loot. Field_0x0a is not set.
struct LootAcquiredMessage
{
    unsigned int LootID;
    unsigned int ShipID;
    unsigned short SubObjID;      // the id of the new cargo
    unsigned short Field_0x0a;
    unsigned int GoodID;
    unsigned int Count;           // the amount taken
};
