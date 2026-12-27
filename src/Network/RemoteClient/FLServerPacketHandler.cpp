// HandleClientPacket: turns a packet of a remote client into the call of the local IServer.
//
// Retail: RemoteClient.dll, Network\FLServerPacketHandler.cpp.

#include <windows.h>
#include "ClientImpl.h"
#include "RPC/Packet.h"
#include "../RemoteCommon/ClientPacketCodecs.h"
#include "../RemoteCommon/CommonPacketCodecs.h"
#include "../RemoteCommon/PacketHandlerTable.h"
#include "DACOM/DACOM.h"
#include "Server/IServerTypes.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Decomp/BitCast.h"
#include "Common/EquipDesc.h"

// Helpers local to this file.
namespace
{
    void BuildEquipDescList(const std::list<RPCEquipWireRecord>& records, EquipDescList& outList)
    {
        for (const RPCEquipWireRecord& record : records)
        {
            const EquipDesc blankEquip;
            outList.Add(blankEquip);
            RPCApplyEquipWireRecord(record, outList.Back(), false);
        }
    }

    void HandlePlayerTrade(const CPlayerTradePacket& packet, IServer* server, GameClientID clientID)
    {
        switch (packet.Action)
        {
        case PLAYER_TRADE_INITIATE_TRADE:
            server->InitiateTrade(clientID, (GameClientID)packet.TargetPlayer);
            break;
        case PLAYER_TRADE_TERMINATE_TRADE:
            server->TerminateTrade(clientID, (TradeEndReason)packet.Reason);
            break;
        case PLAYER_TRADE_SET_TRADE_MONEY:
            server->SetTradeMoney(clientID, (unsigned long)packet.Money);
            break;
        case PLAYER_TRADE_ADD_TRADE_EQUIP:
        {
            EquipDesc equip;
            equip.SetArchID(packet.EquipArchID);
            equip.SetCount(packet.EquipCount);
            equip.SetStatus(packet.EquipHealth);
            equip.SetID(packet.EquipID);
            server->AddTradeEquip(clientID, equip);
            break;
        }
        case PLAYER_TRADE_DEL_TRADE_EQUIP:
        {
            EquipDesc equip;
            equip.SetArchID(packet.EquipArchID);
            equip.SetCount(packet.EquipCount);
            equip.SetID(packet.EquipID);
            server->DelTradeEquip(clientID, equip);
            break;
        }
        case PLAYER_TRADE_REQUEST_TRADE:
            server->RequestTrade(clientID, (GameClientID)packet.TargetPlayer);
            break;
        case PLAYER_TRADE_ACCEPT_TRADE:
            server->AcceptTrade(clientID, packet.Accepted != 0);
            break;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            // The packet names the player whose request ends: the client sends its own id to
            // withdraw a request and the other player's id to refuse one. The server tests it
            // against the sender (AntiCheat::AcceptStopTradeRequest).
            server->StopTradeRequest((GameClientID)packet.TargetPlayer);
            break;
        default:
            break;
        }
    }

    void HandleSPObjUpdate(const CUpdateObjectPacket& packet, IServer* server, GameClientID clientID)
    {
        SPObjUpdateInfo info;
        info.ObjectID = packet.ObjectID;
        info.Orientation = packet.Orientation;
        info.Position = packet.Position;
        info.State = packet.State;
        info.Timestamp = packet.UpdateTime;
        BitCopy(info.Throttle, packet.Throttle);
        server->SPObjUpdate(info, clientID);
    }

    void HandleChatMsg(const CChatMsgPacket& packet, IServer*, GameClientID clientID)
    {
        RemoteClientGetChatServer()->SubmitChat(
            ChatID((unsigned short)clientID), packet.DataSize,
            packet.Data.get(), ChatID(packet.TargetID), NO_CHAT_SYSTEM_ID);
    }

    void HandleStopTradelane(const CStopTradeLanePacket& packet, IServer* server, GameClientID clientID)
    {
        server->StopTradelane(clientID, packet.ShipID, packet.TradeLaneRing1, packet.TradeLaneRing2);
    }

