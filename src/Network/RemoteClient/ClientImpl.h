// CClientImpl, the IClient and IChatClient that Server.dll calls to send to remote players. It
// holds the packet factory, the DirectPlay host and the proxies of the connected clients.
//
// RemoteClient.dll runs in the server process; the game client uses RemoteServer.dll.
//
// Retail: RemoteClient.dll, class CClientImpl.

#pragma once

#include "RPC/IClient.h"
#include "RemoteClient/RemoteClient.h"

class CClientImpl : public IClient, public IChatClient
{
public:
    CClientImpl();
    ~CClientImpl();

    class CPacketFactory* GetPacketFactory() const { return m_PacketFactory; }
    class CDPServer* GetHost() const { return m_Host; }
    class CDPClientProxy* GetClientProxy(unsigned int index) const { return m_ClientProxies[index]; }
    void SetClientProxy(unsigned int index, class CDPClientProxy* proxy) { m_ClientProxies[index] = proxy; }
    int GetNumClients() const { return m_NumClients; }
    void CountClient() { ++m_NumClients; }
    // Decomp-only. Asks the plugins of the server (CONNECTION_LOST). true: the client is gone,
    // but it is logged out later, and its id stays taken until then.
    bool DelayLogout(GameClientID clientID);
    bool IsLogoutDelayed(unsigned int index) const { return m_DelayedLogouts[index].Waiting; }

private:
    class CPacketFactory* m_PacketFactory;
    class CDPServer* m_Host;
    class CDPClientProxy* m_ClientProxies[MAX_REMOTE_CLIENTS];
    int m_NumClients;

    // Start: a time of GetTickCount. Delay: milliseconds.
    struct DelayedLogout
    {
        bool Waiting;
        unsigned long Start;
        unsigned long Delay;
    };
    DelayedLogout m_DelayedLogouts[MAX_REMOTE_CLIENTS];

    void FinishDelayedLogouts();

    // Fills a new packet with its Set function and pushes it.
    template<typename PacketType, typename... ArgType>
    void SendPacket(GameClientID clientID, const ArgType&... args)
    {
        PacketType* packet = new PacketType;
        packet->Set(args...);
        PushToClient(clientID, packet);
    }

public:
    CDPClientProxy* FindProxy(GameClientID clientID) const;

