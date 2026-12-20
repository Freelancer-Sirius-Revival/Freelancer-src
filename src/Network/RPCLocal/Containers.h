// The containers some packets carry: the equipment record list, the create-object header of
// CREATESHIP and CREATESOLAR, the character-info records and the FmtStr flatten helpers
// (implemented in Containers.cpp).
//
// Retail: rpclocal.dll.

#pragma once

#include "Transport.h"
#include "Payloads.h"
// The CREATESHIP / CREATESOLAR source record, shared with Server.dll and freelancer.exe.
#include "Server/CreateInfo.h"
#include "Server/CharacterSet.h"
#include "RPC/EquipWireRecord.h"

#include <list>
#include <string>

// ===========================================================================
// The equipment list
//
// SETEQUIPMENT, SETCARGO and REMOTEOBJECTCARGOUPDATE (channel 2), REQEQUIPMENT and REQCARGO
// (channel 3), the create-object header and the character-info record carry equipment as a
// list of RPCEquipWireRecord (RPC/EquipWireRecord.h), one record per EquipDesc. The record
// takes ArchID, Count, Health, ID and Equipped; Mission only in CHARACTERINFO; the hardpoint
// name by the HardpointRule of the packet. The receivers apply each record to a default
// EquipDesc through EquipDesc's setters.
// ===========================================================================
class RPCEquipWireList
{
public:
    RPCEquipWireList() = default;
    // Frees every record with its hardpoint name.
    ~RPCEquipWireList();
    RPCEquipWireList(const RPCEquipWireList&) = delete;
    RPCEquipWireList& operator=(const RPCEquipWireList&) = delete;

    // Appends a record of every item of source; with includeEquipped false only the items
    // that are not equipped. Internal items carry no hardpoint name.
    void AddItems(const EquipDescVector& source, bool includeEquipped);
    // Appends a record of every item of source.
    void AddItems(const EquipDescList& source, HardpointRule rule, bool withMission);
    // Appends one EquipDesc per record to dest, in order.
    void ApplyTo(EquipDescList& dest, HardpointRule rule, bool withMission) const;

private:
    void Add(const EquipDesc& item, HardpointRule rule, bool withMission);

    std::list<RPCEquipWireRecord*> m_Records;
};

// ch2 0x3d FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE. The SETEQUIPMENT, SETCARGO, REQEQUIPMENT
// and REQCARGO payloads are the list alone.
struct PayloadServerRemoteObjectCargoUpdate
{
    RPCEquipWireList Equipment;     // the cargo without the equipped items
    // IClient::SendServerRemoteObjectCargoUpdate's flag: Server.dll always passes 1 and
    // freelancer.exe's handler never reads it; its meaning is not known.
    unsigned char Flag = 0;
    unsigned int ObjectID = 0;      // the ship whose cargo is synced
};

// ===========================================================================
// The create-object header (ch2 0x04 CREATESHIP, 0x42 CREATESOLAR)
//
// RPCCreateObjectHeaderWrite copies the fields of the CEqObjCreateInfo that both packets
// share; RPCCreateObjectHeaderRead copies them back. The equipment travels as records (all
// items, internal ones without a hardpoint name), the collision groups and the damage list as
// copies.
// ===========================================================================

// The caller-side record is Server.dll's CEqObjCreateInfo / CShipCreateInfo /
// CSolarCreateInfo (src/include/Server/CreateInfo.h): the sender reads the one Server.dll
// hands to IClient::SendServerCreateSolar / SendServerCreateShip, and the receiver fills a
// local one for freelancer.exe.

// The start of both payloads.
struct RPCCreateObjectWire
{
    unsigned int ObjID = 0;
    unsigned int ArchetypeNickname = 0;
    unsigned int DockingBaseID = 0;
    int VibeGroupID = 0;
    unsigned int CostumeHead = 0;
    unsigned int CostumeBody = 0;
    unsigned int CostumeLeftHand = 0;
    unsigned int CostumeRightHand = 0;
    // CostumeAccessoryCount, cut to 0 .. COSTUME_ACCESSORY_CAPACITY.
    int IDCount = 0;
    unsigned int IDs[COSTUME_ACCESSORY_CAPACITY] = {};
    unsigned int VoiceID = 0;
    float PosX = 0.0f;
    float PosY = 0.0f;
    float PosZ = 0.0f;
    float OrientW = 1.0f;
    float OrientX = 0.0f;
    float OrientY = 0.0f;
    float OrientZ = 0.0f;
    // The record's integer hit points.
    unsigned int HitPts = 0;
    unsigned int LoadoutID = 0;
    RPCEquipWireList Equipment;
    std::list<CollisionGroupDesc> CollisionGroups;
    DamageList Damage;
};