    void HandlePopUpDialog(const CPopUpDialogPacket& packet, IServer* server, GameClientID clientID)
    {
        server->PopUpDialog(clientID, (PopUpButton)packet.Buttons);
    }

    void HandleLogin(const CClientLoginPacket& packet, IServer* server, GameClientID clientID)
    {
        LoginInfo info = {};
        wcsncpy(info.AccountName, packet.AccountName, _countof(info.AccountName));
        wcsncpy(info.Password, packet.Password, _countof(info.Password));
        info.CreateFlag = packet.CreateFlag != 0;
        info.AccountName[_countof(info.AccountName) - 1] = L'\0';
        info.Password[_countof(info.Password) - 1] = L'\0';
        server->Login(info, clientID);
    }

    void HandleSPMunitionCollision(const CMunitionCollisionPacket& packet,
                                   IServer* server, GameClientID clientID)
    {
        SPMunitionCollisionInfo info;
        info.ProjectileArchID = packet.ProjectileArchID;
        info.AttackerID = packet.AttackerID;
        info.ObjectID = packet.ObjectID;
        info.SubObjID = packet.SubObjID;
        BitCopy(info.HitPos, packet.HitPosition);
        server->SPMunitionCollision(info, clientID);
    }

    void HandleCharacterInfoReq(const CDAPacket& packet, IServer* server, GameClientID clientID)
    {
        server->CharacterInfoReq(clientID, false);
    }

    void HandleCharacterSelect(const CSelectCharacterPacket& packet, IServer* server, GameClientID clientID)
    {
        server->CharacterSelect(packet.CharID, clientID);
    }

    void HandleBaseInfoRequest(const CRequestBaseInfoPacket& packet, IServer* server, GameClientID clientID)
    {
        server->BaseInfoRequest((UniverseBaseID)packet.ID, clientID, packet.Full != 0);
    }

    void HandleLocationInfoRequest(const CRequestLocationInfoPacket& packet,
                                   IServer* server, GameClientID clientID)
    {
        server->LocationInfoRequest((BaseRoomID)packet.ID, clientID, packet.Full != 0);
    }

    void HandleSPObjCollision(const CObjectCollisionPacket& packet, IServer* server, GameClientID clientID)
    {
        SPObjCollisionInfo info;
        info.SourceID = packet.SourceID;
        info.SourceSubObjID = packet.SourceSubObjID;
        info.TargetID = packet.TargetID;
        info.TargetSubObjID = packet.TargetSubObjID;
        BitCopy(info.Damage, packet.Damage);
        server->SPObjCollision(info, clientID);
    }

    void HandleGFGoodSell(const CGFGoodSellPacket& packet, IServer* server, GameClientID clientID)
    {
        GFGoodSellInfo info;
        info.BaseID = (UniverseBaseID)packet.First;
        info.GoodID = (TradeGoodID)packet.Second;
        info.Count = packet.Third;
        server->GFGoodSell(info, clientID);
    }

    void HandleGFGoodBuy(const CGFGoodBuyPacket& packet, IServer* server, GameClientID clientID)
    {
        GFGoodBuyInfo info;
        info.BaseID = (UniverseBaseID)packet.First;
        info.UnusedZero = packet.Second;
        info.GoodID = (TradeGoodID)packet.Third;
        info.Count = packet.Fourth;
        server->GFGoodBuy(info, clientID);
    }

    void HandleMissionResponse(const CMissionResponsePacket& packet, IServer* server, GameClientID clientID)
    {
        server->MissionResponse(packet.OfferID, (pub::Controller::MissionOfferKind)packet.OfferKind,
                                packet.Accepted != 0, clientID);
    }

    void HandleReqEquipment(const CRequestEquipmentPacket& packet, IServer* server, GameClientID clientID)
    {
        EquipDescList list;
        BuildEquipDescList(packet.Equipment, list);
        server->ReqEquipment(list, clientID);
    }

    void HandleReqCargo(const CRequestCargoPacket& packet, IServer* server, GameClientID clientID)
    {
        EquipDescList list;
        BuildEquipDescList(packet.Equipment, list);
        server->ReqCargo(list, clientID);
    }

