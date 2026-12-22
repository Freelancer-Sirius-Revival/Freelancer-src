// The server packets' part of the wire codec: the helpers shared by the packets of the two
// remote DLLs, the create-object block shared by CREATESHIP and CREATESOLAR, and the blob
// packet template. The packet classes of the three id ranges are declared in
// ServerChannelCodecs01To1F.h, ServerChannelCodecs20To3F.h and ServerChannelCodecs40To5B.h.
//
// Compiled separately into RemoteClient.dll and RemoteServer.dll; legacy packet bodies remain
// module-specific. The create-object block and the quantizers are described below.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "RPCWireStream.h"
#include "EquipmentCodecs.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/Costume.h"
#include "Common/DamageList.h"
#include "Common/Reputation.h"
#include "RPC/IClientArgs.h"
#include "Server/IServerTypes.h"
#include <cstring>
#include <iostream>
#include <list>
#include <string>
#include <vector>

// ===== shared SERVER helpers =====
struct FmtStr;

// The length-prefixed block decoder and the FmtStr flattened size are RPCWireStream.h's
// RPCWireDecodeOwnedBlock and RPCGetFlattenedFmtStrSize.

// Attitude component quantizer: the float times double 127.0, truncated to 64 bits,
// low byte. Expand sign-extends the byte, multiplies it by double 1/127 and stores a float.
// Used by CREATEGUIDED; the same constants as COMMON UPDATEOBJECT.
unsigned char RPCServerQuantize127(const float* value);
void RPCServerExpand127(unsigned char encoded, float* value);

// --- create-object block: 0x04 CREATESHIP and 0x42 CREATESOLAR ---
// Both packets carry the same block, built by the base constructor (the costume, an identity
// quaternion, the collision list and the DamageList).

struct CEqObjCreateInfo;

// A costume as the create-object block and the character record of CHARACTERINFO hold it.
struct RPCServerCostume
{
    unsigned int Head = 0;
    unsigned int Body = 0;
    unsigned int LeftHand = 0;  // travels only in CHARACTERINFO
    unsigned int RightHand = 0; // travels only in CHARACTERINFO
    int Count = 0;              // accessory ids in IDs
    unsigned int IDs[COSTUME_ACCESSORY_CAPACITY] = {};
};

// The create-object block of CREATESHIP and CREATESOLAR. The containers are this toolchain's.
struct RPCServerCreateObjectFields
{
    RPCServerCreateObjectFields();
    RPCServerCreateObjectFields(const RPCServerCreateObjectFields&) = delete;
    RPCServerCreateObjectFields& operator=(const RPCServerCreateObjectFields&) = delete;

    unsigned int ObjID;                 // <- CEqObjCreateInfo::ObjID
    unsigned int ArchetypeID;           // <- ArchetypeNickname
    unsigned int DockingBaseID;         // <- DockingBaseID
    int VibeGroupID;                    // <- VibeGroupID
    RPCServerCostume Costume;           // <- CostumeHead to CostumeAccessory
    unsigned int VoiceID;               // <- VoiceID
    Vector Position;                    // <- Position
    Quaternion Orientation;             // <- Orientation, w first
    int HitPts;                         // <- HitPts, converted to float on encode
    unsigned int LoadoutID;            // <- LoadoutID; travels only in single player
    std::list<RPCEquipWireRecord> Equipment; // <- Equipment
    std::list<CollisionGroupDesc> CollisionGroups; // <- CollisionGroups
    DamageList Damage;                  // <- Damage; the list travels only in single player
};

// The senders' copy of the create info into the block (SendServerCreateSolar,
// SendServerCreateShip). Called by RemoteClient only.
void RPCServerCreateObjectFill(const CEqObjCreateInfo* info,
    RPCServerCreateObjectFields* fields);
// The receivers' copy of the block into the create info of the CREATESHIP and CREATESOLAR
// cases. Called by RemoteServer only.
void RPCServerCreateObjectRead(const RPCServerCreateObjectFields* fields,
    CEqObjCreateInfo* info);
// Fills the hardpoint dictionary the create-object codec uses (names -> codes 1..42). The
// packet factory's constructor calls it once, at its end.
void RPCServerBuildHardpointDictionary();

struct EquipDescVector;

// Append one record per item, skipping mounted equipment when includeEquipped is false.
void RPCServerEquipRecordsFromVector(const EquipDescVector* source,
    std::list<RPCEquipWireRecord>& records, bool includeEquipped);
// The receivers' converter: records -> EquipDesc elements.
void RPCServerEquipVectorFromRecords(const std::list<RPCEquipWireRecord>& records,
    EquipDescVector* dest);

// Owned byte block {size, data}: GFSCRIPTBEHAVIOR, GFUPDATEMISSIONCOMPUTER and
// GFUPDATENEWSBROADCAST and GFUPDATEAMBIENTSCRIPT. Wire: dword size, size bytes. Both DLLs use
// the same decoder here.
template<unsigned int packetTypeID>
class CServerBlobPacket : public CDAPacket
{
public:
    CServerBlobPacket() : CDAPacket(packetTypeID) {}
    // The senders' copy of the data. False when the block cannot be allocated (memory
    // exhausted); the packet then keeps no data and the senders release it unsent.
    bool SetData(const void* data, unsigned int size)
    {
        Size = RPCWireCopyBlock(Data, data, size) ? size : 0;
        return Data != nullptr;
    }
    // A size of 0 still runs every check.
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&Size, sizeof(Size))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(Data.get(), Size)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&Size, sizeof(Size))) return MarshalError;
        const unsigned int result = RPCWireDecodeBlock(*this, stream, Size, Data);
        if (result != 0) return result;
        return stream.Finish(outLength, false);
    }
    unsigned int Size = 0;
    std::unique_ptr<unsigned char[]> Data;
};

// ===== end shared SERVER helpers =====