void RPCCreateObjectHeaderWrite(RPCCreateObjectWire& wire, const CEqObjCreateInfo& source);
// Appends the equipment to dest's vector, which must be empty, and replaces its collision and
// damage lists.
void RPCCreateObjectHeaderRead(CEqObjCreateInfo& dest, const RPCCreateObjectWire& wire);

// ---------------------------------------------------------------------------
// ch2 0x42 FLPACKET_SERVER_CREATESOLAR
//
// Destructible and MarkedBy travel in both modes. Only multiplayer sends the names and
// reputation. In single player the receiver ignores the unset Affiliation and Attitude.
//
//   GetAffiliation(VibeGroupID, Affiliation, false)
//   AttitudeTowards(VibeGroupID, the record's attitude target, Attitude)
//   GetName(VibeGroupID, nameA, nameB, &wide)  -- the wide name is DISCARDED here,
//            unlike CREATESHIP which ships it
//   then    the NameA pair = Flatten(nameA), the NameB pair = Flatten(nameB)
//
// and the receiver runs the exact inverse: Unflatten into nameA and nameB, then
// EnsureExists, SetName(VibeGroupID, nameA, nameB, 0), SetAffiliation(VibeGroupID,
// Affiliation, false) and SetAttitudeTowardsPlayer(VibeGroupID, Attitude).
// ---------------------------------------------------------------------------
struct PayloadServerCreateSolar
{
    RPCCreateObjectWire Header;
    unsigned char Destructible;
    unsigned char MarkedBy;
    unsigned int NameASize;
    void* NameABuffer;
    unsigned int NameBSize;
    void* NameBBuffer;
    unsigned int Affiliation;       // Reputation::Vibe::GetAffiliation out
    float Attitude;                 // Reputation::Vibe::AttitudeTowards out
};

// ---------------------------------------------------------------------------
// ch2 0x04 FLPACKET_SERVER_CREATESHIP.
//
// Same shape as CREATESOLAR with a longer tail, and one extra branch: GetName's fourth
// out-parameter is a wide display name, and when it comes back non-empty (wcslen) the sender
// ships THAT (DisplayNameLength, and DisplayName by operator new + wcscpy) and leaves both
// flattened FmtStr slots zero. The receiver unflattens both regardless and passes the
// wide pointer as SetName's fourth argument, so an empty pair plus a name, or a name pair
// plus a null, are the two legal states.
//
// Three fields are NARROWED on the way out and zero-extended back on the way in; the high
// halves never travel:
//   GroupNameID    <- WORD  CShipCreateInfo::GroupNameID
//   ReputationRank <- BYTE  CShipCreateInfo::ReputationRank
//   GroupID        <- WORD  CShipCreateInfo::GroupID
// ---------------------------------------------------------------------------
struct PayloadServerCreateShip
{
    RPCCreateObjectWire Header;
    unsigned char UsingTradelane;
    Vector Velocity;
    Vector AngularVelocity;
    float Throttle;               // [-1,+1]
    // OwnerPlayer is the wire's own discriminator as well as a value: the encoder sets flag
    // bit 0x04 from `ownerPlayer != 0` and only then ships its LOW BYTE plus groupID --
    // and the display name instead of the two FmtStrs.
    unsigned int OwnerPlayer;
    unsigned short GroupNameID;      // <- LOW WORD of the record's GroupNameID
    unsigned char ReputationRank;       // <- LOW BYTE of the record's ReputationRank
    unsigned short GroupID;      // <- LOW WORD of the record's GroupID
    unsigned int NameASize;
    void* NameABuffer;
    unsigned int NameBSize;
    void* NameBBuffer;
    unsigned int DisplayNameLength; // wcslen, written but never read back
    wchar_t* DisplayName;           // operator new((len*2)+2) + wcscpy
    unsigned int Affiliation;
    float Attitude;
    unsigned char MarkedBy;
};

