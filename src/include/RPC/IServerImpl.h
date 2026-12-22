// The public interface of rpclocal.dll: IServerImpl, the data exports g_Client and g_Server and
// the four Get*Interface functions. RemoteServer uses it too.
//
// Server.dll exports a different IServerImpl (Server/IServerImpl.h), which RemoteClient uses. A
// file must not include both.
//
// Retail: rpclocal.dll, class IServerImpl.

#pragma once

#include "Server/Pub.h"
#include "Server/IServer.h"
#include "IClient.h"

class CDAPCharacterInfo;
class CDAPDamageSpaceObj;
class CPacketFactory;

// C4275: IServer and IChatServer are not exported.
#pragma warning(push)
#pragma warning(disable : 4275)

// Each call of IServer and IChatServer becomes a packet; HandlePacket handles the packets for the
// client.
struct RPCLOCAL_API IServerImpl : public IServer, public IChatServer
{
    IServerImpl();

    void FireWeapon(unsigned int playerID, const FireWeaponInfo& info) override;
    void ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) override;
    void ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) override;
    void ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) override;
    void SetTarget(unsigned int playerID, const SetTargetInfo& info) override;
    void TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) override;
    void GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) override;
    void StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2) override;
    void JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) override;
    bool Startup(const StartupInfo& info) override;
    void Shutdown() override;
    void Update() override;
    void ElapseTime(float dt) override;
    void Connect(const char* serverName, const wchar_t* password) override;
    void DisConnect(unsigned int sessionID, FLConnection type) override;
    void OnConnect(unsigned int sessionID) override;
    void Login(const LoginInfo& info, unsigned int sessionID) override;
    void CharacterInfoReq(unsigned int sessionID, bool sendEmpty) override;
    void CharacterSelect(const CharacterID& charID, unsigned int sessionID) override;
    void NewCharacterInfoReq(unsigned int sessionID) override;
    void CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) override;
    void DestroyCharacter(const CharacterID& charID, unsigned int sessionID) override;
    void CharacterSkipAutosave(unsigned int sessionID) override;
    void ReqShipArch(unsigned int archID, unsigned int sessionID) override;
    void ReqHullStatus(float hullStatus, unsigned int sessionID) override;
    void ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) override;
    void ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) override;
    void ReqCargo(const EquipDescList& cargo, unsigned int sessionID) override;
    void ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health, bool mounted, unsigned int sessionID) override;
    void ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) override;
    void ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, bool mounted, unsigned int sessionID) override;
    void ReqSetCash(int cash, unsigned int sessionID) override;
    void ReqChangeCash(int delta, unsigned int sessionID) override;
    void BaseEnter(unsigned int baseID, unsigned int sessionID) override;
    void BaseExit(unsigned int baseID, unsigned int sessionID) override;
    void LocationEnter(unsigned int locationID, unsigned int sessionID) override;
    void LocationExit(unsigned int locationID, unsigned int sessionID) override;
    void BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) override;
    void LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) override;
    void GFObjSelect(unsigned int objectID, unsigned int sessionID) override;
    void GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) override;
    void MissionResponse(unsigned int offerID, pub::Controller::MissionOfferKind offerKind, bool accepted, unsigned int sessionID) override;
    void TradeResponse(const unsigned char* data, int size, unsigned int sessionID) override;
    void GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) override;
    void GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) override;
    void SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) override;
    void PlayerLaunch(unsigned int shipID, unsigned int sessionID) override;
    void LaunchComplete(unsigned int baseObjID, unsigned int objectID) override;
    void JumpInComplete(unsigned int systemID, unsigned int objectID) override;
    void Hail(unsigned int objectID, unsigned int targetID, unsigned int systemID) override;
    void SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) override;
    void SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) override;
    void SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) override;
    void SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) override;
    void SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) override;
    void SPRequestInvincibility(unsigned int shipID, bool invincible, InvincibilityReason reason, unsigned int sessionID) override;
    void SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID) override;
    void MissionSaveB(unsigned int sessionID, unsigned long missionID) override;
    void RequestEvent(RequestEventType eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, bool noTimeout, unsigned int sessionID) override;
    void RequestCancel(RequestEventType eventType, unsigned int objectID, unsigned int targetID,
                       unsigned long unusedValue, unsigned int sessionID) override;
    void MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) override;
    void CommComplete(unsigned int senderID, unsigned int receiverID, unsigned int msgID, CommResult result) override;
    void RequestCreateShip(unsigned int sessionID) override;
    void SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID) override;
    void SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) override;
    void InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) override;
    void AbortMission(unsigned int sessionID, unsigned int missionID) override;
    void RTCDone(unsigned int sessionID, unsigned int rtcID) override;
    void SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) override;
    void SetVisitedState(unsigned int sessionID, unsigned char* data, int size) override;
    void RequestBestPath(unsigned int sessionID, unsigned char* data, int size) override;
    void RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size) override;
    void PopUpDialog(unsigned int sessionID, PopUpButton button) override;
    void RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) override;
    void SetMissionLog(unsigned int sessionID, unsigned char* data, int size) override;
    void SetInterfaceState(unsigned int sessionID, unsigned char* data, int size) override;
    void RequestRankLevel(unsigned int sessionID, unsigned char* data, int size) override;
    void InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) override;
    void TerminateTrade(unsigned int sessionID, TradeEndReason reason) override;
    void AcceptTrade(unsigned int sessionID, bool accepted) override;
    void SetTradeMoney(unsigned int sessionID, unsigned long money) override;
    void AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) override;
    void DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) override;
    void RequestTrade(unsigned int sessionID, unsigned int targetSessionID) override;
    void StopTradeRequest(unsigned int sessionID) override;
    void ReqDifficultyScale(float scale, unsigned int sessionID) override;
    unsigned int GetServerID() override;
    const char* GetServerSig() override;
    void DumpPacketStats(const char* name) override;
    void Dock(const unsigned int& baseID, const unsigned int& sessionID) override;

    virtual void PushToServer(CDAPacket* packet);

    void SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, int systemID) override;

    // Receives CHARACTERINFO.
    bool HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID);
    // Receives DAMAGEOBJECT.
    bool HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID);
    // Releases the packet, also when the opcode is unknown.
    void HandlePacket(CDAPacket* packet);

    CPacketFactory* GetPacketFactory() const { return m_PacketFactory; }

protected:
    // Null before Startup and after Shutdown. A copy of IServerImpl gets the pointer without a
    // reference.
    CPacketFactory* m_PacketFactory;
};

#pragma warning(pop)

// The proxies of this DLL. rpclocal defines g_Client in LocalClientProxy.cpp. RemoteServer
// defines g_Server itself, as a class derived from IServerImpl.
#if !defined(REMOTESERVER_INSTANCE_DEFINITION)
extern "C" RPCLOCAL_API IServerImpl g_Server;
#endif

// C4273: IServer.h declares the first two as dllimport; here they are exported.
#pragma warning(push)
#pragma warning(disable : 4273)
extern "C" {
    RPCLOCAL_API IServer* __cdecl GetServerInterface();
    RPCLOCAL_API void* __cdecl GetChatServerInterface();
#if !defined(REMOTESERVER_EXPORTS)
    RPCLOCAL_API IClient* __cdecl GetClientInterface();
    RPCLOCAL_API void* __cdecl GetChatClientInterface();
#endif
}
#pragma warning(pop)
