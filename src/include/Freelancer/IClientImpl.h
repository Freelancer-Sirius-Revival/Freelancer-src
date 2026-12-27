// IClientImpl: freelancer.exe's receiver of the server's IClient calls.
//
// One object carries both interfaces; GetChatClientInterface returns the IChatClient
// sub-object of the same instance, not a second object. The object (g_Client) and the two
// getters live in ClientExports.cpp. The slot bodies are split in two files: IClientS.cpp holds
// the space side, IClientImpl.cpp everything else (the game-flow mirror
// forwards, the player-state / chat / trade block, the login forwards and three shared stubs).
//
// Most message handlers ignore their first argument, the client connection ID.
//
// Retail: freelancer.exe, class IClientImpl.

#pragma once

#include "RPC/IClient.h"

#include <string>
#include <vector>

class IClientImpl : public IClient, public IChatClient
{
public:
    IClientImpl();

    // IClient methods in interface order.
    void SendCommonFireWeapon(GameClientID clientID, const FireWeaponInfo& info) override;
    void SendCommonActivateEquip(GameClientID clientID, const ActivateEquipInfo& info) override;
    void SendCommonActivateCruise(GameClientID clientID, const ActivateCruiseInfo& info) override;
    void SendCommonActivateThrusters(GameClientID clientID, const ActivateThrustersInfo& info) override;
    void SendCommonSetTarget(GameClientID clientID, const SetTargetInfo& info) override;
    void SendCommonTractorObjects(GameClientID clientID, const TractorObjectsInfo& info) override;
    void SendCommonGoTradeLane(GameClientID clientID, const GoTradelaneInfo& info) override;
    void SendCommonStopTradeLane(GameClientID clientID, WorldObjectID shipID, WorldObjectID tradelaneRing1,
                                 WorldObjectID tradelaneRing2) override;
    void SendCommonJettisonCargo(GameClientID clientID, const JettisonCargoInfo& info) override;
    // The executable ignores raw packets here. Its handlers receive decoded calls.
    void PushToClient(GameClientID clientID, CDAPacket* packet) override;
    bool Startup(unsigned int maxPlayers, unsigned int port) override;
    void OnConnect(GameClientID clientID) override;
    void SendServerLoginResponse(GameClientID clientID, const unsigned char& status) override;
    void SendServerCharacterInfo(GameClientID clientID, const CharacterSet& characters) override;
    void SendServerCharSelectVerified(GameClientID clientID, const ServerCharSelectVerifiedInfo& info) override;
    void Shutdown() override;
    int Update() override;
    void DisconnectClient(GameClientID clientID) override;
    unsigned int GetSendQSize(GameClientID clientID) const override;
    unsigned int GetSendQBytes(GameClientID clientID) const override;
    double GetLinkSaturation(GameClientID clientID) const override;
    void SendServerSetShipArch(GameClientID clientID, GameArchetypeID shipArchID) override;
    void SendServerSetHullStatus(GameClientID clientID, float hullStatus) override;
    void SendServerSetCollisionGroups(GameClientID clientID, const std::list<CollisionGroupDesc>& groups) override;
    void SendServerSetEquipment(GameClientID clientID, const EquipDescVector& equipment) override;
    void SendServerSetCargo(GameClientID clientID, const EquipDescVector& cargo) override;
    void SendServerSetAddItem(GameClientID clientID, int addResult, const EquipDesc& item) override;
    void SendServerSetRemoveItem(GameClientID clientID, int removeResult, unsigned short itemID,
                                 int count) override;
    void SendServerSetStartRoom(GameClientID clientID, UniverseBaseID baseID, BaseRoomID roomID) override;
    void SendServerGFDestroyCharacter(GameClientID clientID, BaseRoomID roomID, unsigned int key) override;
    void SendServerGFUpdateChar(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    void SendServerGFCompleteCharList(GameClientID clientID, BaseRoomID roomID) override;
    void SendServerGFScriptBehavior(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    void SendServerGFDestroyScriptBehavior(GameClientID clientID, BaseRoomID roomID,
                                           unsigned int behaviorID) override;
    void SendServerGFCompleteScriptBehaviorList(GameClientID clientID, BaseRoomID roomID) override;
    void SendServerGFUpdateAmbientScript(GameClientID clientID, const unsigned char* data,
                                         unsigned int size) override;
    void SendServerGFDestroyAmbientScript(GameClientID clientID, BaseRoomID roomID, unsigned int key) override;
    void SendServerGFCompleteAmbientScriptList(GameClientID clientID, BaseRoomID roomID) override;
    void SendServerGFDestroyMissionComputer(GameClientID clientID, UniverseBaseID baseID, unsigned int key) override;
    void SendServerGFUpdateMissionComputer(GameClientID clientID, const unsigned char* data,
                                           unsigned int size) override;
    void SendServerGFCompleteMissionComputerList(GameClientID clientID, UniverseBaseID baseID) override;
    void SendServerGFMissionVendorAcceptance(GameClientID clientID, const unsigned char* data,
                                             unsigned int size) override;
    void SendServerGFMissionVendorWhyEmpty(GameClientID clientID, unsigned int reason) override;
    void SendServerGFDestroyNewsBroadcast(GameClientID clientID, UniverseBaseID baseID, unsigned int key) override;
    void SendServerGFUpdateNewsBroadcast(GameClientID clientID, const unsigned char* data,
                                         unsigned int size) override;
    void SendServerGFCompleteNewsBroadcastList(GameClientID clientID, UniverseBaseID baseID) override;
    void SendServerCreateSolar(GameClientID clientID, const CSolarCreateInfo& info) override;
    void SendServerCreateShip(GameClientID clientID, const CShipCreateInfo& info) override;
    void SendServerCreateLoot(GameClientID clientID, const ServerCreateLootRequest& info) override;
    void SendServerCreateMine(GameClientID clientID, const ServerCreateProjectileInfo& info) override;
    void SendServerCreateGuided(GameClientID clientID, const ServerCreateGuidedInfo& info) override;
    void SendServerCreateCounter(GameClientID clientID, const ServerCreateProjectileInfo& info) override;
    void SendServerExplodeAsteroidMine(GameClientID clientID, const MineExplosion& info) override;
    void SendServerSetGuidedTarget(GameClientID clientID, WorldObjectID guidedID, WorldObjectID targetID,
                                   unsigned short targetSubObjID) override;
    void SendCommonUpdateObject(GameClientID clientID, const CommonUpdateObjectInfo& info) override;
    void SendServerDestroyObject(GameClientID clientID, const ServerDestroyObjectInfo& info) override;
    void SendServerActivateObject(GameClientID clientID, const PayloadServerActivateObject& info) override;
    void SendServerSystemSwitchOut(GameClientID clientID, const ServerSystemSwitchOutInfo& info) override;
    void SendServerSystemSwitchIn(GameClientID clientID, const PayloadServerSystemSwitchIn& info) override;
    void SendServerLand(GameClientID clientID, const ServerLandInfo& info) override;
    void SendServerLaunch(GameClientID clientID, const ServerLaunchInfo& info) override;
    void SendServerRequestCreateShipResp(GameClientID clientID, bool success, WorldObjectID shipID) override;
    void SendServerRequestSpaceScript(GameClientID clientID, const ServerRequestSpaceScriptInfo& info) override;
    void SendServerDamageObject(GameClientID clientID, WorldObjectID objectID, const DamageList& damage) override;
    void SendServerItemTractored(GameClientID clientID, const PayloadServerItemTractored& info) override;
    void SendServerUseItem(GameClientID clientID, const PayloadServerUseItem& info) override;
    void SendServerSetReputation(GameClientID clientID, const ServerSetReputationInfo& info) override;
    void SendServerAdjustAttitude(GameClientID clientID, const PayloadServerAdjustAttitude& info) override;
    void SendServerSendComm(GameClientID clientID, WorldObjectID senderID, WorldObjectID receiverID,
                            VoiceProfileID voiceID, Costume commCostume, unsigned int captionIDs,
                            const VoiceLineID* textIDs, int textCount, unsigned int permutationIDs, float duration,
                            bool receiverIsOwnShip) override;
    void SendServerSendNNMessage(GameClientID clientID, VoiceLineID messageID) override;
    void SendServerSetMissionMessage(GameClientID clientID, const SetMissionMessageInfo& message) override;
    void SendServerReplaceMissionObjective(GameClientID clientID,
                                           const ServerReplaceMissionObjectiveInfo& info) override;
    void SendServerSetMissionObjectives(GameClientID clientID,
                                        const ServerSetMissionObjectivesInfo& info) override;
    void SendServerSetMissionObjectiveState(GameClientID clientID,
                                            const ServerMissionObjectiveStateInfo& info) override;
    // Answer the save request with MissionSaveB on the local server interface.
    void SendServerMissionSaveA(GameClientID clientID, unsigned long missionID) override;
    void SendServerMarkObj(GameClientID clientID, WorldObjectID objectID, MarkObjMode markType) override;
    void SendServerCfgInterfaceNotification(GameClientID clientID,
                                            const PayloadServerCfgInterfaceNotification& info) override;
    void SendServerSetCash(GameClientID clientID, int cash) override;
    void SendServerSetNumKills(GameClientID clientID, int numKills) override;
    void SendServerSetMissionSuccesses(GameClientID clientID, int numSuccesses) override;
    void SendServerSetMissionFailures(GameClientID clientID, int numFailures) override;
    void SendServerLoadHint(GameClientID clientID, CBaseHint* hint) override;
    void SendServerSetGroupFeelings(GameClientID clientID, const ServerSetGroupFeelingsInfo& info) override;
    void SendServerRequestReturned(GameClientID clientID, WorldObjectID shipID, int requestType,
                                   int response, int extra) override;
    void SendServerRepairObject(GameClientID clientID, const ServerRepairObjectInfo& info) override;
    void SendServerRemoteObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
                                           const EquipDescVector& cargo, unsigned char flag) override;
    void SendServerObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
                                     const EquipDesc& item) override;
    void SendServerBurnFuse(GameClientID clientID, const ServerBurnFuseInfo& info) override;
    void SendServerSetCamera(GameClientID clientID, const PayloadServerSetCamera& info) override;
    void SendServerRevertCamera(GameClientID clientID) override;
    void SendServerSetStoryCue(GameClientID clientID, const unsigned int& cueID) override;
    void SendCommonSetWeaponGroup(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    void SendCommonSetVisitedState(GameClientID clientID, unsigned char* data, unsigned int size) override;
    void SendCommonRequestBestPath(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    void SendCommonRequestPlayerStats(GameClientID clientID, const unsigned char* data, unsigned int size) override;
    void SendCommonPopUpDialog(GameClientID clientID, const FmtStr& title, const FmtStr& text,
                               unsigned int buttons) override;
    void SendCommonRequestGroupPositions(GameClientID clientID, unsigned char* data, unsigned int size) override;
    void SendCommonSetMissionLog(GameClientID clientID, unsigned char* data, unsigned int size) override;
    void SendCommonSetInterfaceState(GameClientID clientID, unsigned char* data, unsigned int size) override;
    void SendCommonRequestRankLevel(GameClientID clientID, unsigned char* data, unsigned int size) override;
    void SendServerSetDirective(GameClientID clientID, const PayloadServerSetDirective& info) override;
    void SendCommonPlayerTradeInitiateTrade(GameClientID clientID, WorldObjectID shipID) override;
    void SendCommonPlayerTradeTerminateTrade(GameClientID clientID, int reason) override;
    void SendCommonPlayerTradeAcceptTrade(GameClientID clientID, WorldObjectID shipID, bool accepted) override;
    void SendCommonPlayerTradeSetTradeMoney(GameClientID clientID, WorldObjectID shipID, unsigned long money) override;
    void SendCommonPlayerTradeAddTradeEquip(GameClientID clientID, WorldObjectID shipID, const EquipDesc& item) override;
    void SendCommonPlayerTradeDelTradeEquip(GameClientID clientID, WorldObjectID shipID, const EquipDesc& item) override;
    void SendCommonPlayerTradeRequestTrade(GameClientID clientID, WorldObjectID shipID) override;
    void SendCommonPlayerTradeStopTradeRequest(GameClientID clientID, WorldObjectID shipID) override;
    void SendServerScanNotify(GameClientID clientID, WorldObjectID scannerID, TradeGoodID goodID) override;
    void SendServerPlayerListAdd(GameClientID clientID, const wchar_t* name, GameClientID playerID,
                                 bool alreadyPresent) override;
    void SendServerPlayerListRemove(GameClientID clientID, GameClientID playerID) override;
    void SendServerPlayerListClear(GameClientID clientID) override;
    void SendServerMiscObjUpdateObjectGroup(GameClientID clientID, WorldObjectID objectID,
                                            PlayerGroupID groupID) override;
    void SendServerMiscObjUpdateMission(GameClientID clientID, ContentControllerID missionID,
                                        GameClientID missionSetBy) override;
    void SendServerMiscObjUpdateMotd(GameClientID clientID, const std::wstring& motd) override;
    void SendServerMiscObjUpdateAffiliation(GameClientID clientID, WorldObjectID objectID,
                                            ReputationGroupID affiliation) override;
    void SendServerMiscObjUpdateRank(GameClientID clientID, GameClientID playerID, int rank) override;
    void SendServerMiscObjUpdatePlayerGroup(GameClientID clientID, GameClientID playerID,
                                            PlayerGroupID groupID) override;
    void SendServerMiscObjUpdateSystem(GameClientID clientID, GameClientID playerID, StarSystemID systemID) override;
    void SendServerMiscObjUpdateFormation(GameClientID clientID, const std::vector<WorldObjectID>& memberIDs) override;
    void SendServerFormationUpdate(GameClientID clientID, WorldObjectID leaderID, const Vector& offset) override;
    void SendServerSetMusic(GameClientID clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                            unsigned int battleMusic, unsigned int overrideMusic, bool flag, float fade) override;
    void SendServerCancelMusic(GameClientID clientID) override;
    void SendServerPlaySoundEffect(GameClientID clientID, unsigned int soundID) override;
    void DumpPacketStats(const char* name) override;

    // IChatClient (FLPACKET_COMMON_CHATMSG).
    void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data) override;
};

// Only the g_Client data object crosses this boundary; the class has no export attribute.
#if defined(FREELANCER_EXPORTS)
#define FREELANCER_CLIENT_DATA_API __declspec(dllexport)
#else
#define FREELANCER_CLIENT_DATA_API __declspec(dllimport)
#endif

extern "C" FREELANCER_CLIENT_DATA_API IClientImpl g_Client;  // retail: Client
