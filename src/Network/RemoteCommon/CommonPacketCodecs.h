// The packet classes of the COMMON channel (channel 1: the packets both sides send), shared by
// RemoteClient.dll and remoteserver.dll.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPCWireStream.h"
#include "Common/INIReader.h"
#include "Common/PhySys.h"
#include "Server/IServerTypes.h"
#include <cfloat>
#include <vector>

struct EquipDesc;

// A length followed by raw bytes. The destructor frees the buffer only when OwnsData is set.
class CCommonBufferPacketBase : public CDAPacket
{
public:
    CCommonBufferPacketBase(unsigned int id, bool nullTerminate);
    ~CCommonBufferPacketBase() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;

    // The caller keeps the ownership after BorrowData and gives it up with AdoptData.
    void BorrowData(unsigned char* data, unsigned int size);
    void AdoptData(unsigned char* data, unsigned int size);

    unsigned char* Data = nullptr;
    unsigned int DataSize = 0;
    bool OwnsData = false;
private:
    const bool m_NullTerminate;
};

template<unsigned int id, bool terminatePayloadData = false>
class CCommonBufferPacket : public CCommonBufferPacketBase
{
public:
    CCommonBufferPacket() : CCommonBufferPacketBase(id, terminatePayloadData) {}
};

using CSetWeaponGroupPacket = CCommonBufferPacket<FLPACKET_COMMON_SET_WEAPON_GROUP, true>;
using CSetVisitedStatePacket = CCommonBufferPacket<FLPACKET_COMMON_SET_VISITED_STATE>;
using CRequestBestPathPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_BEST_PATH>;
using CRequestPlayerStatsPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_PLAYER_STATS>;
using CRequestGroupPositionsPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_GROUP_POSITIONS>;
using CSetMissionLogPacket = CCommonBufferPacket<FLPACKET_COMMON_SET_MISSION_LOG>;
using CSetInterfaceStatePacket = CCommonBufferPacket<FLPACKET_COMMON_SET_INTERFACE_STATE>;
using CRequestRankLevelPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_RANK_LEVEL>;

