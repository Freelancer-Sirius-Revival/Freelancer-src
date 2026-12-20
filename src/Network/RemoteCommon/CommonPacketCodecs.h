// The packet classes of the COMMON channel (channel 1: the packets both sides send), shared by
// RemoteClient.dll and remoteserver.dll and defined in CommonPacketCodecs.cpp.
//
// The packet classes keep each sender's ownership contract, with native C++ containers.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPCWireStream.h"
#include "Common/INIReader.h"
#include "Common/PhySys.h"
#include "Server/IServerTypes.h"
#include <vector>

// Eight packet types carry a length followed by raw bytes. Only packets with OwnsData set
// release the buffer on destruction.
class CCommonBufferPacketBase : public CDAPacket
{
public:
    CCommonBufferPacketBase(unsigned int id, bool nullTerminate);
    ~CCommonBufferPacketBase() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;

    // BorrowData leaves ownership unchanged. AdoptData transfers it to the packet.
    void BorrowData(unsigned char* data, unsigned int size);
    void AdoptData(unsigned char* data, unsigned int size);
    // Both copy the bytes. CopyDataIfNull reuses an existing buffer without resizing it.
    void CopyData(const void* data, unsigned int size);
    void CopyDataIfNull(const void* data, unsigned int size);

    unsigned char* Data;
    unsigned int DataSize; // The constructor leaves this unset.
    bool OwnsData;
private:
    const bool m_NullTerminate;
};

template<unsigned int id, bool terminatePayloadData = false>
class CCommonBufferPacket : public CCommonBufferPacketBase
{
public:
    CCommonBufferPacket() : CCommonBufferPacketBase(id, terminatePayloadData) {}
    static int Factory(CDAPacket** outPacket)
    {
        return RPCPacketFactory<CCommonBufferPacket>(outPacket);
    }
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
    CUpdateObjectPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket)
    {
        return RPCPacketFactory<CUpdateObjectPacket>(outPacket);
    }
    // SPObjUpdateInfo::State on the way to the server; freelancer.exe stores it as the ship's
    // BehaviorIndex.
    unsigned char State;
    unsigned int ObjectID;
    Vector Position;
    Quaternion Orientation;
    float UpdateTime;
    // The ship's throttle: SPObjUpdateInfo's ThrottleBits on the way to the server; on the way
    // to a client freelancer.exe passes it to CShip::SetThrottle.
    float Throttle;
};

class CPlayerTradePacket : public CDAPacket
{
public:
    CPlayerTradePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket)
    {
        return RPCPacketFactory<CPlayerTradePacket>(outPacket);
    }
    // Fields coexist; a variant would discard untouched decode state.
    unsigned int Action;
    int Reason;
    unsigned int TargetPlayer;
    int Money;
    unsigned char Accepted;
    unsigned int EquipArchID;
    int EquipCount;
    float EquipHealth;
    unsigned short EquipID;
};

class CChatMsgPacket : public CDAPacket
{
public:
    CChatMsgPacket();
    ~CChatMsgPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket)
    {
        return RPCPacketFactory<CChatMsgPacket>(outPacket);
    }
    unsigned int TargetID; // the receiving player's chat id on the way to a client
    // IChatClient::SendCommonChatMsg's 2nd chat id: the other end of the message (the sending
    // player, the target on the copy echoed back to the sender, a channel or a source id such
    // as the console's).
    unsigned int SenderID;
    unsigned int DataSize;
    unsigned char* Data;
};

class CPopUpDialogPacket : public CDAPacket
{
public:
    CPopUpDialogPacket();
    ~CPopUpDialogPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket)
    {
        return RPCPacketFactory<CPopUpDialogPacket>(outPacket);
    }
    unsigned int TitleSize;
    unsigned char* TitleData;
    unsigned int TextSize;
    unsigned char* TextData;
    // PopUpButton bits (Server/Pub.h): the buttons the client shows, and on the way back to
    // the server the button the player pressed.
    unsigned int Buttons;
};

