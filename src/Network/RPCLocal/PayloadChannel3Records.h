// The payload records of channel 3 (FLPACKET_CLIENT_*, client -> server): what the packet
// classes of PacketClasses.h carry behind their CDAPacket base. The senders fill them through
// the Fill overloads of PayloadChannel3.h; the deliver functions of PayloadChannel3.cpp read them.
//
// Retail: rpclocal.dll.

#pragma once

#include "Server/IServerTypes.h"

// ===========================================================================
// Channel-3 payload structures (client -> server, the IServer direction).
//
// The sender is the IServerImpl method, the receiver the channel-3 case of
// RPCDispatchToServer, which calls one method of the real IServer (the session's RealServer); the
// IServer signatures in IServer.h agree with every field order. Where the sender permutes its
// argument struct (BADLANDSOBJCOLLISION, REQMODIFYITEM, REQINVINCIBILITY,
// CREATENEWCHAR) the receiver is the strict inverse.
//
// Argument order: the session id is usually the last IServer argument, never serialized;
// the receiver supplies the connection id the pump passes in. A few methods take the session
// first (InterfaceItemUsed, RTCDone, AbortMission, MissionSaveB, SetManeuver); for those
// the second argument is serialized.
//
// The senders fill these payloads through the Fill overloads of PayloadChannel3.h.
// ===========================================================================

// --- generic shapes, reused by many opcodes -------------------------------

// One dword. ch3 0x04, 0x07, 0x0b, 0x0d, 0x0e, 0x0f, 0x13, 0x15, 0x1b, 0x1c, 0x24,
// 0x35, 0x3b, 0x41, 0x45, 0x46, 0x47.
struct PayloadClientDword
{
    unsigned int Field_0x00;
};

// One float. ch3 0x3b REQHULLSTATUS, 0x46 REQDIFFICULTYSCALE.
struct PayloadClientFloat
{
    float Field_0x00;
};

// Two dwords. ch3 0x19, 0x2b, 0x3e, 0x43.
struct PayloadClientDwordPair
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
};

// Three dwords. ch3 0x11 GFGOODSELL, 0x3c GFGOODVAPORIZED, 0x2f SETMANEUVER, 0x3f HAIL.
struct PayloadClientDwordTriple
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
};

// Four dwords. ch3 0x12 GFGOODBUY, 0x37 COMMCOMPLETE.
struct PayloadClientDwordQuad
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
    unsigned int Field_0x0c;
};

// --- per-opcode views of the generic shapes --------------------------------
// The wire codecs keep the shapes above; the fill functions and receivers use these.

// ch3 0x19 REQREMOVEITEM: IServer::ReqRemoveItem(ushort, int, uint), the equip id
// zero-extended into the first dword.
struct PayloadClientReqRemoveItem
{
    unsigned int EquipID;         // read back as a word
    unsigned int Count;
};

// ch3 0x2b CARGOSCAN: IServer::SPScanCargo(uint const&, uint const&, uint).
struct PayloadClientScanCargo
{
    unsigned int ScannerID;
    unsigned int TargetID;
};

// ch3 0x3e LAUNCHCOMPLETE: Common's CLaunchAction hands the ship's IObjAffect the base
// object's id; freelancer.exe forwards it with the ship's own id.
struct PayloadClientLaunchComplete
{
    unsigned int BaseObjID;
    unsigned int ShipID;
};

// ch3 0x43 JUMPINCOMPLETE: Common's CJumpInAction hands the ship's IObjAffect the arrival
// system's id; freelancer.exe forwards it with the ship's own id.
struct PayloadClientJumpInComplete
{
    unsigned int SystemID;
    unsigned int ShipID;
};

// ch3 0x3f HAIL: the target panel's comm button sends (own ship, hailed object, own system).
struct PayloadClientHail
{
    unsigned int ShipID;
    unsigned int TargetID;
    unsigned int SystemID;
};

// ch3 0x37 COMMCOMPLETE: the comm HUD reports (sender, receiver, last line's id, result).
struct PayloadClientCommComplete
{
    unsigned int SenderID;
    unsigned int ReceiverID;
    unsigned int MsgID;
    unsigned int Result;          // CommResult
};

