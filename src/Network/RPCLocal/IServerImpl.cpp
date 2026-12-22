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

// rpclocal stands between freelancer.exe and Server.dll in single player: freelancer.exe asks it
// for IServer, Server.dll asks it for IClient, and every call becomes a CDAPacket on one of three
// channels. The transport is in Transport.cpp, the packet classes in PacketClassesInternal.h,
// IClient in LocalClientProxy.cpp.

// Helpers local to this file.
namespace
{
    HMODULE s_ServerDll = nullptr;
    // The interfaces of Server.dll. Startup puts them into the session when Server.dll has
    // started.
    IServer* s_ServerInterface = nullptr;
    IChatServer* s_ChatServerInterface = nullptr;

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
        s_ServerInterface->Shutdown();

        if (s_ServerDll != nullptr)
        {
            FreeLibrary(s_ServerDll);
            s_ServerDll = nullptr;
            s_ChatServerInterface = nullptr;
        }

        s_ServerInterface = nullptr;
    }
} // namespace

// Retail: 0x06d8ddd0
void IServerImpl::FireWeapon(unsigned int playerID, const FireWeaponInfo& info)
{
    SendToServer<CCommonFireWeaponPacket>(this, info);
}
// Retail: 0x06d8e6c0
void IServerImpl::ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info)
{
    SendToServer<CCommonActivateEquipPacket>(this, info);
}
// Retail: 0x06d8e7c0
void IServerImpl::ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info)
{
    SendToServer<CCommonActivateCruisePacket>(this, info);
}
// Retail: 0x06d8e810
void IServerImpl::ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info)
{
    SendToServer<CCommonActivateThrustersPacket>(this, info);
}
// Retail: 0x06d8ea30
void IServerImpl::SetTarget(unsigned int playerID, const SetTargetInfo& info)
{
    SendToServer<CCommonSetTargetPacket>(this, info);
}
// Retail: 0x06d8e860
void IServerImpl::TractorObjects(unsigned int playerID, const TractorObjectsInfo& info)
{
    SendToServer<CCommonTractorObjectsPacket>(this, info);
}
// Retail: 0x06d8e710
void IServerImpl::GoTradelane(unsigned int playerID, const GoTradelaneInfo& info)
{
    SendToServer<CCommonGoTradeLanePacket>(this, info);
}
// Retail: 0x06d8e770
void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int entranceRingID, unsigned int exitRingID)
{
    SendToServer<CCommonStopTradeLanePacket>(this, ServerBound{}, shipID, entranceRingID, exitRingID);
}
// Retail: 0x06d8ea90
void IServerImpl::JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info)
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
        s_ServerInterface = getServer();
        GetChatServerInterfaceFn getChat =
            (GetChatServerInterfaceFn)GetProcAddress(s_ServerDll, "GetChatServerInterface");
        s_ChatServerInterface = getChat();
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Connect - failed to LoadLibrary(%s)\n",
              __FILE__, __LINE__, "server.dll");
    }

    if (s_ServerInterface == nullptr)
    {
        return false;
    }

    // Server.dll must ask rpclocal for IClient, so ModulePath becomes our own path.
    StartupInfo forwarded = info;
    GetModuleFileNameA(s_SelfModule, forwarded.ModulePath, MAX_PATH);

    // On a refusal the library stays loaded and both interfaces stay set.
    const bool started = s_ServerInterface->Startup(forwarded);
    if (!started)
    {
        return false;
    }

    // For RPCDispatchToServer.
    session.RealServer = s_ServerInterface;
    session.RealChatServer = s_ChatServerInterface;

    // Server.dll's Startup has usually created the factory already, through the client proxy.
    m_PacketFactory = RPCGetPacketFactory();
    // A failed registration does not fail the start.
    if (RPCRegisterClientPackets(m_PacketFactory) == REGISTER_OK)
    {
        RPCRegisterCommonPackets(m_PacketFactory);
    }
    return true;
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

    // The last reference: this deletes the factory.
    m_PacketFactory->Release();
    m_PacketFactory = nullptr;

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
    s_ServerInterface->ElapseTime(dt);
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
    s_ServerInterface->Connect(serverName, password);
}
// Retail: 0x06d8f3d0
void IServerImpl::DisConnect(unsigned int sessionID, FLConnection type)
{
    s_ServerInterface->DisConnect(sessionID, type);
    RPCSession().Connected = false;
}
// Retail: 0x06d8eae0
void IServerImpl::OnConnect(unsigned int /*sessionID*/)
{
}

