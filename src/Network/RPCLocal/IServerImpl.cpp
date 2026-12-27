// IServerImpl turns the calls of freelancer.exe into packets for Server.dll. Update delivers the
// replies to the client and then runs the pump that hands the queued packets to the server.
// Startup, Shutdown, ElapseTime, Connect and DisConnect call Server.dll directly.
//
// Retail: rpclocal.dll, RPCLocal\RPCServer.cpp, class IServerImpl.

#include "Server/Pub.h"
#include "TransportInternal.h"
#include "CodecInternal.h"
#include "PacketClassesInternal.h"
#include "PayloadChannel1Internal.h"
#include "PayloadChannel3Internal.h"
#include "RPC/IClient.h"
#include "RPC/IServerImpl.h"
#include "Common/CmnMisc.h"
#include <windows.h>
#include <cstring>
#include <cstdio>
#include <new>
#include <vector>

// rpclocal stands between freelancer.exe and Server.dll in single player: freelancer.exe asks it
// for IServer, Server.dll asks it for IClient, and every call becomes a CDAPacket on one of three
// channels. The transport is in Transport.cpp, the packet classes in PacketClassesInternal.h,
// IClient in LocalClientProxy.cpp.

// Helpers local to this file.
namespace
{
    HMODULE s_ServerDll = nullptr;
    // Our own module; Startup needs its path.
    HMODULE s_SelfModule = nullptr;

    // The methods of IServer. Each one sends a packet; the session id is not in it (only
    // StopTradeRequest sends its argument). Nothing is sent back.

    // Fills a new packet with the arguments and pushes it.
    template<typename PacketType, typename... ArgType>
    void SendToServer(IServerImpl* self, const ArgType&... args)
    {
        PacketType* packet = new PacketType;
        Fill(*packet, args...);
        self->PushToServer(packet);
    }

    // Shuts Server.dll down and unloads it.
    void RPCShutdownServerDll()
    {
        RPCSession().RealServer->Shutdown();

        if (s_ServerDll != nullptr)
        {
            FreeLibrary(s_ServerDll);
            s_ServerDll = nullptr;
        }
    }
} // namespace

// Retail: 0x06d8ddd0
void IServerImpl::FireWeapon(GameClientID playerID, const FireWeaponInfo& info)
{
    SendToServer<CCommonFireWeaponPacket>(this, info);
}
// Retail: 0x06d8e6c0
void IServerImpl::ActivateEquip(GameClientID playerID, const ActivateEquipInfo& info)
{
    SendToServer<CCommonActivateEquipPacket>(this, info);
}
// Retail: 0x06d8e7c0
void IServerImpl::ActivateCruise(GameClientID playerID, const ActivateCruiseInfo& info)
{
    SendToServer<CCommonActivateCruisePacket>(this, info);
}
// Retail: 0x06d8e810
void IServerImpl::ActivateThrusters(GameClientID playerID, const ActivateThrustersInfo& info)
{
    SendToServer<CCommonActivateThrustersPacket>(this, info);
}
// Retail: 0x06d8ea30
void IServerImpl::SetTarget(GameClientID playerID, const SetTargetInfo& info)
{
    SendToServer<CCommonSetTargetPacket>(this, info);
}
// Retail: 0x06d8e860
void IServerImpl::TractorObjects(GameClientID playerID, const TractorObjectsInfo& info)
{
    SendToServer<CCommonTractorObjectsPacket>(this, info);
}
// Retail: 0x06d8e710
void IServerImpl::GoTradelane(GameClientID playerID, const GoTradelaneInfo& info)
{
    SendToServer<CCommonGoTradeLanePacket>(this, info);
}
// Retail: 0x06d8e770
void IServerImpl::StopTradelane(GameClientID sessionID, WorldObjectID shipID, WorldObjectID entranceRingID, WorldObjectID exitRingID)
{
    SendToServer<CCommonStopTradeLanePacket>(this, ServerBound{}, shipID, entranceRingID, exitRingID);
}
// Retail: 0x06d8ea90
void IServerImpl::JettisonCargo(GameClientID playerID, const JettisonCargoInfo& info)
{
    SendToServer<CCommonJettisonCargoPacket>(this, info);
}

