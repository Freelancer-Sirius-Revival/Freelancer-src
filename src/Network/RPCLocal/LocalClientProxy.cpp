// The IClient and IChatClient of rpclocal, which Server.dll gets from GetClientInterface. Each
// method fills a packet of channel 1 or 2 with its arguments and hands it to PushToClient.
//
// Retail: rpclocal.dll, the Client object.

#include "TransportInternal.h"
#include "CodecInternal.h"
#include "PayloadChannel1Internal.h"
#include "PayloadChannel2Internal.h"
#include "Common/Costume.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "Common/Reputation.h"

#include <cstring>

// IServerImpl::Startup gives Server.dll the path of rpclocal, so Server.dll takes this object for
// the client. Startup loads the real client (freelancer.exe) from the session's CallerModulePath.

// Variables local to this file.
namespace
{
    HMODULE s_RealClientModule = nullptr;
} // namespace

class CLocalClientProxy : public IClient, public IChatClient
{
public:
    // Retail: 0x06d8ee90
    CLocalClientProxy()
    {
    }

    // Fills a new packet with the arguments and pushes it.
    template<typename PacketType, typename... ArgType>
    void SendToClient(GameClientID clientID, const ArgType&... args)
    {
        PacketType* packet = new PacketType;
        Fill(*packet, args...);
        PushToClient(clientID, packet);
    }

    // Retail: 0x06d8b310
    void SendCommonFireWeapon(GameClientID clientID, const FireWeaponInfo& info) override
    {
        SendToClient<CCommonFireWeaponPacket>(clientID, info);
    }

    // Retail: 0x06d8bbb0
    void SendCommonActivateEquip(GameClientID clientID, const ActivateEquipInfo& info) override
    {
        SendToClient<CCommonActivateEquipPacket>(clientID, info);
    }

    // Retail: 0x06d8bc10
    void SendCommonActivateCruise(GameClientID clientID, const ActivateCruiseInfo& info) override
    {
        SendToClient<CCommonActivateCruisePacket>(clientID, info);
    }

    // Retail: 0x06d8bc60
    void SendCommonActivateThrusters(GameClientID clientID, const ActivateThrustersInfo& info) override
    {
        SendToClient<CCommonActivateThrustersPacket>(clientID, info);
    }

    // Retail: 0x06d8bd50
    void SendCommonSetTarget(GameClientID clientID, const SetTargetInfo& info) override
    {
        SendToClient<CCommonSetTargetPacket>(clientID, info);
    }

    // Retail: 0x06d8be10
    void SendCommonTractorObjects(GameClientID clientID, const TractorObjectsInfo& info) override
    {
        SendToClient<CCommonTractorObjectsPacket>(clientID, info);
    }

    // Retail: 0x06d8bcb0
    void SendCommonGoTradeLane(GameClientID clientID, const GoTradelaneInfo& info) override
    {
        SendToClient<CCommonGoTradeLanePacket>(clientID, info);
    }

    // The two rings are not sent; the receiver gets 0 for both.
    // Retail: 0x06d8bd10
    void SendCommonStopTradeLane(GameClientID clientID, WorldObjectID shipID,
                                 WorldObjectID tradelaneRing1, WorldObjectID tradelaneRing2) override
    {
        (void)tradelaneRing1;
        (void)tradelaneRing2;
        SendToClient<CCommonStopTradeLanePacket>(clientID, ClientBound{}, shipID);
    }

    // Retail: 0x06d8bdb0
    void SendCommonJettisonCargo(GameClientID clientID, const JettisonCargoInfo& info) override
    {
        SendToClient<CCommonJettisonCargoPacket>(clientID, info);
    }

    // Queues the packet for the client. Before the first Update after Connect and after
    // IServerImpl::Shutdown the packet is released.
    // Retail: 0x06d8f080
    void PushToClient(GameClientID clientID, CDAPacket* packet) override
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

    // Loads the client module and starts the real client.
    // Retail: 0x06d8eed0
    bool Startup(unsigned int maxPlayers, unsigned int port) override
    {
        typedef IClient* (__cdecl *GetClientInterfaceFn)();
        typedef IChatClient* (__cdecl *GetChatClientInterfaceFn)();

        LocalSession& session = RPCSession();
        IClient* client = nullptr;
        IChatClient* chatClient = nullptr;
        s_RealClientModule = LoadLibraryA(session.CallerModulePath);
        if (s_RealClientModule != nullptr)
        {
            GetClientInterfaceFn getClient =
                (GetClientInterfaceFn)GetProcAddress(s_RealClientModule, "GetClientInterface");
            client = getClient();
            GetChatClientInterfaceFn getChat =
                (GetChatClientInterfaceFn)GetProcAddress(s_RealClientModule, "GetChatClientInterface");
            chatClient = getChat();
        }
        if (client == nullptr)
        {
            return false;
        }
        session.RealClient = client;
        session.RealChatClient = chatClient;
        return client->Startup(maxPlayers, port);
    }