// Retail: 0x06d8cc70
void IServerImpl::Login(const LoginInfo& info, unsigned int sessionID)
{
    SendToServer<CClientLoginPacket>(this, info);
}
// Retail: 0x06d8cd00
void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty)
{
    // sendEmpty is not sent.
    SendToServer<CClientRequestCharInfoPacket>(this);
}
// Retail: 0x06d8cd60
void IServerImpl::CharacterSelect(const CharacterID& charID, unsigned int sessionID)
{
    SendToServer<CClientSelectCharacterPacket>(this, charID);
}
// Retail: 0x06d8cdc0
void IServerImpl::NewCharacterInfoReq(unsigned int sessionID)
{
    SendToServer<CClientRequestNewCharInfoPacket>(this);
}
// Retail: 0x06d8cdf0
void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID)
{
    SendToServer<CClientCreateNewCharacterPacket>(this, info);
}
// Retail: 0x06d8ce90
void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID)
{
    SendToServer<CClientDestroyCharacterPacket>(this, charID);
}
// Retail: 0x06d8cd30
void IServerImpl::CharacterSkipAutosave(unsigned int sessionID)
{
    SendToServer<CClientSkipAutosavePacket>(this);
}

// Retail: 0x06d8ced0
void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID)
{
    SendToServer<CClientRequestShipArchPacket>(this, archID);
}
// Retail: 0x06d8cf10
void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID)
{
    SendToServer<CClientRequestHullStatusPacket>(this, hullStatus);
}
// Retail: 0x06d8cf50
void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID)
{
    SendToServer<CClientRequestCollisionGroupsPacket>(this, groups);
}
// Retail: 0x06d8cf90
void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID)
{
    SendToServer<CClientRequestEquipmentPacket>(this, equipment);
}
// Retail: 0x06d8d0e0
void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID)
{
    SendToServer<CClientRequestCargoPacket>(this, cargo);
}
// Retail: 0x06d8d230
void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health,
                bool mounted, unsigned int sessionID)
{
    SendToServer<CClientRequestAddItemPacket>(this, archID, hardpoint, count, health, mounted);
}
// Retail: 0x06d8d2b0
void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID)
{
    SendToServer<CClientRequestRemoveItemPacket>(this, equipID, count);
}
// Retail: 0x06d8d300
void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health,
                   bool mounted, unsigned int sessionID)
{
    SendToServer<CClientRequestModifyItemPacket>(this, equipID, hardpoint, count, health, mounted);
}

// Retail: 0x06d8d380
void IServerImpl::ReqSetCash(int cash, unsigned int sessionID)
{
    SendToServer<CClientRequestSetCashPacket>(this, (unsigned int)cash);
}
// Retail: 0x06d8d3c0
void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID)
{
    SendToServer<CClientRequestChangeCashPacket>(this, (unsigned int)delta);
}

// Retail: 0x06d8d480
void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID)
{
    SendToServer<CClientEnterBasePacket>(this, baseID);
}
// Retail: 0x06d8d4c0
void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID)
{
    SendToServer<CClientExitBasePacket>(this, baseID);
}
// Retail: 0x06d8d400
void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID)
{
    SendToServer<CClientEnterLocationPacket>(this, locationID);
}
// Retail: 0x06d8d440
void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID)
{
    SendToServer<CClientExitLocationPacket>(this, locationID);
}
// Retail: 0x06d8d500
void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full)
{
    SendToServer<CClientRequestBaseInfoPacket>(this, baseID, full);
}
// Retail: 0x06d8d550
void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full)
{
    SendToServer<CClientRequestLocationInfoPacket>(this, locationID, full);
}

