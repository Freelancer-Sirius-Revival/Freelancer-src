// IClient and IChatClient: the interfaces that Server.dll calls to send every event to a player.
// freelancer.exe, rpclocal.dll and RemoteClient.dll implement them.
//
// Retail: rpclocal.dll, class IClient.

// Two modules export GetClientInterface: freelancer.exe, whose path IServerImpl::Startup gets in
// StartupInfo, and rpclocal.dll, which puts its own path into StartupInfo before it calls
// Server.dll.
//
// Almost every method allocates a packet, fills it and hands it to PushToClient. Its name is
// `Send` + the channel (Common, Server) + the rest of the packet's FLPACKET_* name (Packet.h):
// SendServerSetCamera sends FLPACKET_SERVER_SET_CAMERA. Several methods send PLAYER_TRADE,
// PLAYERLIST and MISCOBJUPDATE; there a suffix names the message or the field.
//
// clientID is the connection the packet goes to. rpclocal does not read it.
//
// Byte blocks: with `const unsigned char* data` the packet copies or borrows the bytes, with
// `unsigned char* data` it takes over a block made with operator new and frees it.
#pragma once

#include "Common/IDTypes.h"

#include <list>
#include <string>
#include <vector>

class CDAPacket;
enum MarkObjMode : int;

class CharacterSet;
class Vector;
struct CBaseHint;
struct ChatID;
struct CollisionGroupDesc;
struct Costume;
struct SetMissionMessageInfo;
struct CShipCreateInfo;
struct CSolarCreateInfo;
struct DamageList;
struct DecompConnectionInfo;
struct EquipDesc;
struct EquipDescVector;
struct CommonUpdateObjectInfo;
struct MineExplosion;
struct FmtStr;
struct PayloadServerActivateObject;
struct PayloadServerItemTractored;
struct PayloadServerSetDirective;
struct PayloadServerSystemSwitchIn;
struct PayloadServerUseItem;
struct ServerBurnFuseInfo;
struct ServerCharSelectVerifiedInfo;
struct ServerCreateGuidedInfo;
struct ServerCreateLootRequest;
struct ServerCreateProjectileInfo;
struct ServerLandInfo;
struct ServerLaunchInfo;
struct ServerMissionObjectiveStateInfo;
struct ServerReplaceMissionObjectiveInfo;
struct ServerRequestSpaceScriptInfo;
struct ServerSetGroupFeelingsInfo;
struct ServerSetMissionObjectivesInfo;
struct ServerSetReputationInfo;
struct ServerSystemSwitchOutInfo;
struct ActivateCruiseInfo;
struct ActivateEquipInfo;
struct ActivateThrustersInfo;
struct FireWeaponInfo;
struct GoTradelaneInfo;
struct JettisonCargoInfo;
struct SetTargetInfo;
struct TractorObjectsInfo;
struct PayloadServerAdjustAttitude;
struct PayloadServerCfgInterfaceNotification;
struct PayloadServerSetCamera;
struct ServerDestroyObjectInfo;
struct ServerRepairObjectInfo;

// RPC_ICLIENT_API is never dllimport: no module imports a member of IClient. RPCLOCAL_API marks
// rpclocal's own exports.
#if defined(RPCLOCAL_EXPORTS) || defined(SERVER_EXPORTS) || defined(FREELANCER_EXPORTS) || defined(REMOTECLIENT_EXPORTS)
#define RPC_ICLIENT_API __declspec(dllexport)
#else
#define RPC_ICLIENT_API
#endif

#ifdef RPCLOCAL_EXPORTS
#define RPCLOCAL_API __declspec(dllexport)
#else
#define RPCLOCAL_API __declspec(dllimport)
#endif

// The player id in single player.
constexpr GameClientID LOCAL_CLIENT_ID = (GameClientID)1;

class RPC_ICLIENT_API IClient
{
public:
    // Also in IServer, for the other direction.