class CUpdateObjectPacket : public CDAPacket
{
public:
    CUpdateObjectPacket() : CDAPacket(FLPACKET_COMMON_UPDATEOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // SPObjUpdateInfo::State on the way to the server; freelancer.exe stores it as the ship's
    // BehaviorIndex.
    unsigned char State = 0;
    WorldObjectID ObjectID = NO_OBJECT_ID;
    Vector Position = {0.0f, 0.0f, 0.0f};
    Quaternion Orientation = {1.0f, 0.0f, 0.0f, 0.0f};
    float UpdateTime = 0.0f;
    float Throttle = 0.0f;
};

class CPlayerTradePacket : public CDAPacket
{
public:
    explicit CPlayerTradePacket(unsigned int action = 0)
        : CDAPacket(FLPACKET_COMMON_PLAYER_TRADE), Action(action) {}
    // For ADD_TRADE_EQUIP and DEL_TRADE_EQUIP; the health is sent only with ADD_TRADE_EQUIP.
    void SetEquip(const EquipDesc& item);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Decode writes only the fields of the received action.
    unsigned int Action; // PLAYER_TRADE_*
    int Reason = 0;
    // To the client: the ship of the player whose request, offer or answer it is, with
    // INITIATE_TRADE that of the other player. To the server: the client id of the other player, with
    // STOP_TRADE_REQUEST that of the player whose request ends. 0 with TERMINATE_TRADE and, to the
    // server, with SET_TRADE_MONEY, ADD_TRADE_EQUIP, DEL_TRADE_EQUIP and ACCEPT_TRADE.
    unsigned int TargetPlayer = 0;
    int Money = 0;
    unsigned char Accepted = 0;
    GameArchetypeID EquipArchID = (GameArchetypeID)0xffffffff;
    int EquipCount = 0;
    float EquipHealth = 0.0f;
    unsigned short EquipID = 0;
};

class CChatMsgPacket : public CDAPacket
{
public:
    CChatMsgPacket() : CDAPacket(FLPACKET_COMMON_CHATMSG) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int TargetID = 0; // the receiving player's chat id on the way to a client
    // The other end of the message: the sending player, the target on the copy sent back to the
    // sender, a channel, or a source id such as the console's.
    unsigned int SenderID = 0;
    unsigned int DataSize = 0;
    std::unique_ptr<unsigned char[]> Data;
};

class CPopUpDialogPacket : public CDAPacket
{
public:
    CPopUpDialogPacket() : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    RPCFlatText Title;
    RPCFlatText Text;
    // PopUpButton bits (Server/Pub.h): the buttons to show, and on the way back to the server the
    // button the player pressed.
    unsigned int Buttons = 0;
};

class CFireWeaponPacket : public CDAPacket
{
public:
    CFireWeaponPacket() : CDAPacket(FLPACKET_COMMON_FIREWEAPON) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Set(const FireWeaponInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_TargetPos = info.TargetPos;
        m_Hardpoints = info.Hardpoints;
    }
    void GetInfo(FireWeaponInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.TargetPos = m_TargetPos;
        info.Hardpoints = m_Hardpoints;
    }

private:
    WorldObjectID m_ObjectID = NO_OBJECT_ID;
    Vector m_TargetPos = {FLT_MAX, FLT_MAX, FLT_MAX};
    std::vector<unsigned short> m_Hardpoints;
};

class CTractorObjectsPacket : public CDAPacket
{
public:
    CTractorObjectsPacket() : CDAPacket(FLPACKET_COMMON_TRACTOROBJECTS) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Set(const TractorObjectsInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_TractorEquipID = info.TractorEquipID;
        m_TargetIDs = info.TargetIDs;
    }
    void GetInfo(TractorObjectsInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.TractorEquipID = m_TractorEquipID;
        info.TargetIDs = m_TargetIDs;
    }

private:
    WorldObjectID m_ObjectID = NO_OBJECT_ID;
    unsigned short m_TractorEquipID = 0;
    std::vector<WorldObjectID> m_TargetIDs;
};

class CGoTradeLanePacket : public CFieldPacket<CGoTradeLanePacket, FLPACKET_COMMON_GOTRADELANE>
{
public:
    auto Fields() { return std::tie(m_ObjectID, m_TradelaneRing1, m_TradelaneRing2, m_MidLane); }
    void Set(const GoTradelaneInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_TradelaneRing1 = info.TradelaneRing1;
        m_TradelaneRing2 = info.TradelaneRing2;
        m_MidLane = info.MidLane;
    }
    void GetInfo(GoTradelaneInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.TradelaneRing1 = m_TradelaneRing1;
        info.TradelaneRing2 = m_TradelaneRing2;
        info.MidLane = (m_MidLane != 0);
    }

private:
    WorldObjectID m_ObjectID = NO_OBJECT_ID;
    WorldObjectID m_TradelaneRing1 = NO_OBJECT_ID;
    WorldObjectID m_TradelaneRing2 = NO_OBJECT_ID;
    unsigned char m_MidLane = 0; // instant entry without the approach
};

class CJettisonCargoPacket : public CFieldPacket<CJettisonCargoPacket, FLPACKET_COMMON_JETTISONCARGO>
{
public:
    auto Fields() { return std::tie(m_ObjectID, m_ItemID, m_Count); }
    void Set(const JettisonCargoInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_ItemID = info.ItemID;
        m_Count = info.Count;
    }
    void GetInfo(JettisonCargoInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.ItemID = m_ItemID;
        info.Count = m_Count;
    }

private:
    WorldObjectID m_ObjectID = NO_OBJECT_ID;
    unsigned short m_ItemID = 0;
    unsigned int m_Count = 0;
};

class CActivateEquipPacket : public CFieldPacket<CActivateEquipPacket, FLPACKET_COMMON_ACTIVATEEQUIP>
{
public:
    auto Fields() { return std::tie(m_ObjectID, m_EquipID, m_Active); }
    void Set(const ActivateEquipInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_EquipID = info.EquipID;
        m_Active = info.Activate;
    }
    void GetInfo(ActivateEquipInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.EquipID = m_EquipID;
        info.Activate = (m_Active != 0);
    }

private:
    WorldObjectID m_ObjectID = NO_OBJECT_ID;
    unsigned char m_Active = 0;
    unsigned short m_EquipID = 0;
};

class CActivateCruisePacket : public CFieldPacket<CActivateCruisePacket, FLPACKET_COMMON_ACTIVATECRUISE>
{
public:
    auto Fields() { return std::tie(m_ObjectID, m_Active, m_DisruptCruise); }
    void Set(const ActivateCruiseInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_Active = info.Activate;
        m_DisruptCruise = info.DisruptCruise;
    }
    void GetInfo(ActivateCruiseInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.Activate = (m_Active != 0);
        info.DisruptCruise = (m_DisruptCruise != 0);
    }

private:
    WorldObjectID m_ObjectID = NO_OBJECT_ID;
    unsigned char m_Active = 0;
    // The instant flag of ToggleCruise and CEEngine::EngageCruise.
    unsigned char m_DisruptCruise = 0;
};

class CActivateThrustersPacket : public CFieldPacket<CActivateThrustersPacket, FLPACKET_COMMON_ACTIVATETHRUSTERS>
{
public:
    auto Fields() { return std::tie(m_ObjectID, m_Active); }
    void Set(const ActivateThrustersInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_Active = info.Activate;
    }
    void GetInfo(ActivateThrustersInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.Activate = (m_Active != 0);
    }

private:
    WorldObjectID m_ObjectID = NO_OBJECT_ID;
    unsigned char m_Active = 0;
};

class CSetTargetPacket : public CFieldPacket<CSetTargetPacket, FLPACKET_COMMON_SETTARGET>
{
public:
    auto Fields() { return std::tie(m_ObjectID, m_TargetID, m_SubObjID, m_TargetSubObjID); }
    void Set(const SetTargetInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_TargetID = info.TargetObjectID;
        m_SubObjID = info.SubObjID;
        m_TargetSubObjID = info.TargetSubObjID;
    }
    void GetInfo(SetTargetInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.SubObjID = m_SubObjID;
        info.TargetObjectID = m_TargetID;
        info.TargetSubObjID = m_TargetSubObjID;
    }

private:
    WorldObjectID m_ObjectID = NO_OBJECT_ID;
    WorldObjectID m_TargetID = NO_OBJECT_ID;
    unsigned short m_SubObjID = 0;
    unsigned short m_TargetSubObjID = 0;
};

class CStopTradeLanePacket : public CFieldPacket<CStopTradeLanePacket, FLPACKET_COMMON_STOPTRADELANE>
{
public:
    auto Fields() { return std::tie(ShipID, TradeLaneRing1, TradeLaneRing2); }
    WorldObjectID ShipID = NO_OBJECT_ID;
    WorldObjectID TradeLaneRing1 = NO_OBJECT_ID;
    WorldObjectID TradeLaneRing2 = NO_OBJECT_ID;
};