// Remembers the path of the client module and gives Server.dll our own path instead.
// Retail: 0x06d8f1e0
bool IServerImpl::Startup(const StartupInfo& info)
{
    // The client proxy loads this path later. A path of MAX_PATH characters or more is cut.
    LocalSession& session = RPCSession();
    strncpy(session.CallerModulePath, info.ModulePath, MAX_PATH - 1);
    session.CallerModulePath[MAX_PATH - 1] = '\0';

    typedef IServer* (*GetServerInterfaceFn)();
    typedef IChatServer* (*GetChatServerInterfaceFn)();

    s_ServerDll = LoadLibraryA("server.dll");
    if (s_ServerDll != nullptr)
    {
        // Neither result is tested.
        GetServerInterfaceFn getServer =
            (GetServerInterfaceFn)GetProcAddress(s_ServerDll, "GetServerInterface");
        session.RealServer = getServer();
        GetChatServerInterfaceFn getChat =
            (GetChatServerInterfaceFn)GetProcAddress(s_ServerDll, "GetChatServerInterface");
        session.RealChatServer = getChat();
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Connect - failed to LoadLibrary(%s)\n",
              __FILE__, __LINE__, "server.dll");
    }

    if (session.RealServer == nullptr)
    {
        return false;
    }

    // Server.dll must ask rpclocal for IClient, so ModulePath becomes our own path.
    StartupInfo forwarded = info;
    GetModuleFileNameA(s_SelfModule, forwarded.ModulePath, MAX_PATH);

    // On a refusal the library stays loaded and both interfaces stay set.
    return session.RealServer->Startup(forwarded);
}

// Does nothing without a connection. Server.dll's Shutdown shuts the client proxy down.
// Retail: 0x06d8f300
void IServerImpl::Shutdown()
{
    if (RPCSession().Connection == nullptr)
    {
        return;
    }

    RPCShutdownServerDll();

    RPCEndSession();
}

// Lets the server thread run, delivers the packets for the client, waits for the server thread,
// then runs the client pump. Does nothing without a connection.
// Retail: 0x06d8f400
void IServerImpl::Update()
{
    if (RPCSession().Connection == nullptr)
    {
        return;
    }

    GiveServerRunPermission();

    CDAPacket* packet = RPCSession().Connection->PopClientBound();
    while (packet != nullptr)
    {
        HandlePacket(packet);   // also releases it
        packet = RPCSession().Connection->PopClientBound();
    }

    WaitForClientRunPermission();

    RPCClientPump();
}

// Retail: 0x06d8f370
void IServerImpl::ElapseTime(float dt)
{
    RPCSession().RealServer->ElapseTime(dt);
}

// Retail: 0x06d8f390
void IServerImpl::Connect(const char* serverName, const wchar_t* password)
{
    // An existing connection is used again and Connected stays as it is.
    LocalSession& session = RPCSession();
    if (session.Connection == nullptr)
    {
        RPCCreateConnection();
        session.Connected = true;
    }
    session.RealServer->Connect(serverName, password);
}
// Retail: 0x06d8f3d0
void IServerImpl::DisConnect(GameClientID sessionID, FLConnection type)
{
    RPCSession().RealServer->DisConnect(sessionID, type);
    RPCSession().Connected = false;
}
// Retail: 0x06d8eae0
void IServerImpl::OnConnect(GameClientID /*sessionID*/)
{
}

// Retail: 0x06d8cc70
void IServerImpl::Login(const LoginInfo& info, GameClientID sessionID)
{
    SendToServer<CClientLoginPacket>(this, info);
}
// Retail: 0x06d8cd00
void IServerImpl::CharacterInfoReq(GameClientID sessionID, bool sendEmpty)
{
    // sendEmpty is not sent.
    SendToServer<CClientRequestCharInfoPacket>(this);
}
// Retail: 0x06d8cd60
void IServerImpl::CharacterSelect(const CharacterID& charID, GameClientID sessionID)
{
    SendToServer<CClientSelectCharacterPacket>(this, charID);
}
// Retail: 0x06d8cdc0
void IServerImpl::NewCharacterInfoReq(GameClientID sessionID)
{
    SendToServer<CClientRequestNewCharInfoPacket>(this);
}
// Retail: 0x06d8cdf0
void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, GameClientID sessionID)
{
    SendToServer<CClientCreateNewCharacterPacket>(this, info);
}
// Retail: 0x06d8ce90
void IServerImpl::DestroyCharacter(const CharacterID& charID, GameClientID sessionID)
{
    SendToServer<CClientDestroyCharacterPacket>(this, charID);
}
// Retail: 0x06d8cd30
void IServerImpl::CharacterSkipAutosave(GameClientID sessionID)
{
    SendToServer<CClientSkipAutosavePacket>(this);
}

