// The packet classes of the CLIENT channel (channel 3: what a client sends to the server), shared
// by RemoteClient.dll and remoteserver.dll.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPCWireStream.h"
#include "EquipmentCodecs.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/INIReader.h"
#include "Common/PhySys.h"
#include "Server/IServerTypes.h"
#include <list>

using CRequestChangeCashPacket = CScalarPacket<FLPACKET_CLIENT_REQCHANGECASH, int>;
using CRequestSetCashPacket = CScalarPacket<FLPACKET_CLIENT_REQSETCASH, int>;

class CSaveGamePacket : public CDAPacket
{
public:
    CSaveGamePacket() : CDAPacket(FLPACKET_CLIENT_SAVEGAME) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void CopyDescription(const wchar_t* source, unsigned int count);
    CharacterID CharID;
    // Null without a description.
    std::unique_ptr<wchar_t[]> Description;
    unsigned int DescriptionCount = 0;
};

class CTradeResponsePacket : public CDAPacket
{
public:
    CTradeResponsePacket() : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void CopyData(const unsigned char* source, unsigned int size);
    unsigned int DataSize = 0;
    std::unique_ptr<unsigned char[]> Data;
};

class CMissionResponsePacket : public CFieldPacket<CMissionResponsePacket, FLPACKET_CLIENT_MISSIONRESPONSE>
{
public:
    auto Fields() { return std::tie(OfferID, OfferKind, Accepted); }
    // OfferKind (MissionOfferKind) says what OfferID identifies.
    unsigned int OfferID = 0;
    unsigned long OfferKind = 0;
    unsigned char Accepted = 0;
};

using CGFSelectObjectPacket = CScalarPacket<FLPACKET_CLIENT_GFSELECTOBJECT, unsigned int>;
using CAbortMissionPacket = CScalarPacket<FLPACKET_CLIENT_ABORT_MISSION, unsigned int>;
using CRTCDonePacket = CScalarPacket<FLPACKET_CLIENT_RTCDONE, unsigned int>;
using CMissionSaveBPacket = CScalarPacket<FLPACKET_CLIENT_MISSIONSAVEB, unsigned int>;

class CLaunchCompletePacket : public CFieldPacket<CLaunchCompletePacket, FLPACKET_CLIENT_LAUNCHCOMPLETE>
{
public:
    auto Fields() { return std::tie(BaseObjID, ShipID); }
    WorldObjectID BaseObjID = NO_OBJECT_ID;
    WorldObjectID ShipID = NO_OBJECT_ID;
};

class CJumpInCompletePacket : public CFieldPacket<CJumpInCompletePacket, FLPACKET_CLIENT_JUMPINCOMPLETE>
{
public:
    auto Fields() { return std::tie(SystemID, ShipID); }
    StarSystemID SystemID = NO_SYSTEM_ID;
    WorldObjectID ShipID = NO_OBJECT_ID;
};

class CGFGoodSellPacket : public CFieldPacket<CGFGoodSellPacket, FLPACKET_CLIENT_GFGOODSELL>
{
public:
    auto Fields() { return std::tie(BaseID, GoodID, Count); }
    UniverseBaseID BaseID = NO_BASE_ID;
    TradeGoodID GoodID = NO_GOOD_ID;
    unsigned int Count = 0;
};

class CHailPacket : public CFieldPacket<CHailPacket, FLPACKET_CLIENT_HAIL>
{
public:
    auto Fields() { return std::tie(ShipID, TargetID, SystemID); }
    WorldObjectID ShipID = NO_OBJECT_ID;
    WorldObjectID TargetID = NO_OBJECT_ID;
    StarSystemID SystemID = NO_SYSTEM_ID;
};

class CGFGoodBuyPacket : public CFieldPacket<CGFGoodBuyPacket, FLPACKET_CLIENT_GFGOODBUY>
{
public:
    auto Fields() { return std::tie(BaseID, UnusedZero, GoodID, Count); }
    UniverseBaseID BaseID = NO_BASE_ID;
    unsigned int UnusedZero = 0;
    TradeGoodID GoodID = NO_GOOD_ID;
    unsigned int Count = 0;
};

