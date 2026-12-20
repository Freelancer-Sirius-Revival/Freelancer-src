// The server-to-client sender of rpclocal: its own IClient and IChatClient, the object that
// Server.dll gets from GetClientInterface. Each packet sender fills a packet on channel 1 or 2
// with its arguments and hands it to PushToClient.
//
// The payload layouts are in Payloads.h. The channel-2 senders fill their packets through the
// Fill overloads of PayloadChannel2.h; the channel-1 senders through the Marshal functions of
// PayloadChannel1.cpp.
//
// Retail: rpclocal.dll, the Client object.

#include "Transport.h"
#include "Payloads.h"
#include "PayloadChannel2.h"
#include "Common/Costume.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Server/IServerTypes.h"
#include "Common/Reputation.h"

#include <cstdint>
#include <cstring>

// The outgoing half of the server -> client direction. Server.dll loads the module named by
// StartupInfo's module path, calls its GetClientInterface and gets this object, because
// IServerImpl::Startup overwrites the first 0x104 bytes of the StartupInfo copy it forwards
// with rpclocal's own module path. The caller's original path (freelancer.exe) is kept in
// the session's CallerModulePath, and Startup loads that one to reach the real client interface.
//
// Every sender allocates a packet from m_PacketFactory for its channel and opcode, fills the
// payload, then hands the packet to PushToClient. Opcodes and arities are listed in
// docs/re/rpclocal.md.
//
// The channel-1 Marshal functions of PayloadChannel1.cpp read the sender's arguments as a
// stack image -- one dword per argument slot, a by-reference or pointer argument as its
// address. Each channel-1 slot converts its typed arguments into that image (RPCArgAddress /
// RPCArgPointer).

// ---------------------------------------------------------------------------
// IClient's special members are declared out of line (rpclocal exports its constructor and
// assignment operator), so every module that derives from IClient defines
// its own; this is rpclocal's.
// ---------------------------------------------------------------------------
IClient::IClient()
{
}

IClient::IClient(const IClient& other)
{
    (void)other;
}

IClient& IClient::operator=(const IClient& other)
{
    (void)other;
    return *this;
}

// Helpers local to this file.
namespace
{
    // ---------------------------------------------------------------------------
    // The argument-image conversions of the channel-1 senders: a by-reference / pointer
    // argument is its address. The channel-1 Marshal functions consume exactly that image.
    // ---------------------------------------------------------------------------
    template<typename T>
    unsigned int RPCArgAddress(const T& value)
    {
        return (unsigned int)reinterpret_cast<uintptr_t>(&value);
    }

    unsigned int RPCArgPointer(const void* value)
    {
        return (unsigned int)reinterpret_cast<uintptr_t>(value);
    }
} // namespace

// Variables local to this file.
namespace
{
    // The interfaces Startup gets from the real client module; Startup publishes them in the
    // session, and Shutdown clears only these two.
    IClient* s_CachedRealClient = nullptr;
    IChatClient* s_CachedRealChatClient = nullptr;
    // The module handle from Startup's LoadLibraryA.
    HMODULE s_RealClientModule = nullptr;
} // namespace

// ===========================================================================
// CLocalClientProxy -- the client-interface object of rpclocal: one object that is both an
// IClient and an IChatClient, like IServerImpl = IServer + IChatServer.
// ===========================================================================
class CLocalClientProxy : public IClient, public IChatClient
{
public:
    // Retail: 0x06d8ee90
    CLocalClientProxy() : m_PacketFactory(nullptr)
    {
    }

    // -----------------------------------------------------------------------
    // Sender helpers.
    // -----------------------------------------------------------------------
    // Channel 2: allocates the packet class PacketType registered for id, fills it with the
    // sender's arguments through the Fill overload of that class (PayloadChannel2.h) and pushes
    // it. Without a packet factory (Startup could not allocate it; Server.dll goes on after a
    // failed client start-up) or with a refused allocation nothing is sent; a fill that fails
    // (a block it cannot allocate when memory is exhausted) releases the packet.
    template<typename PacketType, typename... ArgType>
    void SendToClient(unsigned int clientID, FLPacket id, const ArgType&... args)
    {
        PacketType* packet = nullptr;
        if (m_PacketFactory == nullptr || m_PacketFactory->AllocateAs(id, &packet) != 0)
        {
            return;
        }
        if (!Fill(*packet, args...))
        {
            packet->Release();
            return;
        }
        PushToClient(clientID, packet);
    }

    // Channel 1: the shape every channel-1 sender slot repeats.
    void SendPacket(unsigned int channel, unsigned int opcode,
                    const unsigned int* args, unsigned int argCount)
    {
        // The slot's own first argument goes to PushToClient.
        SendPacketEx(channel, opcode, argCount > 0 ? args[0] : 0, args, argCount);
    }

