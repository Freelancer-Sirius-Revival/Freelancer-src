// The containers that some packets carry: the equipment list, the create-object header of
// CREATESHIP and CREATESOLAR and the FmtStr helpers.
//
// Retail: rpclocal.dll.

#pragma once

#include "TransportInternal.h"
#include "Server/CreateInfo.h"
#include "RPC/EquipWireRecord.h"

#include <list>
#include <string>
#include <vector>

// The equipment of SETEQUIPMENT, SETCARGO, REMOTEOBJECTCARGOUPDATE, REQEQUIPMENT, REQCARGO and the
// create-object header: one RPCEquipWireRecord per item, without Mission. Internal items have no
// hardpoint name.
class RPCEquipWireList
{
public:
    // Without includeEquipped only the items that are not equipped.
    void AddItems(const EquipDescVector& source, bool includeEquipped);
    void AddItems(const EquipDescList& source);
    // Appends one item per record to dest.
    void ApplyTo(EquipDescList& dest) const;

private:
    std::list<RPCEquipWireRecord> m_Records;
};

// The create-object header of CREATESHIP and CREATESOLAR: the fields of CEqObjCreateInfo that
// both packets share. Internal equipment has no hardpoint name.

struct RPCCreateObjectWire
{
    WorldObjectID ObjID = NO_OBJECT_ID;
    GameArchetypeID ArchetypeNickname = NO_ARCHETYPE_ID;
    UniverseBaseID DockingBaseID = NO_BASE_ID;
    int VibeHandle = 0;
    unsigned int CostumeHead = 0;
    unsigned int CostumeBody = 0;
    unsigned int CostumeLeftHand = 0;
    unsigned int CostumeRightHand = 0;
    // Limited to 0..COSTUME_ACCESSORY_CAPACITY.
    int IDCount = 0;
    unsigned int IDs[COSTUME_ACCESSORY_CAPACITY] = {};
    VoiceProfileID VoiceID = NO_VOICE_ID;
    Vector Position = {};
    Quaternion Orientation = {};
    int HitPts = 0;
    unsigned int LoadoutID = 0;
    RPCEquipWireList Equipment;
    std::list<CollisionGroupDesc> CollisionGroups;
    DamageList Damage;
};

void RPCCreateObjectHeaderWrite(RPCCreateObjectWire& wire, const CEqObjCreateInfo& source);
// Appends the equipment to dest, which must have none, and replaces its collision groups and
// damage list.
void RPCCreateObjectHeaderRead(CEqObjCreateInfo& dest, const RPCCreateObjectWire& wire);

// The size that FmtStr::Flatten writes.
unsigned int RPCFlattenedFmtStrSize(const FmtStr& source);

// The bytes that FmtStr::Flatten writes, as a packet carries them.
std::vector<unsigned char> RPCFlattenFmtStr(const FmtStr& source);

// No bytes clear dest.
void RPCUnflattenFmtStr(FmtStr& dest, const std::vector<unsigned char>& flat);
