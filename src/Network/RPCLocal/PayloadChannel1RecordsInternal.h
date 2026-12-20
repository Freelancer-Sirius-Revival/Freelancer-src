// The payload records of channel 1 (FLPACKET_COMMON_*, both directions): what the packet
// classes of PacketClassesInternal.h carry behind their CDAPacket base. The senders fill them through
// the Fill overloads of PayloadChannel1Internal.h; the deliver functions of PayloadChannel1.cpp read them.
//
// Retail: rpclocal.dll.

#pragma once

// ===========================================================================
// Channel-1 payload structures.
//
// UPDATEOBJECT, FIREWEAPON, SETTARGET and TRACTOROBJECTS carry their argument record itself
// (CommonUpdateObjectInfo, FireWeaponInfo, SetTargetInfo, TractorObjectsInfo); their packet
// classes are in PacketClassesInternal.h.
// ===========================================================================

// ch1 op 0x05 FLPACKET_COMMON_CHATMSG.
// The packet owns a copy of the message body.
struct PayloadCommonChatMsg
{
    // The sender's 1st explicit argument. In the IClient direction it is the chat id of the
    // receiving player (the packet goes to its player id); the receiver does not forward it (it
    // passes LOCAL_CLIENT_ID). The IServer direction hands it to SubmitChat as the target.
    unsigned int TargetID;
    // Forwarded as the chat method's 2nd argument. In the IClient direction Server's chat code
    // puts the other end of the message here: the sending player, the target on the copy
    // echoed back to the sender, the universe or system channel's id, or a source id such as
    // the console's or the group messages'.
    unsigned int SenderID;
    unsigned int Size;         // operator new() argument and memcpy length
    void* Buffer;              // owned by the packet
};

// ch1 op 0x08 FLPACKET_COMMON_ACTIVATEEQUIP. Mirrors ActivateEquipInfo with the bool and
// the 16-bit id swapped round.
struct PayloadCommonActivateEquip
{
    unsigned int ObjectID;
    unsigned char Activate;
    unsigned short EquipID;
};

// ch1 op 0x0e FLPACKET_COMMON_ACTIVATECRUISE.
// Same order as ActivateCruiseInfo.
struct PayloadCommonActivateCruise
{
    unsigned int ObjectID;
    unsigned char Activate;
    // ActivateCruiseInfo::DisruptCruise: the instant flag of ToggleCruise and
    // CEEngine::EngageCruise (an instant engage completes the charge at once, an instant
    // disengage starts the disruption timer).
    unsigned char DisruptCruise;
};

// ch1 op 0x0f FLPACKET_COMMON_GOTRADELANE. Same order as GoTradelaneInfo.
struct PayloadCommonGoTradelane
{
    unsigned int ObjectID;
    unsigned int TradelaneRing1;
    unsigned int TradelaneRing2;
    unsigned char MidLane;    // instant entry skips the approach
};

// ch1 op 0x10 FLPACKET_COMMON_STOPTRADELANE.
// IClient's four-argument method serializes only the ship id (the rings stay zero); the
// IServerImpl sender writes all three. Both receivers forward all three.
struct PayloadCommonStopTradelane
{
    unsigned int ShipID;   // the sender's 2nd argument
    unsigned int TradelaneRing1;   // entrance ring (IServer); zero (IClient)
    unsigned int TradelaneRing2;   // exit ring (IServer); zero (IClient)
};

// The buffer family -- ch1 ops 0x11, 0x13, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1c. Every
// receiver calls the real client with (1, Buffer, Size).
//
// OwnsBuffer is the ownership flag; its one reader is the class destructor, which frees
// the block only when it is set. The constructors zero buffer and flag. The IClient
// senders:
//   * 0x16 REQUEST_BEST_PATH and 0x18 REQUEST_PLAYER_STATS copy the caller's bytes and set
//     the flag -- the packet owns its copy;
//   * 0x13 / 0x17 / 0x19 / 0x1a / 0x1c store the caller's pointer and set the flag -- the
//     packet takes the caller's block over (every Server.dll caller hands a fresh block);
//   * 0x11 SET_WEAPON_GROUP stores the caller's pointer with the flag clear -- the one
//     borrower. The caller must keep the bytes alive until the queued packet is delivered.
// The wire decoders set the flag on the block they allocate.
struct PayloadCommonBuffer
{
    void* Buffer;              // sender's 2nd argument
    unsigned int Size;         // sender's 3rd argument
    unsigned char OwnsBuffer; // the destructor frees buffer when set
};

// ch1 op 0x12 FLPACKET_COMMON_PLAYER_TRADE.
// Eight senders, all writing the same packet type with a different bitmask in SubType; the
// receiver switches on it. Each sub-type writes only the fields it needs and leaves the rest
// at the defaults of CCommonPlayerTradePacket's constructor (PacketClassesInternal.h), including
// 0xffffffff for EquipArchID.
struct PayloadCommonPlayerTrade
{
    unsigned int SubType;       // 1, 2, 4, 8, 0x10, 0x20, 0x40 or 0x80
    unsigned int Reason;    // TradeEndReason for PLAYER_TRADE_TERMINATE_TRADE
    unsigned int ShipID;    // every sub-type except 2; what it names is not known for every sub-type
    unsigned int Money;         // sub-type 4 only (SetTradeMoney)
    unsigned char Accepted;    // sub-type 0x40 only (AcceptTrade)
    unsigned int EquipArchID;   // sub-types 8 / 0x10
    unsigned int EquipCount;    // sub-types 8 / 0x10
    float EquipStatus;          // sub-type 8 only
    unsigned short EquipID;     // sub-types 8 / 0x10
};

// ch1 op 0x14 FLPACKET_COMMON_JETTISONCARGO.
// Same order as JettisonCargoInfo.
struct PayloadCommonJettisonCargo
{
    unsigned int ObjectID;
    unsigned short ItemID;
    unsigned int Count;
};

// ch1 op 0x15 FLPACKET_COMMON_ACTIVATETHRUSTERS.
struct PayloadCommonActivateThrusters
{
    unsigned int ObjectID;
    unsigned char Activate;
};

// ch1 op 0x1b FLPACKET_COMMON_POP_UP_DIALOG.
// Each FmtStr is sized, allocated and flattened with Common's FmtStr::Flatten; the receiver
// unflattens it.
struct PayloadCommonPopUpDialog
{
    unsigned int TitleSize;     // flattened size of the 1st FmtStr
    void* TitleData;          // flattened bytes of the 1st FmtStr
    unsigned int TextSize;     // flattened size of the 2nd FmtStr
    void* TextData;          // flattened bytes of the 2nd FmtStr
    // Button bits (1 yes, 2 no, 4 later, 8 ok/close): server -> client the buttons to show
    // (freelancer.exe's NNMissionMessagePopUp), client -> server the one clicked
    // (IServerImpl::PopUpDialog's only field).
    unsigned int Buttons;
};
