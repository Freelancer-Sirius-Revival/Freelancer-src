// The helpers shared by the server packets of the two remote DLLs: the quantizers, the
// create-object block of CREATESHIP and CREATESOLAR, and the blob packet template. The packet
// classes are in ServerChannelCodecs01To1F.h, ServerChannelCodecs20To3F.h and
// ServerChannelCodecs40To5B.h.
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

struct FmtStr;

// A component from -1 to 1 as a signed byte: times 127, truncated.
unsigned char RPCServerQuantize127(const float* value);
void RPCServerExpand127(unsigned char encoded, float* value);

struct CEqObjCreateInfo;

// The costume in the create-object block and in the character record of CHARACTERINFO.
struct RPCServerCostume
{
    unsigned int Head = 0;
    unsigned int Body = 0;
    unsigned int LeftHand = 0;  // sent only in CHARACTERINFO
    unsigned int RightHand = 0; // sent only in CHARACTERINFO
    int Count = 0;              // number of IDs
    unsigned int IDs[COSTUME_ACCESSORY_CAPACITY] = {};
};

// The create-object block of CREATESHIP and CREATESOLAR. The fields are those of
// CEqObjCreateInfo.
struct RPCServerCreateObjectFields
{
    RPCServerCreateObjectFields();
    RPCServerCreateObjectFields(const RPCServerCreateObjectFields&) = delete;
    RPCServerCreateObjectFields& operator=(const RPCServerCreateObjectFields&) = delete;

    unsigned int ObjID;
    unsigned int ArchetypeID;           // CEqObjCreateInfo::ArchetypeNickname
    unsigned int DockingBaseID;
    int VibeGroupID;
    RPCServerCostume Costume;           // CostumeHead to CostumeAccessory
    unsigned int VoiceID;
    Vector Position;
    Quaternion Orientation;
    int HitPts;
    unsigned int LoadoutID;            // sent only in single player
    std::list<RPCEquipWireRecord> Equipment;
    std::list<CollisionGroupDesc> CollisionGroups;
    DamageList Damage;                  // sent only in single player
};

// For the senders.
void RPCServerCreateObjectFill(const CEqObjCreateInfo* info,
    RPCServerCreateObjectFields* fields);
// For the receivers.
void RPCServerCreateObjectRead(const RPCServerCreateObjectFields* fields,
    CEqObjCreateInfo* info);
// Called once by the packet factory's constructor.
void RPCServerBuildHardpointDictionary();

struct EquipDescVector;

// Appends to records.
void RPCServerEquipRecordsFromVector(const EquipDescVector* source,
    std::list<RPCEquipWireRecord>& records, bool includeEquipped);
// Appends to dest.
void RPCServerEquipVectorFromRecords(const std::list<RPCEquipWireRecord>& records,
    EquipDescVector* dest);

// Wire: dword size, size bytes.
template<unsigned int packetTypeID>
class CServerBlobPacket : public CDAPacket
{
public:
    CServerBlobPacket() : CDAPacket(packetTypeID) {}
    // False without memory; the packet must then not be sent.
    bool SetData(const void* data, unsigned int size)
    {
        Size = RPCWireCopyBlock(Data, data, size) ? size : 0;
        return Data != nullptr;
    }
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
