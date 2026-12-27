// The records of pub::SpaceObj for Create, CreateSolar, CreateLoot and related functions.
//
// Retail: Server.dll, pub::SpaceObj.

#pragma once

#include "Math/Math3D.h"
#include "Common/MetaList.h"
#include "Common/Costume.h"
#include "Common/EquipDesc.h"
#include "Common/IDTypes.h"
#include "Common/PubTypes.h"
#include "Exports.h"

// How an object ends. DESTROY_VANISH removes it without an effect (expired or out of range).
// DESTROY_FUSE kills it, with the explosion and the loot. DESTROY_TRACTORED is for loot that was
// tractored in; the client shows the tractored_explosion.
enum DestroyType
{
    DESTROY_VANISH = 0,
    DESTROY_FUSE = 1,
    DESTROY_TRACTORED = 2,
};

// The result of ActivateEquipment.
enum EquipmentRtype // retail: EQUIPMENT_RTYPE
{
    EQUIPMENT_RTYPE_OK = 0,
    EQUIPMENT_RTYPE_INVALID = -1,
    EQUIPMENT_RTYPE_NOT_FOUND = -2,
    EQUIPMENT_RTYPE_ERROR = -4,
    EQUIPMENT_RTYPE_BAD_TYPE = -5,
};

namespace pub
{
namespace SpaceObj
{

// One entry of ShipInfo::Cargo.
struct CargoDesc
{
    TradeGoodID GoodID;
    unsigned int Count;
};

// The argument of pub::SpaceObj::Create.
struct ShipInfo
{
    // The controller must exist.
    ContentControllerID ControllerID;
    StarSystemID SystemID;
    GameArchetypeID ShipArchID;
    Vector Position;
    Vector AngularVelocity;
    Vector Velocity;
    Matrix Orientation;
    // 0 uses the name of the affiliation.
    unsigned int GroupNameID;
    unsigned int LoadoutID;
    COwnerList<CargoDesc> Cargo;
    // The space costume. Only CostumeAccessoryCount accessories are valid.
    unsigned int CostumeHead;
    unsigned int CostumeBody;
    unsigned int CostumeLeftHand;
    unsigned int CostumeRightHand;
    unsigned int CostumeAccessory[COSTUME_ACCESSORY_CAPACITY];
    int CostumeAccessoryCount;
    int VibeHandle;
    VoiceProfileID VoiceID;
    UniverseBaseID DockingBaseID;
    int HitPts;
    // This player gets the ship marked, as with pub::Player::MarkObj. 0 for none.
    GameClientID MarkPlayerID;
    unsigned int ReputationRank;
};

// The argument of pub::SpaceObj::CreateSolar.
struct SolarInfo
{
    // The controller of the mission; not read.
    ContentControllerID ControllerID;
    GameArchetypeID SolarArchID;
    StarSystemID SystemID;
    Vector Position;
    Matrix Orientation;
    unsigned int LoadoutID;
    unsigned int CostumeHead;
    unsigned int CostumeBody;
    unsigned int CostumeLeftHand;
    unsigned int CostumeRightHand;
    unsigned int CostumeAccessory[COSTUME_ACCESSORY_CAPACITY];
    int CostumeAccessoryCount;
    int VibeHandle;
    VoiceProfileID VoiceID;
    UniverseBaseID DockingBaseID;
    unsigned char VisitValue;
    int HitPts;
    // Must not be empty (PUB_RESULT_INVALID_ARGUMENT). The function does not test the length.
    char Nickname[0x44];
    // This player gets the solar marked, as with pub::Player::MarkObj. 0 for none.
    GameClientID MarkPlayerID;
};

// The argument of pub::SpaceObj::CreateLoot.
struct LootInfo
{
    StarSystemID SystemID;          // an unknown one gives PUB_RESULT_INVALID_ARGUMENT
    GameArchetypeID EquipArchID;    // the contents; the container follows from it
    unsigned int NameID;
    WorldObjectID OwnerObjID;       // the object that dropped it
    Vector Velocity;
    Vector Position;
    Matrix Orientation;
    Vector AngularVelocity;
    unsigned int Units;
    float HitPtsScale;              // the part of the maximum hit points
    bool CanAITractor;
    bool Mission;
    GameClientID MarkForPlayer;     // the player for whom it is marked, 0 for none
};

// namespace pub.

// What ActivateEquipment does. The names are those of the decomp.
enum EQInfoType : unsigned int
{
    EQINFO_TYPE_CRUISE = 0,          // turns the cruise engine on or off
    EQINFO_TYPE_SCAN_CARGO = 1,
    EQINFO_TYPE_CLOAK = 2,           // the first cloak
    EQINFO_TYPE_DOCKING_LIGHTS = 3,  // all docking lights
};
struct EQInfo
{
    EQInfoType Type = EQINFO_TYPE_CRUISE;
    bool On = false;                // for the cloak and the docking lights
    unsigned int Count = 0;         // must be 1 for the cruise engine
    // Scan: the object to scan. 0 does nothing; an unknown object gives EQUIPMENT_RTYPE_BAD_TYPE.
    WorldObjectID TargetObjID = NO_OBJECT_ID;
    // Scan: gets the cargo.
    EquipDescVector CargoOut;
};

SERVER_API EquipmentRtype __cdecl ActivateEquipment(WorldObjectID const& objID, EQInfo* info);

// One docking sphere of an object.
struct TerminalInfo
{
    char Name[0x20];                // at most 31 characters
    TerminalType Type;
};

SERVER_API int __cdecl GetTerminalInfo(const WorldObjectID& objID, int index, TerminalInfo& outInfo);

// Where GetEmptyPos tries: on a circle around the base transform in one of its planes, or in a
// box.
enum PosSelectionType
{
    POS_SEL_XY_PLANE = 0,
    POS_SEL_YZ_PLANE = 1,
    POS_SEL_XZ_PLANE = 2,
    POS_SEL_3D_VOLUME = 3,
};

// Tries random offsets from the base transform. The radius doubles after ten collisions.
SERVER_API int __cdecl GetEmptyPos(const StarSystemID& systemIDRef, const Transform& baseTransform,
                                   const float& startRadius, const float& clearance,
                                   const PosSelectionType& selectionType, Vector& outPos);

// Tests the atmospheres of planets too.
SERVER_API int __cdecl IsPosEmpty(const StarSystemID& systemIDRef, const Vector& pos,
                                  const float& radius, bool& outEmpty);

SERVER_API int __cdecl Create(WorldObjectID& outID, ShipInfo const& info);

SERVER_API int __cdecl CreateSolar(WorldObjectID& outID, SolarInfo const& info);

SERVER_API int __cdecl CreateLoot(WorldObjectID& outID, LootInfo const& info);

SERVER_API int __cdecl GetHealth(const WorldObjectID& objIDRef, float& outCurrent, float& outMax);

// An object that is between two systems is destroyed, but the result is PUB_RESULT_NOT_FOUND.
SERVER_API int __cdecl Destroy(WorldObjectID objID, DestroyType type);

} // namespace SpaceObj
} // namespace pub