    // As SendPacket, but with the value handed to PushToClient given separately from
    // the dwords the payload codec marshals. FLPACKET_COMMON_PLAYER_TRADE needs that split:
    // its payload starts with a sub-type literal that is not one of the slot's arguments.
    // Without a packet factory nothing is sent, as in SendToClient.
    void SendPacketEx(unsigned int channel, unsigned int opcode, unsigned int pushClientID,
                      const unsigned int* args, unsigned int argCount)
    {
        CDAPacket* packet = nullptr;
        if (m_PacketFactory == nullptr || m_PacketFactory->Allocate(channel, opcode, &packet) != 0)
        {
            return;
        }
        if (!RPCFindPayloadCodec(channel, opcode)->Marshal(packet, args, argCount))
        {
            packet->Release();
            return;
        }
        PushToClient(pushClientID, packet);
    }

    // FLPACKET_COMMON_PLAYER_TRADE carries eight logical messages discriminated by a bitmask
    // in the payload's first dword; the sub-dispatcher inside HandlePacket reads exactly that
    // dword. Each of the eight senders writes its own literal there and then serializes only
    // the fields its sub-type needs -- MarshalPlayerTrade replays that, so what it gets here is
    // { subType, arg 2, arg 3 } with the client id kept back for PushToClient.
    void SendTradePacket(unsigned int subtype, const unsigned int* args, unsigned int argCount)
    {
        unsigned int marshalled[4];
        marshalled[0] = subtype;
        marshalled[1] = 0;
        marshalled[2] = 0;
        marshalled[3] = 0;
        unsigned int count = (argCount > 0) ? (argCount - 1) : 0;
        if (count > 3)
        {
            count = 3;
        }
        for (unsigned int i = 0; i < count; ++i)
        {
            marshalled[i + 1] = args[i + 1];
        }
        SendPacketEx(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), (argCount > 0) ? args[0] : 0, marshalled, count + 1);
    }

    // Retail: 0x06d8b310
    void SendCommonFireWeapon(unsigned int clientID, const FireWeaponInfo& info) override
    {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON), args, 2);
    }

    // Retail: 0x06d8bbb0
    void SendCommonActivateEquip(unsigned int clientID, const ActivateEquipInfo& info) override
    {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP), args, 2);
    }

    // Retail: 0x06d8bc10
    void SendCommonActivateCruise(unsigned int clientID, const ActivateCruiseInfo& info) override
    {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE), args, 2);
    }

    // Retail: 0x06d8bc60
    void SendCommonActivateThrusters(unsigned int clientID, const ActivateThrustersInfo& info) override
    {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS), args, 2);
    }

    // Retail: 0x06d8bd50
    void SendCommonSetTarget(unsigned int clientID, const SetTargetInfo& info) override
    {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SETTARGET), args, 2);
    }

    // Retail: 0x06d8be10
    void SendCommonTractorObjects(unsigned int clientID, const TractorObjectsInfo& info) override
    {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS), args, 2);
    }

    // Retail: 0x06d8bcb0
    void SendCommonGoTradeLane(unsigned int clientID, const GoTradelaneInfo& info) override
    {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE), args, 2);
    }

    // Retail: 0x06d8bd10
    void SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                 unsigned int tradelaneRing1, unsigned int tradelaneRing2) override
    {
        const unsigned int args[4] = { clientID, shipID, tradelaneRing1, tradelaneRing2 };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE), args, 4);
    }

    // Retail: 0x06d8bdb0
    void SendCommonJettisonCargo(unsigned int clientID, const JettisonCargoInfo& info) override
    {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO), args, 2);
    }

    // The single outbound enqueue point: pushes the packet onto the connection's client-bound
    // queue. The client id is never used. Before the pump has attached to the connection
    // (Update, once IServerImpl::Connect set the connected flag) and after
    // IServerImpl::Shutdown the packet is dropped and released. Every type is queued,
    // FLPACKET_COMMON_SET_WEAPON_GROUP included.
    // Retail: 0x06d8f080
    void PushToClient(unsigned int clientID, CDAPacket* packet) override
    {
        (void)clientID;
        const LocalSession& session = RPCSession();
        if (session.ClientAttached && session.Connection != nullptr)
        {
            session.Connection->PushClientBound(packet);
        }
        else
        {
            packet->Release();
        }
    }

    // Loads the module path IServerImpl::Startup saved (the session's CallerModulePath, i.e.
    // freelancer.exe) on every call; on a load failure
    // the cached interfaces keep whatever they held. Forwards both arguments to the real
    // client's Startup, then gets the packet factory and registers channel 2, then channel 1.
    // Retail: 0x06d8eed0
    bool Startup(unsigned int maxPlayers, unsigned int port) override
    {
        typedef IClient* (__cdecl *GetClientInterfaceFn)();
        typedef IChatClient* (__cdecl *GetChatClientInterfaceFn)();

        LocalSession& session = RPCSession();
        s_RealClientModule = LoadLibraryA(session.CallerModulePath);
        if (s_RealClientModule != nullptr)
        {
            GetClientInterfaceFn getClient =
                (GetClientInterfaceFn)GetProcAddress(s_RealClientModule, "GetClientInterface");
            s_CachedRealClient = getClient();
            GetChatClientInterfaceFn getChat =
                (GetChatClientInterfaceFn)GetProcAddress(s_RealClientModule, "GetChatClientInterface");
            s_CachedRealChatClient = getChat();
        }
        if (s_CachedRealClient == nullptr)
        {
            return false;
        }
        session.RealChatClient = s_CachedRealChatClient;
        session.RealClient = s_CachedRealClient;
        if (!session.RealClient->Startup(maxPlayers, port))
        {
            return false;
        }
        m_PacketFactory = RPCGetPacketFactory();
        if (m_PacketFactory == nullptr)
        {
            return false;
        }
        if (RPCRegisterServerPackets(m_PacketFactory) != 0)
        {
            return false;
        }
        if (RPCRegisterCommonPackets(m_PacketFactory) != 0)
        {
            return false;
        }
        return true;
    }

    // The proxy does nothing here. CONNECTRESPONSE goes to the real client in freelancer.exe.
    // Retail: 0x06d8eae0
    void OnConnect(unsigned int clientID) override
    {
        (void)clientID;
    }

    // Retail: 0x06d883a0
    void SendServerLoginResponse(unsigned int clientID, const unsigned char& status) override
    {
        SendToClient<CServerLoginResponsePacket>(clientID, FLPACKET_SERVER_LOGINRESPONSE, status);
    }

    // Retail: 0x06d89890
    void SendServerCharacterInfo(unsigned int clientID, const CharacterSet& characters) override
    {
        SendToClient<CDAPCharacterInfo>(clientID, FLPACKET_SERVER_CHARACTERINFO, characters);
    }

    // Retail: 0x06d8a030
    void SendServerCharSelectVerified(unsigned int clientID,
                                      const ServerCharSelectVerifiedInfo& info) override
    {
        SendToClient<CServerCharSelectVerifiedPacket>(clientID, FLPACKET_SERVER_CHARSELECTVERIFIED, info);
    }

    // The interfaces published in the session and the pump flags are not touched;
    // IServerImpl::Shutdown resets the session.
    // Retail: 0x06d8ef80
    void Shutdown() override
    {
        s_CachedRealClient->Shutdown();
        if (s_RealClientModule != nullptr)
        {
            FreeLibrary(s_RealClientModule);
            s_RealClientModule = nullptr;
            s_CachedRealChatClient = nullptr;
        }
        s_CachedRealClient = nullptr;
    }

    // The client-side pump, called by IServerImpl::Update. Once connected, the first call
    // fetches the existing connection and, when the packet factory exists, sends
    // FLPACKET_SERVER_CONNECTRESPONSE with value 1; every connected call then drains the
    // server-bound queue. RPCDispatchToServer does not release the packet, so the Release sits
    // after the call here.
    // Retail: 0x06d8efc0
    int Update() override
    {
        LocalSession& session = RPCSession();
        if (!session.PumpStarted)
        {
            if (!session.Connected)
            {
                return 1;
            }
            // Connected implies the connection exists: IServerImpl::Connect sets the flag only
            // when it made one.
            session.ClientAttached = true;
            session.PumpStarted = true;
            // No packet factory (Startup has not run): no CONNECTRESPONSE; the drain below still
            // runs.
            if (m_PacketFactory != nullptr)
            {
                SendToClient<CServerConnectResponsePacket>(LOCAL_CLIENT_ID, FLPACKET_SERVER_CONNECTRESPONSE);
            }
        }
        if (!session.Connected)
        {
            return 1;
        }
        // PopServerBound answers null for an empty queue.
        CDAPacket* packet = session.Connection->PopServerBound();
        while (packet != nullptr)
        {
            RPCDispatchToServer(packet, 1);
            packet->Release();
            packet = session.Connection->PopServerBound();
        }
        return 1;
    }

    // Resets the pump so the next connection gets a fresh connect response.
    // Retail: 0x06d8f070
    void DisconnectClient(unsigned int clientID) override
    {
        (void)clientID;
        RPCSession().PumpStarted = false;
        RPCSession().Connected = false;
    }

    // Always 0.
    // Retail: 0x06d8f0a0
    unsigned int GetSendQSize(unsigned int clientID) override
    {
        (void)clientID;
        return 0;
    }

    // Always 0.
    // Retail: 0x06d8f0a0
    unsigned int GetSendQBytes(unsigned int clientID) override
    {
        (void)clientID;
        return 0;
    }

    // Always 0.0.
    // Retail: 0x06d8f0b0
    double GetLinkSaturation(unsigned int clientID) override
    {
        (void)clientID;
        return 0.0;
    }

    // Retail: 0x06d883e0
    void SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID) override
    {
        SendToClient<CServerSetShipArchPacket>(clientID, FLPACKET_SERVER_SETSHIPARCH, shipArchID);
    }

    // The float's bits are copied.
    // Retail: 0x06d88420
    void SendServerSetHullStatus(unsigned int clientID, float hullStatus) override
    {
        SendToClient<CServerSetHullStatusPacket>(clientID, FLPACKET_SERVER_SETHULLSTATUS, hullStatus);
    }

    // Retail: 0x06d88460
    void SendServerSetCollisionGroups(unsigned int clientID,
                                      const std::list<CollisionGroupDesc>& groups) override
    {
        SendToClient<CServerSetCollisionGroupsPacket>(clientID, FLPACKET_SERVER_SETCOLLISIONGROUPS, groups);
    }

    // Retail: 0x06d884a0
    void SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) override
    {
        SendToClient<CServerSetEquipmentPacket>(clientID, FLPACKET_SERVER_SETEQUIPMENT, equipment);
    }

    // Retail: 0x06d88530
    void SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) override
    {
        SendToClient<CServerSetCargoPacket>(clientID, FLPACKET_SERVER_SETCARGO, cargo);
    }

    // Retail: 0x06d885c0
    void SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item) override
    {
        SendToClient<CServerSetAddItemPacket>(clientID, FLPACKET_SERVER_SETADDITEM, addResult, item);
    }

    // Retail: 0x06d88670
    void SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID,
                                 int count) override
    {
        SendToClient<CServerSetRemoveItemPacket>(clientID, FLPACKET_SERVER_SETREMOVEITEM, removeResult, itemID,
                                                         count);
    }

    // Retail: 0x06d886d0
    void SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) override
    {
        SendToClient<CServerSetStartRoomPacket>(clientID, FLPACKET_SERVER_SETSTARTROOM, baseID, roomID);
    }

    // Retail: 0x06d88720
    void SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) override
    {
        SendToClient<CServerGFDestroyCharacterPacket>(clientID, FLPACKET_SERVER_GFDESTROYCHARACTER, roomID, key);
    }

    // Retail: 0x06d88770
    void SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) override
    {
        SendToClient<CServerGFUpdateCharPacket>(clientID, FLPACKET_SERVER_GFUPDATECHAR, data, size);
    }

    // Retail: 0x06d887c0
    void SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) override
    {
        SendToClient<CServerGFCompleteCharListPacket>(clientID, FLPACKET_SERVER_GFCOMPLETECHARLIST, roomID);
    }

    // Retail: 0x06d88800
    void SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) override
    {
        SendToClient<CServerGFScriptBehaviorPacket>(clientID, FLPACKET_SERVER_GFSCRIPTBEHAVIOR, data, size);
    }

    // Retail: 0x06d88850
    void SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID,
                                           unsigned int behaviorID) override
    {
        SendToClient<CServerGFDestroyScriptBehaviorPacket>(clientID, FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR,
                                                                  roomID, behaviorID);
    }

    // Retail: 0x06d888a0
    void SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) override
    {
        SendToClient<CServerGFCompleteScriptBehaviorListPacket>(clientID,
                                                                      FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, roomID);
    }

    // Retail: 0x06d888e0
    void SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data,
                                         unsigned int size) override
    {
        SendToClient<CServerGFUpdateAmbientScriptPacket>(clientID, FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, data,
                                                                size);
    }

    // Retail: 0x06d88930
    void SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) override
    {
        SendToClient<CServerGFDestroyAmbientScriptPacket>(clientID, FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT, roomID,
                                                                 key);
    }

    // Retail: 0x06d88980
    void SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) override
    {
        SendToClient<CServerGFCompleteAmbientScriptListPacket>(clientID,
                                                                     FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, roomID);
    }

    // Retail: 0x06d889c0
    void SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) override
    {
        SendToClient<CServerGFDestroyMissionComputerPacket>(clientID, FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER,
                                                                   baseID, key);
    }

    // Retail: 0x06d88a10
    void SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data,
                                           unsigned int size) override
    {
        SendToClient<CServerGFUpdateMissionComputerPacket>(clientID, FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER,
                                                                  data, size);
    }

    // Retail: 0x06d88a60
    void SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) override
    {
        SendToClient<CServerGFCompleteMissionComputerListPacket>(clientID,
                                                                       FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, baseID);
    }

    // Retail: 0x06d88aa0
    void SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data,
                                             unsigned int size) override
    {
        SendToClient<CServerGFMissionVendorAcceptancePacket>(clientID,
                                                                    FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE, data, size);
    }

    // Retail: 0x06d88af0
    void SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) override
    {
        SendToClient<CServerGFMissionVendorWhyEmptyPacket>(clientID, FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY,
                                                                  reason);
    }

    // Retail: 0x06d88b30
    void SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) override
    {
        SendToClient<CServerGFDestroyNewsBroadcastPacket>(clientID, FLPACKET_SERVER_GFDESTROYNEWSBROADCAST, baseID,
                                                                 key);
    }

    // Retail: 0x06d88b80
    void SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data,
                                         unsigned int size) override
    {
        SendToClient<CServerGFUpdateNewsBroadcastPacket>(clientID, FLPACKET_SERVER_GFUPDATENEWSBROADCAST, data,
                                                                size);
    }

    // Retail: 0x06d88bd0
    void SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) override
    {
        SendToClient<CServerGFCompleteNewsBroadcastListPacket>(clientID,
                                                                     FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, baseID);
    }

    // Retail: 0x06d89190
    void SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info) override
    {
        SendToClient<CServerCreateSolarPacket>(clientID, FLPACKET_SERVER_CREATESOLAR, info);
    }

    // Retail: 0x06d89410
    void SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info) override
    {
        SendToClient<CServerCreateShipPacket>(clientID, FLPACKET_SERVER_CREATESHIP, info);
    }

    // Retail: 0x06d8aae0
    void SendServerCreateLoot(unsigned int clientID, const ServerCreateLootRequest& info) override
    {
        SendToClient<CServerCreateLootPacket>(clientID, FLPACKET_SERVER_CREATELOOT, info);
    }

    // Retail: 0x06d8a180
    void SendServerCreateMine(unsigned int clientID, const ServerCreateProjectileInfo& info) override
    {
        SendToClient<CServerCreateMinePacket>(clientID, FLPACKET_SERVER_CREATEMINE, info);
    }

    // Retail: 0x06d8a730
    void SendServerCreateGuided(const unsigned int& clientID, const ServerCreateGuidedInfo& info) override
    {
        SendToClient<CServerCreateGuidedPacket>(clientID, FLPACKET_SERVER_CREATEGUIDED, info);
    }

    // clientID by reference.
    // Retail: 0x06d8a270
    void SendServerCreateCounter(const unsigned int& clientID,
                                 const ServerCreateProjectileInfo& info) override
    {
        SendToClient<CServerCreateCounterPacket>(clientID, FLPACKET_SERVER_CREATECOUNTER, info);
    }

    // Retail: 0x06d8a360
    void SendServerExplodeAsteroidMine(unsigned int clientID, const MineExplosion& info) override
    {
        SendToClient<CServerExplodeAsteroidMinePacket>(clientID, FLPACKET_SERVER_EXPLODEASTEROIDMINE, info);
    }

    // Retail: 0x06d8a800
    void SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                   unsigned short targetSubObjID) override
    {
        SendToClient<CServerSetGuidedTargetPacket>(clientID, FLPACKET_SERVER_SETGUIDEDTARGET, guidedID, targetID,
                                                           targetSubObjID);
    }

    // Retail: 0x06d897c0
    void SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) override
    {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT), args, 2);
    }

    // Retail: 0x06d89140
    void SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) override
    {
        SendToClient<CServerDestroyObjectPacket>(clientID, FLPACKET_SERVER_DESTROYOBJECT, info);
    }

    // Retail: 0x06d89770
    void SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) override
    {
        SendToClient<CServerActivateObjectPacket>(clientID, FLPACKET_SERVER_ACTIVATEOBJECT, info);
    }

    // Retail: 0x06d8a860
    void SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) override
    {
        SendToClient<CServerSystemSwitchOutPacket>(clientID, FLPACKET_SERVER_SYSTEM_SWITCH_OUT, info);
    }

    // Retail: 0x06d8a8b0
    void SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info) override
    {
        SendToClient<CServerSystemSwitchInPacket>(clientID, FLPACKET_SERVER_SYSTEM_SWITCH_IN, info);
    }

    // Retail: 0x06d8a990
    void SendServerLand(unsigned int clientID, const ServerLandInfo& info) override
    {
        SendToClient<CServerLandPacket>(clientID, FLPACKET_SERVER_LAND, info);
    }

    // Retail: 0x06d8a080
    void SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info) override
    {
        SendToClient<CServerLaunchPacket>(clientID, FLPACKET_SERVER_LAUNCH, info);
    }

    // Retail: 0x06d8a130
    void SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) override
    {
        SendToClient<CServerRequestCreateShipRespPacket>(clientID, FLPACKET_SERVER_REQUESTCREATESHIPRESP, success,
                                                                shipID);
    }

    // Retail: 0x06d8aa40
    void SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info) override
    {
        SendToClient<CServerRequestSpaceScriptPacket>(clientID, FLPACKET_SERVER_REQUESTSPACESCRIPT, info);
    }

    // Retail: 0x06d88c10
    void SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) override
    {
        SendToClient<CDAPDamageSpaceObj>(clientID, FLPACKET_SERVER_DAMAGEOBJECT, objectID, damage);
    }

    // Retail: 0x06d88c60
    void SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info) override
    {
        SendToClient<CServerItemTractoredPacket>(clientID, FLPACKET_SERVER_ITEMTRACTORED, info);
    }

    // Retail: 0x06d88cc0
    void SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) override
    {
        SendToClient<CServerUseItemPacket>(clientID, FLPACKET_SERVER_USE_ITEM, info);
    }

    // Retail: 0x06d88d70
    void SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info) override
    {
        SendToClient<CServerSetReputationPacket>(clientID, FLPACKET_SERVER_SETREPUTATION, info);
    }

    // Retail: 0x06d88f70
    void SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) override
    {
        SendToClient<CServerAdjustAttitudePacket>(clientID, FLPACKET_SERVER_ADJUSTATTITUDE, info);
    }

    // Retail: 0x06d88fc0
    void SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                            unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                            const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                            float duration, bool receiverIsOwnShip) override
    {
        SendToClient<CServerSendCommPacket>(clientID, FLPACKET_SERVER_SENDCOMM, senderID, receiverID, voiceID,
                                             commCostume, captionIDs, textIDs, textCount, permutationIDs,
                                             duration, receiverIsOwnShip);
    }

    // Retail: 0x06d89100
    void SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) override
    {
        SendToClient<CServerSendNNMessagePacket>(clientID, FLPACKET_SERVER_SENDNNMESSAGE, messageID);
    }

    // Retail: 0x06d8af60
    void SendServerSetMissionMessage(const unsigned int& clientID, const SetMissionMessageInfo& message) override
    {
        SendToClient<CServerSetMissionMessagePacket>(clientID, FLPACKET_SERVER_SET_MISSION_MESSAGE, message);
    }

    // Retail: 0x06d8ad90
    void SendServerReplaceMissionObjective(const unsigned int& clientID,
                                           const ServerReplaceMissionObjectiveInfo& info) override
    {
        SendToClient<CServerReplaceMissionObjectivePacket>(clientID, FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE,
                                                                  info);
    }

    // The client id is read through its reference.
    // Retail: 0x06d8b020
    void SendServerSetMissionObjectives(const unsigned int& clientID,
                                        const ServerSetMissionObjectivesInfo& info) override
    {
        SendToClient<CServerSetMissionObjectivesPacket>(clientID, FLPACKET_SERVER_SETMISSIONOBJECTIVES, info);
    }

    // Retail: 0x06d8ac40
    void SendServerSetMissionObjectiveState(const unsigned int& clientID,
                                            const ServerMissionObjectiveStateInfo& info) override
    {
        SendToClient<CServerSetMissionObjectiveStatePacket>(clientID, FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE,
                                                                   info);
    }

    // Retail: 0x06d8aca0
    void SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) override
    {
        SendToClient<CServerMissionSaveAPacket>(clientID, FLPACKET_SERVER_MISSIONSAVEA, (unsigned int)missionID);
    }

    // Retail: 0x06d8ace0
    void SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, int markType) override
    {
        SendToClient<CServerMarkObjPacket>(clientID, FLPACKET_SERVER_MARKOBJ, objectID, markType);
    }

    // Retail: 0x06d8ad30
    void SendServerCfgInterfaceNotification(const unsigned int& clientID,
                                            const PayloadServerCfgInterfaceNotification& info) override
    {
        SendToClient<CServerCfgInterfaceNotificationPacket>(clientID, FLPACKET_SERVER_CFGINTERFACENOTIFICATION,
                                                                   info);
    }

    // Retail: 0x06d8b210
    void SendServerSetCash(const unsigned int& clientID, int cash) override
    {
        SendToClient<CServerSetCashPacket>(clientID, FLPACKET_SERVER_SETCASH, (unsigned int)cash);
    }

    // Retail: 0x06d8b250
    void SendServerSetNumKills(const unsigned int& clientID, int numKills) override
    {
        SendToClient<CServerSetNumKillsPacket>(clientID, FLPACKET_SERVER_SETNUMKILLS, (unsigned int)numKills);
    }

    // Retail: 0x06d8b290
    void SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses) override
    {
        SendToClient<CServerSetMissionSuccessesPacket>(clientID, FLPACKET_SERVER_SETMISSIONSUCCESSES,
                                                               (unsigned int)numSuccesses);
    }

    // Retail: 0x06d8b2d0
    void SendServerSetMissionFailures(const unsigned int& clientID, int numFailures) override
    {
        SendToClient<CServerSetMissionFailuresPacket>(clientID, FLPACKET_SERVER_SETMISSIONFAILURES,
                                                              (unsigned int)numFailures);
    }

    // Retail: 0x06d8a3c0
    void SendServerLoadHint(const unsigned int& clientID, CBaseHint* hint) override
    {
        SendToClient<CServerLoadHintPacket>(clientID, FLPACKET_SERVER_LOADHINT, hint);
    }

    // Retail: 0x06d8a5c0
    void SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info) override
    {
        SendToClient<CServerSetGroupFeelingsPacket>(clientID, FLPACKET_SERVER_SETGROUPFEELINGS, info);
    }

    // Retail: 0x06d8a9e0
    void SendServerRequestReturned(const unsigned int& clientID, unsigned int shipID, int requestType,
                                   int response, int extra) override
    {
        SendToClient<CServerRequestReturnedPacket>(clientID, FLPACKET_SERVER_REQUEST_RETURNED, shipID, requestType,
                                                          response, extra);
    }

    // Retail: 0x06d8bfe0
    void SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) override
    {
        SendToClient<CServerRepairObjectPacket>(clientID, FLPACKET_SERVER_REPAIROBJECT, info);
    }

    // The packet includes only unequipped items from the supplied vector.
    // Retail: 0x06d8c040
    void SendServerRemoteObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                           const EquipDescVector& cargo, unsigned char flag) override
    {
        SendToClient<CServerRemoteObjectCargoUpdatePacket>(clientID, FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE,
                                                                  objectID, cargo, flag);
    }

    // Retail: 0x06d8c0f0
    void SendServerObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                     const EquipDesc& item) override
    {
        SendToClient<CServerObjectCargoUpdatePacket>(clientID, FLPACKET_SERVER_OBJECTCARGOUPDATE, objectID, item);
    }

    // Retail: 0x06d8c170
    void SendServerBurnFuse(const unsigned int& clientID, const ServerBurnFuseInfo& info) override
    {
        SendToClient<CServerBurnFusePacket>(clientID, FLPACKET_SERVER_BURNFUSE, info);
    }

    // Retail: 0x06d8ae90
    void SendServerSetCamera(const unsigned int& clientID, const PayloadServerSetCamera& info) override
    {
        SendToClient<CServerSetCameraPacket>(clientID, FLPACKET_SERVER_SET_CAMERA, info);
    }

    // Retail: 0x06d8af20
    void SendServerRevertCamera(const unsigned int& clientID) override
    {
        SendToClient<CServerRevertCameraPacket>(clientID, FLPACKET_SERVER_REVERT_CAMERA);
    }

    // Retail: 0x06d8ae50
    void SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID) override
    {
        SendToClient<CServerSetStoryCuePacket>(clientID, FLPACKET_SERVER_SET_STORY_CUE, cueID);
    }

    // The packet borrows data until the client processes it.
    // Retail: 0x06d8b4f0
    void SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) override
    {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP), args, 3);
    }

    // Retail: 0x06d8b540
    void SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) override
    {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE), args, 3);
    }

    // Retail: 0x06d8b590
    void SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) override
    {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH), args, 3);
    }

    // Retail: 0x06d8b610
    void SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) override
    {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS), args, 3);
    }

    // Retail: 0x06d8b690
    void SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                               unsigned int buttons) override
    {
        const unsigned int args[4] = { clientID, RPCArgAddress(title), RPCArgAddress(text), buttons };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG), args, 4);
    }

    // Retail: 0x06d8b7a0
    void SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) override
    {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS), args, 3);
    }

    // Retail: 0x06d8b7f0
    void SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) override
    {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG), args, 3);
    }

    // Retail: 0x06d8b840
    void SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) override
    {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE), args, 3);
    }

    // Retail: 0x06d8b890
    void SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) override
    {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL), args, 3);
    }

    // clientID by reference.
    // Retail: 0x06d8a480
    void SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info) override
    {
        SendToClient<CServerSetDirectivePacket>(clientID, FLPACKET_SERVER_SETDIRECTIVE, info);
    }

    // Retail: 0x06d8b8e0
    void SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) override
    {
        const unsigned int args[2] = { clientID, shipID };
        SendTradePacket(PLAYER_TRADE_INITIATE_TRADE, args, 2);
    }

    // Retail: 0x06d8b980
    void SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) override
    {
        const unsigned int args[2] = { clientID, (unsigned int)reason };
        SendTradePacket(PLAYER_TRADE_TERMINATE_TRADE, args, 2);
    }

    // The codec keeps the slot's low byte.
    // Retail: 0x06d8b930
    void SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) override
    {
        const unsigned int args[3] = { clientID, shipID, accepted ? 1u : 0u };
        SendTradePacket(PLAYER_TRADE_ACCEPT_TRADE, args, 3);
    }

    // Retail: 0x06d8b9d0
    void SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID,
                                            unsigned long money) override
    {
        const unsigned int args[3] = { clientID, shipID, (unsigned int)money };
        SendTradePacket(PLAYER_TRADE_SET_TRADE_MONEY, args, 3);
    }

    // Retail: 0x06d8ba20
    void SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID,
                                            const EquipDesc& item) override
    {
        const unsigned int args[3] = { clientID, shipID, RPCArgAddress(item) };
        SendTradePacket(PLAYER_TRADE_ADD_TRADE_EQUIP, args, 3);
    }

    // Retail: 0x06d8baa0
    void SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID,
                                            const EquipDesc& item) override
    {
        const unsigned int args[3] = { clientID, shipID, RPCArgAddress(item) };
        SendTradePacket(PLAYER_TRADE_DEL_TRADE_EQUIP, args, 3);
    }

    // Retail: 0x06d8bb10
    void SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) override
    {
        const unsigned int args[2] = { clientID, shipID };
        SendTradePacket(PLAYER_TRADE_REQUEST_TRADE, args, 2);
    }

    // Retail: 0x06d8bb60
    void SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) override
    {
        const unsigned int args[2] = { clientID, shipID };
        SendTradePacket(PLAYER_TRADE_STOP_TRADE_REQUEST, args, 2);
    }

    // Retail: 0x06d8a430
    void SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) override
    {
        SendToClient<CServerScanNotifyPacket>(clientID, FLPACKET_SERVER_SCANNOTIFY, scannerID, goodID);
    }

    // Retail: 0x06d8c500
    void SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                 bool alreadyPresent) override
    {
        SendToClient<CServerPlayerListPacket>(clientID, FLPACKET_SERVER_PLAYERLIST, PlayerListAdd(), name, playerID,
                                               alreadyPresent);
    }

    // Retail: 0x06d8c560
    void SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) override
    {
        SendToClient<CServerPlayerListPacket>(clientID, FLPACKET_SERVER_PLAYERLIST, PlayerListRemove(), playerID);
    }

    // Retail: 0x06d8c5b0
    void SendServerPlayerListClear(unsigned int clientID) override
    {
        SendToClient<CServerPlayerListPacket>(clientID, FLPACKET_SERVER_PLAYERLIST, PlayerListClear());
    }

    // Retail: 0x06d8c1f0
    void SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID,
                                            unsigned int groupID) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, FLPACKET_SERVER_MISCOBJUPDATE, MiscObjUpdateObjectGroup(),
                                                       objectID, groupID);
    }

    // Retail: 0x06d8c290
    void SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID,
                                        unsigned int missionSetBy) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, FLPACKET_SERVER_MISCOBJUPDATE, MiscObjUpdateMission(),
                                                       missionID, missionSetBy);
    }

    // Retail: 0x06d8c430
    void SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, FLPACKET_SERVER_MISCOBJUPDATE, MiscObjUpdateMotd(), motd);
    }

    // Retail: 0x06d8c240
    void SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                            unsigned int affiliation) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, FLPACKET_SERVER_MISCOBJUPDATE, MiscObjUpdateAffiliation(),
                                                       objectID, affiliation);
    }

    // Retail: 0x06d8c2e0
    void SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, FLPACKET_SERVER_MISCOBJUPDATE, MiscObjUpdateRank(),
                                                       playerID, rank);
    }

    // Retail: 0x06d8c390
    void SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID,
                                            unsigned int groupID) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, FLPACKET_SERVER_MISCOBJUPDATE, MiscObjUpdatePlayerGroup(),
                                                       playerID, groupID);
    }

    // Retail: 0x06d8c3e0
    void SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID,
                                       unsigned int systemID) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, FLPACKET_SERVER_MISCOBJUPDATE, MiscObjUpdateSystem(),
                                                       playerID, systemID);
    }

    // Retail: 0x06d8c330
    void SendServerMiscObjUpdateFormation(unsigned int clientID,
                                          const std::vector<unsigned int>& memberIDs) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, FLPACKET_SERVER_MISCOBJUPDATE, MiscObjUpdateFormation(),
                                                       memberIDs);
    }

    // Retail: 0x06d8c600
    void SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset) override
    {
        SendToClient<CServerFormationUpdatePacket>(clientID, FLPACKET_SERVER_FORMATION_UPDATE, leaderID, offset);
    }

    // Retail: 0x06d8c660
    void SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                            unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                            float fade) override
    {
        SendToClient<CServerSetMusicPacket>(clientID, FLPACKET_SERVER_SET_MUSIC, spaceMusic, dangerMusic, battleMusic,
                                             overrideMusic, flag, fade);
    }

    // Retail: 0x06d8c6e0
    void SendServerCancelMusic(unsigned int clientID) override
    {
        SendToClient<CServerCancelMusicPacket>(clientID, FLPACKET_SERVER_CANCEL_MUSIC);
    }

    // Retail: 0x06d8c710
    void SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) override
    {
        SendToClient<CServerPlaySoundEffectPacket>(clientID, FLPACKET_SERVER_PLAY_SOUND_EFFECT, soundID);
    }

    // Asks the packet factory singleton afresh rather than m_PacketFactory, as
    // IServerImpl::DumpPacketStats does.
    // Retail: 0x06d8f480
    void DumpPacketStats(const char* name) override
    {
        // Without a factory (memory exhausted) nothing is written.
        CPacketFactory* const factory = RPCGetPacketFactory();
        if (factory == nullptr)
        {
            return;
        }
        factory->DumpStats(name);
    }

    // -----------------------------------------------------------------------
    // IChatClient -- the second base, one function.
    // -----------------------------------------------------------------------
    // targetID and senderID go to the payload whole; PushToClient gets targetID's low word --
    // the client id inside the ChatID. rpclocal's PushToClient never reads it.
    // Retail: 0x06d8c470
    void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size,
                           const void* data) override
    {
        const unsigned int args[4] = { targetID.ID, senderID.ID, (unsigned int)size,
                                       RPCArgPointer(data) };
        SendPacketEx(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_CHATMSG), (unsigned int)targetID.GetPlayerID(), args, 4);
    }

private:
    // The packet-type registry: filled by Startup, tested by every sender (SendPacketEx) and
    // by the pump. It is not released on this side; the one release is
    // IServerImpl::Shutdown's, after which this pointer dangles.
    CPacketFactory* m_PacketFactory;
};

// The singleton exported as the undecorated data name `Client`;
// GetClientInterface returns it and GetChatClientInterface its IChatClient sub-object.
// extern "C" because the export name is the bare C name.
extern "C" RPCLOCAL_API CLocalClientProxy g_Client;  // retail: Client
CLocalClientProxy g_Client;

IClient* RPCGetClientProxy()
{
    return static_cast<IClient*>(&g_Client);
}

IChatClient* RPCGetChatClientProxy()
{
    return static_cast<IChatClient*>(&g_Client);
}

// Runs the proxy's IClient::Update; called from IServerImpl::Update.
void RPCClientPump()
{
    g_Client.Update();
}
