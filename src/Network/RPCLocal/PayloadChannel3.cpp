// The client-to-server half of rpclocal: the channel-3 packet types, the fill functions
// IServerImpl's senders call (declared in PayloadChannel3.h), and the client-side dispatcher
// that reads a packet's routing header and calls one slot of the real IServer Server.dll
// handed back.
//
// Retail: rpclocal.dll, the channel-3 packet types and Network\FLServerPacketHandler.cpp.

#include "PayloadChannel3.h"
#include "Payloads.h"
#include "PacketClasses.h"
#include "Containers.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
// EquipDesc and its setters, used by the two PLAYER_TRADE equipment sub-types, and
// CollisionGroupDesc's complete definition, for ch3 0x36 REQCOLLISIONGROUPS, for which a real
// std::list<CollisionGroupDesc> is built.
#include "Common/Object.h"

#include <cstring>
#include <list>
#include <new>

// RPCDispatchToServer reads the routing
// header, switches on the channel, and for channels 1 and 3 calls one method of the real
// IServer Server.dll handed back (the session's RealServer, set by IServerImpl::Startup). Channel 2
// never reaches it.
//
// The 27 channel-1 and 53 channel-3 cases reach 80 distinct IServer methods whose arity and
// argument types match IServer.h; the 13 no packet reaches are the nine lifecycle and connection
// methods, GetServerID, GetServerSig, DumpPacketStats and PushToServer (IServerImpl's own
// virtual).
//
// ch3 0x0a GFREQUESTSHIPINFO is registered (payload 0) but has no sender and no case: a dead
// entry (docs/re/rpclocal.md).
//
// The container types 0x16 REQEQUIPMENT, 0x17 REQCARGO and 0x36 REQCOLLISIONGROUPS use the
// VC6 std::list wire layout from Containers.{h,cpp}; the real EquipDescList /
// std::list<CollisionGroupDesc> are handed to IServer; rpclocal links Common.lib, so these
// are the real Common types (docs/re/rpclocal.md), and the RPC*Mirror structures are
// wire layouts only.