// The caller-side record is CShipCreateInfo (src/include/Server/CreateInfo.h). The three
// fields the wire narrows are DWORDS in the record -- the receiver writes all four bytes of
// each.

// ===========================================================================
// ch2 0x03 FLPACKET_SERVER_CHARACTERINFO
//
// The receiver is IServerImpl::HandleCharacterInfo. This is the character-select list: the
// sender's save failure count and one wire record per character.
//
// The caller's record (CharacterSet::CharacterInfo, src/include/Server/CharacterSet.h)
// holds its two costumes as Costume blocks, an EquipDescList and a
// std::list<CollisionGroupDesc>; the wire record holds the costumes as RPCCostumeWire, the
// equipment as records and a copy of the collision list. Fifteen scalar fields are
// permuted between the two records; the receiver's permutation is the inverse of the
// sender's.
// ===========================================================================

// A costume as it travels: the four part ids and Count accessory ids.
struct RPCCostumeWire
{
    unsigned int Head = 0;
    unsigned int Body = 0;
    unsigned int LeftHand = 0;
    unsigned int RightHand = 0;
    // The costume's AccessoryCount, cut to 0 .. COSTUME_ACCESSORY_CAPACITY.
    int Count = 0;
    unsigned int IDs[COSTUME_ACCESSORY_CAPACITY] = {};
};

// The wire record. Field order below permutes the caller's; the receiver re-inverts every
// pair.
struct RPCCharacterInfoWireRecord
{
    CharacterID CharID;
    // The receiver re-normalises it to 0/1.
    unsigned char IsRestart = 0;
    unsigned char IsAutoSave = 0;      // same re-normalisation
    std::wstring CharacterName;
    std::wstring Description;
    unsigned int DescripStrID = 0;
    unsigned int TimestampLow = 0;
    unsigned int TimestampHigh = 0;
    unsigned int ShipArchetype = 0;
    unsigned int Money = 0;
    unsigned int SystemID = 0;
    unsigned int BaseID = 0;
    unsigned int LocationID = 0;
    unsigned int VoiceID = 0;
    unsigned int Rank = 0;
    // The original's record has a dword here that travels but is always 0.
    float HullStatus = 0.0f;
    unsigned int NumKills = 0;
    unsigned int NumMissionFailures = 0;
    unsigned int NumMissionSuccesses = 0;
    // The original's record keeps the equipment count here as a byte, for the network codec.
    RPCEquipWireList Equipment;       // every item with its hardpoint name and Mission
    std::list<CollisionGroupDesc> CollisionGroups;
    RPCCostumeWire ComCostume;
    RPCCostumeWire BaseCostume;
};

struct PayloadServerCharacterInfo
{
    unsigned int SaveFailureCount;                // <- the sender's argument struct
    std::list<RPCCharacterInfoWireRecord> Records;
};

// The two record conversions: the body of the sender's loop and the body of the receiver's.
void RPCCharacterInfoRecordToWire(RPCCharacterInfoWireRecord& wire,
                                  const CharacterSet::CharacterInfo& source);
void RPCCharacterInfoRecordFromWire(CharacterSet::CharacterInfo& dest,
                                    const RPCCharacterInfoWireRecord& wire);

// CClientDebugCreateShipPacket's constructor, with its identity quaternion, is in
// PacketClasses.h.

// The PLAYER_TRADE packet's one non-zero default, an equipment archetype id of 0xffffffff,
// is stored by CCommonPlayerTradePacket's constructor in PacketClasses.h.

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
//
// rpclocal imports COMMON.DLL's FmtStr::Flatten, Unflatten and
// Val::GetFlattenedSize. The senders that inline the size walk compute exactly what
// GetFlattenedSize computes (five copies, listed in Payloads.h).
// ===========================================================================

// Base 6 (the mad-lib id dword plus the ushort node count) plus one term per top node.
unsigned int RPCFlattenedFmtStrSize(const FmtStr& source);

// Stores the size, allocates it and calls FmtStr::Flatten. The packet owns the returned
// block; its class destructor frees it.
void* RPCFlattenFmtStr(const FmtStr& source, unsigned int& outSize);

// FmtStr::Unflatten(buffer, size). A null buffer is fine: Unflatten clears the object and
// returns 0.
void RPCUnflattenFmtStr(FmtStr& dest, void* buffer, unsigned int size);