// Retail: 0x06d8ced0
void IServerImpl::ReqShipArch(GameArchetypeID archID, GameClientID sessionID)
{
    SendToServer<CClientRequestShipArchPacket>(this, archID);
}
// Retail: 0x06d8cf10
void IServerImpl::ReqHullStatus(float hullStatus, GameClientID sessionID)
{
    SendToServer<CClientRequestHullStatusPacket>(this, hullStatus);
}
// Retail: 0x06d8cf50
void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, GameClientID sessionID)
{
    SendToServer<CClientRequestCollisionGroupsPacket>(this, groups);
}
// Retail: 0x06d8cf90
void IServerImpl::ReqEquipment(const EquipDescList& equipment, GameClientID sessionID)
{
    SendToServer<CClientRequestEquipmentPacket>(this, equipment);
}
// Retail: 0x06d8d0e0
void IServerImpl::ReqCargo(const EquipDescList& cargo, GameClientID sessionID)
{
    SendToServer<CClientRequestCargoPacket>(this, cargo);
}
// Retail: 0x06d8d230
void IServerImpl::ReqAddItem(GameArchetypeID archID, const char* hardpoint, int count, float health,
                bool mounted, GameClientID sessionID)
{
    SendToServer<CClientRequestAddItemPacket>(
        this, PayloadClientReqAddItem{archID, hardpoint, count, health, mounted});
}
// Retail: 0x06d8d2b0
void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, GameClientID sessionID)
{
    SendToServer<CClientRequestRemoveItemPacket>(this, PayloadClientReqRemoveItem{equipID, count});
}
// Retail: 0x06d8d300
void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health,
                   bool mounted, GameClientID sessionID)
{
    SendToServer<CClientRequestModifyItemPacket>(
        this, PayloadClientReqModifyItem{equipID, hardpoint, count, health, mounted});
}

// Retail: 0x06d8d380
void IServerImpl::ReqSetCash(int cash, GameClientID sessionID)
{
    SendToServer<CClientRequestSetCashPacket>(this, cash);
}
// Retail: 0x06d8d3c0
void IServerImpl::ReqChangeCash(int delta, GameClientID sessionID)
{
    SendToServer<CClientRequestChangeCashPacket>(this, delta);
}

// Retail: 0x06d8d480
void IServerImpl::BaseEnter(UniverseBaseID baseID, GameClientID sessionID)
{
    SendToServer<CClientEnterBasePacket>(this, baseID);
}
// Retail: 0x06d8d4c0
void IServerImpl::BaseExit(UniverseBaseID baseID, GameClientID sessionID)
{
    SendToServer<CClientExitBasePacket>(this, baseID);
}
// Retail: 0x06d8d400
void IServerImpl::LocationEnter(BaseRoomID locationID, GameClientID sessionID)
{
    SendToServer<CClientEnterLocationPacket>(this, locationID);
}
// Retail: 0x06d8d440
void IServerImpl::LocationExit(BaseRoomID locationID, GameClientID sessionID)
{
    SendToServer<CClientExitLocationPacket>(this, locationID);
}
// Retail: 0x06d8d500
void IServerImpl::BaseInfoRequest(UniverseBaseID baseID, GameClientID sessionID, bool full)
{
    SendToServer<CClientRequestBaseInfoPacket>(this, PayloadClientInfoRequest{(unsigned int)baseID, full});
}
// Retail: 0x06d8d550
void IServerImpl::LocationInfoRequest(BaseRoomID locationID, GameClientID sessionID, bool full)
{
    SendToServer<CClientRequestLocationInfoPacket>(this, PayloadClientInfoRequest{(unsigned int)locationID, full});
}

