// The channel 3 packets (client to server): the Deliver functions and the table that call the
// IServer of Server.dll with the arguments that the packets hold. RPCDispatchToServer hands the
// packets of channels 1 and 3 to the server.
//
// Retail: rpclocal.dll, the channel-3 packet types and Network\FLServerPacketHandler.cpp.

#include "PayloadChannel3Internal.h"
#include "PacketDeliveryInternal.h"
#include "PacketClassesInternal.h"
#include "ContainersInternal.h"
#include "Server/IServer.h"
#include "Common/EquipDesc.h"

// GFREQUESTSHIPINFO is registered, but nothing sends it and it has no Deliver function.
//
// RPC/Packet.h lists the packets and their numbers.

// Helpers local to this file.
namespace
{
    // The packets that carry the argument of a method that takes the session last.
    template<typename PacketType, auto Method>
    void DeliverRecordWithSession(const PacketType& packet, IServer* server, GameClientID sessionID)
    {
        (server->*Method)(packet.Wire, sessionID);
    }

    // The packets without an argument.
    template<typename PacketType, auto Method>
    void DeliverSession(const PacketType&, IServer* server, GameClientID sessionID)
    {
        (server->*Method)(sessionID);
    }

    // sendEmpty is not sent; the server gets false.
    void DeliverCharacterInfoReq(const CClientRequestCharInfoPacket&, IServer* server,
                                 GameClientID sessionID)
    {
        server->CharacterInfoReq(sessionID, false);
    }

    void DeliverBaseInfoRequest(const CClientRequestBaseInfoPacket& packet,
                                IServer* server, GameClientID sessionID)
    {
        const PayloadClientInfoRequest& wire = packet.Wire;
        server->BaseInfoRequest((UniverseBaseID)wire.ID, sessionID, wire.Full);
    }

    void DeliverLocationInfoRequest(const CClientRequestLocationInfoPacket& packet,
                                    IServer* server, GameClientID sessionID)
    {
        const PayloadClientInfoRequest& wire = packet.Wire;
        server->LocationInfoRequest((BaseRoomID)wire.ID, sessionID, wire.Full);
    }

    void DeliverMissionResponse(const CClientMissionResponsePacket& packet,
                                IServer* server, GameClientID sessionID)
    {
        const PayloadClientMissionResponse& wire = packet.Wire;
        server->MissionResponse(wire.OfferID, wire.OfferKind, wire.Accepted, sessionID);
    }

    void DeliverReqAddItem(const CClientRequestAddItemPacket& packet, IServer* server,
                           GameClientID sessionID)
    {
        const PayloadClientReqAddItem& wire = packet.Wire;
        server->ReqAddItem(wire.ArchID, wire.Hardpoint.c_str(), wire.Count, wire.Health,
                           wire.Mounted, sessionID);
    }

    void DeliverReqModifyItem(const CClientRequestModifyItemPacket& packet,
                              IServer* server, GameClientID sessionID)
    {
        const PayloadClientReqModifyItem& wire = packet.Wire;
        server->ReqModifyItem(wire.EquipID, wire.Hardpoint.c_str(), wire.Count, wire.Health,
                              wire.Mounted, sessionID);
    }

    void DeliverReqRemoveItem(const CClientRequestRemoveItemPacket& packet,
                              IServer* server, GameClientID sessionID)
    {
        const PayloadClientReqRemoveItem& wire = packet.Wire;
        server->ReqRemoveItem(wire.EquipID, wire.Count, sessionID);
    }

    void DeliverSaveGame(const CClientSaveGamePacket& packet, IServer* server,
                         GameClientID sessionID)
    {
        server->SaveGame(packet.Wire.CharID, packet.Wire.Description.c_str(), sessionID);
    }

    void DeliverMineAsteroid(const CClientMineAsteroidPacket& packet, IServer* server,
                             GameClientID sessionID)
    {
        const PayloadClientMineAsteroid& wire = packet.Wire;
        server->MineAsteroid(wire.SystemID, wire.Position, wire.LootID, wire.SecondaryLoot,
                             wire.Quantity, sessionID);
    }