class CCommCompletePacket : public CFieldPacket<CCommCompletePacket, FLPACKET_CLIENT_COMMCOMPLETE>
{
public:
    auto Fields() { return std::tie(SpeakerID, ListenerID, LastTextID, Result); }
    WorldObjectID SpeakerID = NO_OBJECT_ID;
    WorldObjectID ListenerID = NO_OBJECT_ID;
    VoiceLineID LastTextID{};
    CommResult Result{};
};

using CDockPacket = CScalarPacket<FLPACKET_CLIENT_DOCK, UniverseBaseID>;

class CCargoScanPacket : public CFieldPacket<CCargoScanPacket, FLPACKET_CLIENT_CARGOSCAN>
{
public:
    auto Fields() { return std::tie(ScannerID, TargetID); }
    WorldObjectID ScannerID = NO_OBJECT_ID;
    WorldObjectID TargetID = NO_OBJECT_ID;
};

// Nothing is known about the three values.
class CGFGoodVaporizedPacket : public CFieldPacket<CGFGoodVaporizedPacket, FLPACKET_CLIENT_GFGOODVAPORIZED>
{
public:
    auto Fields() { return std::tie(UnusedValue1, UnusedValue2, UnusedValue3); }
    unsigned int UnusedValue1 = 0;
    unsigned int UnusedValue2 = 0;
    unsigned int UnusedValue3 = 0;
};

class CMunitionCollisionPacket : public CFieldPacket<CMunitionCollisionPacket, FLPACKET_CLIENT_MUNCOLLISION>
{
public:
    auto Fields() { return std::tie(ProjectileArchID, AttackerID, ObjectID, SubObjID, HitPosition); }
    // As in SPMunitionCollisionInfo.
    GameArchetypeID ProjectileArchID = NO_ARCHETYPE_ID;
    WorldObjectID AttackerID = NO_OBJECT_ID;
    WorldObjectID ObjectID = NO_OBJECT_ID;
    unsigned short SubObjID = SUBOBJ_ID_NONE;
    Vector HitPosition = {0.0f, 0.0f, 0.0f};
};

class CObjectCollisionPacket : public CFieldPacket<CObjectCollisionPacket, FLPACKET_CLIENT_OBJCOLLISION>
{
public:
    // The target goes first.
    auto Fields() { return std::tie(TargetID, TargetSubObjID, SourceID, SourceSubObjID, Damage); }
    // As in SPObjCollisionInfo.
    WorldObjectID SourceID = NO_OBJECT_ID;
    unsigned short SourceSubObjID = 0;
    WorldObjectID TargetID = NO_OBJECT_ID;
    unsigned short TargetSubObjID = 0;
    float Damage = 0.0f;
};

class CBadlandsObjectCollisionPacket : public CFieldPacket<CBadlandsObjectCollisionPacket, FLPACKET_CLIENT_BADLANDSOBJCOLLISION>
{
public:
    auto Fields() { return std::tie(ObjectID, SubObjID, BadLandsObjID); }
    // As in SPBadLandsObjCollisionInfo.
    WorldObjectID BadLandsObjID = NO_OBJECT_ID;
    unsigned short SubObjID = 0;
    WorldObjectID ObjectID = NO_OBJECT_ID;
};

class CMineAsteroidPacket : public CFieldPacket<CMineAsteroidPacket, FLPACKET_CLIENT_MINEASTEROID>
{
public:
    auto Fields() { return std::tie(SystemID, Position, LootID, SecondaryLoot, Quantity); }
    StarSystemID SystemID = NO_SYSTEM_ID;
    Vector Position = {0.0f, 0.0f, 0.0f};
    GameArchetypeID LootID = NO_ARCHETYPE_ID;
    GameArchetypeID SecondaryLoot = NO_ARCHETYPE_ID;
    unsigned int Quantity = 0;
};