// Retail: 0x06d8da40
void IServerImpl::GFObjSelect(unsigned int characterID, GameClientID sessionID)
{
    SendToServer<CClientGFSelectObjectPacket>(this, characterID);
}
// Retail: 0x06d8d650
void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, GameClientID sessionID)
{
    SendToServer<CClientGFGoodVaporizedPacket>(this, info);
}
// Retail: 0x06d8da80
void IServerImpl::MissionResponse(unsigned int offerID, pub::Controller::MissionOfferKind offerKind, bool accepted, GameClientID sessionID)
{
    SendToServer<CClientMissionResponsePacket>(this, PayloadClientMissionResponse{offerID, offerKind, accepted});
}
// Retail: 0x06d8dad0
void IServerImpl::TradeResponse(const unsigned char* data, int size, GameClientID sessionID)
{
    // The packet copies the block. data and size are not tested.
    SendToServer<CClientTradeResponsePacket>(this, std::vector<unsigned char>(data, data + size));
}
// Retail: 0x06d8d5a0
void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, GameClientID sessionID)
{
    SendToServer<CClientGFGoodBuyPacket>(this, info);
}
// Retail: 0x06d8d600
void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, GameClientID sessionID)
{
    SendToServer<CClientGFGoodSellPacket>(this, info);
}

// Retail: 0x06d8d6a0
void IServerImpl::SystemSwitchOutComplete(WorldObjectID shipObjectID, GameClientID sessionID)
{
    SendToServer<CClientSystemSwitchOutCompletePacket>(this, shipObjectID);
}
// Retail: 0x06d8da00
void IServerImpl::PlayerLaunch(WorldObjectID shipID, GameClientID sessionID)
{
    SendToServer<CClientRequestLaunchPacket>(this, shipID);
}
// Retail: 0x06d8d8e0
void IServerImpl::LaunchComplete(WorldObjectID baseObjID, WorldObjectID shipID)
{
    SendToServer<CClientLaunchCompletePacket>(this, PayloadClientLaunchComplete{baseObjID, shipID});
}
// Retail: 0x06d8d930
void IServerImpl::JumpInComplete(StarSystemID systemID, WorldObjectID shipID)
{
    SendToServer<CClientJumpInCompletePacket>(this, PayloadClientJumpInComplete{systemID, shipID});
}
// Retail: 0x06d8d980
void IServerImpl::Hail(WorldObjectID shipID, WorldObjectID targetID, StarSystemID systemID)
{
    SendToServer<CClientHailPacket>(this, PayloadClientHail{shipID, targetID, systemID});
}

// Retail: 0x06d8dc30
void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, GameClientID sessionID)
{
    // The timestamp becomes a float.
    SendToServer<CCommonUpdateObjectPacket>(this, info);
}
// Retail: 0x06d8d6e0
void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, GameClientID sessionID)
{
    SendToServer<CClientMunitionCollisionPacket>(this, info);
}
// Retail: 0x06d8d760
void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, GameClientID sessionID)
{
    SendToServer<CClientBadlandsObjectCollisionPacket>(this, info);
}
// Retail: 0x06d8d7b0
void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, GameClientID sessionID)
{
    SendToServer<CClientObjectCollisionPacket>(this, info);
}

// Retail: 0x06d8ec20
void IServerImpl::SPRequestUseItem(const SPUseItem& info, GameClientID sessionID)
{
    SendToServer<CClientRequestUseItemPacket>(this, info);
}
// Retail: 0x06d8ec80
void IServerImpl::SPRequestInvincibility(WorldObjectID shipID, bool invincible,
                            InvincibilityReason reason, GameClientID sessionID)
{
    SendToServer<CClientRequestInvincibilityPacket>(
        this, PayloadClientInvincibility{shipID, invincible, (unsigned char)reason});
}
// Retail: 0x06d8db10
void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description, GameClientID sessionID)
{
    SendToServer<CClientSaveGamePacket>(this, PayloadClientSaveGame{charID, description});
}
// Retail: 0x06d8db70
void IServerImpl::MissionSaveB(GameClientID sessionID, unsigned long missionID)
{
    SendToServer<CClientMissionSaveBPacket>(this, missionID);
}