    void DeliverTradeResponse(const CClientTradeResponsePacket& packet,
                              IServer* server, GameClientID sessionID)
    {
        server->TradeResponse(packet.Wire.data(), (int)packet.Wire.size(), sessionID);
    }

    void DeliverSPScanCargo(const CClientCargoScanPacket& packet, IServer* server,
                            GameClientID sessionID)
    {
        const PayloadClientScanCargo& wire = packet.Wire;
        server->SPScanCargo(wire.ScannerID, wire.TargetID, sessionID);
    }

    void DeliverRequestEvent(const CClientRequestEventPacket& packet,
                             IServer* server, GameClientID sessionID)
    {
        const PayloadClientRequestEvent& wire = packet.Wire;
        server->RequestEvent((RequestEventType)wire.EventType, wire.ShipID, wire.TargetID, wire.SecondID,
                             wire.NoTimeout, sessionID);
    }

    void DeliverRequestCancel(const CClientRequestCancelPacket& packet,
                              IServer* server, GameClientID sessionID)
    {
        const PayloadClientRequestCancel& wire = packet.Wire;
        server->RequestCancel((RequestEventType)wire.EventType, wire.ShipID, wire.TargetID,
                              wire.UnusedValue, sessionID);
    }

    void DeliverCommComplete(const CClientCommCompletePacket& packet, IServer* server,
                             GameClientID)
    {
        const PayloadClientCommComplete& wire = packet.Wire;
        server->CommComplete(wire.SenderID, wire.ReceiverID, wire.MsgID, wire.Result);
    }

    void DeliverLaunchComplete(const CClientLaunchCompletePacket& packet,
                               IServer* server, GameClientID)
    {
        const PayloadClientLaunchComplete& wire = packet.Wire;
        server->LaunchComplete(wire.BaseObjID, wire.ShipID);
    }

    void DeliverJumpInComplete(const CClientJumpInCompletePacket& packet,
                               IServer* server, GameClientID)
    {
        const PayloadClientJumpInComplete& wire = packet.Wire;
        server->JumpInComplete(wire.SystemID, wire.ShipID);
    }

    void DeliverHail(const CClientHailPacket& packet, IServer* server, GameClientID)
    {
        const PayloadClientHail& wire = packet.Wire;
        server->Hail(wire.ShipID, wire.TargetID, wire.SystemID);
    }

    void DeliverSPRequestInvincibility(const CClientRequestInvincibilityPacket& packet,
                                       IServer* server, GameClientID sessionID)
    {
        const PayloadClientInvincibility& wire = packet.Wire;
        server->SPRequestInvincibility(wire.ShipID, wire.Invincible, (InvincibilityReason)wire.Reason,
                                       sessionID);
    }

    // The debug packets have no sender. One that arrives is only logged.

    void ReportDebugPacket(int line, const char* message)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, line, message);
    }

    void DeliverDbgCreateShip(const CClientDebugCreateShipPacket&, IServer*,
                              GameClientID)
    {
        ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGCREATESHIP encountered in release mode");
    }
    void DeliverDbgLoadSystem(const CClientDebugLoadSystemPacket&, IServer*,
                              GameClientID)
    {
        ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGLOADSYSTEM encountered in release mode");
    }
    void DeliverDbgDestroyObject(const CClientDebugDestroyObjectPacket&, IServer*,
                                 GameClientID)
    {
        ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGDESTROYOBJECT encountered in Final Release mode");
    }
    void DeliverDbgConsole(const CClientDebugConsolePacket&, IServer*, GameClientID)
    {
        ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGCONSOLE encountered in release mode");
    }
    void DeliverDbgFreeSystem(const CClientDebugFreeSystemPacket&, IServer*,
                              GameClientID)
    {
        ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGFREESYSTEM encountered in release mode");
    }
    void DeliverDbgRelocateShip(const CClientDebugRelocateShipPacket&, IServer*,
                                GameClientID)
    {
        ReportDebugPacket(__LINE__, "FLPACKET_CLIENT_DBGRELOCATE_SHIP encountered in Final Release mode");
    }

    // The server takes the list as the complete equipment or cargo of the ship.
    EquipDescList ToEquipDescList(const RPCEquipWireList& equipment)
    {
        EquipDescList list;
        equipment.ApplyTo(list, false);
        return list;
    }

    // Retail: 0x06d87ec0
    void DeliverReqEquipment(const CClientRequestEquipmentPacket& packet, IServer* server,
                             GameClientID sessionID)
    {
        server->ReqEquipment(ToEquipDescList(packet.Wire), sessionID);
    }

    // Retail: 0x06d880a0
    void DeliverReqCargo(const CClientRequestCargoPacket& packet, IServer* server,
                         GameClientID sessionID)
    {
        server->ReqCargo(ToEquipDescList(packet.Wire), sessionID);
    }
} // namespace