    void HandleReqAddItem(const CRequestAddItemPacket& packet, IServer* server, GameClientID clientID)
    {
        server->ReqAddItem(packet.ArchID, packet.Hardpoint.get(), packet.Count, packet.Health,
                           packet.Mounted != 0, clientID);
    }

    void HandleReqRemoveItem(const CRequestRemoveItemPacket& packet, IServer* server, GameClientID clientID)
    {
        server->ReqRemoveItem((unsigned short)packet.EquipID, packet.Count, clientID);
    }

    void HandleReqModifyItem(const CRequestModifyItemPacket& packet, IServer* server, GameClientID clientID)
    {
        server->ReqModifyItem((unsigned short)packet.EquipID, packet.Hardpoint.get(), packet.Count,
                              packet.Health, packet.Mounted != 0, clientID);
    }

    void HandleSaveGame(const CSaveGamePacket& packet, IServer* server, GameClientID clientID)
    {
        server->SaveGame(packet.CharID, packet.Description.get(), clientID);
    }

    void HandleMineAsteroid(const CMineAsteroidPacket& packet, IServer* server, GameClientID clientID)
    {
        Vector position;
        BitCopy(position, packet.Position);
        server->MineAsteroid(packet.SystemID, position, packet.LootID, packet.SecondaryLoot,
                             packet.Quantity, clientID);
    }

    void HandleTradeResponse(const CTradeResponsePacket& packet, IServer* server, GameClientID clientID)
    {
        server->TradeResponse(packet.Data.get(), (int)packet.DataSize, clientID);
    }

    void HandleSPScanCargo(const CCargoScanPacket& packet, IServer* server, GameClientID clientID)
    {
        server->SPScanCargo((WorldObjectID)packet.First, (WorldObjectID)packet.Second, clientID);
    }

    void HandleSetManeuver(const CSetManeuverPacket& packet, IServer* server, GameClientID clientID)
    {
        SetManeuverInfo info;
        info.ShipFrom = packet.ShipFrom;
        info.ObjectID = packet.ObjectID;
        info.ManeuverID = packet.ManeuverID;
        server->SetManeuver(clientID, info);
    }

    void HandleRequestEvent(const CRequestEventPacket& packet, IServer* server, GameClientID clientID)
    {
        server->RequestEvent((RequestEventType)packet.EventType, packet.ShipID, packet.TargetID,
                             packet.SecondID, packet.Flag == 1, clientID);
    }

    void HandleRequestCancel(const CRequestCancelPacket& packet, IServer* server, GameClientID clientID)
    {
        server->RequestCancel((RequestEventType)packet.EventType, packet.ShipID, packet.TargetID,
                              (unsigned long)packet.UnusedValue, clientID);
    }

    void HandleReqCollisionGroups(const CRequestCollisionGroupsPacket& packet,
                                  IServer* server, GameClientID clientID)
    {
        server->ReqCollisionGroups(packet.Groups, clientID);
    }

    void HandleCommComplete(const CCommCompletePacket& packet, IServer* server, GameClientID)
    {
        server->CommComplete((WorldObjectID)packet.First, (WorldObjectID)packet.Second,
                             (VoiceLineID)packet.Third, (CommResult)packet.Fourth);
    }

    void HandleCreateNewCharacter(const CCreateNewCharacterPacket& packet,
                                  IServer* server, GameClientID clientID)
    {
        CreateCharacterInfo info;
        wcscpy(info.Name, packet.Name);
        info.FactionID = packet.FactionID;
        info.BaseID = packet.BaseID;
        info.PackageID = packet.PackageID;
        info.PilotID = packet.PilotID;
        server->CreateNewCharacter(info, clientID);
    }

    void HandleDestroyCharacter(const CDestroyCharacterPacket& packet, IServer* server, GameClientID clientID)
    {
        server->DestroyCharacter(packet.CharID, clientID);
    }

