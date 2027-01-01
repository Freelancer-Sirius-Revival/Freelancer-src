// Server.dll's implementation of IServer and IChatServer and its instance g_Server, for
// FLServer.exe and RemoteClient.dll.
//
// RPC/IServerImpl.h declares another class with the same name for rpclocal and RemoteServer:
// never include both. Do not include Pub.h or Object.h here (MFC callers).
//
// Retail: Server.dll, class IServerImpl.

#pragma once

#include "IServer.h"
#include "IServerTypes.h"
#include <list>

// RemoteClient.dll exports the inline members and tables too. Data and functions use SERVER_API.
#if defined(SERVER_EXPORTS) || defined(REMOTECLIENT_EXPORTS)
#define SERVER_ISERVERIMPL_API __declspec(dllexport)
#else
#define SERVER_ISERVERIMPL_API __declspec(dllimport)
#endif

// IServer and IChatServer are not exported.
#pragma warning(push)
#pragma warning(disable : 4275)

// The functions are in IServerImpl.cpp, IServerS.cpp and FLChatServer.cpp of src/Game/Server.
//
// Clients call most of them with their packets (RemoteClient/FLServerPacketHandler.cpp). No value of
// a client is trusted. The checks are in
//   ClientCallChecks.cpp   the sender, for functions without a session parameter (LaunchComplete,
//                          JumpInComplete, Hail), and the base of BaseEnter and BaseExit
//   the function itself    the session and the owner of the object
//   AntiCheat.cpp          movement, hits, mining, purchases and trades; the function calls it
struct SERVER_ISERVERIMPL_API IServerImpl : public IServer, public IChatServer
{
public:
    // called by clients
    void FireWeapon(GameClientID playerID, const FireWeaponInfo& info) override;
    void ActivateEquip(GameClientID playerID, const ActivateEquipInfo& info) override;
    void ActivateCruise(GameClientID playerID, const ActivateCruiseInfo& info) override;
    void ActivateThrusters(GameClientID playerID, const ActivateThrustersInfo& info) override;
    void SetTarget(GameClientID playerID, const SetTargetInfo& info) override;
    void TractorObjects(GameClientID playerID, const TractorObjectsInfo& info) override;
    void GoTradelane(GameClientID playerID, const GoTradelaneInfo& info) override;
    void StopTradelane(GameClientID sessionID, WorldObjectID shipID, WorldObjectID tradelaneRing1, WorldObjectID tradelaneRing2) override;
    void JettisonCargo(GameClientID playerID, const JettisonCargoInfo& info) override;
    // not called by clients
    bool Startup(const StartupInfo& info) override;
    void Shutdown() override;
    void Update() override;
    void ElapseTime(float dt) override;
    void Connect(const char* serverName, const wchar_t* password) override;
    void DisConnect(GameClientID sessionID, FLConnection type) override;
    void OnConnect(GameClientID sessionID) override;