// Internal items are sent without a hardpoint name.
void Fill(CClientRequestEquipmentPacket& packet, const EquipDescList& equipment)
{
    packet.Wire.AddItems(equipment, HardpointRule::SKIP_INTERNAL, false);
}

void Fill(CClientRequestCargoPacket& packet, const EquipDescList& cargo)
{
    packet.Wire.AddItems(cargo, HardpointRule::SKIP_INTERNAL, false);
}

namespace
{
    // In the order of the opcodes.
    const PacketHandler<IServer*, GameClientID> CLIENT_TO_SERVER[] = {
        { FLPACKET_CLIENT_LOGIN,
          HandlePacketAs<DeliverRecordWithSession<CClientLoginPacket, &IServer::Login>> },
        { FLPACKET_CLIENT_MUNCOLLISION,
          HandlePacketAs<DeliverRecordWithSession<CClientMunitionCollisionPacket, &IServer::SPMunitionCollision>> },
        { FLPACKET_CLIENT_REQUESTLAUNCH,
          HandlePacketAs<DeliverRecordWithSession<CClientRequestLaunchPacket, &IServer::PlayerLaunch>> },
        { FLPACKET_CLIENT_REQUESTCHARINFO,          HandlePacketAs<DeliverCharacterInfoReq> },
        { FLPACKET_CLIENT_SELECTCHARACTER,
          HandlePacketAs<DeliverRecordWithSession<CClientSelectCharacterPacket, &IServer::CharacterSelect>> },
        { FLPACKET_CLIENT_ENTERBASE,
          HandlePacketAs<DeliverRecordWithSession<CClientEnterBasePacket, &IServer::BaseEnter>> },
        { FLPACKET_CLIENT_REQUESTBASEINFO,          HandlePacketAs<DeliverBaseInfoRequest> },
        { FLPACKET_CLIENT_REQUESTLOCATIONINFO,      HandlePacketAs<DeliverLocationInfoRequest> },
        { FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE,
          HandlePacketAs<DeliverRecordWithSession<CClientSystemSwitchOutCompletePacket, &IServer::SystemSwitchOutComplete>> },
        { FLPACKET_CLIENT_OBJCOLLISION,
          HandlePacketAs<DeliverRecordWithSession<CClientObjectCollisionPacket, &IServer::SPObjCollision>> },
        { FLPACKET_CLIENT_EXITBASE,
          HandlePacketAs<DeliverRecordWithSession<CClientExitBasePacket, &IServer::BaseExit>> },
        { FLPACKET_CLIENT_ENTERLOCATION,
          HandlePacketAs<DeliverRecordWithSession<CClientEnterLocationPacket, &IServer::LocationEnter>> },
        { FLPACKET_CLIENT_EXITLOCATION,
          HandlePacketAs<DeliverRecordWithSession<CClientExitLocationPacket, &IServer::LocationExit>> },
        { FLPACKET_CLIENT_REQUESTCREATESHIP,
          HandlePacketAs<DeliverSession<CClientRequestCreateShipPacket, &IServer::RequestCreateShip>> },
        { FLPACKET_CLIENT_GFGOODSELL,
          HandlePacketAs<DeliverRecordWithSession<CClientGFGoodSellPacket, &IServer::GFGoodSell>> },
        { FLPACKET_CLIENT_GFGOODBUY,
          HandlePacketAs<DeliverRecordWithSession<CClientGFGoodBuyPacket, &IServer::GFGoodBuy>> },
        { FLPACKET_CLIENT_GFSELECTOBJECT,
          HandlePacketAs<DeliverRecordWithSession<CClientGFSelectObjectPacket, &IServer::GFObjSelect>> },
        { FLPACKET_CLIENT_MISSIONRESPONSE,          HandlePacketAs<DeliverMissionResponse> },
        { FLPACKET_CLIENT_REQSHIPARCH,
          HandlePacketAs<DeliverRecordWithSession<CClientRequestShipArchPacket, &IServer::ReqShipArch>> },
        { FLPACKET_CLIENT_REQEQUIPMENT,             HandlePacketAs<DeliverReqEquipment> },
        { FLPACKET_CLIENT_REQCARGO,                 HandlePacketAs<DeliverReqCargo> },
        { FLPACKET_CLIENT_REQADDITEM,               HandlePacketAs<DeliverReqAddItem> },
        { FLPACKET_CLIENT_REQREMOVEITEM,            HandlePacketAs<DeliverReqRemoveItem> },
        { FLPACKET_CLIENT_REQMODIFYITEM,            HandlePacketAs<DeliverReqModifyItem> },
        { FLPACKET_CLIENT_REQSETCASH,
          HandlePacketAs<DeliverRecordWithSession<CClientRequestSetCashPacket, &IServer::ReqSetCash>> },
        { FLPACKET_CLIENT_REQCHANGECASH,
          HandlePacketAs<DeliverRecordWithSession<CClientRequestChangeCashPacket, &IServer::ReqChangeCash>> },
        { FLPACKET_CLIENT_SAVEGAME,                 HandlePacketAs<DeliverSaveGame> },
        { FLPACKET_CLIENT_MINEASTEROID,             HandlePacketAs<DeliverMineAsteroid> },
        { FLPACKET_CLIENT_DBGCREATESHIP,            HandlePacketAs<DeliverDbgCreateShip> },
        { FLPACKET_CLIENT_DBGLOADSYSTEM,            HandlePacketAs<DeliverDbgLoadSystem> },
        { FLPACKET_CLIENT_DOCK,
          HandlePacketAs<DeliverRecordWithSession<CClientDockPacket, &IServer::Dock>> },
        { FLPACKET_CLIENT_DBGDESTROYOBJECT,         HandlePacketAs<DeliverDbgDestroyObject> },
        { FLPACKET_CLIENT_TRADERESPONSE,            HandlePacketAs<DeliverTradeResponse> },
        { FLPACKET_CLIENT_CARGOSCAN,                HandlePacketAs<DeliverSPScanCargo> },
        { FLPACKET_CLIENT_DBGCONSOLE,               HandlePacketAs<DeliverDbgConsole> },
        { FLPACKET_CLIENT_DBGFREESYSTEM,            HandlePacketAs<DeliverDbgFreeSystem> },
        { FLPACKET_CLIENT_SETMANEUVER,
          HandlePacketAs<DeliverRecordToServer<CClientSetManeuverPacket, &IServer::SetManeuver>> },
        { FLPACKET_CLIENT_DBGRELOCATE_SHIP,         HandlePacketAs<DeliverDbgRelocateShip> },
        { FLPACKET_CLIENT_REQUEST_EVENT,            HandlePacketAs<DeliverRequestEvent> },
        { FLPACKET_CLIENT_REQUEST_CANCEL,           HandlePacketAs<DeliverRequestCancel> },
        { FLPACKET_CLIENT_INTERFACEITEMUSED,
          HandlePacketAs<DeliverRecordToServer<CClientInterfaceItemUsedPacket, &IServer::InterfaceItemUsed>> },
        { FLPACKET_CLIENT_REQCOLLISIONGROUPS,
          HandlePacketAs<DeliverRecordWithSession<CClientRequestCollisionGroupsPacket, &IServer::ReqCollisionGroups>> },
        { FLPACKET_CLIENT_COMMCOMPLETE,             HandlePacketAs<DeliverCommComplete> },
        { FLPACKET_CLIENT_REQUESTNEWCHARINFO,
          HandlePacketAs<DeliverSession<CClientRequestNewCharInfoPacket, &IServer::NewCharacterInfoReq>> },
        { FLPACKET_CLIENT_CREATENEWCHAR,
          HandlePacketAs<DeliverRecordWithSession<CClientCreateNewCharacterPacket, &IServer::CreateNewCharacter>> },
        { FLPACKET_CLIENT_DESTROYCHAR,
          HandlePacketAs<DeliverRecordWithSession<CClientDestroyCharacterPacket, &IServer::DestroyCharacter>> },
        { FLPACKET_CLIENT_REQHULLSTATUS,
          HandlePacketAs<DeliverRecordWithSession<CClientRequestHullStatusPacket, &IServer::ReqHullStatus>> },
        { FLPACKET_CLIENT_GFGOODVAPORIZED,
          HandlePacketAs<DeliverRecordWithSession<CClientGFGoodVaporizedPacket, &IServer::GFGoodVaporized>> },
        { FLPACKET_CLIENT_BADLANDSOBJCOLLISION,
          HandlePacketAs<DeliverRecordWithSession<CClientBadlandsObjectCollisionPacket, &IServer::SPBadLandsObjCollision>> },
        { FLPACKET_CLIENT_LAUNCHCOMPLETE,           HandlePacketAs<DeliverLaunchComplete> },
        { FLPACKET_CLIENT_HAIL,                     HandlePacketAs<DeliverHail> },
        { FLPACKET_CLIENT_REQUEST_USE_ITEM,
          HandlePacketAs<DeliverRecordWithSession<CClientRequestUseItemPacket, &IServer::SPRequestUseItem>> },
        { FLPACKET_CLIENT_ABORT_MISSION,
          HandlePacketAs<DeliverRecordToServer<CClientAbortMissionPacket, &IServer::AbortMission>> },
        { FLPACKET_CLIENT_SKIP_AUTOSAVE,
          HandlePacketAs<DeliverSession<CClientSkipAutosavePacket, &IServer::CharacterSkipAutosave>> },
        { FLPACKET_CLIENT_JUMPINCOMPLETE,           HandlePacketAs<DeliverJumpInComplete> },
        { FLPACKET_CLIENT_REQINVINCIBILITY,         HandlePacketAs<DeliverSPRequestInvincibility> },
        { FLPACKET_CLIENT_MISSIONSAVEB,
          HandlePacketAs<DeliverRecordToServer<CClientMissionSaveBPacket, &IServer::MissionSaveB>> },
        { FLPACKET_CLIENT_REQDIFFICULTYSCALE,
          HandlePacketAs<DeliverRecordWithSession<CClientRequestDifficultyScalePacket, &IServer::ReqDifficultyScale>> },
        { FLPACKET_CLIENT_RTCDONE,
          HandlePacketAs<DeliverRecordToServer<CClientRTCDonePacket, &IServer::RTCDone>> },
    };
} // namespace

// The caller releases the packet. A packet without a Deliver function is dropped.
// Retail: 0x06d86a70
void RPCDispatchToServer(CDAPacket const* packet, GameClientID sessionID)
{
    if (packet == nullptr)
    {
        return;
    }
    IServer* server = RPCSession().RealServer;
    if (server == nullptr)
    {
        return;
    }

    const unsigned int channel = packet->GetChannel();
    if (channel == PACKET_CHANNEL_COMMON)
    {
        DispatchCommonToServer(packet, server, sessionID);
    }
    else if (channel == PACKET_CHANNEL_CLIENT)
    {
        DispatchPacket(CLIENT_TO_SERVER, packet, server, sessionID);
    }
}