    virtual void SendCommonFireWeapon(GameClientID clientID, const FireWeaponInfo& info) override;
    virtual void SendCommonActivateEquip(GameClientID clientID, const ActivateEquipInfo& info) override;
    virtual void SendCommonActivateCruise(GameClientID clientID, const ActivateCruiseInfo& info) override;
    virtual void SendCommonActivateThrusters(GameClientID clientID, const ActivateThrustersInfo& info) override;
    virtual void SendCommonSetTarget(GameClientID clientID, const SetTargetInfo& info) override;
    virtual void SendCommonTractorObjects(GameClientID clientID, const TractorObjectsInfo& info) override;
    virtual void SendCommonGoTradeLane(GameClientID clientID, const GoTradelaneInfo& info) override;
    virtual void SendCommonStopTradeLane(GameClientID clientID, WorldObjectID shipID,
                                         WorldObjectID tradelaneRing1, WorldObjectID tradelaneRing2) override;
    virtual void SendCommonJettisonCargo(GameClientID clientID, const JettisonCargoInfo& info) override;
    // Releases the packet in any case. A null packet disconnects the client.
    virtual void PushToClient(GameClientID clientID, CDAPacket* packet) override;
    virtual bool Startup(unsigned int maxPlayers, unsigned int port) override;
    virtual void OnConnect(GameClientID clientID) override;
    virtual void SendServerLoginResponse(GameClientID clientID, const unsigned char& status) override;
    virtual void SendServerCharacterInfo(GameClientID clientID, const CharacterSet& characters) override;
    virtual void SendServerCharSelectVerified(GameClientID clientID, const ServerCharSelectVerifiedInfo& info) override;
    virtual void Shutdown() override;
    virtual int Update() override;
    virtual void DisconnectClient(GameClientID clientID) override;
    virtual unsigned int GetSendQSize(GameClientID clientID) const override;
    virtual unsigned int GetSendQBytes(GameClientID clientID) const override;
    virtual double GetLinkSaturation(GameClientID clientID) const override;
    virtual bool GetConnection(GameClientID clientID, DecompConnectionInfo& info) override;
    virtual void SendServerSetShipArch(GameClientID clientID, GameArchetypeID shipArchID) override;
    virtual void SendServerSetHullStatus(GameClientID clientID, float hullStatus) override;
    virtual void SendServerSetCollisionGroups(GameClientID clientID, const std::list<CollisionGroupDesc>& groups) override;
    virtual void SendServerSetEquipment(GameClientID clientID, const EquipDescVector& equipment) override;
    virtual void SendServerSetCargo(GameClientID clientID, const EquipDescVector& cargo) override;
    virtual void SendServerSetAddItem(GameClientID clientID, int addResult, const EquipDesc& item) override;
    virtual void SendServerSetRemoveItem(GameClientID clientID, int removeResult, unsigned short itemID, int count) override;
    virtual void SendServerSetStartRoom(GameClientID clientID, UniverseBaseID baseID, BaseRoomID roomID) override;
    virtual void SendServerGFDestroyCharacter(GameClientID clientID, BaseRoomID roomID, unsigned int key) override;
    virtual void SendServerGFUpdateChar(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFCompleteCharList(GameClientID clientID, BaseRoomID roomID) override;
    virtual void SendServerGFScriptBehavior(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFDestroyScriptBehavior(GameClientID clientID, BaseRoomID roomID, unsigned int behaviorID) override;
    virtual void SendServerGFCompleteScriptBehaviorList(GameClientID clientID, BaseRoomID roomID) override;
    virtual void SendServerGFUpdateAmbientScript(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFDestroyAmbientScript(GameClientID clientID, BaseRoomID roomID, unsigned int key) override;
    virtual void SendServerGFCompleteAmbientScriptList(GameClientID clientID, BaseRoomID roomID) override;
    virtual void SendServerGFDestroyMissionComputer(GameClientID clientID, UniverseBaseID baseID, unsigned int key) override;
    virtual void SendServerGFUpdateMissionComputer(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFCompleteMissionComputerList(GameClientID clientID, UniverseBaseID baseID) override;
    virtual void SendServerGFMissionVendorAcceptance(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFMissionVendorWhyEmpty(GameClientID clientID, unsigned int reason) override;
    virtual void SendServerGFDestroyNewsBroadcast(GameClientID clientID, UniverseBaseID baseID, unsigned int key) override;
    virtual void SendServerGFUpdateNewsBroadcast(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFCompleteNewsBroadcastList(GameClientID clientID, UniverseBaseID baseID) override;
    virtual void SendServerCreateSolar(GameClientID clientID, const CSolarCreateInfo& info) override;
    virtual void SendServerCreateShip(GameClientID clientID, const CShipCreateInfo& info) override;
    virtual void SendServerCreateLoot(GameClientID clientID, const ServerCreateLootRequest& info) override;
    virtual void SendServerCreateMine(GameClientID clientID, const ServerCreateProjectileInfo& info) override;
    virtual void SendServerCreateGuided(GameClientID clientID, const ServerCreateGuidedInfo& info) override;
    virtual void SendServerCreateCounter(GameClientID clientID, const ServerCreateProjectileInfo& info) override;
    virtual void SendServerExplodeAsteroidMine(GameClientID clientID, const MineExplosion& info) override;
    virtual void SendServerSetGuidedTarget(GameClientID clientID, WorldObjectID guidedID, WorldObjectID targetID,
                                           unsigned short targetSubObjID) override;
    virtual void SendCommonUpdateObject(GameClientID clientID, const CommonUpdateObjectInfo& info) override;
    virtual void SendServerDestroyObject(GameClientID clientID, const ServerDestroyObjectInfo& info) override;
    virtual void SendServerActivateObject(GameClientID clientID, const PayloadServerActivateObject& info) override;
    virtual void SendServerSystemSwitchOut(GameClientID clientID, const ServerSystemSwitchOutInfo& info) override;
    virtual void SendServerSystemSwitchIn(GameClientID clientID, const PayloadServerSystemSwitchIn& info) override;
    virtual void SendServerLand(GameClientID clientID, const ServerLandInfo& info) override;
    virtual void SendServerLaunch(GameClientID clientID, const ServerLaunchInfo& info) override;
    virtual void SendServerRequestCreateShipResp(GameClientID clientID, bool success, WorldObjectID shipID) override;
    virtual void SendServerRequestSpaceScript(GameClientID clientID, const ServerRequestSpaceScriptInfo& info) override;
    virtual void SendServerDamageObject(GameClientID clientID, WorldObjectID objectID, const DamageList& damage) override;
    virtual void SendServerItemTractored(GameClientID clientID, const PayloadServerItemTractored& info) override;
    virtual void SendServerUseItem(GameClientID clientID, const PayloadServerUseItem& info) override;
    virtual void SendServerSetReputation(GameClientID clientID, const ServerSetReputationInfo& info) override;
    virtual void SendServerAdjustAttitude(GameClientID clientID, const PayloadServerAdjustAttitude& info) override;
    virtual void SendServerSendComm(GameClientID clientID, WorldObjectID senderID, WorldObjectID receiverID,
                                    VoiceProfileID voiceID, Costume commCostume, unsigned int captionIDs,
                                    const VoiceLineID* textIDs, int textCount, unsigned int permutationIDs,
                                    float duration, bool receiverIsOwnShip) override;
    virtual void SendServerSendNNMessage(GameClientID clientID, VoiceLineID messageID) override;
    virtual void SendServerSetMissionMessage(GameClientID clientID, const SetMissionMessageInfo& message) override;
    virtual void SendServerReplaceMissionObjective(GameClientID clientID,
                                                   const ServerReplaceMissionObjectiveInfo& info) override;
    virtual void SendServerSetMissionObjectives(GameClientID clientID,
                                                const ServerSetMissionObjectivesInfo& info) override;
    virtual void SendServerSetMissionObjectiveState(GameClientID clientID,
                                                    const ServerMissionObjectiveStateInfo& info) override;
    virtual void SendServerMissionSaveA(GameClientID clientID, unsigned long missionID) override;
    virtual void SendServerMarkObj(GameClientID clientID, WorldObjectID objectID, MarkObjMode markType) override;
    virtual void SendServerCfgInterfaceNotification(GameClientID clientID,
                                                    const PayloadServerCfgInterfaceNotification& info) override;
    virtual void SendServerSetCash(GameClientID clientID, int cash) override;
    virtual void SendServerSetNumKills(GameClientID clientID, int numKills) override;
    virtual void SendServerSetMissionSuccesses(GameClientID clientID, int numSuccesses) override;
    virtual void SendServerSetMissionFailures(GameClientID clientID, int numFailures) override;
    virtual void SendServerLoadHint(GameClientID clientID, CBaseHint* hint) override;
    virtual void SendServerSetGroupFeelings(GameClientID clientID, const ServerSetGroupFeelingsInfo& info) override;
    virtual void SendServerRequestReturned(GameClientID clientID, WorldObjectID shipID, int requestType,
                                           int response, int extra) override;
    virtual void SendServerRepairObject(GameClientID clientID, const ServerRepairObjectInfo& info) override;
    virtual void SendServerRemoteObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
                                                   const EquipDescVector& cargo, unsigned char flag) override;
    virtual void SendServerObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
                                             const EquipDesc& item) override;
    virtual void SendServerBurnFuse(GameClientID clientID, const ServerBurnFuseInfo& info) override;
    virtual void SendServerSetCamera(GameClientID clientID, const PayloadServerSetCamera& info) override;
    virtual void SendServerRevertCamera(GameClientID clientID) override;
    virtual void SendServerSetStoryCue(GameClientID clientID, const unsigned int& cueID) override;
    virtual void SendCommonSetWeaponGroup(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendCommonSetVisitedState(GameClientID clientID, unsigned char* data, unsigned int size) override;
    virtual void SendCommonRequestBestPath(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendCommonRequestPlayerStats(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendCommonPopUpDialog(GameClientID clientID, const FmtStr& title, const FmtStr& text,
                                       unsigned int buttons) override;
    virtual void SendCommonRequestGroupPositions(GameClientID clientID, unsigned char* data, unsigned int size) override;
    virtual void SendCommonSetMissionLog(GameClientID clientID, unsigned char* data, unsigned int size) override;
    virtual void SendCommonSetInterfaceState(GameClientID clientID, unsigned char* data, unsigned int size) override;
    virtual void SendCommonRequestRankLevel(GameClientID clientID, unsigned char* data, unsigned int size) override;
    virtual void SendServerSetDirective(GameClientID clientID, const PayloadServerSetDirective& info) override;
    virtual void SendCommonPlayerTradeInitiateTrade(GameClientID clientID, WorldObjectID shipID) override;
    virtual void SendCommonPlayerTradeTerminateTrade(GameClientID clientID, int reason) override;
    virtual void SendCommonPlayerTradeAcceptTrade(GameClientID clientID, WorldObjectID shipID, bool accepted) override;
    virtual void SendCommonPlayerTradeSetTradeMoney(GameClientID clientID, WorldObjectID shipID, unsigned long money) override;
    virtual void SendCommonPlayerTradeAddTradeEquip(GameClientID clientID, WorldObjectID shipID, const EquipDesc& item) override;
    virtual void SendCommonPlayerTradeDelTradeEquip(GameClientID clientID, WorldObjectID shipID, const EquipDesc& item) override;
    virtual void SendCommonPlayerTradeRequestTrade(GameClientID clientID, WorldObjectID shipID) override;
    virtual void SendCommonPlayerTradeStopTradeRequest(GameClientID clientID, WorldObjectID shipID) override;
    virtual void SendServerScanNotify(GameClientID clientID, WorldObjectID scannerID, TradeGoodID goodID) override;
    virtual void SendServerPlayerListAdd(GameClientID clientID, const wchar_t* name, GameClientID playerID,
                                         bool alreadyPresent) override;
    virtual void SendServerPlayerListRemove(GameClientID clientID, GameClientID playerID) override;
    virtual void SendServerPlayerListClear(GameClientID clientID) override;
    virtual void SendServerMiscObjUpdateObjectGroup(GameClientID clientID, WorldObjectID objectID, PlayerGroupID groupID) override;
    virtual void SendServerMiscObjUpdateMission(GameClientID clientID, ContentControllerID missionID, GameClientID missionSetBy) override;
    virtual void SendServerMiscObjUpdateMotd(GameClientID clientID, const std::wstring& motd) override;
    virtual void SendServerMiscObjUpdateAffiliation(GameClientID clientID, WorldObjectID objectID,
                                                    ReputationGroupID affiliation) override;
    virtual void SendServerMiscObjUpdateRank(GameClientID clientID, GameClientID playerID, int rank) override;
    virtual void SendServerMiscObjUpdatePlayerGroup(GameClientID clientID, GameClientID playerID, PlayerGroupID groupID) override;
    virtual void SendServerMiscObjUpdateSystem(GameClientID clientID, GameClientID playerID, StarSystemID systemID) override;
    virtual void SendServerMiscObjUpdateFormation(GameClientID clientID, const std::vector<WorldObjectID>& memberIDs) override;
    virtual void SendServerFormationUpdate(GameClientID clientID, WorldObjectID leaderID, const Vector& offset) override;
    virtual void SendServerSetMusic(GameClientID clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                                    unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                                    float fade) override;
    virtual void SendServerCancelMusic(GameClientID clientID) override;
    virtual void SendServerPlaySoundEffect(GameClientID clientID, unsigned int soundID) override;
    virtual void DumpPacketStats(const char* name) override;
    virtual void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data) override;
};

extern "C" __declspec(dllexport) CClientImpl g_Client;

CDPServer* CreateRemoteClientHost();

struct IServer;
class IChatServer;

// The server that gets the received calls (Transport.cpp).
IServer* RemoteClientGetServer();
IChatServer* RemoteClientGetChatServer();
// Server.dll has accepted the login: from now on the client may send every client packet, not
// only LOGIN (Transport.cpp).
void RemoteClientMarkLoginAccepted(GameClientID clientID);
// Makes the call of a decoded packet and releases the packet (FLServerPacketHandler.cpp).
void HandleClientPacket(GameClientID clientID, class CDAPacket* packet);