    void HandleGFGoodVaporized(const CGFGoodVaporizedPacket& packet, IServer* server, GameClientID clientID)
    {
        GFGoodVaporizedInfo info;
        info.UnusedValue1 = packet.First;
        info.UnusedValue2 = packet.Second;
        info.UnusedValue3 = packet.Third;
        server->GFGoodVaporized(info, clientID);
    }

    void HandleSPBadLandsObjCollision(const CBadlandsObjectCollisionPacket& packet,
                                      IServer* server, GameClientID clientID)
    {
        SPBadLandsObjCollisionInfo info;
        info.BadLandsObjID = packet.BadLandsObjID;
        info.ObjectID = packet.ObjectID;
        info.SubObjID = packet.SubObjID;
        server->SPBadLandsObjCollision(info, clientID);
    }

    void HandleLaunchComplete(const CLaunchCompletePacket& packet, IServer* server, GameClientID)
    {
        server->LaunchComplete((WorldObjectID)packet.First, (WorldObjectID)packet.Second);
    }

    void HandleHail(const CHailPacket& packet, IServer* server, GameClientID)
    {
        server->Hail((WorldObjectID)packet.First, (WorldObjectID)packet.Second, (StarSystemID)packet.Third);
    }

    void HandleSPRequestUseItem(const CRequestUseItemPacket& packet, IServer* server, GameClientID clientID)
    {
        SPUseItem info;
        info.ObjectID = packet.ObjectID;
        info.ItemID = packet.ItemID;
        info.Count = packet.Count;
        server->SPRequestUseItem(info, clientID);
    }

    void HandleJumpInComplete(const CJumpInCompletePacket& packet, IServer* server, GameClientID)
    {
        server->JumpInComplete((StarSystemID)packet.First, (WorldObjectID)packet.Second);
    }

    void HandleSPRequestInvincibility(const CRequestInvincibilityPacket& packet,
                                      IServer* server, GameClientID clientID)
    {
        server->SPRequestInvincibility(packet.ShipID, packet.Invincible != 0,
                                       (InvincibilityReason)packet.Reason, clientID);
    }

    // Handlers for packets whose content goes to the server as it is.
    template<auto method>
    void ForwardClient(const CDAPacket&, IServer* server, GameClientID clientID)
    {
        (server->*method)(clientID);
    }

    template<typename PacketType, auto method>
    void ForwardValue(const PacketType& packet, IServer* server, GameClientID clientID)
    {
        (server->*method)(packet.Value, clientID);
    }

    template<typename PacketType, auto method>
    void ForwardClientAndValue(const PacketType& packet, IServer* server, GameClientID clientID)
    {
        (server->*method)(clientID, packet.Value);
    }

    template<typename PacketType, auto method>
    void ForwardData(const PacketType& packet, IServer* server, GameClientID clientID)
    {
        (server->*method)(clientID, packet.Data, (int)packet.DataSize);
    }

    template<typename PacketType, typename InfoType, auto method>
    void ForwardInfo(const PacketType& packet, IServer* server, GameClientID clientID)
    {
        InfoType info;
        packet.GetInfo(info);
        (server->*method)(clientID, info);
    }