    virtual void SendCommonFireWeapon(GameClientID clientID, const FireWeaponInfo& info) = 0;
    virtual void SendCommonActivateEquip(GameClientID clientID, const ActivateEquipInfo& info) = 0;
    virtual void SendCommonActivateCruise(GameClientID clientID, const ActivateCruiseInfo& info) = 0;
    virtual void SendCommonActivateThrusters(GameClientID clientID, const ActivateThrustersInfo& info) = 0;
    virtual void SendCommonSetTarget(GameClientID clientID, const SetTargetInfo& info) = 0;
    virtual void SendCommonTractorObjects(GameClientID clientID, const TractorObjectsInfo& info) = 0;
    virtual void SendCommonGoTradeLane(GameClientID clientID, const GoTradelaneInfo& info) = 0;
    // Only shipID is sent. freelancer.exe reads the first two ids of the received packet.
    virtual void SendCommonStopTradeLane(GameClientID clientID, WorldObjectID shipID,
                                         WorldObjectID tradelaneRing1, WorldObjectID tradelaneRing2) = 0;
    virtual void SendCommonJettisonCargo(GameClientID clientID, const JettisonCargoInfo& info) = 0;

    // Connection.

    // Every sender ends here. RemoteClient.dll disconnects the client when packet is null;
    // Server.dll uses that.
    virtual void PushToClient(GameClientID clientID, CDAPacket* packet) = 0;
    // Both arguments come from StartupInfo.
    virtual bool Startup(unsigned int maxPlayers, unsigned int port) = 0;
    // Does nothing in rpclocal. freelancer.exe gives the id to CLoginMgr::OnConnectResponse.
    virtual void OnConnect(GameClientID clientID) = 0;

    // status is the result of PlayerDB::Login.
    virtual void SendServerLoginResponse(GameClientID clientID, const unsigned char& status) = 0;
    virtual void SendServerCharacterInfo(GameClientID clientID, const CharacterSet& characters) = 0;
    virtual void SendServerCharSelectVerified(GameClientID clientID, const ServerCharSelectVerifiedInfo& info) = 0;

    virtual void Shutdown() = 0;
    // Handles the received messages. Always 1.
    virtual int Update() = 0;
    virtual void DisconnectClient(GameClientID clientID) = 0;
    // 0 in rpclocal and for a clientID outside 1..0x80.
    virtual unsigned int GetSendQSize(GameClientID clientID) const = 0;
    virtual unsigned int GetSendQBytes(GameClientID clientID) const = 0;
    // 0.0 in rpclocal.
    virtual double GetLinkSaturation(GameClientID clientID) const = 0;

    // Player state.

    virtual void SendServerSetShipArch(GameClientID clientID, GameArchetypeID shipArchID) = 0;
    virtual void SendServerSetHullStatus(GameClientID clientID, float hullStatus) = 0;
    // The receiver copies the list.
    virtual void SendServerSetCollisionGroups(GameClientID clientID, const std::list<CollisionGroupDesc>& groups) = 0;
    virtual void SendServerSetEquipment(GameClientID clientID, const EquipDescVector& equipment) = 0;
    virtual void SendServerSetCargo(GameClientID clientID, const EquipDescVector& cargo) = 0;
    // addResult is the result of EquipDescList::AddEquipmentItem: 1 when added to an existing
    // item, 0 for a new one.
    virtual void SendServerSetAddItem(GameClientID clientID, int addResult, const EquipDesc& item) = 0;
    // removeResult is the result of EquipDescList::RemoveEquipmentItem: -1, 0 or 1.
    virtual void SendServerSetRemoveItem(GameClientID clientID, int removeResult, unsigned short itemID, int count) = 0;

    // Bases and rooms. data is a MarshalBuffer image that the packet copies.