class CFireWeaponPacket : public CDAPacket
{
public:
    CFireWeaponPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The sender's fields from the call's argument.
    void SetInfo(const FireWeaponInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_TargetPos = info.TargetPos;
        m_Hardpoints = info.Hardpoints;
    }
    // The receiver's call argument from the fields.
    void GetInfo(FireWeaponInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.TargetPos = m_TargetPos;
        info.Hardpoints = m_Hardpoints;
    }

private:
    unsigned int m_ObjectID;
    Vector m_TargetPos;
    std::vector<unsigned short> m_Hardpoints;
};

class CTractorObjectsPacket : public CDAPacket
{
public:
    CTractorObjectsPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The sender's fields from the call's argument.
    void SetInfo(const TractorObjectsInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_TractorEquipID = info.TractorEquipID;
        m_TargetIDs = info.TargetIDs;
    }
    // The receiver's call argument from the fields.
    void GetInfo(TractorObjectsInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.TractorEquipID = m_TractorEquipID;
        info.TargetIDs = m_TargetIDs;
    }

private:
    unsigned int m_ObjectID;
    unsigned short m_TractorEquipID;
    std::vector<unsigned int> m_TargetIDs;
};

class CGoTradeLanePacket : public CDAPacket
{
public:
    CGoTradeLanePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The sender's fields from the call's argument.
    void SetInfo(const GoTradelaneInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_TradelaneRing1 = info.TradelaneRing1;
        m_TradelaneRing2 = info.TradelaneRing2;
        m_MidLane = info.MidLane;
    }
    // The receiver's call argument from the fields.
    void GetInfo(GoTradelaneInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.TradelaneRing1 = m_TradelaneRing1;
        info.TradelaneRing2 = m_TradelaneRing2;
        info.MidLane = (m_MidLane != 0);
    }

private:
    unsigned int m_ObjectID;
    unsigned int m_TradelaneRing1;
    unsigned int m_TradelaneRing2;
    unsigned char m_MidLane; // instant entry skips the approach
};

class CJettisonCargoPacket : public CDAPacket
{
public:
    CJettisonCargoPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The sender's fields from the call's argument.
    void SetInfo(const JettisonCargoInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_ItemID = info.ItemID;
        m_Count = info.Count;
    }
    // The receiver's call argument from the fields.
    void GetInfo(JettisonCargoInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.ItemID = m_ItemID;
        info.Count = m_Count;
    }

private:
    unsigned int m_ObjectID;
    unsigned short m_ItemID;
    unsigned int m_Count;
};

class CActivateEquipPacket : public CDAPacket
{
public:
    CActivateEquipPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATEEQUIP), m_EquipID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        // Every failed reservation returns PACKET_ENCODE_OVERFLOW.
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, sizeof(m_ObjectID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipID, sizeof(m_EquipID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Active, sizeof(m_Active))) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, sizeof(m_ObjectID))) return MarshalError;
        if (!stream.Get(&m_EquipID, sizeof(m_EquipID))) return MarshalError;
        if (!stream.Get(&m_Active, sizeof(m_Active))) return MarshalError;
        return stream.Finish(outLength, false);
    }
    // The sender's fields from the call's argument.
    void SetInfo(const ActivateEquipInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_EquipID = info.EquipID;
        m_Active = info.Activate;
    }
    // The receiver's call argument from the fields.
    void GetInfo(ActivateEquipInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.EquipID = m_EquipID;
        info.Activate = (m_Active != 0);
    }

private:
    unsigned int m_ObjectID;
    unsigned char m_Active;
    unsigned short m_EquipID;
};

class CActivateCruisePacket : public CDAPacket
{
public:
    CActivateCruisePacket() : CDAPacket(FLPACKET_COMMON_ACTIVATECRUISE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        // Every failed reservation returns PACKET_ENCODE_OVERFLOW.
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, sizeof(m_ObjectID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Active, sizeof(m_Active))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_DisruptCruise, sizeof(m_DisruptCruise))) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, sizeof(m_ObjectID))) return MarshalError;
        if (!stream.Get(&m_Active, sizeof(m_Active))) return MarshalError;
        if (!stream.Get(&m_DisruptCruise, sizeof(m_DisruptCruise))) return MarshalError;
        return stream.Finish(outLength, false);
    }
    // The sender's fields from the call's argument.
    void SetInfo(const ActivateCruiseInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_Active = info.Activate;
        m_DisruptCruise = info.DisruptCruise;
    }
    // The receiver's call argument from the fields.
    void GetInfo(ActivateCruiseInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.Activate = (m_Active != 0);
        info.DisruptCruise = (m_DisruptCruise != 0);
    }

