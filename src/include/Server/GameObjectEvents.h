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
    bool Protect = false;       // against damage by NPCs and the world
    bool FromPlayers = false;   // against damage by players
    float MaxHPLoss = 1.0f;     // the part of the maximum hit points that can still be lost
};

// The argument of DamageSubObj.
struct SubObjDamage
{
    WorldObjectID InflictorID;
    unsigned short SubObjID;
    float Damage;
};

// The argument of MunitionHit.
struct MunitionImpact
{
    const Archetype::CMunitionArchetype* Munition;
    unsigned short SubObjID;
    Vector HitPos;
};

// The argument of ExplosionHit.
struct ExplosionDamageEvent
{
    WorldObjectID ExplodingObjID;
    WorldObjectID InflictorID;
    DamageCause Cause;
    Vector Position;
    const Archetype::Explosion* ExplosionArch;
    // Objects of this PhySys collision group are left out, without regard to case. Can be null.
    const char* SkipCollisionGroup;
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
struct LootRecord
{
    WorldObjectID ID = NO_OBJECT_ID;                           // without the flag bits
    const Archetype::CEquipmentArchetype* Arch = nullptr;      // of the loot object
    float HitPts = 0.0f;
    // Of the contents; Arch itself unless it is a cargo pod.
    const Archetype::CEquipmentArchetype* ContentsArch = nullptr;
    float ContentsHitPts = 0.0f;
    int Count = 0;
    GameClientID MarkForPlayer = NO_CLIENT_ID;       // the player for whom it is marked, 0 for none
    // Replaces the name of the loot. 0 for none.
    unsigned int NameID = 0;
    Vector Velocity = {};
    Vector Position = {};
    Matrix Orientation = {};
    Vector AngularVelocity = {};
    bool CanAITractor = true;                        // AI ships may tractor it in
    bool Mission = false;                            // mission cargo
};

// OBJECT_DESTROYED. SpaceSupport can change DroppedEquip; the object then drops what is left in
// it. In a jump only ObjID is set.
struct ObjectDestroyedMessage
{
    WorldObjectID ObjID = NO_OBJECT_ID;
    WorldObjectID KillerID = NO_OBJECT_ID;
    StarSystemID SystemID = NO_SYSTEM_ID;    // 0 during a jump
    GameClientID OwnerPlayer = NO_CLIENT_ID; // 0 for loot
    DestroyType Kind = DESTROY_VANISH;
    Vector Position = {};
    // Only filled for DESTROY_FUSE; empty for loot.
    std::vector<EquipDesc> DroppedEquip;
};

// OBJECT_DAMAGED: the hit points of a part have changed. An indestructible solar that is hit
// sends it with no damage and RelativeHealth 1.
struct ObjectDamagedMessage
{
    WorldObjectID ObjID;
    StarSystemID SystemID;
    WorldObjectID InflictorID;
    EquipType DamagedEquipType;                    // EQUIP_TYPE_POWER for the power plant, EQUIP_TYPE_NONE
                                                   // when the part is not equipment
    // SUBOBJ_ID_NONE when the part is not a collision group. The original has the type of the group.
    unsigned short CollisionGroupID;
    DamageCause Cause;
    float Damage;                            // the hit points lost
    float RelativeDamage;                    // the part of the maximum hit points
    float RelativeHealth;                    // the part of the maximum hit points that is left
};

// EQUIP_DROP_LOOT: equipment is about to become loot. The receiver can change Desc; the changed
// equipment is dropped.
struct EquipDropLootMessage
{
    StarSystemID SystemID = NO_SYSTEM_ID;
    WorldObjectID InflictorID = NO_OBJECT_ID;
    WorldObjectID ObjID = NO_OBJECT_ID;
    DamageCause Cause = DamageCause::UNKNOWN;
    EquipDesc Desc;
};

// DEATH_FUSE_LIT: the first death fuse of an object is lit. The receiver can set Lifetime.
struct DeathFuseLitMessage
{
    StarSystemID SystemID;
    WorldObjectID ObjID;
    unsigned int ObjType;
    float Lifetime;                          // 0 when sent
};

// LOOT_ACQUIRED: a ship has tractored in loot.
struct LootAcquiredMessage
{
    WorldObjectID LootID;
    WorldObjectID ShipID;
    unsigned short SubObjID;      // the id of the new cargo
    TradeGoodID GoodID;
    unsigned int Count;           // the amount taken
};