// Retail: 0x06d8da40
void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID)
{
    SendToServer<CClientGFSelectObjectPacket>(this, objectID);
}
// Retail: 0x06d8d650
void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID)
{
    SendToServer<CClientGFGoodVaporizedPacket>(this, info);
}
// Retail: 0x06d8da80
void IServerImpl::MissionResponse(unsigned int offerID, pub::Controller::MissionOfferKind offerKind, bool accepted, unsigned int sessionID)
{
    SendToServer<CClientMissionResponsePacket>(this, offerID, offerKind, accepted);
}
// Retail: 0x06d8dad0
void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID)
{
    // The packet copies the block.
    SendToServer<CClientTradeResponsePacket>(this, data, size);
}
// Retail: 0x06d8d5a0
void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID)
{
    SendToServer<CClientGFGoodBuyPacket>(this, info);
}
// Retail: 0x06d8d600
void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID)
{
    SendToServer<CClientGFGoodSellPacket>(this, info);
}

// Retail: 0x06d8d6a0
void IServerImpl::SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID)
{
    SendToServer<CClientSystemSwitchOutCompletePacket>(this, shipObjectID);
}
// Retail: 0x06d8da00
void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID)
{
    SendToServer<CClientRequestLaunchPacket>(this, shipID);
}
// Retail: 0x06d8d8e0
void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int shipID)
{
    SendToServer<CClientLaunchCompletePacket>(this, baseObjID, shipID);
}
// Retail: 0x06d8d930
void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int shipID)
{
    SendToServer<CClientJumpInCompletePacket>(this, systemID, shipID);
}
// Retail: 0x06d8d980
void IServerImpl::Hail(unsigned int shipID, unsigned int targetID, unsigned int systemID)
{
    SendToServer<CClientHailPacket>(this, shipID, targetID, systemID);
}

// Retail: 0x06d8dc30
void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID)
{
    // The timestamp becomes a float.
    SendToServer<CCommonUpdateObjectPacket>(this, info);
}
// Retail: 0x06d8d6e0
void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID)
{
    SendToServer<CClientMunitionCollisionPacket>(this, info);
}
// Retail: 0x06d8d760
void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID)
{
    SendToServer<CClientBadlandsObjectCollisionPacket>(this, info);
}
// Retail: 0x06d8d7b0
void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID)
{
    SendToServer<CClientObjectCollisionPacket>(this, info);
}

// Retail: 0x06d8ec20
void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID)
{
    SendToServer<CClientRequestUseItemPacket>(this, info);
}
// Retail: 0x06d8ec80
void IServerImpl::SPRequestInvincibility(unsigned int shipID, bool invincible,
                            InvincibilityReason reason, unsigned int sessionID)
{
    // Both are sent as bytes.
    SendToServer<CClientRequestInvincibilityPacket>(this, shipID, invincible, reason);
}
// Retail: 0x06d8db10
void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID)
{
    SendToServer<CClientSaveGamePacket>(this, charID, description);
}
// Retail: 0x06d8db70
void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID)
{
    SendToServer<CClientMissionSaveBPacket>(this, (unsigned int)missionID);
}

// Retail: 0x06d8eaf0
void IServerImpl::RequestEvent(RequestEventType eventType, unsigned int shipID, unsigned int targetID, unsigned int secondID,
                  bool noTimeout, unsigned int sessionID)
{
    SendToServer<CClientRequestEventPacket>(this, eventType, shipID, targetID, secondID, noTimeout);
}
// Retail: 0x06d8eb60
void IServerImpl::RequestCancel(RequestEventType eventType, unsigned int shipID, unsigned int targetID,
                                unsigned long unusedValue, unsigned int sessionID)
{
    SendToServer<CClientRequestCancelPacket>(this, eventType, shipID, targetID, unusedValue);
}
// Retail: 0x06d8dcf0
void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID,
                  unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID)
{
    SendToServer<CClientMineAsteroidPacket>(this, systemID, position, lootID, secondaryLoot, quantity);
}
// Retail: 0x06d8dd70
void IServerImpl::CommComplete(unsigned int senderID, unsigned int receiverID, unsigned int msgID, CommResult result)
{
    SendToServer<CClientCommCompletePacket>(this, senderID, receiverID, msgID, result);
}

// Retail: 0x06d8d9d0
void IServerImpl::RequestCreateShip(unsigned int sessionID)
{
    SendToServer<CClientRequestCreateShipPacket>(this);
}
// Retail: 0x06d8ebd0
void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID)
{
    SendToServer<CClientCargoScanPacket>(this, scannerID, targetID);
}
// Retail: 0x06d8e670
void IServerImpl::SetManeuver(unsigned int sessionID, const SetManeuverInfo& info)
{
    SendToServer<CClientSetManeuverPacket>(this, info);
}

