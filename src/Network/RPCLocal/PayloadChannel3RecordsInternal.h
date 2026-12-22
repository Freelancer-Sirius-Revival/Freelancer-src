// The payload records of channel 3 (FLPACKET_CLIENT_*, client -> server): what the packet
// classes of PacketClassesInternal.h carry. A packet that carries its argument record itself has
// no record here (see IServerTypes.h).
//
// Retail: rpclocal.dll.

#pragma once

#include "Server/IServerTypes.h"

// The session id is never in the packet; the receiver uses that of the pump.

struct PayloadClientDword
{
    unsigned int Value;
};

struct PayloadClientFloat
{
    float Value;
};

// GFGOODSELL, GFGOODVAPORIZED and SETMANEUVER.
struct PayloadClientDwordTriple
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
};

struct PayloadClientReqRemoveItem
{
    unsigned int EquipID;
    unsigned int Count;
};

struct PayloadClientScanCargo
{
    unsigned int ScannerID;
    unsigned int TargetID;
};

// LAUNCHCOMPLETE. BaseObjID is the object that the ship launched from.
struct PayloadClientLaunchComplete
{
    unsigned int BaseObjID;
    unsigned int ShipID;
};

// JUMPINCOMPLETE. SystemID is the system that the ship arrived in.
struct PayloadClientJumpInComplete
{
    unsigned int SystemID;
    unsigned int ShipID;
};

// HAIL: the player's ship, the hailed object and the player's system.
struct PayloadClientHail
{
    unsigned int ShipID;
    unsigned int TargetID;
    unsigned int SystemID;
};

// COMMCOMPLETE. MsgID is the last line that was spoken.
struct PayloadClientCommComplete
{
    unsigned int SenderID;
    unsigned int ReceiverID;
    unsigned int MsgID;
    unsigned int Result;          // CommResult
};

struct PayloadClientGFGoodBuy
{
    unsigned int BaseID;
    unsigned int Field_0x04;      // always 0 from the client
    unsigned int GoodID;
    unsigned int Count;
};

// LOGIN. The receiver cuts the account name to 39 characters and the password to 15. The rest of
// both fields is 0.
struct PayloadClientLogin
{
    wchar_t AccountName[0x100];
    wchar_t Password[0x100];
    unsigned char CreateFlag;
};

// REQUESTBASEINFO and REQUESTLOCATIONINFO.
struct PayloadClientInfoRequest
{
    unsigned int ID;              // base or location
    unsigned char Full;
};

struct PayloadClientMissionResponse
{
    unsigned int OfferID;
    unsigned int OfferKind;       // pub::Controller::MissionOfferKind
    unsigned char Accepted;
};

struct PayloadClientReqAddItem
{
    unsigned int ArchID;
    int Count;
    unsigned int HardpointSize;   // with the terminator
    float Health;
    unsigned char Mounted;
    char* Hardpoint;              // owned by the packet
};

struct PayloadClientReqModifyItem
{
    int Count;
    unsigned int HardpointSize;   // with the terminator
    unsigned int EquipID;
    float Health;
    unsigned char Mounted;
    char* Hardpoint;              // owned by the packet
};

struct PayloadClientSaveGame
{
    CharacterID CharID;
    wchar_t* Description;             // owned by the packet
    unsigned int DescriptionCount;    // in characters, with the terminator; the receiver does not read it
};

struct PayloadClientMineAsteroid
{
    unsigned int SystemID;
    Vector Position;
    unsigned int LootID;
    unsigned int SecondaryLoot;
    unsigned int Quantity;
};

// DBGCREATESHIP. Nothing sends it, so the meaning of most fields is not known. The packet owns
// the four blocks.
struct PayloadClientDbgCreateShip
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
    unsigned int Field_0x0c;
    unsigned int Field_0x10;
    Vector Field_0x14;
    Vector Field_0x20;
    Quaternion Orientation;
    unsigned int Field_0x3c;
    wchar_t* NameChars;
    unsigned int NameCharCount;     // in characters
    unsigned int BlockASize;        // in bytes
    unsigned int BlockBSize;        // in bytes
    unsigned int Field_0x50;
    unsigned int Field_0x54;
    unsigned int Field_0x58;
    unsigned int Field_0x5c;
    unsigned int DwordArrayCount;   // in dwords
    unsigned int* DwordArray;
    void* BlockA;
    void* BlockB;
};

// DBGDESTROYOBJECT. Nothing sends it; the meaning of the fields is not known.
struct PayloadClientDbgDestroyObject
{
    unsigned int Field_0x00;
    unsigned short Field_0x04;
};

// DBGRELOCATE_SHIP. Nothing sends it; the meaning of the fields is not known.
struct PayloadClientDbgRelocateShip
{
    unsigned int Field_0x00;
    Vector Field_0x04;
};

struct PayloadClientBlob
{
    unsigned int Size;
    void* Buffer;                 // owned by the packet
};

// DBGCONSOLE. Nothing sends it.
struct PayloadClientDbgConsole
{
    unsigned int Field_0x00;      // meaning not known
    char Text[128];
};

// REQUEST_EVENT.
struct PayloadClientRequestEvent
{
    unsigned char EventType;      // RequestEventType
    unsigned int ShipID;
    unsigned int TargetID;
    unsigned int SecondID;
    unsigned char Flag;          // the noTimeout argument
};

struct PayloadClientRequestCancel
{
    unsigned char EventType;      // RequestEventType
    unsigned int ShipID;
    unsigned int TargetID;
    // The low byte of the fourth argument of IServer::RequestCancel. Content does not read it.
    unsigned char Field_0x0c;
};

// CREATENEWCHAR. CreateCharacterInfo::Name is shorter; the receiver cuts the name to 23
// characters.
struct PayloadClientCreateNewChar
{
    wchar_t Name[0x40];
    unsigned int FactionID;
    unsigned int BaseID;
    unsigned int PackageID;
    unsigned int PilotID;
};

struct PayloadClientBadLandsObjCollision
{
    unsigned int ObjectID;
    unsigned short SubObjID;
    unsigned int BadLandsObjID;
};

struct PayloadClientUseItem
{
    unsigned int ObjectID;
    unsigned short ItemID;
    unsigned short Count;
};

struct PayloadClientInvincibility
{
    unsigned int ShipID;
    unsigned char Reason;         // InvincibilityReason
    unsigned char Invincible;
};