    // No client sends a debug packet.
    void LogDebugPacket(const CDAPacket& packet, IServer*, GameClientID clientID)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: debug packet 0x%x of client %u ignored",
              __FILE__, __LINE__, packet.GetOpcode(), (unsigned int)clientID);
    }

    // In the order of the opcodes.
    const PacketHandler<IServer*, GameClientID> COMMON_PACKET_HANDLERS[] = {
        { FLPACKET_COMMON_UPDATEOBJECT, HandlePacketAs<HandleSPObjUpdate> },
        { FLPACKET_COMMON_FIREWEAPON,
          HandlePacketAs<ForwardInfo<CFireWeaponPacket, FireWeaponInfo, &IServer::FireWeapon>> },
        { FLPACKET_COMMON_SETTARGET,
          HandlePacketAs<ForwardInfo<CSetTargetPacket, SetTargetInfo, &IServer::SetTarget>> },
        { FLPACKET_COMMON_CHATMSG, HandlePacketAs<HandleChatMsg> },
        { FLPACKET_COMMON_ACTIVATEEQUIP,
          HandlePacketAs<ForwardInfo<CActivateEquipPacket, ActivateEquipInfo, &IServer::ActivateEquip>> },
        { FLPACKET_COMMON_ACTIVATECRUISE,
          HandlePacketAs<ForwardInfo<CActivateCruisePacket, ActivateCruiseInfo, &IServer::ActivateCruise>> },
        { FLPACKET_COMMON_GOTRADELANE,
          HandlePacketAs<ForwardInfo<CGoTradeLanePacket, GoTradelaneInfo, &IServer::GoTradelane>> },
        { FLPACKET_COMMON_STOPTRADELANE, HandlePacketAs<HandleStopTradelane> },
        { FLPACKET_COMMON_SET_WEAPON_GROUP,
          HandlePacketAs<ForwardData<CSetWeaponGroupPacket, &IServer::SetWeaponGroup>> },
        { FLPACKET_COMMON_PLAYER_TRADE, HandlePacketAs<HandlePlayerTrade> },
        { FLPACKET_COMMON_SET_VISITED_STATE,
          HandlePacketAs<ForwardData<CSetVisitedStatePacket, &IServer::SetVisitedState>> },
        { FLPACKET_COMMON_JETTISONCARGO,
          HandlePacketAs<ForwardInfo<CJettisonCargoPacket, JettisonCargoInfo, &IServer::JettisonCargo>> },
        { FLPACKET_COMMON_ACTIVATETHRUSTERS,
          HandlePacketAs<ForwardInfo<CActivateThrustersPacket, ActivateThrustersInfo, &IServer::ActivateThrusters>> },
        { FLPACKET_COMMON_REQUEST_BEST_PATH,
          HandlePacketAs<ForwardData<CRequestBestPathPacket, &IServer::RequestBestPath>> },
        { FLPACKET_COMMON_REQUEST_GROUP_POSITIONS,
          HandlePacketAs<ForwardData<CRequestGroupPositionsPacket, &IServer::RequestGroupPositions>> },
        { FLPACKET_COMMON_REQUEST_PLAYER_STATS,
          HandlePacketAs<ForwardData<CRequestPlayerStatsPacket, &IServer::RequestPlayerStats>> },
        { FLPACKET_COMMON_SET_MISSION_LOG,
          HandlePacketAs<ForwardData<CSetMissionLogPacket, &IServer::SetMissionLog>> },
        { FLPACKET_COMMON_REQUEST_RANK_LEVEL,
          HandlePacketAs<ForwardData<CRequestRankLevelPacket, &IServer::RequestRankLevel>> },
        { FLPACKET_COMMON_POP_UP_DIALOG, HandlePacketAs<HandlePopUpDialog> },
        { FLPACKET_COMMON_SET_INTERFACE_STATE,
          HandlePacketAs<ForwardData<CSetInterfaceStatePacket, &IServer::SetInterfaceState>> },
        { FLPACKET_COMMON_TRACTOROBJECTS,
          HandlePacketAs<ForwardInfo<CTractorObjectsPacket, TractorObjectsInfo, &IServer::TractorObjects>> },
    };

    const PacketHandler<IServer*, GameClientID> CLIENT_PACKET_HANDLERS[] = {
        { FLPACKET_CLIENT_LOGIN, HandlePacketAs<HandleLogin> },
        { FLPACKET_CLIENT_MUNCOLLISION, HandlePacketAs<HandleSPMunitionCollision> },
        { FLPACKET_CLIENT_REQUESTLAUNCH,
          HandlePacketAs<ForwardValue<CRequestLaunchPacket, &IServer::PlayerLaunch>> },
        { FLPACKET_CLIENT_REQUESTCHARINFO, HandlePacketAs<HandleCharacterInfoReq> },
        { FLPACKET_CLIENT_SELECTCHARACTER, HandlePacketAs<HandleCharacterSelect> },
        { FLPACKET_CLIENT_ENTERBASE, HandlePacketAs<ForwardValue<CEnterBasePacket, &IServer::BaseEnter>> },
        { FLPACKET_CLIENT_REQUESTBASEINFO, HandlePacketAs<HandleBaseInfoRequest> },
        { FLPACKET_CLIENT_REQUESTLOCATIONINFO, HandlePacketAs<HandleLocationInfoRequest> },
        { FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE,
          HandlePacketAs<ForwardValue<CSystemSwitchOutCompletePacket, &IServer::SystemSwitchOutComplete>> },
        { FLPACKET_CLIENT_OBJCOLLISION, HandlePacketAs<HandleSPObjCollision> },
        { FLPACKET_CLIENT_EXITBASE, HandlePacketAs<ForwardValue<CExitBasePacket, &IServer::BaseExit>> },
        { FLPACKET_CLIENT_ENTERLOCATION,
          HandlePacketAs<ForwardValue<CEnterLocationPacket, &IServer::LocationEnter>> },
        { FLPACKET_CLIENT_EXITLOCATION,
          HandlePacketAs<ForwardValue<CExitLocationPacket, &IServer::LocationExit>> },
        { FLPACKET_CLIENT_REQUESTCREATESHIP, HandlePacketAs<ForwardClient<&IServer::RequestCreateShip>> },
        { FLPACKET_CLIENT_GFGOODSELL, HandlePacketAs<HandleGFGoodSell> },
        { FLPACKET_CLIENT_GFGOODBUY, HandlePacketAs<HandleGFGoodBuy> },
        { FLPACKET_CLIENT_GFSELECTOBJECT,
          HandlePacketAs<ForwardValue<CGFSelectObjectPacket, &IServer::GFObjSelect>> },
        { FLPACKET_CLIENT_MISSIONRESPONSE, HandlePacketAs<HandleMissionResponse> },
        { FLPACKET_CLIENT_REQSHIPARCH,
          HandlePacketAs<ForwardValue<CRequestShipArchPacket, &IServer::ReqShipArch>> },
        { FLPACKET_CLIENT_REQEQUIPMENT, HandlePacketAs<HandleReqEquipment> },
        { FLPACKET_CLIENT_REQCARGO, HandlePacketAs<HandleReqCargo> },
        { FLPACKET_CLIENT_REQADDITEM, HandlePacketAs<HandleReqAddItem> },
        { FLPACKET_CLIENT_REQREMOVEITEM, HandlePacketAs<HandleReqRemoveItem> },
        { FLPACKET_CLIENT_REQMODIFYITEM, HandlePacketAs<HandleReqModifyItem> },
        { FLPACKET_CLIENT_REQSETCASH,
          HandlePacketAs<ForwardValue<CRequestSetCashPacket, &IServer::ReqSetCash>> },
        { FLPACKET_CLIENT_REQCHANGECASH,
          HandlePacketAs<ForwardValue<CRequestChangeCashPacket, &IServer::ReqChangeCash>> },
        { FLPACKET_CLIENT_SAVEGAME, HandlePacketAs<HandleSaveGame> },
        { FLPACKET_CLIENT_MINEASTEROID, HandlePacketAs<HandleMineAsteroid> },
        { FLPACKET_CLIENT_DBGCREATESHIP, HandlePacketAs<LogDebugPacket> },
        { FLPACKET_CLIENT_DBGLOADSYSTEM, HandlePacketAs<LogDebugPacket> },
        { FLPACKET_CLIENT_DOCK, HandlePacketAs<ForwardValue<CDockPacket, &IServer::Dock>> },
        { FLPACKET_CLIENT_DBGDESTROYOBJECT, HandlePacketAs<LogDebugPacket> },
        { FLPACKET_CLIENT_TRADERESPONSE, HandlePacketAs<HandleTradeResponse> },
        { FLPACKET_CLIENT_CARGOSCAN, HandlePacketAs<HandleSPScanCargo> },
        { FLPACKET_CLIENT_DBGCONSOLE, HandlePacketAs<LogDebugPacket> },
        { FLPACKET_CLIENT_DBGFREESYSTEM, HandlePacketAs<LogDebugPacket> },
        { FLPACKET_CLIENT_SETMANEUVER, HandlePacketAs<HandleSetManeuver> },
        { FLPACKET_CLIENT_DBGRELOCATE_SHIP, HandlePacketAs<LogDebugPacket> },
        { FLPACKET_CLIENT_REQUEST_EVENT, HandlePacketAs<HandleRequestEvent> },
        { FLPACKET_CLIENT_REQUEST_CANCEL, HandlePacketAs<HandleRequestCancel> },
        { FLPACKET_CLIENT_INTERFACEITEMUSED,
          HandlePacketAs<ForwardClientAndValue<CInterfaceItemUsedPacket, &IServer::InterfaceItemUsed>> },
        { FLPACKET_CLIENT_REQCOLLISIONGROUPS, HandlePacketAs<HandleReqCollisionGroups> },
        { FLPACKET_CLIENT_COMMCOMPLETE, HandlePacketAs<HandleCommComplete> },
        { FLPACKET_CLIENT_REQUESTNEWCHARINFO, HandlePacketAs<ForwardClient<&IServer::NewCharacterInfoReq>> },
        { FLPACKET_CLIENT_CREATENEWCHAR, HandlePacketAs<HandleCreateNewCharacter> },
        { FLPACKET_CLIENT_DESTROYCHAR, HandlePacketAs<HandleDestroyCharacter> },
        { FLPACKET_CLIENT_REQHULLSTATUS,
          HandlePacketAs<ForwardValue<CRequestHullStatusPacket, &IServer::ReqHullStatus>> },
        { FLPACKET_CLIENT_GFGOODVAPORIZED, HandlePacketAs<HandleGFGoodVaporized> },
        { FLPACKET_CLIENT_BADLANDSOBJCOLLISION, HandlePacketAs<HandleSPBadLandsObjCollision> },
        { FLPACKET_CLIENT_LAUNCHCOMPLETE, HandlePacketAs<HandleLaunchComplete> },
        { FLPACKET_CLIENT_HAIL, HandlePacketAs<HandleHail> },
        { FLPACKET_CLIENT_REQUEST_USE_ITEM, HandlePacketAs<HandleSPRequestUseItem> },
        { FLPACKET_CLIENT_ABORT_MISSION,
          HandlePacketAs<ForwardClientAndValue<CAbortMissionPacket, &IServer::AbortMission>> },
        { FLPACKET_CLIENT_SKIP_AUTOSAVE, HandlePacketAs<ForwardClient<&IServer::CharacterSkipAutosave>> },
        { FLPACKET_CLIENT_JUMPINCOMPLETE, HandlePacketAs<HandleJumpInComplete> },
        { FLPACKET_CLIENT_REQINVINCIBILITY, HandlePacketAs<HandleSPRequestInvincibility> },
        { FLPACKET_CLIENT_MISSIONSAVEB,
          HandlePacketAs<ForwardClientAndValue<CMissionSaveBPacket, &IServer::MissionSaveB>> },
        { FLPACKET_CLIENT_REQDIFFICULTYSCALE,
          HandlePacketAs<ForwardValue<CRequestDifficultyScalePacket, &IServer::ReqDifficultyScale>> },
        { FLPACKET_CLIENT_RTCDONE, HandlePacketAs<ForwardClientAndValue<CRTCDonePacket, &IServer::RTCDone>> },
    };

    void DispatchClientPacket(GameClientID clientID, CDAPacket const* packet)
    {
        IServer* server = RemoteClientGetServer();
        const unsigned int channel = packet->GetChannel();
        if (channel == PACKET_CHANNEL_COMMON)
        {
            DispatchPacket(COMMON_PACKET_HANDLERS, packet, server, clientID);
        }
        else if (channel == PACKET_CHANNEL_CLIENT)
        {
            DispatchPacket(CLIENT_PACKET_HANDLERS, packet, server, clientID);
        }
    }
} // namespace

// Releases the packet.
void HandleClientPacket(GameClientID clientID, CDAPacket* packet)
{
    DispatchClientPacket(clientID, packet);
    packet->Release();
}