// ch3 0x12 GFGOODBUY: IServer::GFGoodBuy(GFGoodBuyInfo const&, uint); the sender copies the
// struct's four dwords straight through, the receiver rebuilds it
// in the same order.
struct PayloadClientGFGoodBuy
{
    unsigned int BaseID;          // GFGoodBuyInfo::BaseID
    unsigned int Field_0x04;      // GFGoodBuyInfo::Field_0x04, always 0 from the client
    unsigned int GoodID;          // GFGoodBuyInfo::GoodID
    unsigned int Count;           // GFGoodBuyInfo::Count
};

// --- per-opcode shapes ----------------------------------------------------

// ch3 0x01 FLPACKET_CLIENT_LOGIN.
// Sender IServerImpl::Login, receiver the LOGIN case of RPCDispatchToServer.
//
// The sender zeroes the payload, wcscpy's LoginInfo's AccountName and Password into the two
// wchar_t[256] fields and puts the low byte of CreateFlag behind them. The
// receiver wcsncpy's them into a file-static LoginInfo (caps 0x28 and 0x10 wide
// characters), NUL-terminates both and stores the flag byte.
//
// Bytes past each string's NUL are zero.
struct PayloadClientLogin
{
    wchar_t AccountName[0x100];   // wcscpy'd, receiver re-caps it at 0x28 wchars
    wchar_t Password[0x100];      // wcscpy'd from LoginInfo::Password, re-capped at 0x10
    unsigned char CreateFlag;     // <- LoginInfo::CreateFlag
};

// ch3 0x03 FLPACKET_CLIENT_MUNCOLLISION. The payload is the argument record
// SPMunitionCollisionInfo (IServerTypes.h).

// ch3 0x06 FLPACKET_CLIENT_SELECTCHARACTER and ch3 0x3a FLPACKET_CLIENT_DESTROYCHAR,
// payload 0x200. The senders do CharacterID::operator= into the payload; the receiver passes
// the payload to IServer::CharacterSelect / DestroyCharacter. The payload is a CharacterID
// (static_assert in IServerTypes.h), so no wire struct is declared.

// ch3 0x08 FLPACKET_CLIENT_REQUESTBASEINFO and 0x09 REQUESTLOCATIONINFO.
// The session id (2nd argument) is dropped; the bool 3rd argument travels as a byte.
struct PayloadClientInfoRequest
{
    unsigned int ID;              // base / location id
    unsigned char Full;
};

// ch3 0x0c FLPACKET_CLIENT_OBJCOLLISION. The payload is the argument record
// SPObjCollisionInfo (IServerTypes.h).

// ch3 0x14 FLPACKET_CLIENT_MISSIONRESPONSE.
// Sender IServerImpl::MissionResponse.
struct PayloadClientMissionResponse
{
    unsigned int OfferID;         // <- 1st argument
    unsigned int OfferKind;       // <- 2nd argument (ulong)
    unsigned char Accepted;      // <- 3rd argument
};

// ch3 0x18 FLPACKET_CLIENT_REQADDITEM.
// Sender IServerImpl::ReqAddItem. The hardpoint string goes through a block writer (block
// in Hardpoint, length in HardpointSize); the packet owns the copy. The receiver calls
//   ReqAddItem(ArchID, Hardpoint, Count, Health, Mounted, session).
struct PayloadClientReqAddItem
{
    unsigned int ArchID;
    int Count;
    unsigned int HardpointSize;   // written by the block writer
    float Health;
    unsigned char Mounted;
    char* Hardpoint;              // packet-owned copy
};

// ch3 0x1a FLPACKET_CLIENT_REQMODIFYITEM.
// Sender IServerImpl::ReqModifyItem, through a block writer of its own. The first three
// fields are in a different order from REQADDITEM: Count leads, the equip id comes third.
struct PayloadClientReqModifyItem
{
    int Count;
    unsigned int HardpointSize;   // written by the block writer
    unsigned int EquipID;         // zero-extended from a ushort, read back as a word
    float Health;
    unsigned char Mounted;
    char* Hardpoint;              // packet-owned copy
};