    virtual void SendServerSetStartRoom(GameClientID clientID, UniverseBaseID baseID, BaseRoomID roomID) = 0;
    virtual void SendServerGFDestroyCharacter(GameClientID clientID, BaseRoomID roomID, unsigned int key) = 0;
    // CharacterProperties.
    virtual void SendServerGFUpdateChar(GameClientID clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFCompleteCharList(GameClientID clientID, BaseRoomID roomID) = 0;
    // ScriptBehavior.
    virtual void SendServerGFScriptBehavior(GameClientID clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFDestroyScriptBehavior(GameClientID clientID, BaseRoomID roomID, unsigned int behaviorID) = 0;
    virtual void SendServerGFCompleteScriptBehaviorList(GameClientID clientID, BaseRoomID roomID) = 0;
    // AmbientScriptProperties.
    virtual void SendServerGFUpdateAmbientScript(GameClientID clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFDestroyAmbientScript(GameClientID clientID, BaseRoomID roomID, unsigned int key) = 0;
    virtual void SendServerGFCompleteAmbientScriptList(GameClientID clientID, BaseRoomID roomID) = 0;
    virtual void SendServerGFDestroyMissionComputer(GameClientID clientID, UniverseBaseID baseID, unsigned int key) = 0;
    // MissionVendorProperties.
    virtual void SendServerGFUpdateMissionComputer(GameClientID clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFCompleteMissionComputerList(GameClientID clientID, UniverseBaseID baseID) = 0;
    // MissionVendorAcceptance.
    virtual void SendServerGFMissionVendorAcceptance(GameClientID clientID, const unsigned char* data, unsigned int size) = 0;
    // reason is an MVEmptyReason (Pub.h); only its low byte is sent.
    virtual void SendServerGFMissionVendorWhyEmpty(GameClientID clientID, unsigned int reason) = 0;
    virtual void SendServerGFDestroyNewsBroadcast(GameClientID clientID, UniverseBaseID baseID, unsigned int key) = 0;
    // NewsBroadcastProperties.
    virtual void SendServerGFUpdateNewsBroadcast(GameClientID clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFCompleteNewsBroadcastList(GameClientID clientID, UniverseBaseID baseID) = 0;

    // Space objects.

    virtual void SendServerCreateSolar(GameClientID clientID, const CSolarCreateInfo& info) = 0;
    virtual void SendServerCreateShip(GameClientID clientID, const CShipCreateInfo& info) = 0;
    virtual void SendServerCreateLoot(GameClientID clientID, const ServerCreateLootRequest& info) = 0;
    virtual void SendServerCreateMine(GameClientID clientID, const ServerCreateProjectileInfo& info) = 0;
    virtual void SendServerCreateGuided(GameClientID clientID, const ServerCreateGuidedInfo& info) = 0;
    virtual void SendServerCreateCounter(GameClientID clientID, const ServerCreateProjectileInfo& info) = 0;
    virtual void SendServerExplodeAsteroidMine(GameClientID clientID, const MineExplosion& info) = 0;
    // Nothing sends it and freelancer.exe ignores it.
    virtual void SendServerSetGuidedTarget(GameClientID clientID, WorldObjectID guidedID, WorldObjectID targetID,
                                           unsigned short targetSubObjID) = 0;
    virtual void SendCommonUpdateObject(GameClientID clientID, const CommonUpdateObjectInfo& info) = 0;
    virtual void SendServerDestroyObject(GameClientID clientID, const ServerDestroyObjectInfo& info) = 0;
    virtual void SendServerActivateObject(GameClientID clientID, const PayloadServerActivateObject& info) = 0;
    virtual void SendServerSystemSwitchOut(GameClientID clientID, const ServerSystemSwitchOutInfo& info) = 0;
    virtual void SendServerSystemSwitchIn(GameClientID clientID, const PayloadServerSystemSwitchIn& info) = 0;
    virtual void SendServerLand(GameClientID clientID, const ServerLandInfo& info) = 0;
    virtual void SendServerLaunch(GameClientID clientID, const ServerLaunchInfo& info) = 0;
    // shipID is the new ship.
    virtual void SendServerRequestCreateShipResp(GameClientID clientID, bool success, WorldObjectID shipID) = 0;
    virtual void SendServerRequestSpaceScript(GameClientID clientID, const ServerRequestSpaceScriptInfo& info) = 0;
    virtual void SendServerDamageObject(GameClientID clientID, WorldObjectID objectID, const DamageList& damage) = 0;
    virtual void SendServerItemTractored(GameClientID clientID, const PayloadServerItemTractored& info) = 0;
    virtual void SendServerUseItem(GameClientID clientID, const PayloadServerUseItem& info) = 0;
    virtual void SendServerSetReputation(GameClientID clientID, const ServerSetReputationInfo& info) = 0;
    virtual void SendServerAdjustAttitude(GameClientID clientID, const PayloadServerAdjustAttitude& info) = 0;
    // textIDs has textCount elements. captionIDs is the name line of the comm window,
    // permutationIDs the string with the order of the texts ("0, 1, 2", resources.dll
    // 19001..19011).
    virtual void SendServerSendComm(GameClientID clientID, WorldObjectID senderID, WorldObjectID receiverID,
                                    unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                    const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                    float duration, bool receiverIsOwnShip) = 0;
    virtual void SendServerSendNNMessage(GameClientID clientID, unsigned int messageID) = 0;

    // Missions.

    virtual void SendServerSetMissionMessage(GameClientID clientID, const SetMissionMessageInfo& message) = 0;
    virtual void SendServerReplaceMissionObjective(GameClientID clientID,
                                                   const ServerReplaceMissionObjectiveInfo& info) = 0;
    virtual void SendServerSetMissionObjectives(GameClientID clientID,
                                                const ServerSetMissionObjectivesInfo& info) = 0;
    virtual void SendServerSetMissionObjectiveState(GameClientID clientID,
                                                    const ServerMissionObjectiveStateInfo& info) = 0;
    // freelancer.exe passes both arguments to IServer::MissionSaveB.
    virtual void SendServerMissionSaveA(GameClientID clientID, unsigned long missionID) = 0;
    virtual void SendServerMarkObj(GameClientID clientID, WorldObjectID objectID,
                                   MarkObjMode markType) = 0;
    virtual void SendServerCfgInterfaceNotification(GameClientID clientID,
                                                    const PayloadServerCfgInterfaceNotification& info) = 0;

    // Player statistics.

    virtual void SendServerSetCash(GameClientID clientID, int cash) = 0;
    virtual void SendServerSetNumKills(GameClientID clientID, int numKills) = 0;
    virtual void SendServerSetMissionSuccesses(GameClientID clientID, int numSuccesses) = 0;
    virtual void SendServerSetMissionFailures(GameClientID clientID, int numFailures) = 0;
    // Calls Serialize and CleanUp of the hint. In single player freelancer.exe gets null for any
    // kind but LOAD_HINT_KIND_COSTUME.
    virtual void SendServerLoadHint(GameClientID clientID, CBaseHint* hint) = 0;
    virtual void SendServerSetGroupFeelings(GameClientID clientID, const ServerSetGroupFeelingsInfo& info) = 0;
    // Only the low byte of each of the last three is sent.
    virtual void SendServerRequestReturned(GameClientID clientID, WorldObjectID shipID, int requestType,
                                           int response, int extra) = 0;
    virtual void SendServerRepairObject(GameClientID clientID, const ServerRepairObjectInfo& info) = 0;
    // The meaning of flag is not known: Server.dll passes 1, freelancer.exe does not read it.
    virtual void SendServerRemoteObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
                                                   const EquipDescVector& cargo, unsigned char flag) = 0;
    virtual void SendServerObjectCargoUpdate(GameClientID clientID, WorldObjectID objectID,
                                             const EquipDesc& item) = 0;
    virtual void SendServerBurnFuse(GameClientID clientID, const ServerBurnFuseInfo& info) = 0;
    virtual void SendServerSetCamera(GameClientID clientID, const PayloadServerSetCamera& info) = 0;
    virtual void SendServerRevertCamera(GameClientID clientID) = 0;
    virtual void SendServerSetStoryCue(GameClientID clientID, const unsigned int& cueID) = 0;

    // Byte blocks.

    // Borrows data.
    virtual void SendCommonSetWeaponGroup(GameClientID clientID, const unsigned char* data, unsigned int size) = 0;
    // Takes over data.
    virtual void SendCommonSetVisitedState(GameClientID clientID, unsigned char* data, unsigned int size) = 0;
    // Copies data.
    virtual void SendCommonRequestBestPath(GameClientID clientID, const unsigned char* data, unsigned int size) = 0;
    // Copies data.
    virtual void SendCommonRequestPlayerStats(GameClientID clientID, const unsigned char* data, unsigned int size) = 0;
    // buttons are PopUpButton bits.
    virtual void SendCommonPopUpDialog(GameClientID clientID, const FmtStr& title, const FmtStr& text,
                                       unsigned int buttons) = 0;
    // Takes over data.
    virtual void SendCommonRequestGroupPositions(GameClientID clientID, unsigned char* data, unsigned int size) = 0;
    // Takes over data.
    virtual void SendCommonSetMissionLog(GameClientID clientID, unsigned char* data, unsigned int size) = 0;
    // Takes over data.
    virtual void SendCommonSetInterfaceState(GameClientID clientID, unsigned char* data, unsigned int size) = 0;
    // Takes over data.
    virtual void SendCommonRequestRankLevel(GameClientID clientID, unsigned char* data, unsigned int size) = 0;

    virtual void SendServerSetDirective(GameClientID clientID, const PayloadServerSetDirective& info) = 0;

    // PLAYER_TRADE: named after the method of IServerImpl that sends the same message.

    virtual void SendCommonPlayerTradeInitiateTrade(GameClientID clientID, WorldObjectID shipID) = 0;
    virtual void SendCommonPlayerTradeTerminateTrade(GameClientID clientID, int reason) = 0;
    virtual void SendCommonPlayerTradeAcceptTrade(GameClientID clientID, WorldObjectID shipID, bool accepted) = 0;
    virtual void SendCommonPlayerTradeSetTradeMoney(GameClientID clientID, WorldObjectID shipID, unsigned long money) = 0;
    virtual void SendCommonPlayerTradeAddTradeEquip(GameClientID clientID, WorldObjectID shipID, const EquipDesc& item) = 0;
    virtual void SendCommonPlayerTradeDelTradeEquip(GameClientID clientID, WorldObjectID shipID, const EquipDesc& item) = 0;
    virtual void SendCommonPlayerTradeRequestTrade(GameClientID clientID, WorldObjectID shipID) = 0;
    virtual void SendCommonPlayerTradeStopTradeRequest(GameClientID clientID, WorldObjectID shipID) = 0;

    virtual void SendServerScanNotify(GameClientID clientID, WorldObjectID scannerID, TradeGoodID goodID) = 0;

    // PLAYERLIST.

    // alreadyPresent is true when a present player is listed to a newcomer, false when the
    // newcomer is announced.
    virtual void SendServerPlayerListAdd(GameClientID clientID, const wchar_t* name, GameClientID playerID,
                                         bool alreadyPresent) = 0;
    virtual void SendServerPlayerListRemove(GameClientID clientID, GameClientID playerID) = 0;
    virtual void SendServerPlayerListClear(GameClientID clientID) = 0;

    // MISCOBJUPDATE.

    virtual void SendServerMiscObjUpdateObjectGroup(GameClientID clientID, WorldObjectID objectID, PlayerGroupID groupID) = 0;
    // PlayerData's GroupMissionID and GroupMissionSetBy.
    virtual void SendServerMiscObjUpdateMission(GameClientID clientID, ContentControllerID missionID, GameClientID missionSetBy) = 0;
    // The message of the day.
    virtual void SendServerMiscObjUpdateMotd(GameClientID clientID, const std::wstring& motd) = 0;
    virtual void SendServerMiscObjUpdateAffiliation(GameClientID clientID, WorldObjectID objectID,
                                                    ReputationGroupID affiliation) = 0;
    // rank is sent as a word.
    virtual void SendServerMiscObjUpdateRank(GameClientID clientID, GameClientID playerID, int rank) = 0;
    virtual void SendServerMiscObjUpdatePlayerGroup(GameClientID clientID, GameClientID playerID, PlayerGroupID groupID) = 0;
    virtual void SendServerMiscObjUpdateSystem(GameClientID clientID, GameClientID playerID, StarSystemID systemID) = 0;
    virtual void SendServerMiscObjUpdateFormation(GameClientID clientID, const std::vector<WorldObjectID>& memberIDs) = 0;

    virtual void SendServerFormationUpdate(GameClientID clientID, WorldObjectID leaderID, const Vector& offset) = 0;
    // The fields of pub::Audio::Tryptich; flag is its PlayOnce.
    virtual void SendServerSetMusic(GameClientID clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                                    unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                                    float fade) = 0;
    virtual void SendServerCancelMusic(GameClientID clientID) = 0;
    virtual void SendServerPlaySoundEffect(GameClientID clientID, unsigned int soundID) = 0;
    // Writes the packet statistics to a CSV file.
    virtual void DumpPacketStats(const char* name) = 0;
    // Decomp-only. Fills everything but Size and ClientID. false for a client without a network
    // connection.
    virtual bool GetConnection(GameClientID /*clientID*/, DecompConnectionInfo& /*info*/) { return false; }
};

// rpclocal and freelancer.exe implement it in the same object as IClient.
class IChatClient
{
public:
    // The packet goes to the client in the low word of targetID. data is copied only when it and
    // size are not 0.
    virtual void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data) = 0;
};

// Exported by rpclocal.dll and by freelancer.exe.
extern "C" {
#if !defined(REMOTESERVER_EXPORTS)
    __declspec(dllexport) IClient* GetClientInterface();
#endif
}
