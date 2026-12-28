// The CREATE* records that Server.dll hands to IClient, and the functions that fill them.
//
// Retail: Server.dll, class CShipCreateInfo and its siblings.

#pragma once

// Server.dll, rpclocal.dll and freelancer.exe pass these records between each other, so all of
// them must be built with this header. There must be no second declaration.

#include <list>

#include "Common/Object.h"
#include "Common/DamageList.h"
#include "Common/Costume.h"
#include "Common/EquipDesc.h"
#include "Common/FLIDMaker.h"
#include "Common/PhySys.h"
#include "Common/Reputation.h"

struct CLoot;        // Loot.h
struct CProjectile;  // Projectile.h
struct CGuided;      // Projectile.h
struct CShip;        // Ship.h

// The common part of the create records of ships and solars.
constexpr int CREATE_HIT_PTS_USE_MAX = -1;

struct CEqObjCreateInfo
{
    CEqObjCreateInfo()
        : ObjID(NO_OBJECT_ID)
        , ArchetypeNickname(NO_ARCHETYPE_ID)
        , DockingBaseID(NO_BASE_ID)
        , VibeHandle(NO_VIBE_ID)
        , CostumeHead(0)
        , CostumeBody(0)
        , CostumeLeftHand(0)
        , CostumeRightHand(0)
        , CostumeAccessoryCount(0)
        , VoiceID(NO_VOICE_ID)
        , HitPts(CREATE_HIT_PTS_USE_MAX)
        , LoadoutID(0)
        , MarkedBy(false)
    {
        for (int index = 0; index < (int)COSTUME_ACCESSORY_CAPACITY; ++index)
            CostumeAccessory[index] = 0;
        Position = {0.0f, 0.0f, 0.0f};
        Orientation = {0.0f, 0.0f, 0.0f, 0.0f};
    }

    CEqObjCreateInfo(CEqObjCreateInfo const& other) = default;
    CEqObjCreateInfo& operator=(CEqObjCreateInfo const&) = delete;

    // Does not reset HitPts, the costume, Position, Orientation and the cause and inflictor of
    // Damage.
    virtual void Clear()
    {
        ObjID = NO_OBJECT_ID;
        ArchetypeNickname = NO_ARCHETYPE_ID;
        DockingBaseID = NO_BASE_ID;
        VoiceID = NO_VOICE_ID;
        LoadoutID = 0;
        MarkedBy = false;
        VibeHandle = NO_VIBE_ID;
        Equipment.Clear();
        CollisionGroups.clear();
        // Count is the size of the list and must agree with it.
        Damage.Entries.clear();
        Damage.Count = 0;
    }

    WorldObjectID ObjID;
    GameArchetypeID ArchetypeNickname;  // the id of the archetype
    UniverseBaseID DockingBaseID;
    int VibeHandle;                     // the reputation vibe
    // The space costume. Only CostumeAccessoryCount accessories are valid.
    unsigned int CostumeHead;
    unsigned int CostumeBody;
    unsigned int CostumeLeftHand;
    unsigned int CostumeRightHand;
    unsigned int CostumeAccessory[COSTUME_ACCESSORY_CAPACITY];
    int CostumeAccessoryCount;
    VoiceProfileID VoiceID;
    Vector Position;
    // A unit quaternion; it is sent with 8 bits per component.
    Quaternion Orientation;
    // Sent as a float.
    int HitPts;                         // CREATE_HIT_PTS_USE_MAX for the maximum
    unsigned int LoadoutID;            // 0
    EquipDescVector Equipment;
    std::list<CollisionGroupDesc> CollisionGroups;
    DamageList Damage;
    // Marked for the receiving player.
    bool MarkedBy;
};

// The record of FLPACKET_SERVER_CREATESHIP.
struct CShipCreateInfo : CEqObjCreateInfo
{
    CShipCreateInfo()
        : OwnerPlayer(NO_CLIENT_ID)
        , GroupNameID(0)
        , ReputationRank(0)
        , Throttle(0.0f)
        , PlayerVibeHandle(NO_VIBE_ID)
        , GroupID(NO_PLAYER_GROUP_ID)
        , UsingTradelane(false)
    {
        Velocity = {0.0f, 0.0f, 0.0f};
        AngularVelocity = {0.0f, 0.0f, 0.0f};
    }

    // Does not reset Velocity and AngularVelocity.
    virtual void Clear() override
    {
        CEqObjCreateInfo::Clear();
        OwnerPlayer = NO_CLIENT_ID;
        GroupNameID = 0;
        ReputationRank = 0;
        Throttle = 0.0f;
        GroupID = NO_PLAYER_GROUP_ID;
        PlayerVibeHandle = NO_VIBE_ID;
        UsingTradelane = false;
    }

