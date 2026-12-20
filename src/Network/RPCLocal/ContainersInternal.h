// The containers some packets carry: the equipment record list, the create-object header of
// CREATESHIP and CREATESOLAR, the character-info records and the FmtStr flatten helpers
// (implemented in Containers.cpp). The payload records that hold them are in
// PayloadChannel2RecordsInternal.h.
//
// Retail: rpclocal.dll.

#pragma once

#include "TransportInternal.h"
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

// The two record conversions: the body of the sender's loop and the body of the receiver's.
void RPCCharacterInfoRecordToWire(RPCCharacterInfoWireRecord& wire,
                                  const CharacterSet::CharacterInfo& source);
void RPCCharacterInfoRecordFromWire(CharacterSet::CharacterInfo& dest,
                                    const RPCCharacterInfoWireRecord& wire);

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
//
// rpclocal imports COMMON.DLL's FmtStr::Flatten, Unflatten and
// Val::GetFlattenedSize. The senders that inline the size walk compute exactly what
// GetFlattenedSize computes (five copies, listed in PayloadChannel2RecordsInternal.h).
// ===========================================================================

// Base 6 (the mad-lib id dword plus the ushort node count) plus one term per top node.
unsigned int RPCFlattenedFmtStrSize(const FmtStr& source);

// Stores the size, allocates it and calls FmtStr::Flatten. The packet owns the returned
// block; its class destructor frees it.
void* RPCFlattenFmtStr(const FmtStr& source, unsigned int& outSize);

// FmtStr::Unflatten(buffer, size). A null buffer is fine: Unflatten clears the object and
// returns 0.
void RPCUnflattenFmtStr(FmtStr& dest, void* buffer, unsigned int size);
