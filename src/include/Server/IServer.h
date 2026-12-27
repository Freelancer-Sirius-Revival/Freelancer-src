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
    virtual void FireWeapon(unsigned int playerID, const FireWeaponInfo& info) = 0;

    virtual void ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) = 0;

    virtual void ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) = 0;

    virtual void ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) = 0;

    virtual void SetTarget(unsigned int playerID, const SetTargetInfo& info) = 0;

    virtual void TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) = 0;

    virtual void GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) = 0;

    // The first argument is the session id. The rings are the entrance and the exit.
    virtual void StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2) = 0;

    virtual void JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) = 0;

    virtual bool Startup(const StartupInfo& info) = 0;

    virtual void Shutdown() = 0;

    // Handles the packets of the client interface. ElapseTime moves the world.
    virtual void Update() = 0;

    // Moves the world by dt seconds, then runs heartbeats and timers.
    virtual void ElapseTime(float dt) = 0;

    // password can be null.
    virtual void Connect(const char* serverName, const wchar_t* password) = 0;

    // The player leaves the room and the base before the logout.
    virtual void DisConnect(unsigned int sessionID, FLConnection type) = 0;

    // Sends the message of the day.
    virtual void OnConnect(unsigned int sessionID) = 0;

    virtual void Login(const LoginInfo& info, unsigned int sessionID) = 0;

    // sendEmpty asks for an empty list, as the answer to a failed creation.
    virtual void CharacterInfoReq(unsigned int sessionID, bool sendEmpty) = 0;

    virtual void CharacterSelect(const CharacterID& charID, unsigned int sessionID) = 0;

    virtual void NewCharacterInfoReq(unsigned int sessionID) = 0;

    virtual void CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) = 0;

    virtual void DestroyCharacter(const CharacterID& charID, unsigned int sessionID) = 0;

    virtual void CharacterSkipAutosave(unsigned int sessionID) = 0;

    virtual void ReqShipArch(unsigned int archID, unsigned int sessionID) = 0;

    virtual void ReqHullStatus(float hullStatus, unsigned int sessionID) = 0;

    virtual void ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) = 0;

    virtual void ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) = 0;

    virtual void ReqCargo(const EquipDescList& cargo, unsigned int sessionID) = 0;

    virtual void ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health, bool mounted, unsigned int sessionID) = 0;

    virtual void ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) = 0;

    virtual void ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, bool mounted, unsigned int sessionID) = 0;

    virtual void ReqSetCash(int cash, unsigned int sessionID) = 0;

    virtual void ReqChangeCash(int delta, unsigned int sessionID) = 0;

    virtual void BaseEnter(unsigned int baseID, unsigned int sessionID) = 0;

    virtual void BaseExit(unsigned int baseID, unsigned int sessionID) = 0;

    virtual void LocationEnter(unsigned int locationID, unsigned int sessionID) = 0;

    virtual void LocationExit(unsigned int locationID, unsigned int sessionID) = 0;

    virtual void BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) = 0;

    virtual void LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) = 0;

    virtual void GFObjSelect(unsigned int objectID, unsigned int sessionID) = 0;

    virtual void GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) = 0;

    // offerKind tells what offerID is.
    virtual void MissionResponse(unsigned int offerID, pub::Controller::MissionOfferKind offerKind, bool accepted, unsigned int sessionID) = 0;

    virtual void TradeResponse(const unsigned char* data, int size, unsigned int sessionID) = 0;

    virtual void GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) = 0;

    virtual void GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) = 0;

    // shipObjectID must belong to the player of sessionID.
    virtual void SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) = 0;

    virtual void PlayerLaunch(unsigned int shipID, unsigned int sessionID) = 0;

    // Neither argument is a session id.
    virtual void LaunchComplete(unsigned int baseObjID, unsigned int objectID) = 0;

    // Neither argument is a session id.
    virtual void JumpInComplete(StarSystemID systemID, unsigned int objectID) = 0;

    // None of the arguments is a session id.
    virtual void Hail(unsigned int shipID, unsigned int targetID, StarSystemID systemID) = 0;

    virtual void SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) = 0;

    virtual void SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) = 0;

    virtual void SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) = 0;

    virtual void SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) = 0;

    virtual void SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) = 0;

    virtual void SPRequestInvincibility(unsigned int shipID, bool invincible, InvincibilityReason reason, unsigned int sessionID) = 0;

    virtual void SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID) = 0;

    // The first argument is the session id.
    virtual void MissionSaveB(unsigned int sessionID, unsigned long missionID) = 0;

    // From the network noTimeout is true only for a flag byte of 1.
    virtual void RequestEvent(RequestEventType eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, bool noTimeout, unsigned int sessionID) = 0;

    // The packet has the low byte of unusedValue; nothing reads it.
    virtual void RequestCancel(RequestEventType eventType, unsigned int objectID, unsigned int targetID,
                               unsigned long unusedValue, unsigned int sessionID) = 0;

    virtual void MineAsteroid(StarSystemID systemID, const Vector& position, unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) = 0;

    virtual void CommComplete(unsigned int speakerID, unsigned int listenerID, unsigned int lastTextID,
                              CommResult result) = 0;

    // Reserves a ship id for PlayerLaunch; an id that is still reserved is used again.
    virtual void RequestCreateShip(unsigned int sessionID) = 0;

    virtual void SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID) = 0;

    virtual void SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) = 0;

    virtual void InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) = 0;

    virtual void AbortMission(unsigned int sessionID, unsigned int missionID) = 0;

    virtual void RTCDone(unsigned int sessionID, unsigned int rtcID) = 0;

    virtual void SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void SetVisitedState(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void RequestBestPath(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size) = 0;

    // The button that closes a dialog; POP_UP_BUTTON_LATER also when another panel closes it.
    virtual void PopUpDialog(unsigned int sessionID, PopUpButton button) = 0;

    virtual void RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void SetMissionLog(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void SetInterfaceState(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void RequestRankLevel(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) = 0;

    virtual void TerminateTrade(unsigned int sessionID, TradeEndReason reason) = 0;

    virtual void AcceptTrade(unsigned int sessionID, bool accepted) = 0;

    virtual void SetTradeMoney(unsigned int sessionID, unsigned long money) = 0;

    virtual void AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) = 0;

    virtual void DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) = 0;

    virtual void RequestTrade(unsigned int sessionID, unsigned int targetSessionID) = 0;

    virtual void StopTradeRequest(unsigned int sessionID) = 0;

    virtual void ReqDifficultyScale(float scale, unsigned int sessionID) = 0;

    virtual unsigned int GetServerID() const = 0;

    virtual const char* GetServerSig() const = 0;

    virtual void DumpPacketStats(const char* name) = 0;

    // The second argument is the session id.
    virtual void Dock(const unsigned int& baseID, const unsigned int& sessionID) = 0;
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
extern SERVER_API void (__cdecl* g_PrivateChatHook)(wchar_t* text, int playerID);
// retail: g_pSystemChatHook
extern SERVER_API void (__cdecl* g_SystemChatHook)(wchar_t* text, StarSystemID systemID);
// retail: g_pUniverseChatHook
extern SERVER_API void (__cdecl* g_UniverseChatHook)(wchar_t* text, int playerID);

extern "C" {
    SERVER_API IServer* __cdecl GetServerInterface();
    SERVER_API void* __cdecl GetChatServerInterface();
}
