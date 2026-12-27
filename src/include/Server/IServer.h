// IServer (the server interface), IChatServer, the two functions that return them and the three
// chat hooks.
//
// Separate from Pub.h, because the MFC code of FLServer.exe cannot include Object.h (both have a
// CObject). Nothing with Object.h may be included here.
//
// Retail: Server.dll, interface IServer.

#pragma once

#include "Exports.h"
#include "IServerTypes.h"
#include <list>

// The server interface. The client's calls carry the session id; rpclocal does not send it,
// because it is always the same in single player. Its position differs: GoTradelane has it first,
// PlayerLaunch last.
namespace pub
{
namespace Controller
{
enum MissionOfferKind : unsigned;  // Controller.h
}
}
enum RequestEventType : int;  // Common/IObjInspectImpl.h

struct IServer
{
    virtual void FireWeapon(GameClientID playerID, const FireWeaponInfo& info) = 0;

    virtual void ActivateEquip(GameClientID playerID, const ActivateEquipInfo& info) = 0;

    virtual void ActivateCruise(GameClientID playerID, const ActivateCruiseInfo& info) = 0;

    virtual void ActivateThrusters(GameClientID playerID, const ActivateThrustersInfo& info) = 0;

    virtual void SetTarget(GameClientID playerID, const SetTargetInfo& info) = 0;

    virtual void TractorObjects(GameClientID playerID, const TractorObjectsInfo& info) = 0;

    virtual void GoTradelane(GameClientID playerID, const GoTradelaneInfo& info) = 0;

    // The first argument is the session id. The rings are the entrance and the exit.
    virtual void StopTradelane(GameClientID sessionID, WorldObjectID shipID, WorldObjectID tradelaneRing1, WorldObjectID tradelaneRing2) = 0;

    virtual void JettisonCargo(GameClientID playerID, const JettisonCargoInfo& info) = 0;

    virtual bool Startup(const StartupInfo& info) = 0;

    virtual void Shutdown() = 0;

    // Handles the packets of the client interface. ElapseTime moves the world.
    virtual void Update() = 0;

    // Moves the world by dt seconds, then runs heartbeats and timers.
    virtual void ElapseTime(float dt) = 0;

    // password can be null.
    virtual void Connect(const char* serverName, const wchar_t* password) = 0;

    // The player leaves the room and the base before the logout.
    virtual void DisConnect(GameClientID sessionID, FLConnection type) = 0;

    // Sends the message of the day.
    virtual void OnConnect(GameClientID sessionID) = 0;

    virtual void Login(const LoginInfo& info, GameClientID sessionID) = 0;

    // sendEmpty asks for an empty list, as the answer to a failed creation.
    virtual void CharacterInfoReq(GameClientID sessionID, bool sendEmpty) = 0;

    virtual void CharacterSelect(const CharacterID& charID, GameClientID sessionID) = 0;

    virtual void NewCharacterInfoReq(GameClientID sessionID) = 0;

    virtual void CreateNewCharacter(const CreateCharacterInfo& info, GameClientID sessionID) = 0;

    virtual void DestroyCharacter(const CharacterID& charID, GameClientID sessionID) = 0;

    virtual void CharacterSkipAutosave(GameClientID sessionID) = 0;

    virtual void ReqShipArch(GameArchetypeID archID, GameClientID sessionID) = 0;

    virtual void ReqHullStatus(float hullStatus, GameClientID sessionID) = 0;

