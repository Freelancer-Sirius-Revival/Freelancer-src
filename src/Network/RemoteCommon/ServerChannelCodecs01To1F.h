// The server packet classes with the ids 0x01..0x1f, and the character record of CHARACTERINFO.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"
#include "Server/CharacterSet.h"
#include <optional>

// 0x01 and 0x02: one scalar each.
class CConnectResponsePacket : public CScalarPacket<FLPACKET_SERVER_CONNECTRESPONSE, unsigned int>
{
public:
    void Dump(std::ostream& out) const override;
};
class CLoginResponsePacket : public CScalarPacket<FLPACKET_SERVER_LOGINRESPONSE, unsigned char>
{
public:
    void Dump(std::ostream& out) const override;
};

// Fields whose meaning is not known are named after their offset.

// 0x05. ObjectID starts uninitialised. Wire: dword ObjectID, byte Destroyed, dword Cause, dword
// InflictorID, word entry count, then per entry word SubObjID, byte Fate, float HitPts. The
// inflictor's owner is not sent.
class CDAPDamageSpaceObj : public CDAPacket
{
public:
    CDAPDamageSpaceObj() : CDAPacket(FLPACKET_SERVER_DAMAGEOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ObjectID;
    DamageList Damage;
};

// 0x06. Wire: dword, byte.
class CServerDestroyObjectPacket : public CDAPacket
{
public:
    CServerDestroyObjectPacket() : CDAPacket(FLPACKET_SERVER_DESTROYOBJECT), ObjectID(0), DestroyType(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ObjectID;
    // DESTROY_VANISH, DESTROY_FUSE or DESTROY_TRACTORED: what CObserver::OnObjectDestroyed gets.
    unsigned char DestroyType;
};

// 0x07. The three ids start uninitialised. Wire: three dwords, position, orientation.
class CServerLaunchPacket : public CDAPacket
{
public:
    CServerLaunchPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    unsigned int ShipID;
    unsigned int LaunchObjID;
    unsigned int LaunchPosIndex;
    Vector Position;
    Quaternion Orientation;
};

// 0x08. Both fields start uninitialised. Wire: dword, double.
class CServerCharSelectVerifiedPacket : public CDAPacket
{
public:
    CServerCharSelectVerifiedPacket() : CDAPacket(FLPACKET_SERVER_CHARSELECTVERIFIED) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    unsigned int RepInstance;
    double Time;
};

// 0x0a. The fields start uninitialised. Wire: dword, byte, dword.
class CServerActivateObjectPacket : public CDAPacket
{
public:
    CServerActivateObjectPacket() : CDAPacket(FLPACKET_SERVER_ACTIVATEOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ObjectID;
    unsigned char Activate;
    unsigned int ActivateParam; // index of the activate state (IClientArgs.h)
};

// 0x0b: the ship, dock and base ids in that order.
using CServerLandPacket = CDwordTriplePacket<FLPACKET_SERVER_LAND>;
// 0x0d: the base id, then the room id.
using CServerSetStartRoomPacket = CDwordPairPacket<FLPACKET_SERVER_SETSTARTROOM>;

// One dword each; Value starts uninitialised.
using CServerGFCompleteNewsBroadcastListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, unsigned int, false>;
using CServerGFCompleteCharListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETECHARLIST, unsigned int, false>;
using CServerGFCompleteMissionComputerListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, unsigned int, false>;
using CServerGFCompleteScriptBehaviorListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, unsigned int, false>;
using CServerGFCompleteAmbientScriptListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, unsigned int, false>;

// The base or room id, then the key of the entry to remove.
using CServerGFDestroyNewsBroadcastPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYNEWSBROADCAST>;
using CServerGFDestroyCharacterPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYCHARACTER>;
using CServerGFDestroyMissionComputerPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER>;
using CServerGFDestroyScriptBehaviorPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR>;
using CServerGFDestroyAmbientScriptPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT>;

using CServerGFScriptBehaviorPacket = CServerBlobPacket<FLPACKET_SERVER_GFSCRIPTBEHAVIOR>;
using CServerGFUpdateMissionComputerPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER>;
using CServerGFUpdateNewsBroadcastPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATENEWSBROADCAST>;
using CServerGFUpdateAmbientScriptPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT>;

// 0x04: the create-object block, then the fields of CShipCreateInfo.
class CServerCreateShipPacket : public CDAPacket
{
public:
    CServerCreateShipPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    RPCServerCreateObjectFields Object;
    unsigned char UsingTradelane;
    Vector Velocity;
    Vector AngularVelocity;              // not sent
    float Throttle;                      // sent as a 127-scale byte
    unsigned int OwnerPlayer;            // only the low byte is sent
    unsigned short GroupNameID;           // low word
    unsigned char ReputationRank;        // low byte
    unsigned short GroupID;           // low word
    unsigned int NameASize;              // flattened FmtStr, the first name of Vibe::GetName
    std::unique_ptr<unsigned char[]> NameA;
    unsigned int NameBSize;              // flattened FmtStr, the second name
    std::unique_ptr<unsigned char[]> NameB;
    int DisplayNameLength;               // without the terminator
    std::unique_ptr<wchar_t[]> DisplayName; // null without a display name
    unsigned int Affiliation;            // Vibe::GetAffiliation
    float Attitude;                      // Vibe::AttitudeTowards, sent as a 127-scale byte
    unsigned char MarkedBy;

    // Defined in ClientImplServerChannel.cpp.
    void SetDisplayName(const wchar_t* name);
};

// One character of CHARACTERINFO, as in CharacterSet::CharacterInfo.
struct RPCServerCharacterRecord
{
    RPCServerCharacterRecord();
    // For the sender.
    void FillFromInfo(const CharacterSet::CharacterInfo* source);
    // For the receiver.
    void FillInfo(CharacterSet::CharacterInfo* dest) const;

    CharacterID Name;
    unsigned char IsRestart;
    unsigned char IsAutoSave;
    std::wstring CharacterName;              // CharacterInfo::Name
    std::wstring Description;
    unsigned int DescripStrID;
    unsigned int TimestampLow;
    unsigned int TimestampHigh;
    unsigned int ShipArchetype;
    unsigned int Money;
    unsigned int SystemID;
    unsigned int BaseID;
    unsigned int LocationID;
    unsigned int VoiceID;
    unsigned int Rank;
    // Always 0 from the sender and ignored by the receiver, but part of the wire format.
    unsigned int Field_0x24c;
    float HullStatus;
    unsigned int NumKills;
    unsigned int NumMissionFailures;
    unsigned int NumMissionSuccesses;
    std::list<RPCEquipWireRecord> Equipment;
    std::list<CollisionGroupDesc> CollisionGroups;
    // A received record can lack either costume.
    std::optional<RPCServerCostume> ComCostume;
    std::optional<RPCServerCostume> BaseCostume;
};

// 0x03. SaveFailureCount starts uninitialised.
class CDAPCharacterInfo : public CDAPacket
{
public:
    CDAPCharacterInfo() : CDAPacket(FLPACKET_SERVER_CHARACTERINFO) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    unsigned int SaveFailureCount;
    std::list<RPCServerCharacterRecord> Records;
};