    // called by clients
    void Login(const LoginInfo& info, GameClientID sessionID) override;
    void CharacterInfoReq(GameClientID sessionID, bool sendEmpty) override;
    void CharacterSelect(const CharacterID& charID, GameClientID sessionID) override;
    void NewCharacterInfoReq(GameClientID sessionID) override;
    void CreateNewCharacter(const CreateCharacterInfo& info, GameClientID sessionID) override;
    void DestroyCharacter(const CharacterID& charID, GameClientID sessionID) override;
    void CharacterSkipAutosave(GameClientID sessionID) override;
    void ReqShipArch(GameArchetypeID archID, GameClientID sessionID) override;
    void ReqHullStatus(float hullStatus, GameClientID sessionID) override;
    void ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, GameClientID sessionID) override;
    void ReqEquipment(const EquipDescList& equipment, GameClientID sessionID) override;
    void ReqCargo(const EquipDescList& cargo, GameClientID sessionID) override;
    void ReqAddItem(GameArchetypeID archID, const char* hardpoint, int count, float health, bool mounted, GameClientID sessionID) override;
    void ReqRemoveItem(unsigned short equipID, int count, GameClientID sessionID) override;
    void ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, bool mounted, GameClientID sessionID) override;
    void ReqSetCash(int cash, GameClientID sessionID) override;
    void ReqChangeCash(int delta, GameClientID sessionID) override;
    void BaseEnter(UniverseBaseID baseID, GameClientID sessionID) override;
    void BaseExit(UniverseBaseID baseID, GameClientID sessionID) override;
    void LocationEnter(BaseRoomID locationID, GameClientID sessionID) override;
    void LocationExit(BaseRoomID locationID, GameClientID sessionID) override;
    void BaseInfoRequest(UniverseBaseID baseID, GameClientID sessionID, bool full) override;
    void LocationInfoRequest(BaseRoomID locationID, GameClientID sessionID, bool full) override;
    void GFObjSelect(unsigned int characterID, GameClientID sessionID) override;
    void GFGoodVaporized(const GFGoodVaporizedInfo& info, GameClientID sessionID) override;
    void MissionResponse(unsigned int offerID, pub::Controller::MissionOfferKind offerKind, bool accepted, GameClientID sessionID) override;
    void TradeResponse(const unsigned char* data, int size, GameClientID sessionID) override;
    void GFGoodBuy(const GFGoodBuyInfo& info, GameClientID sessionID) override;
    void GFGoodSell(const GFGoodSellInfo& info, GameClientID sessionID) override;
    void SystemSwitchOutComplete(WorldObjectID shipObjectID, GameClientID sessionID) override;
    void PlayerLaunch(WorldObjectID shipID, GameClientID sessionID) override;
    void LaunchComplete(WorldObjectID baseObjID, WorldObjectID objectID) override;
    void JumpInComplete(StarSystemID systemID, WorldObjectID objectID) override;
    void Hail(WorldObjectID shipID, WorldObjectID targetID, StarSystemID systemID) override;
    void SPObjUpdate(const SPObjUpdateInfo& info, GameClientID sessionID) override;
    void SPMunitionCollision(const SPMunitionCollisionInfo& info, GameClientID sessionID) override;
    void SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, GameClientID sessionID) override;
    void SPObjCollision(const SPObjCollisionInfo& info, GameClientID sessionID) override;
    void SPRequestUseItem(const SPUseItem& info, GameClientID sessionID) override;
    void SPRequestInvincibility(WorldObjectID shipID, bool invincible, InvincibilityReason reason, GameClientID sessionID) override;
    void SaveGame(const CharacterID& charID, const wchar_t* description, GameClientID sessionID) override;
    void MissionSaveB(GameClientID sessionID, unsigned long missionID) override;
    void RequestEvent(RequestEventType eventType, WorldObjectID objectID, WorldObjectID targetID, WorldObjectID secondID, bool noTimeout, GameClientID sessionID) override;
    void RequestCancel(RequestEventType eventType, WorldObjectID objectID, WorldObjectID targetID,
                       unsigned long unusedValue, GameClientID sessionID) override;
    void MineAsteroid(StarSystemID systemID, const Vector& position, GameArchetypeID lootID, GameArchetypeID secondaryLoot, unsigned int quantity, GameClientID sessionID) override;
    void CommComplete(WorldObjectID speakerID, WorldObjectID listenerID, VoiceLineID lastTextID,
                      CommResult result) override;
    void RequestCreateShip(GameClientID sessionID) override;
    void SPScanCargo(const WorldObjectID& scannerID, const WorldObjectID& targetID, GameClientID sessionID) override;
    void SetManeuver(GameClientID sessionID, const SetManeuverInfo& info) override;
    void InterfaceItemUsed(GameClientID sessionID, unsigned int itemID) override;
    void AbortMission(GameClientID sessionID, unsigned int missionType) override;
    void RTCDone(GameClientID sessionID, unsigned int rtcID) override;
    void SetWeaponGroup(GameClientID sessionID, unsigned char* data, int size) override;
    void SetVisitedState(GameClientID sessionID, unsigned char* data, int size) override;
    void RequestBestPath(GameClientID sessionID, unsigned char* data, int size) override;
    void RequestPlayerStats(GameClientID sessionID, unsigned char* data, int size) override;
    void PopUpDialog(GameClientID sessionID, PopUpButton button) override;
    void RequestGroupPositions(GameClientID sessionID, unsigned char* data, int size) override;
    void SetMissionLog(GameClientID sessionID, unsigned char* data, int size) override;
    void SetInterfaceState(GameClientID sessionID, unsigned char* data, int size) override;
    void RequestRankLevel(GameClientID sessionID, unsigned char* data, int size) override;
    void InitiateTrade(GameClientID sessionID, GameClientID targetSessionID) override;
    void TerminateTrade(GameClientID sessionID, TradeEndReason reason) override;
    void AcceptTrade(GameClientID sessionID, bool accepted) override;
    void SetTradeMoney(GameClientID sessionID, unsigned long money) override;
    void AddTradeEquip(GameClientID sessionID, const EquipDesc& equip) override;
    void DelTradeEquip(GameClientID sessionID, const EquipDesc& equip) override;
    void RequestTrade(GameClientID sessionID, GameClientID targetSessionID) override;
    void StopTradeRequest(GameClientID sessionID) override;
    void ReqDifficultyScale(float scale, GameClientID sessionID) override;
    // not called by clients
    unsigned int GetServerID() const override;
    const char* GetServerSig() const override;
    void DumpPacketStats(const char* name) override;
    // called by clients
    void Dock(const UniverseBaseID& baseID, const GameClientID& sessionID) override;

    // Does nothing.
    virtual void PushToServer(CDAPacket* packet);

    // The packets of a chat client and the windows of FLServer. The sender comes from the connection.
    void SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, StarSystemID systemID) override;

    // Copies the counters and counts the active players.
    void GetServerStats(ServerStats& outStats);
};

#pragma warning(pop)

extern "C" SERVER_API IServerImpl g_Server;  // retail: Server