// ch3 0x1e FLPACKET_CLIENT_SAVEGAME.
// Sender IServerImpl::SaveGame: CharacterID::operator= into CharID, then a wide-string
// writer copies count*2 bytes into Description and the wide-character count into
// DescriptionCount. The receiver calls IServer::SaveGame and never reads the count.
struct PayloadClientSaveGame
{
    CharacterID CharID;
    wchar_t* Description;             // packet-owned wide string copy
    unsigned int DescriptionCount;    // in wide characters, including the NUL
};

// ch3 0x20 FLPACKET_CLIENT_MINEASTEROID. Sender IServerImpl::MineAsteroid; the receiver
// calls IServer::MineAsteroid.
struct PayloadClientMineAsteroid
{
    unsigned int SystemID;
    Vector Position;
    unsigned int LootID;
    unsigned int SecondaryLoot;
    unsigned int Quantity;
};

// ===========================================================================
// ch3 0x22 FLPACKET_CLIENT_DBGCREATESHIP.
//
// The encoder and decoder are strict inverses; the destructor frees exactly the four
// packet-owned blocks.
//
// Constructor defaults: Orientation the identity {1,0,0,0}, everything else zero
// (CClientDebugCreateShipPacket in PacketClasses.h).
//
// Four variable-length blocks, element widths from the codec arithmetic:
//   * NameCharCount   -> NameChars, 2 bytes per element (a wide string, count in characters)
//   * BlockASize      -> BlockA, 1 byte
//   * BlockBSize      -> BlockB, 1 byte
//   * DwordArrayCount -> DwordArray, 4 bytes (a dword array)
// Counts and pointers are not adjacent for three of the four.
//
// The type is registered but never built in release (the ch3 dispatcher answers it with an
// FDUMP), so the remaining dwords have only codec-proven widths and keep Field_0xNN names.
struct PayloadClientDbgCreateShip
{
    unsigned int Field_0x00;        // codec-only (no sender in release)
    unsigned int Field_0x04;        // codec-only (no sender in release)
    unsigned int Field_0x08;        // codec-only (no sender in release)
    unsigned int Field_0x0c;        // codec-only (no sender in release)
    unsigned int Field_0x10;        // codec-only (no sender in release)
    Vector Field_0x14;              // codec-only (no sender in release)
    Vector Field_0x20;              // codec-only (no sender in release)
    Quaternion Orientation;         // constructor default {1,0,0,0}
    unsigned int Field_0x3c;        // codec-only (no sender in release)
    wchar_t* NameChars;             // packet-owned
    unsigned int NameCharCount;     // in wide characters
    unsigned int BlockASize;        // in bytes
    unsigned int BlockBSize;        // in bytes
    unsigned int Field_0x50;        // codec-only (no sender in release)
    unsigned int Field_0x54;        // codec-only (no sender in release)
    unsigned int Field_0x58;        // codec-only (no sender in release)
    unsigned int Field_0x5c;        // codec-only (no sender in release)
    unsigned int DwordArrayCount;   // element count, not a byte count
    unsigned int* DwordArray;       // packet-owned
    void* BlockA;                   // packet-owned
    void* BlockB;                   // packet-owned
};

// ch3 0x25 FLPACKET_CLIENT_DBGDESTROYOBJECT.
// No sender in release (only the constructor writes the packet; the dispatcher answers with
// an FDUMP). The codec pair moves a dword and a word and nothing else; meanings
// are unknown.
struct PayloadClientDbgDestroyObject
{
    unsigned int Field_0x00;      // codec-only (no sender in release, the dispatcher FDUMPs the type)
    unsigned short Field_0x04;    // codec-only (no sender in release, the dispatcher FDUMPs the type)
};

// ch3 0x30 FLPACKET_CLIENT_DBGRELOCATE_SHIP.
// No sender in release (the dispatcher answers with an FDUMP). The codec pair moves a dword
// and a vector; their meanings are unknown.
struct PayloadClientDbgRelocateShip
{
    unsigned int Field_0x00;      // codec-only
    Vector Field_0x04;            // codec-only
};