class CSetManeuverPacket : public CFieldPacket<CSetManeuverPacket, FLPACKET_CLIENT_SETMANEUVER>
{
public:
    auto Fields() { return std::tie(ShipFrom, ObjectID, ManeuverID); }
    // As in SetManeuverInfo.
    WorldObjectID ShipFrom = NO_OBJECT_ID;
    WorldObjectID ObjectID = NO_OBJECT_ID;
    unsigned int ManeuverID = 0;
};

class CRequestEventPacket : public CFieldPacket<CRequestEventPacket, FLPACKET_CLIENT_REQUEST_EVENT>
{
public:
    auto Fields() { return std::tie(EventType, ShipID, TargetID, SecondID, Flag); }
    // The arguments of IServer::RequestEvent.
    unsigned char EventType = 0;
    WorldObjectID ShipID = NO_OBJECT_ID;
    WorldObjectID TargetID = NO_OBJECT_ID;
    WorldObjectID SecondID = NO_OBJECT_ID;
    unsigned char Flag = 0;
};

class CRequestCancelPacket : public CFieldPacket<CRequestCancelPacket, FLPACKET_CLIENT_REQUEST_CANCEL>
{
public:
    auto Fields() { return std::tie(EventType, ShipID, TargetID, UnusedValue); }
    // The arguments of IServer::RequestCancel.
    unsigned char EventType = 0;
    WorldObjectID ShipID = NO_OBJECT_ID;
    WorldObjectID TargetID = NO_OBJECT_ID;
    // The low byte of the fourth argument. Nothing reads it.
    unsigned char UnusedValue = 0;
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

using CRequestShipArchPacket = CScalarPacket<FLPACKET_CLIENT_REQSHIPARCH, GameArchetypeID>;
using CRequestHullStatusPacket = CScalarPacket<FLPACKET_CLIENT_REQHULLSTATUS, float>;
using CInterfaceItemUsedPacket = CScalarPacket<FLPACKET_CLIENT_INTERFACEITEMUSED, unsigned int>;
class CRequestDifficultyScalePacket : public CScalarPacket<FLPACKET_CLIENT_REQDIFFICULTYSCALE, float>
{
public:
    CRequestDifficultyScalePacket() { Value = 1.0f; }
};

class CRequestRemoveItemPacket : public CFieldPacket<CRequestRemoveItemPacket, FLPACKET_CLIENT_REQREMOVEITEM>
{
public:
    auto Fields() { return std::tie(EquipID, Count); }
    unsigned int EquipID = 0;
    int Count = -1;
};

class CRequestUseItemPacket : public CFieldPacket<CRequestUseItemPacket, FLPACKET_CLIENT_REQUEST_USE_ITEM>
{
public:
    auto Fields() { return std::tie(ObjectID, ItemID, Count); }
    WorldObjectID ObjectID = NO_OBJECT_ID;
    unsigned short ItemID = 0;
    unsigned short Count = 0;
};

class CRequestInvincibilityPacket : public CFieldPacket<CRequestInvincibilityPacket, FLPACKET_CLIENT_REQINVINCIBILITY>
{
public:
    auto Fields() { return std::tie(ShipID, Reason, Invincible); }
    WorldObjectID ShipID = NO_OBJECT_ID;
    unsigned char Reason = 0;
    unsigned char Invincible = 0;
};

// The hardpoint is a block of HardpointSize bytes. It has a terminator only when the sender
// supplies one.
class CItemChangePacketBase : public CDAPacket
{
public:
    explicit CItemChangePacketBase(unsigned int packetTypeID);
    void CopyHardpoint(const char* data, unsigned int size);
    int Count = 0;
    float Health = 0.0f;
    unsigned char Mounted = 0;
    unsigned int HardpointSize = 0;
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

using CEnterBasePacket = CScalarPacket<FLPACKET_CLIENT_ENTERBASE, UniverseBaseID>;
using CExitBasePacket = CScalarPacket<FLPACKET_CLIENT_EXITBASE, UniverseBaseID>;
using CEnterLocationPacket = CScalarPacket<FLPACKET_CLIENT_ENTERLOCATION, BaseRoomID>;
using CExitLocationPacket = CScalarPacket<FLPACKET_CLIENT_EXITLOCATION, BaseRoomID>;
using CSystemSwitchOutCompletePacket = CScalarPacket<FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, WorldObjectID>;

class CRequestLaunchPacket : public CScalarPacket<FLPACKET_CLIENT_REQUESTLAUNCH, WorldObjectID>
{
public:
    void Dump(std::ostream& out) const override;
};

template<unsigned int packetTypeID>
class CClientInfoRequestPacket : public CFieldPacket<CClientInfoRequestPacket<packetTypeID>, packetTypeID>
{
public:
    auto Fields() { return std::tie(ID, Full); }
    unsigned int ID = 0;
    unsigned char Full = 0;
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
    CDebugCreateShipPacket() : CDAPacket(FLPACKET_CLIENT_DBGCREATESHIP) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;

