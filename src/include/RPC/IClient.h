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
constexpr unsigned int LOCAL_CLIENT_ID = 1;

class RPC_ICLIENT_API IClient
{
public:
    // Also in IServer, for the other direction.

    virtual void SendCommonFireWeapon(unsigned int clientID, const FireWeaponInfo& info) = 0;
    virtual void SendCommonActivateEquip(unsigned int clientID, const ActivateEquipInfo& info) = 0;
    virtual void SendCommonActivateCruise(unsigned int clientID, const ActivateCruiseInfo& info) = 0;
    virtual void SendCommonActivateThrusters(unsigned int clientID, const ActivateThrustersInfo& info) = 0;
    virtual void SendCommonSetTarget(unsigned int clientID, const SetTargetInfo& info) = 0;
    virtual void SendCommonTractorObjects(unsigned int clientID, const TractorObjectsInfo& info) = 0;
    virtual void SendCommonGoTradeLane(unsigned int clientID, const GoTradelaneInfo& info) = 0;
    // Only shipID is sent. freelancer.exe reads the first two ids of the received packet.
    virtual void SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                         unsigned int tradelaneRing1, unsigned int tradelaneRing2) = 0;
    virtual void SendCommonJettisonCargo(unsigned int clientID, const JettisonCargoInfo& info) = 0;

    // Connection.

    // Every sender ends here. RemoteClient.dll disconnects the client when packet is null;
    // Server.dll uses that.
    virtual void PushToClient(unsigned int clientID, CDAPacket* packet) = 0;
    // Both arguments come from StartupInfo.
    virtual bool Startup(unsigned int maxPlayers, unsigned int port) = 0;
    // Does nothing in rpclocal. freelancer.exe gives the id to CLoginMgr::OnConnectResponse.
    virtual void OnConnect(unsigned int clientID) = 0;

    // status is the result of PlayerDB::Login.
    virtual void SendServerLoginResponse(unsigned int clientID, const unsigned char& status) = 0;
    virtual void SendServerCharacterInfo(unsigned int clientID, const CharacterSet& characters) = 0;
    virtual void SendServerCharSelectVerified(unsigned int clientID, const ServerCharSelectVerifiedInfo& info) = 0;

    virtual void Shutdown() = 0;
    // Handles the received messages. Always 1.
    virtual int Update() = 0;
    virtual void DisconnectClient(unsigned int clientID) = 0;
    // 0 in rpclocal and for a clientID outside 1..0x80.
    virtual unsigned int GetSendQSize(unsigned int clientID) const = 0;
    virtual unsigned int GetSendQBytes(unsigned int clientID) const = 0;
    // 0.0 in rpclocal.
    virtual double GetLinkSaturation(unsigned int clientID) const = 0;

    // Player state.

    virtual void SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID) = 0;
    virtual void SendServerSetHullStatus(unsigned int clientID, float hullStatus) = 0;
    // The receiver copies the list.
    virtual void SendServerSetCollisionGroups(unsigned int clientID, const std::list<CollisionGroupDesc>& groups) = 0;
    virtual void SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) = 0;
    virtual void SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) = 0;
    // addResult is the result of EquipDescList::AddEquipmentItem: 1 when added to an existing
    // item, 0 for a new one.
    virtual void SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item) = 0;
    // removeResult is the result of EquipDescList::RemoveEquipmentItem: -1, 0 or 1.
    virtual void SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID, int count) = 0;

    // Bases and rooms. data is a MarshalBuffer image that the packet copies.

    virtual void SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) = 0;
    virtual void SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) = 0;
    // CharacterProperties.
    virtual void SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) = 0;
    // ScriptBehavior.
    virtual void SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID, unsigned int behaviorID) = 0;
    virtual void SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) = 0;
    // AmbientScriptProperties.
    virtual void SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) = 0;
    virtual void SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) = 0;
    virtual void SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) = 0;
    // MissionVendorProperties.
    virtual void SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) = 0;
    // MissionVendorAcceptance.
    virtual void SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // reason is an MVEmptyReason (Pub.h); only its low byte is sent.
    virtual void SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) = 0;
    virtual void SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) = 0;
    // NewsBroadcastProperties.
    virtual void SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    virtual void SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) = 0;

    // Space objects.

    virtual void SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info) = 0;
    virtual void SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info) = 0;
    virtual void SendServerCreateLoot(unsigned int clientID, const ServerCreateLootRequest& info) = 0;
    virtual void SendServerCreateMine(unsigned int clientID, const ServerCreateProjectileInfo& info) = 0;
    virtual void SendServerCreateGuided(unsigned int clientID, const ServerCreateGuidedInfo& info) = 0;
    virtual void SendServerCreateCounter(unsigned int clientID, const ServerCreateProjectileInfo& info) = 0;
    virtual void SendServerExplodeAsteroidMine(unsigned int clientID, const MineExplosion& info) = 0;
    // Nothing sends it and freelancer.exe ignores it.
    virtual void SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                           unsigned short targetSubObjID) = 0;
    virtual void SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) = 0;
    virtual void SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) = 0;
    virtual void SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) = 0;
    virtual void SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) = 0;
    virtual void SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info) = 0;
    virtual void SendServerLand(unsigned int clientID, const ServerLandInfo& info) = 0;
    virtual void SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info) = 0;
    // shipID is the new ship.
    virtual void SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) = 0;
    virtual void SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info) = 0;
    virtual void SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) = 0;
    virtual void SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info) = 0;
    virtual void SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) = 0;
    virtual void SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info) = 0;
    virtual void SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) = 0;
    // textIDs has textCount elements. captionIDs is the name line of the comm window,
    // permutationIDs the string with the order of the texts ("0, 1, 2", resources.dll
    // 19001..19011).
    virtual void SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                                    unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                    const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                    float duration, bool receiverIsOwnShip) = 0;
    virtual void SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) = 0;

    // Missions.

    virtual void SendServerSetMissionMessage(unsigned int clientID, const SetMissionMessageInfo& message) = 0;
    virtual void SendServerReplaceMissionObjective(unsigned int clientID,
                                                   const ServerReplaceMissionObjectiveInfo& info) = 0;
    virtual void SendServerSetMissionObjectives(unsigned int clientID,
                                                const ServerSetMissionObjectivesInfo& info) = 0;
    virtual void SendServerSetMissionObjectiveState(unsigned int clientID,
                                                    const ServerMissionObjectiveStateInfo& info) = 0;
    // freelancer.exe passes both arguments to IServer::MissionSaveB.
    virtual void SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) = 0;
    virtual void SendServerMarkObj(unsigned int clientID, unsigned int objectID,
                                   MarkObjMode markType) = 0;
    virtual void SendServerCfgInterfaceNotification(unsigned int clientID,
                                                    const PayloadServerCfgInterfaceNotification& info) = 0;

    // Player statistics.

    virtual void SendServerSetCash(unsigned int clientID, int cash) = 0;
    virtual void SendServerSetNumKills(unsigned int clientID, int numKills) = 0;
    virtual void SendServerSetMissionSuccesses(unsigned int clientID, int numSuccesses) = 0;
    virtual void SendServerSetMissionFailures(unsigned int clientID, int numFailures) = 0;
    // Calls Serialize and CleanUp of the hint. In single player freelancer.exe gets null for any
    // kind but LOAD_HINT_KIND_COSTUME.
    virtual void SendServerLoadHint(unsigned int clientID, CBaseHint* hint) = 0;
    virtual void SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info) = 0;
    // Only the low byte of each of the last three is sent.
    virtual void SendServerRequestReturned(unsigned int clientID, unsigned int shipID, int requestType,
                                           int response, int extra) = 0;
    virtual void SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) = 0;
    // The meaning of flag is not known: Server.dll passes 1, freelancer.exe does not read it.
    virtual void SendServerRemoteObjectCargoUpdate(unsigned int clientID, unsigned int objectID,
                                                   const EquipDescVector& cargo, unsigned char flag) = 0;
    virtual void SendServerObjectCargoUpdate(unsigned int clientID, unsigned int objectID,
                                             const EquipDesc& item) = 0;
    virtual void SendServerBurnFuse(unsigned int clientID, const ServerBurnFuseInfo& info) = 0;
    virtual void SendServerSetCamera(unsigned int clientID, const PayloadServerSetCamera& info) = 0;
    virtual void SendServerRevertCamera(unsigned int clientID) = 0;
    virtual void SendServerSetStoryCue(unsigned int clientID, const unsigned int& cueID) = 0;

    // Byte blocks.

    // Borrows data.
    virtual void SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // Takes over data.
    virtual void SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) = 0;
    // Copies data.
    virtual void SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // Copies data.
    virtual void SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // buttons are PopUpButton bits.
    virtual void SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                                       unsigned int buttons) = 0;
    // Takes over data.
    virtual void SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) = 0;
    // Takes over data.
    virtual void SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) = 0;
    // Takes over data.
    virtual void SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) = 0;
    // Takes over data.
    virtual void SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) = 0;

    virtual void SendServerSetDirective(unsigned int clientID, const PayloadServerSetDirective& info) = 0;

    // PLAYER_TRADE: named after the method of IServerImpl that sends the same message.

    virtual void SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) = 0;
    virtual void SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) = 0;
    virtual void SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) = 0;
    virtual void SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID, unsigned long money) = 0;
    virtual void SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) = 0;
    virtual void SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) = 0;
    virtual void SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) = 0;
    virtual void SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) = 0;

    virtual void SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) = 0;

    // PLAYERLIST.

    // alreadyPresent is true when a present player is listed to a newcomer, false when the
    // newcomer is announced.
    virtual void SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                         bool alreadyPresent) = 0;
    virtual void SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) = 0;
    virtual void SendServerPlayerListClear(unsigned int clientID) = 0;

    // MISCOBJUPDATE.

    virtual void SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID, unsigned int groupID) = 0;
    // PlayerData's GroupMissionID and GroupMissionSetBy.
    virtual void SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID, unsigned int missionSetBy) = 0;
    // The message of the day.
    virtual void SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) = 0;
    virtual void SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                                    unsigned int affiliation) = 0;
    // rank is sent as a word.
    virtual void SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) = 0;
    virtual void SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID, unsigned int groupID) = 0;
    virtual void SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID, StarSystemID systemID) = 0;
    virtual void SendServerMiscObjUpdateFormation(unsigned int clientID, const std::vector<unsigned int>& memberIDs) = 0;

    virtual void SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset) = 0;
    // The fields of pub::Audio::Tryptich; flag is its PlayOnce.
    virtual void SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                                    unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                                    float fade) = 0;
    virtual void SendServerCancelMusic(unsigned int clientID) = 0;
    virtual void SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) = 0;
    // Writes the packet statistics to a CSV file.
    virtual void DumpPacketStats(const char* name) = 0;
    // Decomp-only. Fills everything but Size and ClientID. false for a client without a network
    // connection.
    virtual bool GetConnection(unsigned int /*clientID*/, DecompConnectionInfo& /*info*/) { return false; }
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