    // Nothing to do; CONNECTRESPONSE goes to the real client.
    // Retail: 0x06d8eae0
    void OnConnect(GameClientID clientID) override
    {
        (void)clientID;
    }

    // Retail: 0x06d883a0
    void SendServerLoginResponse(GameClientID clientID, const unsigned char& status) override
    {
        SendToClient<CServerLoginResponsePacket>(clientID, status);
    }

    // Retail: 0x06d89890
    void SendServerCharacterInfo(GameClientID clientID, const CharacterSet& characters) override
    {
        SendToClient<CDAPCharacterInfo>(clientID, characters);
    }

    // Retail: 0x06d8a030
    void SendServerCharSelectVerified(GameClientID clientID,
                                      const ServerCharSelectVerifiedInfo& info) override
    {
        SendToClient<CServerCharSelectVerifiedPacket>(clientID, info);
    }

    // The interfaces in the session stay; IServerImpl::Shutdown resets the session.
    // Retail: 0x06d8ef80
    void Shutdown() override
    {
        RPCSession().RealClient->Shutdown();
        if (s_RealClientModule != nullptr)
        {
            FreeLibrary(s_RealClientModule);
            s_RealClientModule = nullptr;
        }
    }

    // The client pump. The first call after Connect sends CONNECTRESPONSE; every call while
    // connected hands the queued packets to the server.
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
            // Connected is set only when the connection exists.
            session.ClientAttached = true;
            session.PumpStarted = true;
            SendToClient<CServerConnectResponsePacket>(LOCAL_CLIENT_ID, (unsigned int)LOCAL_CLIENT_ID);
        }
        if (!session.Connected)
        {
            return 1;
        }
        CDAPacket* packet = session.Connection->PopServerBound();
        while (packet != nullptr)
        {
            RPCDispatchToServer(packet, LOCAL_CLIENT_ID);
            packet->Release();
            packet = session.Connection->PopServerBound();
        }
        return 1;
    }

    // The next connection gets a new connect response.
    // Retail: 0x06d8f070
    void DisconnectClient(GameClientID clientID) override
    {
        (void)clientID;
        RPCSession().PumpStarted = false;
        RPCSession().Connected = false;
    }

    // Retail: 0x06d8f0a0
    unsigned int GetSendQSize(GameClientID clientID) const override
    {
        (void)clientID;
        return 0;
    }

    // Retail: 0x06d8f0a0
    unsigned int GetSendQBytes(GameClientID clientID) const override
    {
        (void)clientID;
        return 0;
    }

    // Retail: 0x06d8f0b0
    double GetLinkSaturation(GameClientID clientID) const override
    {
        (void)clientID;
        return 0.0;
    }

    // Retail: 0x06d883e0
    void SendServerSetShipArch(GameClientID clientID, GameArchetypeID shipArchID) override
    {
        SendToClient<CServerSetShipArchPacket>(clientID, shipArchID);
    }

    // Retail: 0x06d88420
    void SendServerSetHullStatus(GameClientID clientID, float hullStatus) override
    {
        SendToClient<CServerSetHullStatusPacket>(clientID, hullStatus);
    }

    // Retail: 0x06d88460
    void SendServerSetCollisionGroups(GameClientID clientID,
                                      const std::list<CollisionGroupDesc>& groups) override
    {
        SendToClient<CServerSetCollisionGroupsPacket>(clientID, groups);
    }

    // Retail: 0x06d884a0
    void SendServerSetEquipment(GameClientID clientID, const EquipDescVector& equipment) override
    {
        SendToClient<CServerSetEquipmentPacket>(clientID, equipment);
    }

    // Retail: 0x06d88530
    void SendServerSetCargo(GameClientID clientID, const EquipDescVector& cargo) override
    {
        SendToClient<CServerSetCargoPacket>(clientID, cargo);
    }

    // Retail: 0x06d885c0
    void SendServerSetAddItem(GameClientID clientID, int addResult, const EquipDesc& item) override
    {
        SendToClient<CServerSetAddItemPacket>(clientID, addResult, item);
    }

    // Retail: 0x06d88670
    void SendServerSetRemoveItem(GameClientID clientID, int removeResult, unsigned short itemID,
                                 int count) override
    {
        SendToClient<CServerSetRemoveItemPacket>(clientID, removeResult, itemID, count);
    }

    // Retail: 0x06d886d0
    void SendServerSetStartRoom(GameClientID clientID, UniverseBaseID baseID, BaseRoomID roomID) override
    {
        SendToClient<CServerSetStartRoomPacket>(clientID, (unsigned int)baseID, (unsigned int)roomID);
    }

    // Retail: 0x06d88720
    void SendServerGFDestroyCharacter(GameClientID clientID, BaseRoomID roomID, unsigned int key) override
    {
        SendToClient<CServerGFDestroyCharacterPacket>(clientID, (unsigned int)roomID, key);
    }

    // Retail: 0x06d88770
    void SendServerGFUpdateChar(GameClientID clientID, const unsigned char* data, unsigned int size) override
    {
        SendToClient<CServerGFUpdateCharPacket>(clientID, data, size);
    }

    // Retail: 0x06d887c0
    void SendServerGFCompleteCharList(GameClientID clientID, BaseRoomID roomID) override
    {
        SendToClient<CServerGFCompleteCharListPacket>(clientID, roomID);
    }

    // Retail: 0x06d88800
    void SendServerGFScriptBehavior(GameClientID clientID, const unsigned char* data, unsigned int size) override
    {
        SendToClient<CServerGFScriptBehaviorPacket>(clientID, data, size);
    }

    // Retail: 0x06d88850
    void SendServerGFDestroyScriptBehavior(GameClientID clientID, BaseRoomID roomID,
                                           unsigned int behaviorID) override
    {
        SendToClient<CServerGFDestroyScriptBehaviorPacket>(clientID, (unsigned int)roomID, behaviorID);
    }

    // Retail: 0x06d888a0
    void SendServerGFCompleteScriptBehaviorList(GameClientID clientID, BaseRoomID roomID) override
    {
        SendToClient<CServerGFCompleteScriptBehaviorListPacket>(clientID, roomID);
    }

    // Retail: 0x06d888e0
    void SendServerGFUpdateAmbientScript(GameClientID clientID, const unsigned char* data,
                                         unsigned int size) override
    {
        SendToClient<CServerGFUpdateAmbientScriptPacket>(clientID, data, size);
    }

    // Retail: 0x06d88930
    void SendServerGFDestroyAmbientScript(GameClientID clientID, BaseRoomID roomID, unsigned int key) override
    {
        SendToClient<CServerGFDestroyAmbientScriptPacket>(clientID, (unsigned int)roomID, key);
    }

    // Retail: 0x06d88980
    void SendServerGFCompleteAmbientScriptList(GameClientID clientID, BaseRoomID roomID) override
    {
        SendToClient<CServerGFCompleteAmbientScriptListPacket>(clientID, roomID);
    }

    // Retail: 0x06d889c0
    void SendServerGFDestroyMissionComputer(GameClientID clientID, UniverseBaseID baseID, unsigned int key) override
    {
        SendToClient<CServerGFDestroyMissionComputerPacket>(clientID, (unsigned int)baseID, key);
    }

    // Retail: 0x06d88a10
    void SendServerGFUpdateMissionComputer(GameClientID clientID, const unsigned char* data,
                                           unsigned int size) override
    {
        SendToClient<CServerGFUpdateMissionComputerPacket>(clientID, data, size);
    }

    // Retail: 0x06d88a60
    void SendServerGFCompleteMissionComputerList(GameClientID clientID, UniverseBaseID baseID) override
    {
        SendToClient<CServerGFCompleteMissionComputerListPacket>(clientID, baseID);
    }

    // Retail: 0x06d88aa0
    void SendServerGFMissionVendorAcceptance(GameClientID clientID, const unsigned char* data,
                                             unsigned int size) override
    {
        SendToClient<CServerGFMissionVendorAcceptancePacket>(clientID, data, size);
    }

    // Retail: 0x06d88af0
    void SendServerGFMissionVendorWhyEmpty(GameClientID clientID, unsigned int reason) override
    {
        SendToClient<CServerGFMissionVendorWhyEmptyPacket>(clientID, reason);
    }

    // Retail: 0x06d88b30
    void SendServerGFDestroyNewsBroadcast(GameClientID clientID, UniverseBaseID baseID, unsigned int key) override
    {
        SendToClient<CServerGFDestroyNewsBroadcastPacket>(clientID, (unsigned int)baseID, key);
    }

    // Retail: 0x06d88b80
    void SendServerGFUpdateNewsBroadcast(GameClientID clientID, const unsigned char* data,
                                         unsigned int size) override
    {
        SendToClient<CServerGFUpdateNewsBroadcastPacket>(clientID, data, size);
    }

    // Retail: 0x06d88bd0
    void SendServerGFCompleteNewsBroadcastList(GameClientID clientID, UniverseBaseID baseID) override
    {
        SendToClient<CServerGFCompleteNewsBroadcastListPacket>(clientID, baseID);
    }

    // Retail: 0x06d89190
    void SendServerCreateSolar(GameClientID clientID, const CSolarCreateInfo& info) override
    {
        SendToClient<CServerCreateSolarPacket>(clientID, info);
    }

    // Retail: 0x06d89410
    void SendServerCreateShip(GameClientID clientID, const CShipCreateInfo& info) override
    {
        SendToClient<CServerCreateShipPacket>(clientID, info);
    }

    // Retail: 0x06d8aae0
    void SendServerCreateLoot(GameClientID clientID, const ServerCreateLootRequest& info) override
    {
        SendToClient<CServerCreateLootPacket>(clientID, info);
    }

    // Retail: 0x06d8a180
    void SendServerCreateMine(GameClientID clientID, const ServerCreateProjectileInfo& info) override
    {
        SendToClient<CServerCreateMinePacket>(clientID, info);
    }

    // Retail: 0x06d8a730
    void SendServerCreateGuided(GameClientID clientID, const ServerCreateGuidedInfo& info) override
    {
        SendToClient<CServerCreateGuidedPacket>(clientID, info);
    }

    // Retail: 0x06d8a270
    void SendServerCreateCounter(GameClientID clientID,
                                 const ServerCreateProjectileInfo& info) override
    {
        SendToClient<CServerCreateCounterPacket>(clientID, info);
    }

    // Retail: 0x06d8a360
    void SendServerExplodeAsteroidMine(GameClientID clientID, const MineExplosion& info) override
    {
        SendToClient<CServerExplodeAsteroidMinePacket>(clientID, info);
    }

    // Retail: 0x06d8a800
    void SendServerSetGuidedTarget(GameClientID clientID, WorldObjectID guidedID, WorldObjectID targetID,
                                   unsigned short targetSubObjID) override
    {
        SendToClient<CServerSetGuidedTargetPacket>(clientID, guidedID, targetID, targetSubObjID);
    }

    // Retail: 0x06d897c0
    void SendCommonUpdateObject(GameClientID clientID, const CommonUpdateObjectInfo& info) override
    {
        SendToClient<CCommonUpdateObjectPacket>(clientID, info);
    }

    // Retail: 0x06d89140
    void SendServerDestroyObject(GameClientID clientID, const ServerDestroyObjectInfo& info) override
    {
        SendToClient<CServerDestroyObjectPacket>(clientID, info);
    }

    // Retail: 0x06d89770
    void SendServerActivateObject(GameClientID clientID, const PayloadServerActivateObject& info) override
    {
        SendToClient<CServerActivateObjectPacket>(clientID, info);
    }

    // Retail: 0x06d8a860
    void SendServerSystemSwitchOut(GameClientID clientID, const ServerSystemSwitchOutInfo& info) override
    {
        SendToClient<CServerSystemSwitchOutPacket>(clientID, info);
    }

    // Retail: 0x06d8a8b0
    void SendServerSystemSwitchIn(GameClientID clientID, const PayloadServerSystemSwitchIn& info) override
    {
        SendToClient<CServerSystemSwitchInPacket>(clientID, info);
    }

    // Retail: 0x06d8a990
    void SendServerLand(GameClientID clientID, const ServerLandInfo& info) override
    {
        SendToClient<CServerLandPacket>(clientID, info);
    }

    // Retail: 0x06d8a080
    void SendServerLaunch(GameClientID clientID, const ServerLaunchInfo& info) override
    {
        SendToClient<CServerLaunchPacket>(clientID, info);
    }

    // Retail: 0x06d8a130
    void SendServerRequestCreateShipResp(GameClientID clientID, bool success, WorldObjectID shipID) override
    {
        SendToClient<CServerRequestCreateShipRespPacket>(clientID, success, shipID);
    }

    // Retail: 0x06d8aa40
    void SendServerRequestSpaceScript(GameClientID clientID, const ServerRequestSpaceScriptInfo& info) override
    {
        SendToClient<CServerRequestSpaceScriptPacket>(clientID, info);
    }

    // Retail: 0x06d88c10
    void SendServerDamageObject(GameClientID clientID, WorldObjectID objectID, const DamageList& damage) override
    {
        SendToClient<CDAPDamageSpaceObj>(clientID, objectID, damage);
    }

    // Retail: 0x06d88c60
    void SendServerItemTractored(GameClientID clientID, const PayloadServerItemTractored& info) override
    {
        SendToClient<CServerItemTractoredPacket>(clientID, info);
    }

    // Retail: 0x06d88cc0
    void SendServerUseItem(GameClientID clientID, const PayloadServerUseItem& info) override
    {
        SendToClient<CServerUseItemPacket>(clientID, info);
    }

    // Retail: 0x06d88d70
    void SendServerSetReputation(GameClientID clientID, const ServerSetReputationInfo& info) override
    {
        SendToClient<CServerSetReputationPacket>(clientID, info);
    }

    // Retail: 0x06d88f70
    void SendServerAdjustAttitude(GameClientID clientID, const PayloadServerAdjustAttitude& info) override
    {
        SendToClient<CServerAdjustAttitudePacket>(clientID, info);
    }

    // Retail: 0x06d88fc0
    void SendServerSendComm(GameClientID clientID, WorldObjectID senderID, WorldObjectID receiverID,
                            VoiceProfileID voiceID, Costume commCostume, unsigned int captionIDs,
                            const VoiceLineID* textIDs, int textCount, unsigned int permutationIDs,
                            float duration, bool /*receiverIsOwnShip*/) override
    {
        SendToClient<CServerSendCommPacket>(clientID, senderID, receiverID, voiceID,
                                             commCostume, captionIDs, textIDs, textCount, permutationIDs,
                                             duration);
    }

    // Retail: 0x06d89100
    void SendServerSendNNMessage(GameClientID clientID, VoiceLineID messageID) override
    {
        SendToClient<CServerSendNNMessagePacket>(clientID, messageID);
    }

    // Retail: 0x06d8af60
    void SendServerSetMissionMessage(GameClientID clientID, const SetMissionMessageInfo& message) override
    {
        SendToClient<CServerSetMissionMessagePacket>(clientID, message);
    }

    // Retail: 0x06d8ad90
    void SendServerReplaceMissionObjective(GameClientID clientID,
                                           const ServerReplaceMissionObjectiveInfo& info) override
    {
        SendToClient<CServerReplaceMissionObjectivePacket>(clientID, info);
    }

    // Retail: 0x06d8b020
    void SendServerSetMissionObjectives(GameClientID clientID,
                                        const ServerSetMissionObjectivesInfo& info) override
    {
        SendToClient<CServerSetMissionObjectivesPacket>(clientID, info);
    }

    // Retail: 0x06d8ac40
    void SendServerSetMissionObjectiveState(GameClientID clientID,
                                            const ServerMissionObjectiveStateInfo& info) override
    {
        SendToClient<CServerSetMissionObjectiveStatePacket>(clientID, info);
    }

    // Retail: 0x06d8aca0
    void SendServerMissionSaveA(GameClientID clientID, unsigned long missionID) override
    {
        SendToClient<CServerMissionSaveAPacket>(clientID, missionID);
    }

    // Retail: 0x06d8ace0
    void SendServerMarkObj(GameClientID clientID, WorldObjectID objectID, MarkObjMode markType) override
    {
        SendToClient<CServerMarkObjPacket>(clientID, objectID, markType);
    }

    // Retail: 0x06d8ad30
    void SendServerCfgInterfaceNotification(GameClientID clientID,
                                            const PayloadServerCfgInterfaceNotification& info) override
    {
        SendToClient<CServerCfgInterfaceNotificationPacket>(clientID, info);
    }

    // Retail: 0x06d8b210
    void SendServerSetCash(GameClientID clientID, int cash) override
    {
        SendToClient<CServerSetCashPacket>(clientID, cash);
    }

    // Retail: 0x06d8b250
    void SendServerSetNumKills(GameClientID clientID, int numKills) override
    {
        SendToClient<CServerSetNumKillsPacket>(clientID, numKills);
    }

    // Retail: 0x06d8b290
    void SendServerSetMissionSuccesses(GameClientID clientID, int numSuccesses) override
    {
        SendToClient<CServerSetMissionSuccessesPacket>(clientID, numSuccesses);
    }

    // Retail: 0x06d8b2d0
    void SendServerSetMissionFailures(GameClientID clientID, int numFailures) override
    {
        SendToClient<CServerSetMissionFailuresPacket>(clientID, numFailures);
    }

    // Retail: 0x06d8a3c0
    void SendServerLoadHint(GameClientID clientID, CBaseHint* hint) override
    {
        SendToClient<CServerLoadHintPacket>(clientID, hint);
    }

    // Retail: 0x06d8a5c0
    void SendServerSetGroupFeelings(GameClientID clientID, const ServerSetGroupFeelingsInfo& info) override
    {
        SendToClient<CServerSetGroupFeelingsPacket>(clientID, info);
    }

    // Retail: 0x06d8a9e0
    void SendServerRequestReturned(GameClientID clientID, WorldObjectID shipID, int requestType,
                                   int response, int extra) override
    {
        SendToClient<CServerRequestReturnedPacket>(clientID, shipID, requestType, response, extra);
    }

    // Retail: 0x06d8bfe0
    void SendServerRepairObject(GameClientID clientID, const ServerRepairObjectInfo& info) override
    {
        SendToClient<CServerRepairObjectPacket>(clientID, info);
    }

    // Only the items that are not equipped are sent.
    // Retail: 0x06d8c040
    void SendServerRemoteObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
                                           const EquipDescVector& cargo, unsigned char flag) override
    {
        SendToClient<CServerRemoteObjectCargoUpdatePacket>(clientID, objectID, cargo, flag);
    }

    // Retail: 0x06d8c0f0
    void SendServerObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
                                     const EquipDesc& item) override
    {
        SendToClient<CServerObjectCargoUpdatePacket>(clientID, objectID, item);
    }

    // Retail: 0x06d8c170
    void SendServerBurnFuse(GameClientID clientID, const ServerBurnFuseInfo& info) override
    {
        SendToClient<CServerBurnFusePacket>(clientID, info);
    }

    // Retail: 0x06d8ae90
    void SendServerSetCamera(GameClientID clientID, const PayloadServerSetCamera& info) override
    {
        SendToClient<CServerSetCameraPacket>(clientID, info);
    }

    // Retail: 0x06d8af20
    void SendServerRevertCamera(GameClientID clientID) override
    {
        SendToClient<CServerRevertCameraPacket>(clientID);
    }

    // Retail: 0x06d8ae50
    void SendServerSetStoryCue(GameClientID clientID, const unsigned int& cueID) override
    {
        SendToClient<CServerSetStoryCuePacket>(clientID, cueID);
    }

    // The packet borrows data; the caller must keep it until the client has processed the packet.
    // Retail: 0x06d8b4f0
    void SendCommonSetWeaponGroup(GameClientID clientID, const unsigned char* data, unsigned int size) override
    {
        SendToClient<CCommonSetWeaponGroupPacket>(clientID, BufferBorrowed{}, data, size);
    }

    // The packet takes data over and frees it. The same holds for REQUEST_GROUP_POSITIONS,
    // SET_MISSION_LOG, SET_INTERFACE_STATE and REQUEST_RANK_LEVEL.
    // Retail: 0x06d8b540
    void SendCommonSetVisitedState(GameClientID clientID, unsigned char* data, unsigned int size) override
    {
        SendToClient<CCommonSetVisitedStatePacket>(clientID, BufferTakenOver{}, data, size);
    }

    // The packet copies data. The same holds for REQUEST_PLAYER_STATS.
    // Retail: 0x06d8b590
    void SendCommonRequestBestPath(GameClientID clientID, const unsigned char* data, unsigned int size) override
    {
        SendToClient<CCommonRequestBestPathPacket>(clientID, BufferCopied{}, data, size);
    }

    // Retail: 0x06d8b610
    void SendCommonRequestPlayerStats(GameClientID clientID, const unsigned char* data, unsigned int size) override
    {
        SendToClient<CCommonRequestPlayerStatsPacket>(clientID, BufferCopied{}, data, size);
    }

    // Retail: 0x06d8b690
    void SendCommonPopUpDialog(GameClientID clientID, const FmtStr& title, const FmtStr& text,
                               unsigned int buttons) override
    {
        SendToClient<CCommonPopUpDialogPacket>(clientID, ClientBound{}, title, text, buttons);
    }

    // Retail: 0x06d8b7a0
    void SendCommonRequestGroupPositions(GameClientID clientID, unsigned char* data, unsigned int size) override
    {
        SendToClient<CCommonRequestGroupPositionsPacket>(clientID, BufferTakenOver{}, data, size);
    }

    // Retail: 0x06d8b7f0
    void SendCommonSetMissionLog(GameClientID clientID, unsigned char* data, unsigned int size) override
    {
        SendToClient<CCommonSetMissionLogPacket>(clientID, BufferTakenOver{}, data, size);
    }

    // Retail: 0x06d8b840
    void SendCommonSetInterfaceState(GameClientID clientID, unsigned char* data, unsigned int size) override
    {
        SendToClient<CCommonSetInterfaceStatePacket>(clientID, BufferTakenOver{}, data, size);
    }

    // Retail: 0x06d8b890
    void SendCommonRequestRankLevel(GameClientID clientID, unsigned char* data, unsigned int size) override
    {
        SendToClient<CCommonRequestRankLevelPacket>(clientID, BufferTakenOver{}, data, size);
    }

    // Retail: 0x06d8a480
    void SendServerSetDirective(GameClientID clientID, const PayloadServerSetDirective& info) override
    {
        SendToClient<CServerSetDirectivePacket>(clientID, info);
    }

    // Retail: 0x06d8b8e0
    void SendCommonPlayerTradeInitiateTrade(GameClientID clientID, WorldObjectID shipID) override
    {
        SendToClient<CCommonPlayerTradePacket>(clientID, PlayerTradeInitiate{}, (unsigned int)shipID);
    }

    // Retail: 0x06d8b980
    void SendCommonPlayerTradeTerminateTrade(GameClientID clientID, int reason) override
    {
        SendToClient<CCommonPlayerTradePacket>(clientID, PlayerTradeTerminate{}, reason);
    }

    // Retail: 0x06d8b930
    void SendCommonPlayerTradeAcceptTrade(GameClientID clientID, WorldObjectID shipID, bool accepted) override
    {
        SendToClient<CCommonPlayerTradePacket>(clientID, PlayerTradeAccept{}, (unsigned int)shipID, accepted);
    }

    // Retail: 0x06d8b9d0
    void SendCommonPlayerTradeSetTradeMoney(GameClientID clientID, WorldObjectID shipID,
                                            unsigned long money) override
    {
        SendToClient<CCommonPlayerTradePacket>(clientID, PlayerTradeSetMoney{}, (unsigned int)shipID, (unsigned int)money);
    }

    // Retail: 0x06d8ba20
    void SendCommonPlayerTradeAddTradeEquip(GameClientID clientID, WorldObjectID shipID,
                                            const EquipDesc& item) override
    {
        SendToClient<CCommonPlayerTradePacket>(clientID, PlayerTradeAddEquip{}, (unsigned int)shipID, item);
    }

    // Retail: 0x06d8baa0
    void SendCommonPlayerTradeDelTradeEquip(GameClientID clientID, WorldObjectID shipID,
                                            const EquipDesc& item) override
    {
        SendToClient<CCommonPlayerTradePacket>(clientID, PlayerTradeDelEquip{}, (unsigned int)shipID, item);
    }

    // Retail: 0x06d8bb10
    void SendCommonPlayerTradeRequestTrade(GameClientID clientID, WorldObjectID shipID) override
    {
        SendToClient<CCommonPlayerTradePacket>(clientID, PlayerTradeRequest{}, (unsigned int)shipID);
    }

    // Retail: 0x06d8bb60
    void SendCommonPlayerTradeStopTradeRequest(GameClientID clientID, WorldObjectID shipID) override
    {
        SendToClient<CCommonPlayerTradePacket>(clientID, PlayerTradeStopRequest{}, (unsigned int)shipID);
    }

    // Retail: 0x06d8a430
    void SendServerScanNotify(GameClientID clientID, WorldObjectID scannerID, TradeGoodID goodID) override
    {
        SendToClient<CServerScanNotifyPacket>(clientID, (unsigned int)scannerID, (unsigned int)goodID);
    }

    // Retail: 0x06d8c500
    void SendServerPlayerListAdd(GameClientID clientID, const wchar_t* name, GameClientID playerID,
                                 bool alreadyPresent) override
    {
        SendToClient<CServerPlayerListPacket>(clientID, PlayerListAdd(), name, playerID, alreadyPresent);
    }

    // Retail: 0x06d8c560
    void SendServerPlayerListRemove(GameClientID clientID, GameClientID playerID) override
    {
        SendToClient<CServerPlayerListPacket>(clientID, PlayerListRemove(), playerID);
    }

    // Retail: 0x06d8c5b0
    void SendServerPlayerListClear(GameClientID clientID) override
    {
        SendToClient<CServerPlayerListPacket>(clientID, PlayerListClear());
    }

    // Retail: 0x06d8c1f0
    void SendServerMiscObjUpdateObjectGroup(GameClientID clientID, WorldObjectID objectID,
                                            PlayerGroupID groupID) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, MiscObjUpdateObjectGroup(), objectID, groupID);
    }

    // Retail: 0x06d8c290
    void SendServerMiscObjUpdateMission(GameClientID clientID, ContentControllerID missionID,
                                        GameClientID missionSetBy) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, MiscObjUpdateMission(), missionID, missionSetBy);
    }

    // Retail: 0x06d8c430
    void SendServerMiscObjUpdateMotd(GameClientID clientID, const std::wstring& motd) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, MiscObjUpdateMotd(), motd);
    }

    // Retail: 0x06d8c240
    void SendServerMiscObjUpdateAffiliation(GameClientID clientID, WorldObjectID objectID,
                                            ReputationGroupID affiliation) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, MiscObjUpdateAffiliation(), objectID, affiliation);
    }

    // Retail: 0x06d8c2e0
    void SendServerMiscObjUpdateRank(GameClientID clientID, GameClientID playerID, int rank) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, MiscObjUpdateRank(), playerID, rank);
    }

    // Retail: 0x06d8c390
    void SendServerMiscObjUpdatePlayerGroup(GameClientID clientID, GameClientID playerID,
                                            PlayerGroupID groupID) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, MiscObjUpdatePlayerGroup(), playerID, groupID);
    }

    // Retail: 0x06d8c3e0
    void SendServerMiscObjUpdateSystem(GameClientID clientID, GameClientID playerID,
                                       StarSystemID systemID) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, MiscObjUpdateSystem(), playerID, systemID);
    }

    // Retail: 0x06d8c330
    void SendServerMiscObjUpdateFormation(GameClientID clientID,
                                          const std::vector<WorldObjectID>& memberIDs) override
    {
        SendToClient<CServerMiscObjUpdatePacket>(clientID, MiscObjUpdateFormation(), memberIDs);
    }

    // Retail: 0x06d8c600
    void SendServerFormationUpdate(GameClientID clientID, WorldObjectID leaderID, const Vector& offset) override
    {
        SendToClient<CServerFormationUpdatePacket>(clientID, leaderID, offset);
    }

    // Retail: 0x06d8c660
    void SendServerSetMusic(GameClientID clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                            unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                            float fade) override
    {
        SendToClient<CServerSetMusicPacket>(clientID, spaceMusic, dangerMusic, battleMusic, overrideMusic, flag, fade);
    }

    // Retail: 0x06d8c6e0
    void SendServerCancelMusic(GameClientID clientID) override
    {
        SendToClient<CServerCancelMusicPacket>(clientID);
    }

    // Retail: 0x06d8c710
    void SendServerPlaySoundEffect(GameClientID clientID, unsigned int soundID) override
    {
        SendToClient<CServerPlaySoundEffectPacket>(clientID, soundID);
    }

    // The local packets are not encoded, so there is nothing to count.
    // Retail: 0x06d8f480
    void DumpPacketStats(const char* name) override
    {
        (void)name;
    }

    // Both ids are sent whole. PushToClient does not read the client id.
    // Retail: 0x06d8c470
    void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size,
                           const void* data) override
    {
        SendToClient<CCommonChatMsgPacket>(targetID.GetPlayerID(), ClientBound{},
                                           targetID, senderID, (unsigned int)size, data);
    }
};

// Exported as the data name `Client`.
extern "C" RPCLOCAL_API CLocalClientProxy g_Client;
CLocalClientProxy g_Client;

IClient* RPCGetClientProxy()
{
    return static_cast<IClient*>(&g_Client);
}

IChatClient* RPCGetChatClientProxy()
{
    return static_cast<IChatClient*>(&g_Client);
}

void RPCClientPump()
{
    // Calls g_Client.Update between the UPDATE hooks of the plugins.
    RPCSession().RealServer->Update();
}
