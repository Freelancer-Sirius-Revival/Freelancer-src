// The payload records of channel 1 (FLPACKET_COMMON_*, both directions): what the packet
// classes of PacketClassesInternal.h carry.
//
// Retail: rpclocal.dll.

#pragma once

#include <vector>

enum class GameArchetypeID : unsigned int;  // Common/IDTypes.h
enum class WorldObjectID : unsigned int;  // Common/IDTypes.h

// Every packet whose methods have one argument record carries that record itself.

struct PayloadCommonChatMsg
{
    // To the client: the player who gets the message; the client receives LOCAL_CLIENT_ID
    // instead. To the server: the target.
    unsigned int TargetID;
    // To the client: the sending player, the target on the copy that goes back to the sender, the
    // id of the universe or system channel, or a source such as the console. To the server: 0.
    unsigned int SenderID;
    std::vector<unsigned char> Buffer;
};

// To the client only the ship is sent and the rings are 0.
struct PayloadCommonStopTradelane
{
    WorldObjectID ShipID;
    WorldObjectID TradelaneRing1;
    WorldObjectID TradelaneRing2;
};

// COMMON_PLAYER_TRADE. A field that the action does not use keeps its default; EquipArchID is
// then 0xffffffff.
struct PayloadCommonPlayerTrade
{
    unsigned int Action;         // PLAYER_TRADE_*
    unsigned int Reason;         // TradeEndReason; TERMINATE_TRADE
    // To the client: the ship of the player whose request, offer or answer it is, with
    // INITIATE_TRADE that of the other player. To the server: the client id of the other player, with
    // STOP_TRADE_REQUEST that of the player whose request ends. 0 with TERMINATE_TRADE and, to the
    // server, with SET_TRADE_MONEY, ADD_TRADE_EQUIP, DEL_TRADE_EQUIP and ACCEPT_TRADE.
    unsigned int ShipID;
    unsigned int Money;          // SET_TRADE_MONEY
    unsigned char Accepted;      // ACCEPT_TRADE
    GameArchetypeID EquipArchID; // ADD_TRADE_EQUIP, DEL_TRADE_EQUIP
    unsigned int EquipCount;     // as EquipArchID
    float EquipHealth;           // ADD_TRADE_EQUIP
    unsigned short EquipID;      // as EquipArchID
};

// The two texts are flattened FmtStrs.
struct PayloadCommonPopUpDialog
{
    std::vector<unsigned char> Title;
    std::vector<unsigned char> Text;
    // PopUpButton bits: to the client the buttons to show, to the server the one that was
    // clicked.
    unsigned int Buttons;
};
