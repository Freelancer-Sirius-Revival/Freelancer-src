// The packet classes of the CLIENT channel (channel 3: what a client sends to the server), shared
// by RemoteClient.dll and remoteserver.dll.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPCWireStream.h"
#include "EquipmentCodecs.h"
#include "Common/Archetype.h"
#include "Common/INIReader.h"
#include "Common/PhySys.h"
#include "Server/IServerTypes.h"
#include <list>

using CRequestChangeCashPacket = CScalarPacket<FLPACKET_CLIENT_REQCHANGECASH, int, false>;
using CRequestSetCashPacket = CScalarPacket<FLPACKET_CLIENT_REQSETCASH, int, false>;

class CSaveGamePacket : public CDAPacket
{
public:
    CSaveGamePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void CopyDescription(const wchar_t* source, unsigned int count);
    CharacterID CharID;
    // Null without a description.
    std::unique_ptr<wchar_t[]> Description;
    unsigned int DescriptionCount;
};

class CTradeResponsePacket : public CDAPacket
{
public:
    CTradeResponsePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void CopyData(const unsigned char* source, unsigned int size);
    unsigned int DataSize;
    std::unique_ptr<unsigned char[]> Data;
};

class CMissionResponsePacket : public CDAPacket
{
public:
    CMissionResponsePacket() : CDAPacket(FLPACKET_CLIENT_MISSIONRESPONSE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // OfferKind (MissionOfferKind) says what OfferID identifies.
    unsigned int OfferID;
    unsigned long OfferKind;
    unsigned char Accepted;
};

using CGFSelectObjectPacket = CScalarPacket<FLPACKET_CLIENT_GFSELECTOBJECT, unsigned int, false>;
using CAbortMissionPacket = CScalarPacket<FLPACKET_CLIENT_ABORT_MISSION, unsigned int, false>;
using CRTCDonePacket = CScalarPacket<FLPACKET_CLIENT_RTCDONE, unsigned int>;
using CMissionSaveBPacket = CScalarPacket<FLPACKET_CLIENT_MISSIONSAVEB, unsigned int, false>;

using CLaunchCompletePacket = CDwordPairPacket<FLPACKET_CLIENT_LAUNCHCOMPLETE>;
using CJumpInCompletePacket = CDwordPairPacket<FLPACKET_CLIENT_JUMPINCOMPLETE, true>;
using CGFGoodSellPacket = CDwordTriplePacket<FLPACKET_CLIENT_GFGOODSELL>;
using CHailPacket = CDwordTriplePacket<FLPACKET_CLIENT_HAIL, true>;
using CGFGoodBuyPacket = CDwordQuadPacket<FLPACKET_CLIENT_GFGOODBUY>;
using CCommCompletePacket = CDwordQuadPacket<FLPACKET_CLIENT_COMMCOMPLETE>;

using CDockPacket = CScalarPacket<FLPACKET_CLIENT_DOCK, UniverseBaseID, false>;
using CCargoScanPacket = CDwordPairPacket<FLPACKET_CLIENT_CARGOSCAN>;
using CGFGoodVaporizedPacket = CDwordTriplePacket<FLPACKET_CLIENT_GFGOODVAPORIZED>;

class CMunitionCollisionPacket : public CDAPacket
{
public:
    CMunitionCollisionPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // As in SPMunitionCollisionInfo.
    GameArchetypeID ProjectileArchID;
    WorldObjectID AttackerID;
    WorldObjectID ObjectID;
    unsigned short SubObjID;
    Vector HitPosition;
};

class CObjectCollisionPacket : public CDAPacket
{
public:
    CObjectCollisionPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // As in SPObjCollisionInfo; the wire sends the target's pair first.
    WorldObjectID SourceID;
    unsigned short SourceSubObjID;
    WorldObjectID TargetID;
    unsigned short TargetSubObjID;
    float Damage;
};

class CBadlandsObjectCollisionPacket : public CDAPacket
{
public:
    CBadlandsObjectCollisionPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // As in SPBadLandsObjCollisionInfo.
    WorldObjectID BadLandsObjID;
    unsigned short SubObjID;
    WorldObjectID ObjectID;
};

class CMineAsteroidPacket : public CDAPacket
{
public:
    CMineAsteroidPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    StarSystemID SystemID;
    Vector Position;
    GameArchetypeID LootID;
    GameArchetypeID SecondaryLoot;
    unsigned int Quantity;
};

class CSetManeuverPacket : public CDAPacket
{
public:
    CSetManeuverPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // As in SetManeuverInfo.
    WorldObjectID ShipFrom;
    WorldObjectID ObjectID;
    unsigned int ManeuverID;
};

class CRequestEventPacket : public CDAPacket
{
public:
    CRequestEventPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The arguments of IServer::RequestEvent.
    unsigned char EventType;
    WorldObjectID ShipID;
    WorldObjectID TargetID;
    WorldObjectID SecondID;
    unsigned char Flag;
};

class CRequestCancelPacket : public CDAPacket
{
public:
    CRequestCancelPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The arguments of IServer::RequestCancel.
    unsigned char EventType;
    WorldObjectID ShipID;
    WorldObjectID TargetID;
    // The low byte of the fourth argument. Nothing reads it.
    unsigned char UnusedValue;
};

class CRequestEquipmentPacket : public CServerEquipListPacketBase
{
public:
    CRequestEquipmentPacket() : CServerEquipListPacketBase(FLPACKET_CLIENT_REQEQUIPMENT) {}
};

class CRequestCargoPacket : public CServerEquipListPacketBase
{
public:
    CRequestCargoPacket() : CServerEquipListPacketBase(FLPACKET_CLIENT_REQCARGO) {}
};

class CRequestCollisionGroupsPacket : public CDAPacket
{
public:
    CRequestCollisionGroupsPacket() : CDAPacket(FLPACKET_CLIENT_REQCOLLISIONGROUPS) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    std::list<CollisionGroupDesc> Groups;
};

using CRequestShipArchPacket = CScalarPacket<FLPACKET_CLIENT_REQSHIPARCH, GameArchetypeID, false>;
using CRequestHullStatusPacket = CScalarPacket<FLPACKET_CLIENT_REQHULLSTATUS, float>;
using CInterfaceItemUsedPacket = CScalarPacket<FLPACKET_CLIENT_INTERFACEITEMUSED, unsigned int, false>;
class CRequestDifficultyScalePacket : public CScalarPacket<FLPACKET_CLIENT_REQDIFFICULTYSCALE, float, false>
{
public:
    CRequestDifficultyScalePacket() { Value = 1.0f; }
};

class CRequestRemoveItemPacket : public CDAPacket
{
public:
    CRequestRemoveItemPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int EquipID;
    int Count;
};

class CRequestUseItemPacket : public CDAPacket
{
public:
    CRequestUseItemPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    WorldObjectID ObjectID;
    unsigned short ItemID;
    unsigned short Count;
};

class CRequestInvincibilityPacket : public CDAPacket
{
public:
    CRequestInvincibilityPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    WorldObjectID ShipID;
    unsigned char Reason;
    unsigned char Invincible;
};

// The hardpoint is a block of HardpointSize bytes. It has a terminator only when the sender
// supplies one.
class CItemChangePacketBase : public CDAPacket
{
public:
    explicit CItemChangePacketBase(unsigned int packetTypeID);
    void CopyHardpoint(const char* data, unsigned int size);
    int Count;
    float Health;
    unsigned char Mounted;
    unsigned int HardpointSize;
    std::unique_ptr<char[]> Hardpoint; // null without a hardpoint
protected:
    unsigned int EncodeFields(const unsigned int& selector, unsigned char** bufferHolder,
        unsigned int capacity, unsigned int* outLength);
    unsigned int DecodeFields(unsigned int& selector, const unsigned char* buffer,
        unsigned int size, unsigned int* outLength);
};

class CRequestAddItemPacket : public CItemChangePacketBase
{
public:
    CRequestAddItemPacket() : CItemChangePacketBase(FLPACKET_CLIENT_REQADDITEM), ArchID(NO_ARCHETYPE_ID) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        return EncodeFields((unsigned int)ArchID, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        unsigned int archID = (unsigned int)ArchID;
        unsigned int const result = DecodeFields(archID, buffer, size, outLength);
        ArchID = (GameArchetypeID)archID;
        return result;
    }
    GameArchetypeID ArchID;
};

class CRequestModifyItemPacket : public CItemChangePacketBase
{
public:
    CRequestModifyItemPacket() : CItemChangePacketBase(FLPACKET_CLIENT_REQMODIFYITEM), EquipID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        return EncodeFields(EquipID, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        return DecodeFields(EquipID, buffer, size, outLength);
    }
    unsigned int EquipID;
};

using CEnterBasePacket = CScalarPacket<FLPACKET_CLIENT_ENTERBASE, UniverseBaseID, false>;
using CExitBasePacket = CScalarPacket<FLPACKET_CLIENT_EXITBASE, UniverseBaseID, false>;
using CEnterLocationPacket = CScalarPacket<FLPACKET_CLIENT_ENTERLOCATION, BaseRoomID, false>;
using CExitLocationPacket = CScalarPacket<FLPACKET_CLIENT_EXITLOCATION, BaseRoomID, false>;
using CSystemSwitchOutCompletePacket = CScalarPacket<FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, WorldObjectID, false>;

class CRequestLaunchPacket : public CScalarPacket<FLPACKET_CLIENT_REQUESTLAUNCH, WorldObjectID, false>
{
public:
    void Dump(std::ostream& out) const override;
};

class CClientInfoRequestPacketBase : public CDAPacket
{
public:
    explicit CClientInfoRequestPacketBase(unsigned int packetTypeID);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ID;
    unsigned char Full;
};
template<unsigned int packetTypeID>
class CClientInfoRequestPacket : public CClientInfoRequestPacketBase
{
public:
    CClientInfoRequestPacket() : CClientInfoRequestPacketBase(packetTypeID) {}
};
using CRequestBaseInfoPacket = CClientInfoRequestPacket<FLPACKET_CLIENT_REQUESTBASEINFO>;
using CRequestLocationInfoPacket = CClientInfoRequestPacket<FLPACKET_CLIENT_REQUESTLOCATIONINFO>;

using CRequestCharInfoPacket = CEmptyPacket<FLPACKET_CLIENT_REQUESTCHARINFO>;
using CRequestNewCharInfoPacket = CEmptyPacket<FLPACKET_CLIENT_REQUESTNEWCHARINFO>;
using CSkipAutosavePacket = CEmptyPacket<FLPACKET_CLIENT_SKIP_AUTOSAVE>;
using CRequestCreateShipPacket = CEmptyPacket<FLPACKET_CLIENT_REQUESTCREATESHIP>;
using CGFRequestShipInfoPacket = CEmptyPacket<FLPACKET_CLIENT_GFREQUESTSHIPINFO>;

// DBGCREATESHIP. Nothing sends it, and the receiver only logs it. The meaning of the Unused members
// is not known.
class CDebugCreateShipPacket : public CDAPacket
{
public:
    CDebugCreateShipPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;

