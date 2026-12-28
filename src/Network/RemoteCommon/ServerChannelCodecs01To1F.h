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

// 0x05. Wire: dword ObjectID, byte Destroyed, dword Cause, dword InflictorID, word entry count, then
// per entry word SubObjID, byte Fate, float HitPts. The inflictor's owner is not sent.
class CDAPDamageSpaceObj : public CDAPacket
{
public:
    CDAPDamageSpaceObj() : CDAPacket(FLPACKET_SERVER_DAMAGEOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    WorldObjectID ObjectID = NO_OBJECT_ID;
    DamageList Damage;
};

// 0x06.
class CServerDestroyObjectPacket : public CFieldPacket<CServerDestroyObjectPacket, FLPACKET_SERVER_DESTROYOBJECT>
{
public:
    auto Fields() { return std::tie(ObjectID, DestroyType); }
    WorldObjectID ObjectID = NO_OBJECT_ID;
    // DESTROY_VANISH, DESTROY_FUSE or DESTROY_TRACTORED: what CObserver::OnObjectDestroyed gets.
    unsigned char DestroyType = 0;
};

// 0x07.
class CServerLaunchPacket : public CFieldPacket<CServerLaunchPacket, FLPACKET_SERVER_LAUNCH>
{
public:
    auto Fields() { return std::tie(ShipID, LaunchObjID, LaunchPosIndex, Position, Orientation); }
    void Dump(std::ostream& out) const override;
    WorldObjectID ShipID = NO_OBJECT_ID;
    WorldObjectID LaunchObjID = NO_OBJECT_ID;
    unsigned int LaunchPosIndex = 0;
    Vector Position = {0.0f, 0.0f, 0.0f};
    Quaternion Orientation = {1.0f, 0.0f, 0.0f, 0.0f};
};

// 0x08.
class CServerCharSelectVerifiedPacket : public CFieldPacket<CServerCharSelectVerifiedPacket, FLPACKET_SERVER_CHARSELECTVERIFIED>
{
public:
    auto Fields() { return std::tie(RepInstance, Time); }
    void Dump(std::ostream& out) const override;
    unsigned int RepInstance = 0;
    double Time = 0.0;
};

// 0x0a.
class CServerActivateObjectPacket : public CFieldPacket<CServerActivateObjectPacket, FLPACKET_SERVER_ACTIVATEOBJECT>
{
public:
    auto Fields() { return std::tie(ObjectID, Activate, ActivateParam); }
    WorldObjectID ObjectID = NO_OBJECT_ID;
    unsigned char Activate = 0;
    unsigned int ActivateParam = 0; // index of the activate state (IClientArgs.h)
};

// 0x0b.
class CServerLandPacket : public CFieldPacket<CServerLandPacket, FLPACKET_SERVER_LAND>
{
public:
    auto Fields() { return std::tie(ShipID, DockID, BaseID); }
    WorldObjectID ShipID = NO_OBJECT_ID;
    WorldObjectID DockID = NO_OBJECT_ID; // the object docked with
    UniverseBaseID BaseID = NO_BASE_ID;
};

// 0x0d.
class CServerSetStartRoomPacket : public CFieldPacket<CServerSetStartRoomPacket, FLPACKET_SERVER_SETSTARTROOM>
{
public:
    auto Fields() { return std::tie(BaseID, RoomID); }
    UniverseBaseID BaseID = NO_BASE_ID;
    BaseRoomID RoomID = NO_ROOM_ID;
};

// One dword each.
using CServerGFCompleteNewsBroadcastListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, UniverseBaseID>;
using CServerGFCompleteCharListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETECHARLIST, BaseRoomID>;
using CServerGFCompleteMissionComputerListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, UniverseBaseID>;
using CServerGFCompleteScriptBehaviorListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, BaseRoomID>;
using CServerGFCompleteAmbientScriptListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, BaseRoomID>;

// The base or room, then the key of the entry to remove.
template<unsigned int id, typename PlaceType>
class CServerGFDestroyPacket : public CFieldPacket<CServerGFDestroyPacket<id, PlaceType>, id>
{
public:
    auto Fields() { return std::tie(PlaceID, Key); }
    PlaceType PlaceID{};
    unsigned int Key = 0;
};

using CServerGFDestroyNewsBroadcastPacket = CServerGFDestroyPacket<FLPACKET_SERVER_GFDESTROYNEWSBROADCAST, UniverseBaseID>;
using CServerGFDestroyCharacterPacket = CServerGFDestroyPacket<FLPACKET_SERVER_GFDESTROYCHARACTER, BaseRoomID>;
using CServerGFDestroyMissionComputerPacket = CServerGFDestroyPacket<FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER, UniverseBaseID>;
using CServerGFDestroyScriptBehaviorPacket = CServerGFDestroyPacket<FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR, BaseRoomID>;
using CServerGFDestroyAmbientScriptPacket = CServerGFDestroyPacket<FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT, BaseRoomID>;

using CServerGFScriptBehaviorPacket = CServerBlobPacket<FLPACKET_SERVER_GFSCRIPTBEHAVIOR>;
using CServerGFUpdateMissionComputerPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER>;
using CServerGFUpdateNewsBroadcastPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATENEWSBROADCAST>;
using CServerGFUpdateAmbientScriptPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT>;

// 0x04: the create-object block, then the fields of CShipCreateInfo.
class CServerCreateShipPacket : public CDAPacket
{
public:
    CServerCreateShipPacket() : CDAPacket(FLPACKET_SERVER_CREATESHIP) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    RPCServerCreateObjectFields Object;
    unsigned char UsingTradelane = 0;
    Vector Velocity = {0.0f, 0.0f, 0.0f};
    Vector AngularVelocity = {0.0f, 0.0f, 0.0f}; // not sent
    float Throttle = 0.0f; // sent as a 127-scale byte
    GameClientID OwnerPlayer = NO_CLIENT_ID; // only the low byte is sent
    unsigned short GroupNameID = 0; // low word
    unsigned char ReputationRank = 0; // low byte
    unsigned short GroupID = 0; // low word
    // The two names of Vibe::GetName. A Size of 0 is no name.
    RPCFlatText NameA;
    RPCFlatText NameB;
    int DisplayNameLength = 0; // without the terminator
    std::unique_ptr<wchar_t[]> DisplayName; // null without a display name
    ReputationGroupID Affiliation = (ReputationGroupID)0; // Vibe::GetAffiliation
    float Attitude = 0.0f; // Vibe::AttitudeTowards, sent as a 127-scale byte
    unsigned char MarkedBy = 0;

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
    GameArchetypeID ShipArchetype;
    unsigned int Money;
    StarSystemID SystemID;
    UniverseBaseID BaseID;
    BaseRoomID LocationID;
    VoiceProfileID VoiceID;
    unsigned int Rank;
    // Sent as 0; nothing reads it.
    unsigned int UnusedZero;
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

// 0x03.
class CDAPCharacterInfo : public CDAPacket
{
public:
    CDAPCharacterInfo() : CDAPacket(FLPACKET_SERVER_CHARACTERINFO) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    unsigned int SaveFailureCount = 0;
    std::list<RPCServerCharacterRecord> Records;
};