    unsigned int UnusedValue1 = 0;
    unsigned int UnusedValue2 = 0;
    unsigned int UnusedValue3 = 0;
    unsigned int UnusedValue4 = 0;
    unsigned int UnusedValue5 = 0;
    Vector UnusedVector1 = {0.0f, 0.0f, 0.0f};
    Vector UnusedVector2 = {0.0f, 0.0f, 0.0f};
    Quaternion Orientation = {1.0f, 0.0f, 0.0f, 0.0f};
    unsigned int UnusedValue6 = 0;
    std::unique_ptr<wchar_t[]> WideData;
    unsigned int WideCount = 0;
    std::unique_ptr<unsigned char[]> DataA;
    unsigned int DataSizeA = 0;
    std::unique_ptr<unsigned char[]> DataB;
    unsigned int DataSizeB = 0;
    unsigned int CostumeHead = 0;
    unsigned int CostumeBody = 0;
    unsigned int CostumeLeftHand = 0;
    unsigned int CostumeRightHand = 0;
    unsigned int CostumeAccessoryCount = 0;
    std::unique_ptr<unsigned int[]> CostumeAccessories;
};

class CDebugLoadSystemPacket : public CDAPacket
{
public:
    CDebugLoadSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGLOADSYSTEM) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    std::unique_ptr<char[]> Data;
    unsigned int DataSize = 0;
};

// DBGDESTROYOBJECT. Nothing sends it, and the receiver only logs it. The meaning of the members is
// not known.
class CDebugDestroyObjectPacket : public CFieldPacket<CDebugDestroyObjectPacket, FLPACKET_CLIENT_DBGDESTROYOBJECT>
{
public:
    auto Fields() { return std::tie(UnusedDword, UnusedWord); }
    unsigned int UnusedDword = 0;
    unsigned short UnusedWord = 0;
};

// DBGCONSOLE. Nothing sends it, and the receiver only logs it.
class CDebugConsolePacket : public CFieldPacket<CDebugConsolePacket, FLPACKET_CLIENT_DBGCONSOLE>
{
public:
    auto Fields() { return std::tie(UnusedZero, Command); }
    unsigned int UnusedZero = 0;
    unsigned char Command[128] = {};
};

// DBGRELOCATE_SHIP. Nothing sends it, and the receiver only logs it. The meaning of UnusedValue is
// not known.
class CDebugRelocateShipPacket : public CFieldPacket<CDebugRelocateShipPacket, FLPACKET_CLIENT_DBGRELOCATE_SHIP>
{
public:
    auto Fields() { return std::tie(UnusedValue, Position); }
    unsigned int UnusedValue = 0;
    Vector Position = {0.0f, 0.0f, 0.0f};
};

using CDebugFreeSystemPacket = CEmptyPacket<FLPACKET_CLIENT_DBGFREESYSTEM>;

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
    CCreateNewCharacterPacket() : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    // Decode copies at most 24 characters and leaves a name of length 0 unwritten.
    wchar_t Name[64] = {};
    unsigned int FactionID = 0;
    UniverseBaseID BaseID = NO_BASE_ID;
    unsigned int PackageID = 0;
    unsigned int PilotID = 0;
};

class CClientLoginPacket : public CDAPacket
{
public:
    CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    wchar_t AccountName[256] = {};
    wchar_t Password[256] = {};
    unsigned char CreateFlag = 0;
};