// Retail: 0x06d8eaf0
void IServerImpl::RequestEvent(RequestEventType eventType, WorldObjectID shipID, WorldObjectID targetID, WorldObjectID secondID,
                  bool noTimeout, GameClientID sessionID)
{
    SendToServer<CClientRequestEventPacket>(
        this, PayloadClientRequestEvent{(unsigned char)eventType, shipID, targetID, secondID, noTimeout});
}
// Retail: 0x06d8eb60
void IServerImpl::RequestCancel(RequestEventType eventType, WorldObjectID shipID, WorldObjectID targetID,
                                unsigned long unusedValue, GameClientID sessionID)
{
    SendToServer<CClientRequestCancelPacket>(
        this, PayloadClientRequestCancel{(unsigned char)eventType, shipID, targetID, (unsigned char)unusedValue});
}
// Retail: 0x06d8dcf0
void IServerImpl::MineAsteroid(StarSystemID systemID, const Vector& position, GameArchetypeID lootID,
                  GameArchetypeID secondaryLoot, unsigned int quantity, GameClientID sessionID)
{
    SendToServer<CClientMineAsteroidPacket>(
        this, PayloadClientMineAsteroid{systemID, position, lootID, secondaryLoot, quantity});
}
// Retail: 0x06d8dd70
void IServerImpl::CommComplete(WorldObjectID senderID, WorldObjectID receiverID, unsigned int msgID, CommResult result)
{
    SendToServer<CClientCommCompletePacket>(this, PayloadClientCommComplete{senderID, receiverID, msgID, result});
}

// Retail: 0x06d8d9d0
void IServerImpl::RequestCreateShip(GameClientID sessionID)
{
    SendToServer<CClientRequestCreateShipPacket>(this);
}
// Retail: 0x06d8ebd0
void IServerImpl::SPScanCargo(const WorldObjectID& scannerID, const WorldObjectID& targetID, GameClientID sessionID)
{
    SendToServer<CClientCargoScanPacket>(this, PayloadClientScanCargo{scannerID, targetID});
}
// Retail: 0x06d8e670
void IServerImpl::SetManeuver(GameClientID sessionID, const SetManeuverInfo& info)
{
    SendToServer<CClientSetManeuverPacket>(this, info);
}

// Retail: 0x06d8d820
void IServerImpl::InterfaceItemUsed(GameClientID sessionID, unsigned int itemID)
{
    SendToServer<CClientInterfaceItemUsedPacket>(this, itemID);
}
// Retail: 0x06d8d8a0
void IServerImpl::AbortMission(GameClientID sessionID, unsigned int missionType)
{
    SendToServer<CClientAbortMissionPacket>(this, missionType);
}
// Retail: 0x06d8d860
void IServerImpl::RTCDone(GameClientID sessionID, unsigned int rtcID)
{
    SendToServer<CClientRTCDonePacket>(this, rtcID);
}
// The caller must keep the bytes until the server has processed the packet.
// Retail: 0x06d8dfb0
void IServerImpl::SetWeaponGroup(GameClientID sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonSetWeaponGroupPacket>(this, BufferBorrowed{}, data, (unsigned int)size);
}

// The packets of the next seven methods with a block copy its bytes.
// Retail: 0x06d8e000
void IServerImpl::SetVisitedState(GameClientID sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonSetVisitedStatePacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e080
void IServerImpl::RequestBestPath(GameClientID sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonRequestBestPathPacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e100
void IServerImpl::RequestPlayerStats(GameClientID sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonRequestPlayerStatsPacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e180
void IServerImpl::PopUpDialog(GameClientID sessionID, PopUpButton button)
{
    SendToServer<CCommonPopUpDialogPacket>(this, ServerBound{}, button);
}
// Retail: 0x06d8e1c0
void IServerImpl::RequestGroupPositions(GameClientID sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonRequestGroupPositionsPacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e240
void IServerImpl::SetMissionLog(GameClientID sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonSetMissionLogPacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e2c0
void IServerImpl::SetInterfaceState(GameClientID sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonSetInterfaceStatePacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e340
void IServerImpl::RequestRankLevel(GameClientID sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonRequestRankLevelPacket>(this, BufferCopied{}, data, (unsigned int)size);
}

// The trade messages all use COMMON_PLAYER_TRADE; its sub-type tells them apart.

// Constants local to this file.
namespace
{
    constexpr unsigned int NO_TRADE_TARGET = 0;
} // namespace

// Retail: 0x06d8e3c0
void IServerImpl::InitiateTrade(GameClientID sessionID, GameClientID targetSessionID)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeInitiate{}, (unsigned int)targetSessionID);
}
// Retail: 0x06d8e410
void IServerImpl::TerminateTrade(GameClientID sessionID, TradeEndReason reason)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeTerminate{}, reason);
}
// Retail: 0x06d8e460
void IServerImpl::AcceptTrade(GameClientID sessionID, bool accepted)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeAccept{}, NO_TRADE_TARGET, accepted);
}
// Retail: 0x06d8e4b0
void IServerImpl::SetTradeMoney(GameClientID sessionID, unsigned long money)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeSetMoney{}, NO_TRADE_TARGET, (unsigned int)money);
}
// Retail: 0x06d8e500
void IServerImpl::AddTradeEquip(GameClientID sessionID, const EquipDesc& equip)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeAddEquip{}, NO_TRADE_TARGET, equip);
}
// Retail: 0x06d8e570
void IServerImpl::DelTradeEquip(GameClientID sessionID, const EquipDesc& equip)
{
    // The health is not sent.
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeDelEquip{}, NO_TRADE_TARGET, equip);
}
// Retail: 0x06d8e5d0
void IServerImpl::RequestTrade(GameClientID sessionID, GameClientID targetSessionID)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeRequest{}, (unsigned int)targetSessionID);
}
// The session id is sent in the field of the trade target.
// Retail: 0x06d8e620
void IServerImpl::StopTradeRequest(GameClientID sessionID)
{
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeStopRequest{}, (unsigned int)sessionID);
}