    virtual void ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, GameClientID sessionID) = 0;

    virtual void ReqEquipment(const EquipDescList& equipment, GameClientID sessionID) = 0;

    virtual void ReqCargo(const EquipDescList& cargo, GameClientID sessionID) = 0;

    virtual void ReqAddItem(GameArchetypeID archID, const char* hardpoint, int count, float health, bool mounted, GameClientID sessionID) = 0;

    virtual void ReqRemoveItem(unsigned short equipID, int count, GameClientID sessionID) = 0;

    virtual void ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, bool mounted, GameClientID sessionID) = 0;

    virtual void ReqSetCash(int cash, GameClientID sessionID) = 0;

    virtual void ReqChangeCash(int delta, GameClientID sessionID) = 0;

    virtual void BaseEnter(UniverseBaseID baseID, GameClientID sessionID) = 0;

    virtual void BaseExit(UniverseBaseID baseID, GameClientID sessionID) = 0;

    virtual void LocationEnter(BaseRoomID locationID, GameClientID sessionID) = 0;

    virtual void LocationExit(BaseRoomID locationID, GameClientID sessionID) = 0;

    virtual void BaseInfoRequest(UniverseBaseID baseID, GameClientID sessionID, bool full) = 0;

    virtual void LocationInfoRequest(BaseRoomID locationID, GameClientID sessionID, bool full) = 0;

    virtual void GFObjSelect(unsigned int characterID, GameClientID sessionID) = 0;

    virtual void GFGoodVaporized(const GFGoodVaporizedInfo& info, GameClientID sessionID) = 0;

    // offerKind tells what offerID is.
    virtual void MissionResponse(unsigned int offerID, pub::Controller::MissionOfferKind offerKind, bool accepted, GameClientID sessionID) = 0;

    virtual void TradeResponse(const unsigned char* data, int size, GameClientID sessionID) = 0;

    virtual void GFGoodBuy(const GFGoodBuyInfo& info, GameClientID sessionID) = 0;

    virtual void GFGoodSell(const GFGoodSellInfo& info, GameClientID sessionID) = 0;

    // shipObjectID must belong to the player of sessionID.
    virtual void SystemSwitchOutComplete(WorldObjectID shipObjectID, GameClientID sessionID) = 0;

    virtual void PlayerLaunch(WorldObjectID shipID, GameClientID sessionID) = 0;

    // Neither argument is a session id.
    virtual void LaunchComplete(WorldObjectID baseObjID, WorldObjectID objectID) = 0;

    // Neither argument is a session id.
    virtual void JumpInComplete(StarSystemID systemID, WorldObjectID objectID) = 0;

    // None of the arguments is a session id.
    virtual void Hail(WorldObjectID shipID, WorldObjectID targetID, StarSystemID systemID) = 0;

    virtual void SPObjUpdate(const SPObjUpdateInfo& info, GameClientID sessionID) = 0;

    virtual void SPMunitionCollision(const SPMunitionCollisionInfo& info, GameClientID sessionID) = 0;

    virtual void SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, GameClientID sessionID) = 0;

    virtual void SPObjCollision(const SPObjCollisionInfo& info, GameClientID sessionID) = 0;

    virtual void SPRequestUseItem(const SPUseItem& info, GameClientID sessionID) = 0;

    virtual void SPRequestInvincibility(WorldObjectID shipID, bool invincible, InvincibilityReason reason, GameClientID sessionID) = 0;

    virtual void SaveGame(const CharacterID& charID, const wchar_t* description, GameClientID sessionID) = 0;

    // The first argument is the session id.
    virtual void MissionSaveB(GameClientID sessionID, unsigned long missionID) = 0;

    // From the network noTimeout is true only for a flag byte of 1.
    virtual void RequestEvent(RequestEventType eventType, WorldObjectID objectID, WorldObjectID targetID, WorldObjectID secondID, bool noTimeout, GameClientID sessionID) = 0;

    // The packet has the low byte of unusedValue; nothing reads it.
    virtual void RequestCancel(RequestEventType eventType, WorldObjectID objectID, WorldObjectID targetID,
                               unsigned long unusedValue, GameClientID sessionID) = 0;

    virtual void MineAsteroid(StarSystemID systemID, const Vector& position, GameArchetypeID lootID, GameArchetypeID secondaryLoot, unsigned int quantity, GameClientID sessionID) = 0;

    virtual void CommComplete(WorldObjectID speakerID, WorldObjectID listenerID, unsigned int lastTextID,
                              CommResult result) = 0;

    // Reserves a ship id for PlayerLaunch; an id that is still reserved is used again.
    virtual void RequestCreateShip(GameClientID sessionID) = 0;

    virtual void SPScanCargo(const WorldObjectID& scannerID, const WorldObjectID& targetID, GameClientID sessionID) = 0;

    virtual void SetManeuver(GameClientID sessionID, const SetManeuverInfo& info) = 0;

    virtual void InterfaceItemUsed(GameClientID sessionID, unsigned int itemID) = 0;

    virtual void AbortMission(GameClientID sessionID, unsigned int missionType) = 0;

    virtual void RTCDone(GameClientID sessionID, unsigned int rtcID) = 0;

    virtual void SetWeaponGroup(GameClientID sessionID, unsigned char* data, int size) = 0;

    virtual void SetVisitedState(GameClientID sessionID, unsigned char* data, int size) = 0;

    virtual void RequestBestPath(GameClientID sessionID, unsigned char* data, int size) = 0;

    virtual void RequestPlayerStats(GameClientID sessionID, unsigned char* data, int size) = 0;

    // The button that closes a dialog; POP_UP_BUTTON_LATER also when another panel closes it.
    virtual void PopUpDialog(GameClientID sessionID, PopUpButton button) = 0;

    virtual void RequestGroupPositions(GameClientID sessionID, unsigned char* data, int size) = 0;

    virtual void SetMissionLog(GameClientID sessionID, unsigned char* data, int size) = 0;

    virtual void SetInterfaceState(GameClientID sessionID, unsigned char* data, int size) = 0;

    virtual void RequestRankLevel(GameClientID sessionID, unsigned char* data, int size) = 0;

    virtual void InitiateTrade(GameClientID sessionID, GameClientID targetSessionID) = 0;

    virtual void TerminateTrade(GameClientID sessionID, TradeEndReason reason) = 0;

    virtual void AcceptTrade(GameClientID sessionID, bool accepted) = 0;

    virtual void SetTradeMoney(GameClientID sessionID, unsigned long money) = 0;

    virtual void AddTradeEquip(GameClientID sessionID, const EquipDesc& equip) = 0;

    virtual void DelTradeEquip(GameClientID sessionID, const EquipDesc& equip) = 0;

    virtual void RequestTrade(GameClientID sessionID, GameClientID targetSessionID) = 0;

    virtual void StopTradeRequest(GameClientID sessionID) = 0;

    virtual void ReqDifficultyScale(float scale, GameClientID sessionID) = 0;

    virtual unsigned int GetServerID() const = 0;

    virtual const char* GetServerSig() const = 0;

    virtual void DumpPacketStats(const char* name) = 0;

    // The second argument is the session id.
    virtual void Dock(const UniverseBaseID& baseID, const GameClientID& sessionID) = 0;
};

// The chat interface. IServerImpl implements it too.
class IChatServer
{
public:
    // data is a BinaryRDL buffer of size bytes. systemID is NO_CHAT_SYSTEM_ID for a message
    // without a star system.
    virtual void SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, StarSystemID systemID) = 0;
};

// Called by SubmitChat with the text of a chat message. null until a host such as FLServer.exe
// sets them.
// retail: g_pPrivateChatHook
extern SERVER_API void (__cdecl* g_PrivateChatHook)(wchar_t* text, GameClientID playerID);
// retail: g_pSystemChatHook
extern SERVER_API void (__cdecl* g_SystemChatHook)(wchar_t* text, StarSystemID systemID);
// retail: g_pUniverseChatHook
extern SERVER_API void (__cdecl* g_UniverseChatHook)(wchar_t* text, GameClientID playerID);

extern "C" {
    SERVER_API IServer* __cdecl GetServerInterface();
    SERVER_API void* __cdecl GetChatServerInterface();
}