// Retail: 0x06d8d820
void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID)
{
    SendToServer<CClientInterfaceItemUsedPacket>(this, itemID);
}
// Retail: 0x06d8d8a0
void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID)
{
    SendToServer<CClientAbortMissionPacket>(this, missionID);
}
// Retail: 0x06d8d860
void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID)
{
    SendToServer<CClientRTCDonePacket>(this, rtcID);
}
// The caller must keep the bytes until the server has processed the packet.
// Retail: 0x06d8dfb0
void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonSetWeaponGroupPacket>(this, BufferBorrowed{}, data, (unsigned int)size);
}

// The packets of the next seven methods with a block copy its bytes.
// Retail: 0x06d8e000
void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonSetVisitedStatePacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e080
void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonRequestBestPathPacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e100
void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonRequestPlayerStatsPacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e180
void IServerImpl::PopUpDialog(unsigned int sessionID, PopUpButton button)
{
    SendToServer<CCommonPopUpDialogPacket>(this, ServerBound{}, button);
}
// Retail: 0x06d8e1c0
void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonRequestGroupPositionsPacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e240
void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonSetMissionLogPacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e2c0
void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int size)
{
    SendToServer<CCommonSetInterfaceStatePacket>(this, BufferCopied{}, data, (unsigned int)size);
}
// Retail: 0x06d8e340
void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int size)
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
void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetSessionID)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeInitiate{}, targetSessionID);
}
// Retail: 0x06d8e410
void IServerImpl::TerminateTrade(unsigned int sessionID, TradeEndReason reason)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeTerminate{}, reason);
}
// Retail: 0x06d8e460
void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeAccept{}, NO_TRADE_TARGET, accepted);
}
// Retail: 0x06d8e4b0
void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeSetMoney{}, NO_TRADE_TARGET, (unsigned int)money);
}
// Retail: 0x06d8e500
void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeAddEquip{}, NO_TRADE_TARGET, equip);
}
// Retail: 0x06d8e570
void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip)
{
    // The health is not sent.
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeDelEquip{}, NO_TRADE_TARGET, equip);
}
// Retail: 0x06d8e5d0
void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetSessionID)
{
    (void)sessionID;
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeRequest{}, targetSessionID);
}
// The session id is sent in the field of the trade target.
// Retail: 0x06d8e620
void IServerImpl::StopTradeRequest(unsigned int sessionID)
{
    SendToServer<CCommonPlayerTradePacket>(this, PlayerTradeStopRequest{}, sessionID);
}

// Retail: 0x06d8dbf0
void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID)
{
    SendToServer<CClientRequestDifficultyScalePacket>(this, scale);
}
// Always 0.
// Retail: 0x06d8cda0
unsigned int IServerImpl::GetServerID()
{
    return 0;
}
// The local server has an empty signature.
// Retail: 0x06d8cdb0
const char* IServerImpl::GetServerSig()
{
    static const char emptySig[8] = {0};
    return emptySig;
}
// Retail: 0x06d8f480
void IServerImpl::DumpPacketStats(const char* name)
{
    CPacketFactory* const factory = RPCGetPacketFactory();
    factory->DumpStats(name);
}
// Retail: 0x06d8dbb0
void IServerImpl::Dock(const unsigned int& baseID, const unsigned int& sessionID)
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
void IServerImpl::SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, int systemID)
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

void RPCHandleIncomingPacket(CDAPacket* packet)
{
    const RPCDeliverFn deliver = RPCFindClientBoundDeliver(packet->GetChannel(), packet->GetOpcode());
    if (deliver == nullptr)
    {
        return;
    }
    deliver(packet, RPCSession().RealClient, RPCSession().RealChatClient);
}

// Retail: 0x06d84490
bool IServerImpl::HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID)
{
    return RPCHandleCharacterInfo(packet, client, clientID);
}

// Retail: 0x06d84c60
bool IServerImpl::HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID)
{
    return RPCHandleDamageObject(packet, client, clientID);
}

// Retail: 0x06d81110
IServerImpl::IServerImpl() : m_PacketFactory(nullptr)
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