// Retail: 0x06d8dbf0
void IServerImpl::ReqDifficultyScale(float scale, GameClientID sessionID)
{
    SendToServer<CClientRequestDifficultyScalePacket>(this, scale);
}
// Always 0.
// Retail: 0x06d8cda0
unsigned int IServerImpl::GetServerID() const
{
    return 0;
}
// The local server has an empty signature.
// Retail: 0x06d8cdb0
const char* IServerImpl::GetServerSig() const
{
    static const char emptySig[8] = {0};
    return emptySig;
}
// The local packets are not encoded, so there is nothing to count.
// Retail: 0x06d8f480
void IServerImpl::DumpPacketStats(const char* /*name*/)
{
}
// Retail: 0x06d8dbb0
void IServerImpl::Dock(const UniverseBaseID& baseID, const GameClientID& sessionID)
{
    SendToServer<CClientDockPacket>(this, baseID);
}
// Without a connection the packet is released.
// Retail: 0x06d8f460
void IServerImpl::PushToServer(CDAPacket* packet)
{
    RPCConnection* connection = RPCSession().Connection;
    if (connection != nullptr)
    {
        connection->PushServerBound(packet);
    }
    else
    {
        packet->Release();
    }
}

// The sender id and the system id are not sent; the receiver sets both again.
// Retail: 0x06d8ecd0
void IServerImpl::SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, StarSystemID systemID)
{
    (void)senderID;
    (void)systemID;
    SendToServer<CCommonChatMsgPacket>(this, ServerBound{}, (unsigned int)size, msgData, targetID);
}

// The way from the server to the client: hands the packet to the client and releases it.
// Retail: 0x06d81170
void IServerImpl::HandlePacket(CDAPacket* packet)
{
    RPCHandleIncomingPacket(packet);
    packet->Release();
}

// A packet without a codec is dropped.

void RPCHandleIncomingPacket(CDAPacket const* packet)
{
    const RPCDeliverFn deliver = RPCFindClientBoundDeliver(packet->GetChannel(), packet->GetOpcode());
    if (deliver == nullptr)
    {
        return;
    }
    deliver(packet, RPCSession().RealClient, RPCSession().RealChatClient);
}

// Retail: 0x06d84490
bool IServerImpl::HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, GameClientID clientID)
{
    return RPCHandleCharacterInfo(packet, client, clientID);
}

// Retail: 0x06d84c60
bool IServerImpl::HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, GameClientID clientID)
{
    return RPCHandleDamageObject(packet, client, clientID);
}

// Retail: 0x06d81110
IServerImpl::IServerImpl()
{
}

IServerImpl g_Server;

extern "C" {

// Retail: 0x06d8f1c0
IServer* __cdecl GetServerInterface()
{
    return &g_Server;
}

// Retail: 0x06d8f1d0
void* __cdecl GetChatServerInterface()
{
    return static_cast<IChatServer*>(&g_Server);
}

// The object that Server.dll gets.
// Retail: 0x06d8eeb0
IClient* __cdecl GetClientInterface()
{
    return RPCGetClientProxy();
}

void* __cdecl GetChatClientInterface()
{
    return RPCGetChatClientProxy();
}

}

// Retail: 0x06d8ed90
BOOL APIENTRY DllMain(HMODULE module, DWORD ulReasonForCall, LPVOID reserved)
{
    (void)reserved;
    if (ulReasonForCall == DLL_PROCESS_ATTACH)
    {
        s_SelfModule = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