// ---------------------------------------------------------------------------
// REQADDITEM's and REQMODIFYITEM's hardpoint, SAVEGAME's description and TRADERESPONSE's blob
// are copied with RPCCopyBlock (Payloads.h) into a block the packet owns; block and length
// are stored in two payload fields.
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // wcslen; text must not be null. (strlen is RPCStringLength.)
    unsigned int RPCWideLength(const wchar_t* text)
    {
        unsigned int length = 0;
        while (text[length] != 0)
        {
            ++length;
        }
        return length;
    }

    // The hardpoint name, strlen + 1 bytes, copied into a block for Hardpoint and HardpointSize
    // of REQADDITEM and REQMODIFYITEM. hardpoint must not be null. False when the block cannot
    // be allocated (memory exhausted); then nothing is stored.
    template<typename PayloadType>
    bool CopyHardpoint(PayloadType& wire, const char* hardpoint)
    {
        const unsigned int size = RPCStringLength(hardpoint) + 1;
        char* const block = static_cast<char*>(RPCCopyBlock(hardpoint, size));
        if (block == nullptr)
        {
            return false;
        }
        wire.Hardpoint = block;
        wire.HardpointSize = size;
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x01 FLPACKET_CLIENT_LOGIN -- sender IServerImpl::Login,
// IServer::Login(LoginInfo const&, uint).
//
// The receiver caps the two names at 0x28 and 0x10 wide characters and terminates both
// explicitly.
// ===========================================================================

// The payload is zeroed, so the characters behind each name's terminator are zero. CreateFlag
// is stored as 0 or 1.
bool Fill(CClientLoginPacket& packet, const LoginInfo& info)
{
    PayloadClientLogin& wire = packet.Wire;
    wire = {};
    wcscpy(wire.AccountName, info.AccountName);
    wcscpy(wire.Password, info.Password);
    wire.CreateFlag = info.CreateFlag ? 1 : 0;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverLogin(const CClientLoginPacket& packet, IServer* server,
                      unsigned int sessionID)
    {
        const PayloadClientLogin* wire =
            &packet.Wire;
        // wcsncpy pads with NULs up to the count.
        LoginInfo info = {};
        wcsncpy(info.AccountName, wire->AccountName, 0x28);
        wcsncpy(info.Password, wire->Password, 0x10);
        info.CreateFlag = wire->CreateFlag != 0;
        info.AccountName[0x27] = 0;
        info.Password[0x0f] = 0;
        server->Login(info, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x03 FLPACKET_CLIENT_MUNCOLLISION --
// IServer::SPMunitionCollision(SPMunitionCollisionInfo const&, uint).
// Identity mapping; the only narrow field is SubObjID, a word on both sides.
// ===========================================================================
bool Fill(CClientMunitionCollisionPacket& packet, const SPMunitionCollisionInfo& info)
{
    PayloadClientMunCollision& wire = packet.Wire;
    wire.ProjectileArchID = info.ProjectileArchID;
    wire.AttackerID = info.AttackerID;
    wire.ObjectID = info.ObjectID;
    wire.SubObjID = info.SubObjID;
    wire.HitPosX = info.HitPosX;
    wire.HitPosY = info.HitPosY;
    wire.HitPosZ = info.HitPosZ;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverMunCollision(const CClientMunitionCollisionPacket& packet, IServer* server,
                             unsigned int sessionID)
    {
        const PayloadClientMunCollision& wire = packet.Wire;
        SPMunitionCollisionInfo info;
        info.ProjectileArchID = wire.ProjectileArchID;
        info.AttackerID = wire.AttackerID;
        info.ObjectID = wire.ObjectID;
        info.SubObjID = wire.SubObjID;
        info.Pad_0x0e = 0;
        info.HitPosX = wire.HitPosX;
        info.HitPosY = wire.HitPosY;
        info.HitPosZ = wire.HitPosZ;
        server->SPMunitionCollision(info, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x04 REQUESTLAUNCH / 0x07 ENTERBASE / 0x0b SYSTEM_SWITCH_OUT_COMPLETE /
// 0x0d EXITBASE / 0x0e ENTERLOCATION / 0x0f EXITLOCATION / 0x13 GFSELECTOBJECT /
// 0x15 REQSHIPARCH / 0x1b REQSETCASH / 0x1c REQCHANGECASH / 0x24 DOCK -- one dword, the
// FIRST argument; the session is the second and is not sent. Receivers pass (the payload
// dword, sessionID) in that order. Except REQUESTLAUNCH, the senders fill through the one-dword
// Fill of PayloadChannel3.h. REQHULLSTATUS and REQDIFFICULTYSCALE send one float the same way.
// ===========================================================================
bool Fill(CClientRequestLaunchPacket& packet, unsigned int shipID)
{
    packet.Wire.Field_0x00 = shipID;
    return true;
}

bool Fill(CClientRequestHullStatusPacket& packet, float hullStatus)
{
    packet.Wire.Field_0x00 = hullStatus;
    return true;
}

bool Fill(CClientRequestDifficultyScalePacket& packet, float scale)
{
    packet.Wire.Field_0x00 = scale;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverPlayerLaunch(const CClientRequestLaunchPacket& packet,
                             IServer* server, unsigned int sessionID)
    {
        server->PlayerLaunch(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverBaseEnter(const CClientEnterBasePacket& packet, IServer* server,
                          unsigned int sessionID)
    {
        server->BaseEnter(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverBaseExit(const CClientExitBasePacket& packet, IServer* server,
                         unsigned int sessionID)
    {
        server->BaseExit(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverLocationEnter(const CClientEnterLocationPacket& packet,
                              IServer* server, unsigned int sessionID)
    {
        server->LocationEnter(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverLocationExit(const CClientExitLocationPacket& packet, IServer* server,
                             unsigned int sessionID)
    {
        server->LocationExit(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverSystemSwitchOutComplete(const CClientSystemSwitchOutCompletePacket& packet,
                                        IServer* server, unsigned int sessionID)
    {
        server->SystemSwitchOutComplete(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverGFObjSelect(const CClientGFSelectObjectPacket& packet,
                            IServer* server, unsigned int sessionID)
    {
        server->GFObjSelect(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqShipArch(const CClientRequestShipArchPacket& packet, IServer* server,
                            unsigned int sessionID)
    {
        server->ReqShipArch(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqSetCash(const CClientRequestSetCashPacket& packet, IServer* server,
                           unsigned int sessionID)
    {
        server->ReqSetCash((int)packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqChangeCash(const CClientRequestChangeCashPacket& packet,
                              IServer* server, unsigned int sessionID)
    {
        server->ReqChangeCash((int)packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqHullStatus(const CClientRequestHullStatusPacket& packet,
                              IServer* server, unsigned int sessionID)
    {
        server->ReqHullStatus(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqDifficultyScale(const CClientRequestDifficultyScalePacket& packet,
                                   IServer* server, unsigned int sessionID)
    {
        server->ReqDifficultyScale(packet.Wire.Field_0x00, sessionID);
        return true;
    }
} // namespace

// ch3 0x35 INTERFACEITEMUSED / 0x41 ABORT_MISSION / 0x45 MISSIONSAVEB / 0x47 RTCDONE --
// these four take the session FIRST, so the SECOND argument is sent and the receiver passes
// (sessionID, the payload dword). Except RTCDONE, the senders fill through the one-dword Fill
// of PayloadChannel3.h.
bool Fill(CClientRTCDonePacket& packet, unsigned int rtcID)
{
    packet.Wire.Field_0x00 = rtcID;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverInterfaceItemUsed(const CClientInterfaceItemUsedPacket& packet,
                                  IServer* server, unsigned int sessionID)
    {
        server->InterfaceItemUsed(sessionID, packet.Wire.Field_0x00);
        return true;
    }
    bool DeliverAbortMission(const CClientAbortMissionPacket& packet,
                             IServer* server, unsigned int sessionID)
    {
        server->AbortMission(sessionID, packet.Wire.Field_0x00);
        return true;
    }
    bool DeliverMissionSaveB(const CClientMissionSaveBPacket& packet, IServer* server,
                             unsigned int sessionID)
    {
        server->MissionSaveB(sessionID, packet.Wire.Field_0x00);
        return true;
    }
    bool DeliverRTCDone(const CClientRTCDonePacket& packet, IServer* server,
                        unsigned int sessionID)
    {
        server->RTCDone(sessionID, packet.Wire.Field_0x00);
        return true;
    }

    // ===========================================================================
    // ch3 0x05 REQUESTCHARINFO -- sender IServerImpl::CharacterInfoReq writes NOTHING, and
    // the receiver passes a literal 0 for the bool. So the bool argument is lost in transit
    // on purpose: the short form is always asked for over the wire.
    // ch3 0x10 REQUESTCREATESHIP / 0x38 REQUESTNEWCHARINFO / 0x42 SKIP_AUTOSAVE take the
    // session only.
    // ===========================================================================
    bool DeliverCharacterInfoReq(const CClientRequestCharInfoPacket&, IServer* server,
                                 unsigned int sessionID)
    {
        server->CharacterInfoReq(sessionID, false);
        return true;
    }
    bool DeliverRequestCreateShip(const CClientRequestCreateShipPacket&,
                                  IServer* server, unsigned int sessionID)
    {
        server->RequestCreateShip(sessionID);
        return true;
    }
    bool DeliverNewCharacterInfoReq(const CClientRequestNewCharInfoPacket&,
                                    IServer* server, unsigned int sessionID)
    {
        server->NewCharacterInfoReq(sessionID);
        return true;
    }
    bool DeliverCharacterSkipAutosave(const CClientSkipAutosavePacket&,
                                      IServer* server, unsigned int sessionID)
    {
        server->CharacterSkipAutosave(sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x06 SELECTCHARACTER / 0x3a DESTROYCHAR -- the payload IS the CharacterID, and
// the receiver hands the payload straight to the method.
//
// The senders (and SAVEGAME's) call Common's CharacterID::operator= into the payload, no
// size test in front.
// ===========================================================================
bool Fill(CRPCCharacterIDPacket& packet, const CharacterID& charID)
{
    *reinterpret_cast<CharacterID*>(packet.CharacterID) = charID;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverCharacterSelect(const CClientSelectCharacterPacket& packet,
                                IServer* server, unsigned int sessionID)
    {
        server->CharacterSelect(*reinterpret_cast<const CharacterID*>(packet.CharacterID), sessionID);
        return true;
    }

    bool DeliverDestroyCharacter(const CClientDestroyCharacterPacket& packet,
                                 IServer* server, unsigned int sessionID)
    {
        server->DestroyCharacter(*reinterpret_cast<const CharacterID*>(packet.CharacterID), sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x08 REQUESTBASEINFO / 0x09 REQUESTLOCATIONINFO -- IServer::BaseInfoRequest and
// LocationInfoRequest, both (uint, uint, bool). The bool travels as a byte.
// ===========================================================================
bool Fill(CClientRequestBaseInfoPacket& packet, unsigned int baseID, bool full)
{
    packet.Wire.ID = baseID;
    packet.Wire.Full = (unsigned char)(full ? 1 : 0);
    return true;
}

bool Fill(CClientRequestLocationInfoPacket& packet, unsigned int locationID, bool full)
{
    packet.Wire.ID = locationID;
    packet.Wire.Full = (unsigned char)(full ? 1 : 0);
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverBaseInfoRequest(const CClientRequestBaseInfoPacket& packet,
                                IServer* server, unsigned int sessionID)
    {
        const PayloadClientInfoRequest& wire = packet.Wire;
        server->BaseInfoRequest(wire.ID, sessionID, wire.Full != 0);
        return true;
    }

    bool DeliverLocationInfoRequest(const CClientRequestLocationInfoPacket& packet,
                                    IServer* server, unsigned int sessionID)
    {
        const PayloadClientInfoRequest& wire = packet.Wire;
        server->LocationInfoRequest(wire.ID, sessionID, wire.Full != 0);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x0c OBJCOLLISION -- the wire carries the target's pair of SPObjCollisionInfo
// first.
// ===========================================================================
bool Fill(CClientObjectCollisionPacket& packet, const SPObjCollisionInfo& info)
{
    PayloadClientObjCollision& wire = packet.Wire;
    wire.TargetID = info.TargetID;
    wire.TargetSubObjID = info.TargetSubObjID;
    wire.SourceID = info.SourceID;
    wire.SourceSubObjID = info.SourceSubObjID;
    wire.DamageBits = info.DamageBits;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverObjCollision(const CClientObjectCollisionPacket& packet, IServer* server,
                             unsigned int sessionID)
    {
        const PayloadClientObjCollision& wire = packet.Wire;
        SPObjCollisionInfo info;
        info.SourceID = wire.SourceID;
        info.SourceSubObjID = wire.SourceSubObjID;
        info.Pad_0x06 = 0;
        info.TargetID = wire.TargetID;
        info.TargetSubObjID = wire.TargetSubObjID;
        info.Pad_0x0e = 0;
        info.DamageBits = wire.DamageBits;
        server->SPObjCollision(info, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x3d BADLANDSOBJCOLLISION -- the same idea, a three-field rotation.
// ===========================================================================
bool Fill(CClientBadlandsObjectCollisionPacket& packet, const SPBadLandsObjCollisionInfo& info)
{
    PayloadClientBadLandsObjCollision& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.SubObjID = info.SubObjID;
    wire.BadLandsObjID = info.BadLandsObjID;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverBadLandsObjCollision(const CClientBadlandsObjectCollisionPacket& packet,
                                     IServer* server, unsigned int sessionID)
    {
        const PayloadClientBadLandsObjCollision& wire = packet.Wire;
        SPBadLandsObjCollisionInfo info;
        info.BadLandsObjID = wire.BadLandsObjID;
        info.ObjectID = wire.ObjectID;
        info.SubObjID = wire.SubObjID;
        info.Pad_0x0a = 0;
        server->SPBadLandsObjCollision(info, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x11 GFGOODSELL / 0x12 GFGOODBUY / 0x3c GFGOODVAPORIZED -- straight copies of three,
// four and three dwords.
// ===========================================================================
bool Fill(CClientGFGoodSellPacket& packet, const GFGoodSellInfo& info)
{
    PayloadClientDwordTriple& wire = packet.Wire;
    wire.Field_0x00 = info.BaseID;
    wire.Field_0x04 = info.GoodID;
    wire.Field_0x08 = info.Count;
    return true;
}

bool Fill(CClientGFGoodVaporizedPacket& packet, const GFGoodVaporizedInfo& info)
{
    PayloadClientDwordTriple& wire = packet.Wire;
    wire.Field_0x00 = info.Field_0x00;
    wire.Field_0x04 = info.Field_0x04;
    wire.Field_0x08 = info.Field_0x08;
    return true;
}

bool Fill(CClientGFGoodBuyPacket& packet, const GFGoodBuyInfo& info)
{
    PayloadClientGFGoodBuy& wire = packet.Wire;
    wire.BaseID = info.BaseID;
    wire.Field_0x04 = info.Field_0x04;
    wire.GoodID = info.GoodID;
    wire.Count = info.Count;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverGFGoodSell(const CClientGFGoodSellPacket& packet, IServer* server,
                           unsigned int sessionID)
    {
        const PayloadClientDwordTriple& wire = packet.Wire;
        GFGoodSellInfo info;
        info.BaseID = wire.Field_0x00;
        info.GoodID = wire.Field_0x04;
        info.Count = wire.Field_0x08;
        server->GFGoodSell(info, sessionID);
        return true;
    }

    bool DeliverGFGoodVaporized(const CClientGFGoodVaporizedPacket& packet,
                                IServer* server, unsigned int sessionID)
    {
        const PayloadClientDwordTriple& wire = packet.Wire;
        GFGoodVaporizedInfo info;
        info.Field_0x00 = wire.Field_0x00;
        info.Field_0x04 = wire.Field_0x04;
        info.Field_0x08 = wire.Field_0x08;
        server->GFGoodVaporized(info, sessionID);
        return true;
    }

    bool DeliverGFGoodBuy(const CClientGFGoodBuyPacket& packet, IServer* server,
                          unsigned int sessionID)
    {
        const PayloadClientGFGoodBuy& wire = packet.Wire;
        GFGoodBuyInfo info;
        info.BaseID = wire.BaseID;
        info.Field_0x04 = wire.Field_0x04;
        info.GoodID = wire.GoodID;
        info.Count = wire.Count;
        server->GFGoodBuy(info, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x14 MISSIONRESPONSE -- IServer::MissionResponse.
// ===========================================================================
bool Fill(CClientMissionResponsePacket& packet, unsigned int offerID,
          pub::Controller::MissionOfferKind offerKind, bool accepted)
{
    PayloadClientMissionResponse& wire = packet.Wire;
    wire.OfferID = offerID;
    wire.OfferKind = (unsigned int)offerKind;
    wire.Accepted = accepted ? 1 : 0;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverMissionResponse(const CClientMissionResponsePacket& packet,
                                IServer* server, unsigned int sessionID)
    {
        const PayloadClientMissionResponse& wire = packet.Wire;
        server->MissionResponse(wire.OfferID, (pub::Controller::MissionOfferKind)wire.OfferKind,
                                wire.Accepted != 0, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x18 REQADDITEM / 0x1a REQMODIFYITEM -- IServer::ReqAddItem and ReqModifyItem.
// The packet owns the hardpoint copy, so both are self-contained and get a destructor.
// ===========================================================================
bool Fill(CClientRequestAddItemPacket& packet, unsigned int archID, const char* hardpoint, int count,
          float health, bool mounted)
{
    PayloadClientReqAddItem& wire = packet.Wire;
    wire.ArchID = archID;
    wire.Count = count;
    wire.Health = health;
    wire.Mounted = mounted ? 1 : 0;
    return CopyHardpoint(wire, hardpoint);
}

// Helpers local to this file.
namespace
{
    bool DeliverReqAddItem(const CClientRequestAddItemPacket& packet, IServer* server,
                           unsigned int sessionID)
    {
        const PayloadClientReqAddItem& wire = packet.Wire;
        server->ReqAddItem(wire.ArchID, wire.Hardpoint, wire.Count, wire.Health,
                           wire.Mounted != 0, sessionID);
        return true;
    }
} // namespace

// Stores the equipment ID after the count and hardpoint length. The packet owns the name.
bool Fill(CClientRequestModifyItemPacket& packet, unsigned short equipID, const char* hardpoint,
          int count, float health, bool mounted)
{
    PayloadClientReqModifyItem& wire = packet.Wire;
    wire.Count = count;
    // Zero-extended into the dword.
    wire.EquipID = equipID;
    wire.Health = health;
    wire.Mounted = mounted ? 1 : 0;
    return CopyHardpoint(wire, hardpoint);
}

// Helpers local to this file.
namespace
{
    bool DeliverReqModifyItem(const CClientRequestModifyItemPacket& packet,
                              IServer* server, unsigned int sessionID)
    {
        const PayloadClientReqModifyItem& wire = packet.Wire;
        // EquipID is read back as a word, not the dword the sender wrote.
        server->ReqModifyItem((unsigned short)(wire.EquipID & 0xffff), wire.Hardpoint, wire.Count,
                              wire.Health, wire.Mounted != 0, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x19 REQREMOVEITEM -- IServer::ReqRemoveItem.
// The sender zero-extends the ushort into a dword; the receiver reads it back as a word.
// ===========================================================================
bool Fill(CClientRequestRemoveItemPacket& packet, unsigned short equipID, int count)
{
    packet.Wire.EquipID = equipID;
    packet.Wire.Count = (unsigned int)count;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverReqRemoveItem(const CClientRequestRemoveItemPacket& packet,
                              IServer* server, unsigned int sessionID)
    {
        const PayloadClientReqRemoveItem& wire = packet.Wire;
        server->ReqRemoveItem((unsigned short)(wire.EquipID & 0xffff), (int)wire.Count, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x1e SAVEGAME -- IServer::SaveGame. The packet owns the description copy.
// ===========================================================================

// CharacterID::operator= into the payload, as for SELECTCHARACTER, then the description with
// its terminator; description must not be null.
bool Fill(CClientSaveGamePacket& packet, const CharacterID& charID, const wchar_t* description)
{
    *reinterpret_cast<CharacterID*>(packet.Wire.CharID) = charID;
    const unsigned int count = RPCWideLength(description) + 1;
    wchar_t* const block =
        static_cast<wchar_t*>(RPCCopyBlock(description, count * (unsigned int)sizeof(wchar_t)));
    if (block == nullptr)
    {
        return false;
    }
    packet.Wire.Description = block;
    packet.Wire.DescriptionCount = count;
    return true;
}

// Helpers local to this file.
namespace
{
    // Passes the stored description directly. The server reads it as a terminated string.
    bool DeliverSaveGame(const CClientSaveGamePacket& packet, IServer* server,
                         unsigned int sessionID)
    {
        const wchar_t* description = packet.Wire.Description;
        server->SaveGame(*reinterpret_cast<const CharacterID*>(packet.Wire.CharID), description, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x20 MINEASTEROID -- IServer::MineAsteroid. The receiver rebuilds the Vector on its
// own stack between the first and the last three dwords.
// ===========================================================================
bool Fill(CClientMineAsteroidPacket& packet, unsigned int systemID, const Vector& position,
          unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity)
{
    PayloadClientMineAsteroid& wire = packet.Wire;
    wire.SystemID = systemID;
    wire.PositionX = position.x;
    wire.PositionY = position.y;
    wire.PositionZ = position.z;
    wire.LootID = lootID;
    wire.SecondaryLoot = secondaryLoot;
    wire.Quantity = quantity;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverMineAsteroid(const CClientMineAsteroidPacket& packet, IServer* server,
                             unsigned int sessionID)
    {
        const PayloadClientMineAsteroid& wire = packet.Wire;
        const Vector position = {wire.PositionX, wire.PositionY, wire.PositionZ};
        server->MineAsteroid(wire.SystemID, position, wire.LootID, wire.SecondaryLoot,
                             wire.Quantity, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x24 DOCK -- IServer::Dock(uint const&, uint const&); the sender sends the value of
    // its first argument. The receiver passes the payload dword for the first and the
    // ADDRESS of its own session local for the second.
    // ===========================================================================
    bool DeliverDock(const CClientDockPacket& packet, IServer* server,
                     unsigned int sessionID)
    {
        server->Dock(packet.Wire.Field_0x00, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x27 TRADERESPONSE -- length first, block second.
// IServer::TradeResponse(uchar const*, int, uint).
// ===========================================================================

// The blob is copied with no test of the source or the length.
bool Fill(CClientTradeResponsePacket& packet, const unsigned char* data, int size)
{
    void* const block = RPCCopyBlock(data, (unsigned int)size);
    if (block == nullptr)
    {
        return false;
    }
    packet.Wire.Size = (unsigned int)size;
    packet.Wire.Buffer = block;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverTradeResponse(const CClientTradeResponsePacket& packet,
                              IServer* server, unsigned int sessionID)
    {
        const PayloadClientBlob& wire = packet.Wire;
        server->TradeResponse(static_cast<const unsigned char*>(wire.Buffer), (int)wire.Size, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x2b CARGOSCAN -- the sender sends the values of both `uint const&` arguments.
// IServer::SPScanCargo; the receiver passes the two payload dwords as the two
// references, so the packet's own storage backs them.
// ===========================================================================
bool Fill(CClientCargoScanPacket& packet, unsigned int scannerID, unsigned int targetID)
{
    packet.Wire.ScannerID = scannerID;
    packet.Wire.TargetID = targetID;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverSPScanCargo(const CClientCargoScanPacket& packet, IServer* server,
                            unsigned int sessionID)
    {
        const PayloadClientScanCargo* wire =
            &packet.Wire;
        server->SPScanCargo(wire->ScannerID, wire->TargetID, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x2f SETMANEUVER -- IServer::SetManeuver(uint session, SetManeuverInfo const&):
// the session comes FIRST.
// ===========================================================================
bool Fill(CClientSetManeuverPacket& packet, const SetManeuverInfo& info)
{
    PayloadClientDwordTriple& wire = packet.Wire;
    wire.Field_0x00 = info.ShipFrom;
    wire.Field_0x04 = info.ObjectID;
    wire.Field_0x08 = info.ManeuverID;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverSetManeuver(const CClientSetManeuverPacket& packet, IServer* server,
                            unsigned int sessionID)
    {
        const PayloadClientDwordTriple& wire = packet.Wire;
        SetManeuverInfo info;
        info.ShipFrom = wire.Field_0x00;
        info.ObjectID = wire.Field_0x04;
        info.ManeuverID = wire.Field_0x08;
        server->SetManeuver(sessionID, info);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x31 REQUEST_EVENT / 0x32 REQUEST_CANCEL -- IServer::RequestEvent and
// RequestCancel. The int event type and the trailing ulong are truncated to one byte each
// on the way out and extended back on the way in.
// ===========================================================================
bool Fill(CClientRequestEventPacket& packet, RequestEventType eventType, unsigned int shipID, unsigned int targetID,
          unsigned int secondID, bool noTimeout)
{
    PayloadClientRequestEvent& wire = packet.Wire;
    wire.EventType = (unsigned char)eventType;
    wire.ShipID = shipID;
    wire.TargetID = targetID;
    wire.SecondID = secondID;
    wire.Flag = noTimeout ? 1 : 0;
    return true;
}

bool Fill(CClientRequestCancelPacket& packet, RequestEventType eventType, unsigned int shipID, unsigned int targetID,
          unsigned long param4)
{
    PayloadClientRequestCancel& wire = packet.Wire;
    wire.EventType = (unsigned char)eventType;
    wire.ShipID = shipID;
    wire.TargetID = targetID;
    wire.Field_0x0c = (unsigned char)param4;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverRequestEvent(const CClientRequestEventPacket& packet,
                             IServer* server, unsigned int sessionID)
    {
        const PayloadClientRequestEvent& wire = packet.Wire;
        server->RequestEvent((RequestEventType)wire.EventType, wire.ShipID, wire.TargetID, wire.SecondID,
                             wire.Flag == 1, sessionID);
        return true;
    }

    bool DeliverRequestCancel(const CClientRequestCancelPacket& packet,
                              IServer* server, unsigned int sessionID)
    {
        const PayloadClientRequestCancel& wire = packet.Wire;
        server->RequestCancel((RequestEventType)wire.EventType, wire.ShipID, wire.TargetID,
                              (unsigned long)wire.Field_0x0c, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x37 COMMCOMPLETE -- IServer::CommComplete. The method takes four payload values
// and no session id.
// ===========================================================================
bool Fill(CClientCommCompletePacket& packet, unsigned int senderID, unsigned int receiverID,
          unsigned int msgID, CommResult result)
{
    PayloadClientCommComplete& wire = packet.Wire;
    wire.SenderID = senderID;
    wire.ReceiverID = receiverID;
    wire.MsgID = msgID;
    wire.Result = (unsigned int)result;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverCommComplete(const CClientCommCompletePacket& packet, IServer* server,
                             unsigned int)
    {
        const PayloadClientCommComplete& wire = packet.Wire;
        server->CommComplete(wire.SenderID, wire.ReceiverID, wire.MsgID, (CommResult)wire.Result);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x39 CREATENEWCHAR -- IServer::CreateNewCharacter.
// ===========================================================================

// wcsncpy of 0x40 wide characters out of the 0x18-character Name (it stops at the first NUL
// and pads); all 0x90 payload bytes are written.
bool Fill(CClientCreateNewCharacterPacket& packet, const CreateCharacterInfo& info)
{
    PayloadClientCreateNewChar& wire = packet.Wire;
    wcsncpy(wire.Name, info.Name, 0x40);
    wire.Name[0x3f] = 0;
    wire.FactionID = info.FactionID;
    wire.BaseID = info.BaseID;
    wire.PackageID = info.PackageID;
    wire.PilotID = info.PilotID;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverCreateNewCharacter(const CClientCreateNewCharacterPacket& packet,
                                   IServer* server, unsigned int sessionID)
    {
        const PayloadClientCreateNewChar& wire = packet.Wire;
        // The payload's name has room for 0x3f characters; a longer name than the record holds
        // is cut.
        CreateCharacterInfo info = {};
        const unsigned int nameLength = sizeof(info.Name) / sizeof(info.Name[0]);
        wcsncpy(info.Name, wire.Name, nameLength - 1);
        info.Name[nameLength - 1] = 0;
        info.FactionID = wire.FactionID;
        info.BaseID = wire.BaseID;
        info.PackageID = wire.PackageID;
        info.PilotID = wire.PilotID;
        server->CreateNewCharacter(info, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x3e LAUNCHCOMPLETE / 0x43 JUMPINCOMPLETE -- IServer::LaunchComplete and
// JumpInComplete. Both arguments travel; no session is appended.
// ===========================================================================
bool Fill(CClientLaunchCompletePacket& packet, unsigned int baseObjID, unsigned int shipID)
{
    packet.Wire.BaseObjID = baseObjID;
    packet.Wire.ShipID = shipID;
    return true;
}

bool Fill(CClientJumpInCompletePacket& packet, unsigned int systemID, unsigned int shipID)
{
    packet.Wire.SystemID = systemID;
    packet.Wire.ShipID = shipID;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverLaunchComplete(const CClientLaunchCompletePacket& packet,
                               IServer* server, unsigned int)
    {
        const PayloadClientLaunchComplete& wire = packet.Wire;
        server->LaunchComplete(wire.BaseObjID, wire.ShipID);
        return true;
    }

    bool DeliverJumpInComplete(const CClientJumpInCompletePacket& packet,
                               IServer* server, unsigned int)
    {
        const PayloadClientJumpInComplete& wire = packet.Wire;
        server->JumpInComplete(wire.SystemID, wire.ShipID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x3f HAIL -- IServer::Hail. All three arguments travel; no session is appended.
// ===========================================================================
bool Fill(CClientHailPacket& packet, unsigned int shipID, unsigned int targetID, unsigned int systemID)
{
    PayloadClientHail& wire = packet.Wire;
    wire.ShipID = shipID;
    wire.TargetID = targetID;
    wire.SystemID = systemID;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverHail(const CClientHailPacket& packet, IServer* server, unsigned int)
    {
        const PayloadClientHail& wire = packet.Wire;
        server->Hail(wire.ShipID, wire.TargetID, wire.SystemID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x40 REQUEST_USE_ITEM -- IServer::SPRequestUseItem. Identity mapping of SPUseItem.
// ===========================================================================
bool Fill(CClientRequestUseItemPacket& packet, const SPUseItem& info)
{
    PayloadClientUseItem& wire = packet.Wire;
    wire.ObjectID = info.ObjectID;
    wire.ItemID = info.ItemID;
    wire.Count = info.Count;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverSPRequestUseItem(const CClientRequestUseItemPacket& packet,
                                 IServer* server, unsigned int sessionID)
    {
        const PayloadClientUseItem& wire = packet.Wire;
        SPUseItem info;
        info.ObjectID = wire.ObjectID;
        info.ItemID = wire.ItemID;
        info.Count = wire.Count;
        server->SPRequestUseItem(info, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// ch3 0x44 REQINVINCIBILITY -- IServer::SPRequestInvincibility. The sender crosses the
// two byte arguments (the reason first, then the bool) and the receiver crosses them
// back.
// ===========================================================================
bool Fill(CClientRequestInvincibilityPacket& packet, unsigned int shipID, bool invincible,
          InvincibilityReason reason)
{
    PayloadClientInvincibility& wire = packet.Wire;
    wire.ShipID = shipID;
    wire.Reason = (unsigned char)reason;
    wire.Invincible = invincible ? 1 : 0;
    return true;
}

// Helpers local to this file.
namespace
{
    bool DeliverSPRequestInvincibility(const CClientRequestInvincibilityPacket& packet,
                                       IServer* server, unsigned int sessionID)
    {
        const PayloadClientInvincibility& wire = packet.Wire;
        server->SPRequestInvincibility(wire.ShipID, wire.Invincible != 0,
                                       (InvincibilityReason)wire.Reason, sessionID);
        return true;
    }

    // ===========================================================================
    // The six debug-only channel-3 types. They are registered but have no sender; the
    // dispatcher logs each unexpected packet and returns false.
    // ===========================================================================

    // A DACOM FDUMP at error severity; the format has no trailing newline.
    bool ReportDebugPacket(int line, const char* message)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, line, message);
        return false;
    }

    bool DeliverDbgCreateShip(const CClientDebugCreateShipPacket&, IServer*,
                              unsigned int)
    {
        return ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGCREATESHIP encountered in release mode");
    }
    bool DeliverDbgLoadSystem(const CClientDebugLoadSystemPacket&, IServer*,
                              unsigned int)
    {
        return ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGLOADSYSTEM encountered in release mode");
    }
    bool DeliverDbgDestroyObject(const CClientDebugDestroyObjectPacket&, IServer*,
                                 unsigned int)
    {
        return ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGDESTROYOBJECT encountered in Final Release mode");
    }
    bool DeliverDbgConsole(const CClientDebugConsolePacket&, IServer*, unsigned int)
    {
        return ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGCONSOLE encountered in release mode");
    }
    bool DeliverDbgFreeSystem(const CClientDebugFreeSystemPacket&, IServer*,
                              unsigned int)
    {
        return ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGFREESYSTEM encountered in release mode");
    }
    bool DeliverDbgRelocateShip(const CClientDebugRelocateShipPacket&, IServer*,
                                unsigned int)
    {
        return ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGRELOCATE_SHIP encountered in Final Release mode");
    }
} // namespace

// ===========================================================================
// The three container types, closed by the serializer in Containers.{h,cpp}.
//
// 0x16 REQEQUIPMENT        -- IServerImpl::ReqEquipment -> IServer::ReqEquipment
// 0x17 REQCARGO            -- IServerImpl::ReqCargo -> IServer::ReqCargo
// 0x36 REQCOLLISIONGROUPS  -- IServerImpl::ReqCollisionGroups -> IServer::ReqCollisionGroups
//
// The two REQ*EQUIPMENT senders differ only in the opcode they allocate, their receivers
// only in the IServer method they call. Payloads: REQEQUIPMENT and REQCARGO 0x04 (the
// handle pointer), REQCOLLISIONGROUPS 0x0c (the std::list header itself). Each case
// passes one container reference plus the session id.
//
// Both containers are the real Common types (docs/re/rpclocal.md).
// ===========================================================================

// Helpers local to this file.
namespace
{
    // The caller's EquipDescList, whose node chain is walked directly.
    bool FillEquipList(CRPCEquipListPacket& packet, const EquipDescList& source)
    {
        // The local handle is filled, deep-copied into the packet and destroyed, also on a
        // throw.
        // A list that cannot be copied whole (memory exhausted) fails the packet: the server
        // takes it as the ship's complete equipment.
        RPCEquipWireHandle handle;
        return RPCEquipHandleFromList(&handle, source) && packet.AssignEquipHandle(&handle);
    }
} // namespace

bool Fill(CClientRequestEquipmentPacket& packet, const EquipDescList& equipment)
{
    return FillEquipList(packet, equipment);
}

bool Fill(CClientRequestCargoPacket& packet, const EquipDescList& cargo)
{
    return FillEquipList(packet, cargo);
}

// 0x36 REQCOLLISIONGROUPS. The payload is the list object: the caller's list is walked
// directly into the list the packet constructor built; each value travels as 8 raw bytes. A
// node that cannot be allocated (memory exhausted) fails the packet.
bool Fill(CClientRequestCollisionGroupsPacket& packet, const std::list<CollisionGroupDesc>& groups)
{
    return packet.AssignGroups(groups);
}

// Helpers local to this file.
namespace
{
    // Delivers a temporary list only if the entire handle could be copied.
    bool DeliverReqEquipmentCommon(const CRPCEquipListPacket& packet, IServer* server,
                                   unsigned int sessionID, bool cargo)
    {
        // An empty EquipDescList, then the handle (filled from the
        // packet), the list refilled from it, one IServer call, and both destroyed in reverse
        // order (also on a throw).
        EquipDescList list;
        RPCEquipWireHandle handle;
        // A list that cannot be copied whole (memory exhausted) is not delivered: the server
        // takes it as the ship's complete equipment.
        if (!packet.ExtractEquipHandle(&handle))
        {
            return true;
        }
        RPCEquipListFromHandle(list, &handle);

        if (cargo)
        {
            server->ReqCargo(list, sessionID);
        }
        else
        {
            server->ReqEquipment(list, sessionID);
        }

        return true;
    }

    // Retail: 0x06d87ec0
    bool DeliverReqEquipment(const CClientRequestEquipmentPacket& packet, IServer* server,
                             unsigned int sessionID)
    {
        return DeliverReqEquipmentCommon(packet, server, sessionID, false);
    }

    // Retail: 0x06d880a0
    bool DeliverReqCargo(const CClientRequestCargoPacket& packet, IServer* server,
                         unsigned int sessionID)
    {
        return DeliverReqEquipmentCommon(packet, server, sessionID, true);
    }

    // Converts the packet nodes into a temporary list for the server call.
    bool DeliverReqCollisionGroups(const CClientRequestCollisionGroupsPacket& packet,
                                   IServer* server, unsigned int sessionID)
    {
        // The node chain is copied into a std::list of this toolchain first (as the
        // create-object header does).
        std::list<CollisionGroupDesc> groups;
        RPCCollisionGroupListFromWire(groups, &packet.Wire);
        server->ReqCollisionGroups(groups, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// The channel-3 table. Ordered by opcode.
// ===========================================================================
const RPCServerBoundCodec CLIENT_PACKET_CODECS[] = {
    { FLPacketOpcode(FLPACKET_CLIENT_LOGIN),                    RPCDeliverToServerAs<DeliverLogin> },
    { FLPacketOpcode(FLPACKET_CLIENT_MUNCOLLISION),             RPCDeliverToServerAs<DeliverMunCollision> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQUESTLAUNCH),            RPCDeliverToServerAs<DeliverPlayerLaunch> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQUESTCHARINFO),          RPCDeliverToServerAs<DeliverCharacterInfoReq> },
    { FLPacketOpcode(FLPACKET_CLIENT_SELECTCHARACTER),          RPCDeliverToServerAs<DeliverCharacterSelect> },
    { FLPacketOpcode(FLPACKET_CLIENT_ENTERBASE),                RPCDeliverToServerAs<DeliverBaseEnter> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQUESTBASEINFO),          RPCDeliverToServerAs<DeliverBaseInfoRequest> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQUESTLOCATIONINFO),      RPCDeliverToServerAs<DeliverLocationInfoRequest> },
    { FLPacketOpcode(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE), RPCDeliverToServerAs<DeliverSystemSwitchOutComplete> },
    { FLPacketOpcode(FLPACKET_CLIENT_OBJCOLLISION),             RPCDeliverToServerAs<DeliverObjCollision> },
    { FLPacketOpcode(FLPACKET_CLIENT_EXITBASE),                 RPCDeliverToServerAs<DeliverBaseExit> },
    { FLPacketOpcode(FLPACKET_CLIENT_ENTERLOCATION),            RPCDeliverToServerAs<DeliverLocationEnter> },
    { FLPacketOpcode(FLPACKET_CLIENT_EXITLOCATION),             RPCDeliverToServerAs<DeliverLocationExit> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQUESTCREATESHIP),        RPCDeliverToServerAs<DeliverRequestCreateShip> },
    { FLPacketOpcode(FLPACKET_CLIENT_GFGOODSELL),               RPCDeliverToServerAs<DeliverGFGoodSell> },
    { FLPacketOpcode(FLPACKET_CLIENT_GFGOODBUY),                RPCDeliverToServerAs<DeliverGFGoodBuy> },
    { FLPacketOpcode(FLPACKET_CLIENT_GFSELECTOBJECT),           RPCDeliverToServerAs<DeliverGFObjSelect> },
    { FLPacketOpcode(FLPACKET_CLIENT_MISSIONRESPONSE),          RPCDeliverToServerAs<DeliverMissionResponse> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQSHIPARCH),              RPCDeliverToServerAs<DeliverReqShipArch> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQEQUIPMENT),             RPCDeliverToServerAs<DeliverReqEquipment> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQCARGO),                 RPCDeliverToServerAs<DeliverReqCargo> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQADDITEM),               RPCDeliverToServerAs<DeliverReqAddItem> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQREMOVEITEM),            RPCDeliverToServerAs<DeliverReqRemoveItem> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQMODIFYITEM),            RPCDeliverToServerAs<DeliverReqModifyItem> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQSETCASH),               RPCDeliverToServerAs<DeliverReqSetCash> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQCHANGECASH),            RPCDeliverToServerAs<DeliverReqChangeCash> },
    { FLPacketOpcode(FLPACKET_CLIENT_SAVEGAME),                 RPCDeliverToServerAs<DeliverSaveGame> },
    { FLPacketOpcode(FLPACKET_CLIENT_MINEASTEROID),             RPCDeliverToServerAs<DeliverMineAsteroid> },
    { FLPacketOpcode(FLPACKET_CLIENT_DBGCREATESHIP),            RPCDeliverToServerAs<DeliverDbgCreateShip> },
    { FLPacketOpcode(FLPACKET_CLIENT_DBGLOADSYSTEM),            RPCDeliverToServerAs<DeliverDbgLoadSystem> },
    { FLPacketOpcode(FLPACKET_CLIENT_DOCK),                     RPCDeliverToServerAs<DeliverDock> },
    { FLPacketOpcode(FLPACKET_CLIENT_DBGDESTROYOBJECT),         RPCDeliverToServerAs<DeliverDbgDestroyObject> },
    { FLPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE),            RPCDeliverToServerAs<DeliverTradeResponse> },
    { FLPacketOpcode(FLPACKET_CLIENT_CARGOSCAN),                RPCDeliverToServerAs<DeliverSPScanCargo> },
    { FLPacketOpcode(FLPACKET_CLIENT_DBGCONSOLE),               RPCDeliverToServerAs<DeliverDbgConsole> },
    { FLPacketOpcode(FLPACKET_CLIENT_DBGFREESYSTEM),            RPCDeliverToServerAs<DeliverDbgFreeSystem> },
    { FLPacketOpcode(FLPACKET_CLIENT_SETMANEUVER),              RPCDeliverToServerAs<DeliverSetManeuver> },
    { FLPacketOpcode(FLPACKET_CLIENT_DBGRELOCATE_SHIP),         RPCDeliverToServerAs<DeliverDbgRelocateShip> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQUEST_EVENT),            RPCDeliverToServerAs<DeliverRequestEvent> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQUEST_CANCEL),           RPCDeliverToServerAs<DeliverRequestCancel> },
    { FLPacketOpcode(FLPACKET_CLIENT_INTERFACEITEMUSED),        RPCDeliverToServerAs<DeliverInterfaceItemUsed> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQCOLLISIONGROUPS),       RPCDeliverToServerAs<DeliverReqCollisionGroups> },
    { FLPacketOpcode(FLPACKET_CLIENT_COMMCOMPLETE),             RPCDeliverToServerAs<DeliverCommComplete> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQUESTNEWCHARINFO),       RPCDeliverToServerAs<DeliverNewCharacterInfoReq> },
    { FLPacketOpcode(FLPACKET_CLIENT_CREATENEWCHAR),            RPCDeliverToServerAs<DeliverCreateNewCharacter> },
    { FLPacketOpcode(FLPACKET_CLIENT_DESTROYCHAR),              RPCDeliverToServerAs<DeliverDestroyCharacter> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQHULLSTATUS),            RPCDeliverToServerAs<DeliverReqHullStatus> },
    { FLPacketOpcode(FLPACKET_CLIENT_GFGOODVAPORIZED),          RPCDeliverToServerAs<DeliverGFGoodVaporized> },
    { FLPacketOpcode(FLPACKET_CLIENT_BADLANDSOBJCOLLISION),     RPCDeliverToServerAs<DeliverBadLandsObjCollision> },
    { FLPacketOpcode(FLPACKET_CLIENT_LAUNCHCOMPLETE),           RPCDeliverToServerAs<DeliverLaunchComplete> },
    { FLPacketOpcode(FLPACKET_CLIENT_HAIL),                     RPCDeliverToServerAs<DeliverHail> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQUEST_USE_ITEM),         RPCDeliverToServerAs<DeliverSPRequestUseItem> },
    { FLPacketOpcode(FLPACKET_CLIENT_ABORT_MISSION),            RPCDeliverToServerAs<DeliverAbortMission> },
    { FLPacketOpcode(FLPACKET_CLIENT_SKIP_AUTOSAVE),            RPCDeliverToServerAs<DeliverCharacterSkipAutosave> },
    { FLPacketOpcode(FLPACKET_CLIENT_JUMPINCOMPLETE),           RPCDeliverToServerAs<DeliverJumpInComplete> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQINVINCIBILITY),         RPCDeliverToServerAs<DeliverSPRequestInvincibility> },
    { FLPacketOpcode(FLPACKET_CLIENT_MISSIONSAVEB),             RPCDeliverToServerAs<DeliverMissionSaveB> },
    { FLPacketOpcode(FLPACKET_CLIENT_REQDIFFICULTYSCALE),       RPCDeliverToServerAs<DeliverReqDifficultyScale> },
    { FLPacketOpcode(FLPACKET_CLIENT_RTCDONE),                  RPCDeliverToServerAs<DeliverRTCDone> },
};

const unsigned int CLIENT_PACKET_CODEC_COUNT =
    (unsigned int)(sizeof(CLIENT_PACKET_CODECS) / sizeof(CLIENT_PACKET_CODECS[0]));

// Only channel 3 uses this table. The dispatcher handles common packets separately.
const RPCServerBoundCodec* RPCFindServerBoundCodec(unsigned int channel, unsigned int opcode)
{
    if (channel != PACKET_CHANNEL_CLIENT)
    {
        return nullptr;
    }
    for (unsigned int i = 0; i < CLIENT_PACKET_CODEC_COUNT; ++i)
    {
        if (CLIENT_PACKET_CODECS[i].Opcode == (unsigned short)opcode)
        {
            return &CLIENT_PACKET_CODECS[i];
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// AddTradeEquip / DelTradeEquip take `EquipDesc const&`, built with Common's EquipDesc
// constructor and setters.
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // ===========================================================================
    // Routes shared packets to IServer and chat to IChatServer. The pump supplies the session ID
    // except for StopTradeRequest, which takes the value stored in the packet.
    // ===========================================================================
    bool DispatchCommonPacketToServer(const CDAPacket* packet, IServer* server,
                                         IChatServer* chatServer, unsigned int sessionID)
    {
        switch (packet->GetOpcode())
        {
        case FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT): // UPDATEOBJECT -> SPObjUpdate
        {
            const PayloadCommonUpdateObject& wire =
                static_cast<const CCommonUpdateObjectPacket*>(packet)->Wire;
            SPObjUpdateInfo info;
            info.ObjectID = wire.ObjectID;
            info.Orientation = wire.Orientation;
            info.Position = wire.Position;
            // The wire float is widened into the struct's double.
            info.Timestamp = (double)wire.Timestamp;
            // Throttle is copied as a plain dword into ThrottleBits.
            info.ThrottleBits = *reinterpret_cast<const unsigned int*>(&wire.Throttle);
            info.State = wire.State;
            info.Pad_0x2d[0] = 0;
            info.Pad_0x2d[1] = 0;
            info.Pad_0x2d[2] = 0;
            server->SPObjUpdate(info, sessionID);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON): // FIREWEAPON -> FireWeapon
        {
            const PayloadCommonFireWeapon& wire =
                static_cast<const CCommonFireWeaponPacket*>(packet)->Wire;
            // A local FireWeaponInfo; the hardpoint vector is a copy of the elements (inlined
            // operator=), never the packet's block, freed after the call.
            FireWeaponInfo info;
            info.ObjectID = wire.ObjectID;
            info.TargetPos = wire.TargetPos;
            const unsigned int count = wire.Hardpoints.Count();
            if (count != 0)
            {
                info.Hardpoints.assign(wire.Hardpoints.Begin, wire.Hardpoints.Begin + count);
            }
            server->FireWeapon(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SETTARGET): // SETTARGET -> SetTarget. The wire packs both ids first, SetTargetInfo interleaves.
        {
            const PayloadCommonSetTarget& wire =
                static_cast<const CCommonSetTargetPacket*>(packet)->Wire;
            SetTargetInfo info;
            info.ObjectID = wire.ObjectID;
            info.SubObjID = wire.SubObjID;
            info.Pad_0x06 = 0;
            info.TargetObjectID = wire.TargetObjectID;
            info.TargetSubObjID = wire.TargetSubObjID;
            info.Pad_0x0e = 0;
            server->SetTarget(sessionID, info);
            return true;
        }
        // CHATMSG -> IChatServer::SubmitChat(session & 0xffff, Size, Buffer, TargetID, -1).
        case FLPacketOpcode(FLPACKET_COMMON_CHATMSG):
        {
            if (chatServer == nullptr)
            {
                return false;
            }
            const PayloadCommonChatMsg& wire =
                static_cast<const CCommonChatMsgPacket*>(packet)->Wire;
            const ChatID sender(sessionID & 0xffff);
            const ChatID target(wire.TargetID);
            chatServer->SubmitChat(sender, wire.Size, wire.Buffer, target, -1);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP): // ACTIVATEEQUIP -> ActivateEquip
        {
            const PayloadCommonActivateEquip& wire =
                static_cast<const CCommonActivateEquipPacket*>(packet)->Wire;
            ActivateEquipInfo info;
            info.ObjectID = wire.ObjectID;
            info.EquipID = wire.EquipID;
            info.Activate = (wire.Activate != 0);
            info.Pad_0x07 = 0;
            server->ActivateEquip(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE): // ACTIVATECRUISE -> ActivateCruise
        {
            const PayloadCommonActivateCruise& wire =
                static_cast<const CCommonActivateCruisePacket*>(packet)->Wire;
            ActivateCruiseInfo info;
            info.ObjectID = wire.ObjectID;
            info.Activate = (wire.Activate != 0);
            info.DisruptCruise = wire.DisruptCruise != 0;
            info.Pad_0x06[0] = 0;
            info.Pad_0x06[1] = 0;
            server->ActivateCruise(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE): // GOTRADELANE -> GoTradelane
        {
            const PayloadCommonGoTradelane& wire =
                static_cast<const CCommonGoTradeLanePacket*>(packet)->Wire;
            GoTradelaneInfo info;
            info.ObjectID = wire.ObjectID;
            info.TradelaneRing1 = wire.TradelaneRing1;
            info.TradelaneRing2 = wire.TradelaneRing2;
            info.MidLane = (wire.MidLane != 0);
            info.Pad_0x0d[0] = 0;
            info.Pad_0x0d[1] = 0;
            info.Pad_0x0d[2] = 0;
            server->GoTradelane(sessionID, info);
            return true;
        }
        // STOPTRADELANE -> StopTradelane: ship, entrance and exit from the IServerImpl sender;
        // sessionID comes from this dispatcher.
        case FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE):
        {
            const PayloadCommonStopTradelane& wire =
                static_cast<const CCommonStopTradeLanePacket*>(packet)->Wire;
            server->StopTradelane(sessionID, wire.ShipID, wire.TradelaneRing1, wire.TradelaneRing2);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP): // SET_WEAPON_GROUP -> SetWeaponGroup
        {
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonSetWeaponGroupPacket*>(packet)->Wire;
            server->SetWeaponGroup(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE): // PLAYER_TRADE -> the eight trade methods, picked by SubType
        {
            const PayloadCommonPlayerTrade& wire =
                static_cast<const CCommonPlayerTradePacket*>(packet)->Wire;
            switch (wire.SubType)
            {
            case PLAYER_TRADE_INITIATE_TRADE:
                server->InitiateTrade(sessionID, wire.ShipID);
                return true;
            case PLAYER_TRADE_TERMINATE_TRADE:
                server->TerminateTrade(sessionID, (TradeEndReason)wire.Reason);
                return true;
            case PLAYER_TRADE_SET_TRADE_MONEY:
                server->SetTradeMoney(sessionID, wire.Money);
                return true;
            case PLAYER_TRADE_ADD_TRADE_EQUIP:
            {
                EquipDesc desc;
                desc.SetArchID(wire.EquipArchID);
                desc.SetCount((int)wire.EquipCount);
                desc.SetStatus(wire.EquipStatus);
                desc.SetID(wire.EquipID);                       // zero-extended word
                server->AddTradeEquip(sessionID, desc);
                return true;
            }
            case PLAYER_TRADE_DEL_TRADE_EQUIP:
            {
                // SetStatus is not called here; health stays at the constructor default.
                EquipDesc desc;
                desc.SetArchID(wire.EquipArchID);
                desc.SetCount((int)wire.EquipCount);
                desc.SetID(wire.EquipID);
                server->DelTradeEquip(sessionID, desc);
                return true;
            }
            case PLAYER_TRADE_REQUEST_TRADE:
                server->RequestTrade(sessionID, wire.ShipID);
                return true;
            case PLAYER_TRADE_ACCEPT_TRADE:
                server->AcceptTrade(sessionID, wire.Accepted != 0);
                return true;
            case PLAYER_TRADE_STOP_TRADE_REQUEST:
                // The one sub-type that does not forward the session id;
                // StopTradeRequest gets ShipID instead.
                server->StopTradeRequest(wire.ShipID);
                return true;
            default:
                return false;
            }
        }
        case FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE): // SET_VISITED_STATE -> SetVisitedState
        {
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonSetVisitedStatePacket*>(packet)->Wire;
            server->SetVisitedState(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO): // JETTISONCARGO -> JettisonCargo
        {
            const PayloadCommonJettisonCargo& wire =
                static_cast<const CCommonJettisonCargoPacket*>(packet)->Wire;
            JettisonCargoInfo info;
            info.ObjectID = wire.ObjectID;
            info.ItemID = wire.ItemID;
            info.Pad_0x06 = 0;
            info.Count = wire.Count;
            server->JettisonCargo(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS): // ACTIVATETHRUSTERS -> ActivateThrusters
        {
            const PayloadCommonActivateThrusters& wire =
                static_cast<const CCommonActivateThrustersPacket*>(packet)->Wire;
            ActivateThrustersInfo info;
            info.ObjectID = wire.ObjectID;
            info.Activate = (wire.Activate != 0);
            info.Pad_0x05[0] = 0;
            info.Pad_0x05[1] = 0;
            info.Pad_0x05[2] = 0;
            server->ActivateThrusters(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH): // REQUEST_BEST_PATH -> RequestBestPath
        {
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonRequestBestPathPacket*>(packet)->Wire;
            server->RequestBestPath(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS): // REQUEST_GROUP_POSITIONS -> RequestGroupPositions
        {
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonRequestGroupPositionsPacket*>(packet)->Wire;
            server->RequestGroupPositions(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS): // REQUEST_PLAYER_STATS -> RequestPlayerStats
        {
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonRequestPlayerStatsPacket*>(packet)->Wire;
            server->RequestPlayerStats(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG): // SET_MISSION_LOG -> SetMissionLog
        {
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonSetMissionLogPacket*>(packet)->Wire;
            server->SetMissionLog(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL): // REQUEST_RANK_LEVEL -> RequestRankLevel
        {
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonRequestRankLevelPacket*>(packet)->Wire;
            server->RequestRankLevel(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        // POP_UP_DIALOG -> PopUpDialog. Only Buttons is forwarded; the two flattened
        // FmtStr blocks are dropped on this side of the wire.
        case FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG):
        {
            const PayloadCommonPopUpDialog& wire =
                static_cast<const CCommonPopUpDialogPacket*>(packet)->Wire;
            server->PopUpDialog(sessionID, (PopUpButton)wire.Buttons);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE): // SET_INTERFACE_STATE -> SetInterfaceState
        {
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonSetInterfaceStatePacket*>(packet)->Wire;
            server->SetInterfaceState(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS): // TRACTOROBJECTS -> TractorObjects
        {
            const PayloadCommonTractorObjects& wire =
                static_cast<const CCommonTractorObjectsPacket*>(packet)->Wire;
            TractorObjectsInfo info;
            info.ObjectID = wire.ObjectID;
            info.TractorEquipID = wire.TractorEquipID;
            info.Pad_0x06 = 0;
            const unsigned int count = wire.TargetIDs.Count();
            if (count != 0)
            {
                info.TargetIDs.assign(wire.TargetIDs.Begin, wire.TargetIDs.End);
            }
            server->TractorObjects(sessionID, info);
            return true;
        }
        default:
            // The packet is dropped silently.
            return false;
        }
    }
} // namespace

// ===========================================================================
// RPCDispatchToServer -- the entry point.
//
// The caller (the pump in LocalClientProxy.cpp) releases the packet; this function only routes.
// ===========================================================================
// Retail: 0x06d86a70
bool RPCDispatchToServer(CDAPacket* packet, unsigned int sessionID)
{
    if (packet == nullptr)
    {
        return false;
    }
    IServer* server = RPCSession().RealServer;
    if (server == nullptr)
    {
        return false;
    }

    const unsigned int channel = packet->GetChannel();
    if (channel == PACKET_CHANNEL_COMMON)
    {
        return DispatchCommonPacketToServer(packet, server, RPCSession().RealChatServer, sessionID);
    }
    if (channel != PACKET_CHANNEL_CLIENT)
    {
        // Channel 2 never reaches this dispatcher.
        return false;
    }

    const RPCServerBoundCodec* codec = RPCFindServerBoundCodec(PACKET_CHANNEL_CLIENT, packet->GetOpcode());
    if (codec == nullptr || codec->Deliver == nullptr)
    {
        // ch3 0x0a GFREQUESTSHIPINFO: registered, no case.
        return false;
    }
    return codec->Deliver(packet, server, sessionID);
}