    unsigned int UnusedValue1;
    unsigned int UnusedValue2;
    unsigned int UnusedValue3;
    unsigned int UnusedValue4;
    unsigned int UnusedValue5;
    Vector UnusedVector1;
    Vector UnusedVector2;
    Quaternion Orientation;
    unsigned int UnusedValue6;
    std::unique_ptr<wchar_t[]> WideData;
    unsigned int WideCount;
    std::unique_ptr<unsigned char[]> DataA;
    unsigned int DataSizeA;
    std::unique_ptr<unsigned char[]> DataB;
    unsigned int DataSizeB;
    unsigned int CostumeHead;
    unsigned int CostumeBody;
    unsigned int CostumeLeftHand;
    unsigned int CostumeRightHand;
    unsigned int CostumeAccessoryCount;
    std::unique_ptr<unsigned int[]> CostumeAccessories;
};

class CDebugLoadSystemPacket : public CDAPacket
{
public:
    CDebugLoadSystemPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    std::unique_ptr<char[]> Data;
    unsigned int DataSize;
};

// DBGDESTROYOBJECT. Nothing sends it, and the receiver only logs it. The meaning of the members is
// not known.
class CDebugDestroyObjectPacket : public CDAPacket
{
public:
    CDebugDestroyObjectPacket() : CDAPacket(FLPACKET_CLIENT_DBGDESTROYOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int UnusedDword;
    unsigned short UnusedWord;
};

// DBGCONSOLE. Nothing sends it, and the receiver only logs it.
class CDebugConsolePacket : public CDAPacket
{
public:
    CDebugConsolePacket() : CDAPacket(FLPACKET_CLIENT_DBGCONSOLE), UnusedZero(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int UnusedZero;
    unsigned char Command[128];
};

// DBGRELOCATE_SHIP. Nothing sends it, and the receiver only logs it. The meaning of UnusedValue is
// not known.
class CDebugRelocateShipPacket : public CDAPacket
{
public:
    CDebugRelocateShipPacket()
        : CDAPacket(FLPACKET_CLIENT_DBGRELOCATE_SHIP), Position{0.0f, 0.0f, 0.0f} {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int UnusedValue;
    Vector Position;
};

class CDebugFreeSystemPacket : public CDAPacket
{
public:
    CDebugFreeSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGFREESYSTEM) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
};

class CCharacterIDPacketBase : public CDAPacket
{
public:
    explicit CCharacterIDPacketBase(unsigned int id);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    CharacterID CharID;
};
template<unsigned int id>
class CCharacterIDPacket : public CCharacterIDPacketBase
{
public:
    CCharacterIDPacket() : CCharacterIDPacketBase(id) {}
};
using CSelectCharacterPacket = CCharacterIDPacket<FLPACKET_CLIENT_SELECTCHARACTER>;
using CDestroyCharacterPacket = CCharacterIDPacket<FLPACKET_CLIENT_DESTROYCHAR>;

class CCreateNewCharacterPacket : public CDAPacket
{
public:
    CCreateNewCharacterPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    // Decode copies at most 24 characters.
    wchar_t Name[64];
    unsigned int FactionID;
    UniverseBaseID BaseID;
    unsigned int PackageID;
    unsigned int PilotID;
};

class CClientLoginPacket : public CDAPacket
{
public:
    CClientLoginPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    wchar_t AccountName[256];
    wchar_t Password[256];
    unsigned char CreateFlag;
};