// ch3 0x27 FLPACKET_CLIENT_TRADERESPONSE.
// Sender IServerImpl::TradeResponse uses channel 2's blob writer: length in Size, owned copy
// in Buffer. The receiver calls TradeResponse(Buffer, Size, Session).
struct PayloadClientBlob
{
    unsigned int Size;
    void* Buffer;                 // packet-owned copy
};

// ch3 0x2d FLPACKET_CLIENT_DBGCONSOLE.
// The encoder and decoder move the leading dword and then a 128-byte run.
//
// The 128-byte run is copied whole, not as a NUL-terminated string (no length prefix either
// way), so bytes past the terminator go out as they sit in the packet.
//
// Debug-only type with no sender in rpclocal, so nothing fixes the dword's meaning.
struct PayloadClientDbgConsole
{
    unsigned int Field_0x00;      // codec-only: no sender in release, the dispatcher FDUMPs the type
    char Text[128];          // fixed 128-byte run, sent in full
};

// ch3 0x31 FLPACKET_CLIENT_REQUEST_EVENT.
// Sender IServerImpl::RequestEvent. The int first argument and the ulong fifth argument are
// truncated to a byte each on the wire (an information loss). The fields are
// IObjAffect::RequestEvent's arguments: freelancer.exe sends the ship's own id, *targetID,
// *secondID and flag; Server.dll passes them on to the ship.
struct PayloadClientRequestEvent
{
    unsigned char EventType;      // <- int, truncated
    unsigned int ShipID;
    unsigned int TargetID;
    unsigned int SecondID;
    unsigned char Flag;          // <- ulong, truncated
};

// ch3 0x32 FLPACKET_CLIENT_REQUEST_CANCEL.
// Sender IServerImpl::RequestCancel, same truncation habit.
struct PayloadClientRequestCancel
{
    unsigned char EventType;      // <- int, truncated
    unsigned int ShipID;
    unsigned int TargetID;
    // IServer::RequestCancel's 4th argument (a byte); it lands in DOCK_CANCEL msg[2], which
    // Content never reads.
    unsigned char Field_0x0c;
};

// ch3 0x39 FLPACKET_CLIENT_CREATENEWCHAR.
// Sender IServerImpl::CreateNewCharacter: wcsncpy(Name, info.Name, 0x40), zero the last
// wide character, CreateCharacterInfo's four dwords behind the name. The receiver copies the
// name into a CreateCharacterInfo and restores the four dwords.
//
// The wire name window is 0x40 wide characters while CreateCharacterInfo::Name is 0x18 (the
// wcsncpy count exceeds the field; it stops at the NUL and pads).
struct PayloadClientCreateNewChar
{
    wchar_t Name[0x40];
    unsigned int FactionID;
    unsigned int BaseID;
    unsigned int PackageID;
    unsigned int PilotID;
};

// ch3 0x3d FLPACKET_CLIENT_BADLANDSOBJCOLLISION.
// Sender IServerImpl::SPBadLandsObjCollision rotates the three fields of
// SPBadLandsObjCollisionInfo; the receiver rotates them back.
struct PayloadClientBadLandsObjCollision
{
    unsigned int ObjectID;        // <- SPBadLandsObjCollisionInfo::ObjectID
    unsigned short SubObjID;    // <- SPBadLandsObjCollisionInfo::SubObjID
    unsigned int BadLandsObjID;      // <- SPBadLandsObjCollisionInfo::BadLandsObjID
};

// ch3 0x40 FLPACKET_CLIENT_REQUEST_USE_ITEM.
// Sender IServerImpl::SPRequestUseItem, identity mapping of SPUseItem.
struct PayloadClientUseItem
{
    unsigned int ObjectID;
    unsigned short ItemID;
    unsigned short Count;
};

// ch3 0x44 FLPACKET_CLIENT_REQINVINCIBILITY.
// Sender IServerImpl::SPRequestInvincibility writes the reason before the bool, the reverse
// of the argument order; the receiver crosses them back.
struct PayloadClientInvincibility
{
    unsigned int ShipID;
    unsigned char Reason;         // InvincibilityReason, one byte on the wire
    unsigned char Invincible;
};
