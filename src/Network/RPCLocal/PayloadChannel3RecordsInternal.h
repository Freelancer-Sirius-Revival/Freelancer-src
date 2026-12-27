// The payload records of channel 3 (FLPACKET_CLIENT_*, client -> server): what the packet
// classes of PacketClassesInternal.h carry. A packet that carries its argument record itself has
// no record here (see IServerTypes.h).
//
// Retail: rpclocal.dll.

#pragma once

#include "Server/Controller.h"
#include "Server/IServerTypes.h"

#include <string>
#include <vector>

// The session id is never in the packet; the receiver uses that of the pump.

struct PayloadClientReqRemoveItem
{
    unsigned short EquipID;
    int Count;
};

struct PayloadClientScanCargo
{
    WorldObjectID ScannerID;
    WorldObjectID TargetID;
};

// LAUNCHCOMPLETE. BaseObjID is the object that the ship launched from.
struct PayloadClientLaunchComplete
{
    WorldObjectID BaseObjID;
    WorldObjectID ShipID;
};

// JUMPINCOMPLETE. SystemID is the system that the ship arrived in.
struct PayloadClientJumpInComplete
{
    StarSystemID SystemID;
    WorldObjectID ShipID;
};

// HAIL: the player's ship, the hailed object and the player's system.
struct PayloadClientHail
{
    WorldObjectID ShipID;
    WorldObjectID TargetID;
    StarSystemID SystemID;
};

// COMMCOMPLETE. MsgID is the last line that was spoken.
struct PayloadClientCommComplete
{
    WorldObjectID SenderID;
    WorldObjectID ReceiverID;
    unsigned int MsgID;
    CommResult Result;
};

// REQUESTBASEINFO and REQUESTLOCATIONINFO.
struct PayloadClientInfoRequest
{
    unsigned int ID;              // base or location
    bool Full;
};

struct PayloadClientMissionResponse
{
    unsigned int OfferID;
    pub::Controller::MissionOfferKind OfferKind;
    bool Accepted;
};

struct PayloadClientReqAddItem
{
    GameArchetypeID ArchID;
    std::string Hardpoint;
    int Count;
    float Health;
    bool Mounted;
};

struct PayloadClientReqModifyItem
{
    unsigned short EquipID;
    std::string Hardpoint;
    int Count;
    float Health;
    bool Mounted;
};

struct PayloadClientSaveGame
{
    CharacterID CharID;
    std::wstring Description;
};

struct PayloadClientMineAsteroid
{
    StarSystemID SystemID;
    Vector Position;
    GameArchetypeID LootID;
    GameArchetypeID SecondaryLoot;
    unsigned int Quantity;
};

// DBGCREATESHIP. Nothing sends it, and the receiver only logs it. The meaning of the Unused members
// is not known.
struct PayloadClientDbgCreateShip
{
    unsigned int UnusedValue1;
    unsigned int UnusedValue2;
    unsigned int UnusedValue3;
    unsigned int UnusedValue4;
    unsigned int UnusedValue5;
    Vector UnusedVector1;
    Vector UnusedVector2;
    Quaternion Orientation;
    unsigned int UnusedValue6;
    std::wstring Name;
    unsigned int CostumeHead;
    unsigned int CostumeBody;
    unsigned int CostumeLeftHand;
    unsigned int CostumeRightHand;
    std::vector<unsigned int> CostumeAccessories;
    std::vector<unsigned char> BlockA;
    std::vector<unsigned char> BlockB;
};

// DBGDESTROYOBJECT. Nothing sends it, and the receiver only logs it. The meaning of the members is
// not known.
struct PayloadClientDbgDestroyObject
{
    unsigned int UnusedDword;
    unsigned short UnusedWord;
};

// DBGRELOCATE_SHIP. Nothing sends it, and the receiver only logs it. The meaning of UnusedValue is
// not known.
struct PayloadClientDbgRelocateShip
{
    unsigned int UnusedValue;
    Vector Position;
};

// DBGCONSOLE. Nothing sends it.
struct PayloadClientDbgConsole
{
    unsigned int UnusedZero;      // 0; nothing else sets or reads it
    char Text[128];
};

// REQUEST_EVENT. The event type is cut to a byte.
struct PayloadClientRequestEvent
{
    unsigned char EventType;      // RequestEventType
    WorldObjectID ShipID;
    WorldObjectID TargetID;
    WorldObjectID SecondID;
    bool NoTimeout;
};

// REQUEST_CANCEL. The event type and the last argument are cut to a byte.
struct PayloadClientRequestCancel
{
    unsigned char EventType;      // RequestEventType
    WorldObjectID ShipID;
    WorldObjectID TargetID;
    unsigned char UnusedValue;    // nothing reads it
};

// REQINVINCIBILITY. The reason is cut to a byte.
struct PayloadClientInvincibility
{
    WorldObjectID ShipID;
    bool Invincible;
    unsigned char Reason;         // InvincibilityReason
};