private:
    unsigned int m_ObjectID;
    unsigned char m_Active;
    // ActivateCruiseInfo::DisruptCruise, the instant flag of ToggleCruise and
    // CEEngine::EngageCruise.
    unsigned char m_DisruptCruise;
};

class CActivateThrustersPacket : public CDAPacket
{
public:
    CActivateThrustersPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATETHRUSTERS) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        // Every failed reservation returns PACKET_ENCODE_OVERFLOW.
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, sizeof(m_ObjectID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Active, sizeof(m_Active))) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, sizeof(m_ObjectID))) return MarshalError;
        if (!stream.Get(&m_Active, sizeof(m_Active))) return MarshalError;
        return stream.Finish(outLength, false);
    }
    // The sender's fields from the call's argument.
    void SetInfo(const ActivateThrustersInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_Active = info.Activate;
    }
    // The receiver's call argument from the fields.
    void GetInfo(ActivateThrustersInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.Activate = (m_Active != 0);
    }

private:
    unsigned int m_ObjectID;
    unsigned char m_Active;
};

class CSetTargetPacket : public CDAPacket
{
public:
    CSetTargetPacket() : CDAPacket(FLPACKET_COMMON_SETTARGET), m_SubObjID(0), m_TargetSubObjID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        // Every failure returns PACKET_ENCODE_OVERFLOW.
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, sizeof(m_ObjectID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TargetID, sizeof(m_TargetID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_SubObjID, sizeof(m_SubObjID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TargetSubObjID, sizeof(m_TargetSubObjID))) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, sizeof(m_ObjectID))) return MarshalError;
        if (!stream.Get(&m_TargetID, sizeof(m_TargetID))) return MarshalError;
        if (!stream.Get(&m_SubObjID, sizeof(m_SubObjID))) return MarshalError;
        if (!stream.Get(&m_TargetSubObjID, sizeof(m_TargetSubObjID))) return MarshalError;
        return stream.Finish(outLength, false);
    }
    // The sender's fields from the call's argument.
    void SetInfo(const SetTargetInfo& info)
    {
        m_ObjectID = info.ObjectID;
        m_TargetID = info.TargetObjectID;
        m_SubObjID = info.SubObjID;
        m_TargetSubObjID = info.TargetSubObjID;
    }
    // The receiver's call argument from the fields.
    void GetInfo(SetTargetInfo& info) const
    {
        info.ObjectID = m_ObjectID;
        info.SubObjID = m_SubObjID;
        info.TargetObjectID = m_TargetID;
        info.TargetSubObjID = m_TargetSubObjID;
    }

private:
    unsigned int m_ObjectID;
    unsigned int m_TargetID;
    unsigned short m_SubObjID;
    unsigned short m_TargetSubObjID;
};

class CStopTradeLanePacket : public CDAPacket
{
public:
    CStopTradeLanePacket() : CDAPacket(FLPACKET_COMMON_STOPTRADELANE), ShipID(0), TradeLaneRing1(0), TradeLaneRing2(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        // Every failed reservation returns PACKET_ENCODE_OVERFLOW.
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&ShipID, sizeof(ShipID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&TradeLaneRing1, sizeof(TradeLaneRing1))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&TradeLaneRing2, sizeof(TradeLaneRing2))) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&ShipID, sizeof(ShipID))) return MarshalError;
        if (!stream.Get(&TradeLaneRing1, sizeof(TradeLaneRing1))) return MarshalError;
        if (!stream.Get(&TradeLaneRing2, sizeof(TradeLaneRing2))) return MarshalError;
        return stream.Finish(outLength, false);
    }
    unsigned int ShipID;
    unsigned int TradeLaneRing1;
    unsigned int TradeLaneRing2;
};