    GameClientID OwnerPlayer;      // the player, 0 for an NPC
    // Only the low 16 bits are sent.
    unsigned int GroupNameID;
    // Only the low 8 bits are sent.
    unsigned int ReputationRank;
    Vector Velocity;
    Vector AngularVelocity;
    // Sent with 8 bits.
    float Throttle;
    // The vibe of the receiving player. The sender needs it for the attitude; it is not sent.
    int PlayerVibeHandle;
    // Only the low 16 bits are sent.
    PlayerGroupID GroupID;      // the player group
    bool UsingTradelane;
};

// The argument of CStarSystem::CreateShip. The members behind the CShipCreateInfo are used only
// there.
struct CShipCreateRequest : CShipCreateInfo
{
    SubObjectID::EquipIDMaker EquipIDs;
    void const* EquipStateData = nullptr;
    GameClientID MarkPlayerID = NO_CLIENT_ID;
};

// The record of FLPACKET_SERVER_CREATESOLAR.
//
// The last three members are passed from pub::SpaceObj::CreateSolar to CStarSystem::CreateSolar
// and are not sent.
struct CSolarCreateInfo : CEqObjCreateInfo
{
    CSolarCreateInfo()
        : Dynamic(false)
        , Destructible(false)
        , PlayerVibeHandle(NO_VIBE_ID)
    {
    }

    bool Dynamic;
    bool Destructible;
    // The vibe of the receiving player, as in CShipCreateInfo.
    int PlayerVibeHandle;
    unsigned char VisitValue = 0;
    IDString NicknameSrc = {};
    GameClientID MarkPlayerID = NO_CLIENT_ID;
};

// Flat records for loot, mines, countermeasures and guided munitions.

// One loot object of a ServerCreateLootRequest.
struct ServerLootDesc
{
    WorldObjectID LootID;
    GameArchetypeID ContentsNickname; // the archetype of the contents
    float ContentsHitPts;
    unsigned int Units;
    GameArchetypeID ContainerNickname; // the archetype of the container
    float HitPts;
    // Only set when the loot has another name than its contents.
    unsigned int NameOverride;
    Vector Position;
    Quaternion Orientation;
    Vector Velocity;
    bool Temporary;
    // Marked for the receiving player.
    bool MarkedBy;

    // Sets the start values, but not the position, orientation and velocity. There is no constructor.
    void Init();
};

// How the loot came about. The client plays the jettison sound only for LOOT_CREATE_JETTISONED.
enum LootCreateKind : unsigned int
{
    LOOT_CREATE_JETTISONED = 1,  // cargo that a ship has jettisoned
    LOOT_CREATE_DROPPED = 2,     // cargo and equipment that an object drops, or a split stack
    LOOT_CREATE_MINED = 3,       // mined from an asteroid
    LOOT_CREATE_SCRIPTED = 4,    // pub::SpaceObj::CreateLoot
    LOOT_CREATE_EXISTING = 5,    // existing loot that a player sees from now on
};

// The argument of SendServerCreateLoot.
struct ServerCreateLootRequest
{
    WorldObjectID OwnerID;
    LootCreateKind Kind;
    ServerLootDesc* Items;
    unsigned char Count;              // entries of Items
};

// The argument of SendServerCreateCounter and SendServerCreateMine.
struct ServerCreateProjectileInfo
{
    WorldObjectID ObjID;
    GameArchetypeID ArchetypeNickname;
    WorldObjectID OwnerID;
    unsigned short SubObjID;          // SUBOBJ_ID_NONE
    Vector Position;
    Quaternion Orientation;
    Vector Velocity;
    Vector AngularVelocity;           // 0 for a player who sees the object later
    GameClientID OwnerPlayer;          // 0
};

// The argument of SendServerCreateGuided.
struct ServerCreateGuidedInfo
{
    WorldObjectID ObjID;
    Vector Position;
    Quaternion Orientation;
    WorldObjectID TargetID;           // 0 without a target
    unsigned short TargetSubObjID;
    GameArchetypeID ArchetypeNickname;
    GameClientID OwnerPlayer;          // 0
    WorldObjectID OwnerID;
    unsigned short SubObjID;          // SUBOBJ_ID_NONE
};

void __cdecl CShipCreateInfoFill(CShipCreateInfo* info, CShip* ship);

void __cdecl CSolarCreateInfoFill(CSolarCreateInfo* info, CSolar* solar);

void __cdecl ServerLootDescFill(ServerLootDesc* desc, CLoot* loot);

// For mines and countermeasures.
void __cdecl ServerCreateProjectileInfoFill(ServerCreateProjectileInfo* info,
                                             CProjectile const* projectile);

void __cdecl ServerCreateGuidedInfoFill(ServerCreateGuidedInfo* info, CGuided const* guided);
