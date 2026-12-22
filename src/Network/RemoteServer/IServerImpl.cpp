// RemoteServer's IServerImpl, the IServer the game calls to talk to a remote server: each method
// serializes its arguments into a common or client packet and sends it. The game loads
// RemoteServer.dll for every multiplayer game. The server talks to its clients through
// RemoteClient.dll.
//
// Retail: RemoteServer.dll, class IServerImpl.

#define RPCLOCAL_EXPORTS
#include <windows.h>
#include "RPC/IServerImpl.h"
#include "RPC/Packet.h"
#include "../RemoteCommon/ClientPacketCodecs.h"
#include "../RemoteCommon/CommonPacketCodecs.h"
#include "../RemoteCommon/ServerChannelCodecs.h"
#include "Common/EquipDesc.h"
#include <string.h>
#include <cwchar>
#include <new>
#include "Decomp/BitCast.h"

// Helpers local to this file.
namespace
{

// Sends a PacketType filled by its Set function.
template<typename PacketType, typename... ArgType>
void SendToServer(IServerImpl* self, const ArgType&... args)
{
    PacketType* packet = new PacketType;
    packet->Set(args...);
    self->PushToServer(packet);
}

} // namespace

// m_PacketFactory starts null; the connection's Startup creates the factory and installs the
// packet registries.
// Retail: 0x06bd11b0
IServerImpl::IServerImpl() : m_PacketFactory(nullptr) {}
IServerImpl::IServerImpl(const IServerImpl& other) { m_PacketFactory = other.m_PacketFactory; }
IServerImpl& IServerImpl::operator=(const IServerImpl& other) { m_PacketFactory = other.m_PacketFactory; return *this; }

// The packet owns its copy of all hardpoint IDs.
// Retail: 0x06bd8140
void IServerImpl::FireWeapon(unsigned int playerID, const FireWeaponInfo& info)
{
    SendToServer<CFireWeaponPacket>(this, info);
}

void IServerImpl::ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info)
{
    SendToServer<CActivateEquipPacket>(this, info);
}

void IServerImpl::ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info)
{
    SendToServer<CActivateCruisePacket>(this, info);
}

void IServerImpl::ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info)
{
    SendToServer<CActivateThrustersPacket>(this, info);
}

void IServerImpl::SetTarget(unsigned int playerID, const SetTargetInfo& info)
{
    SendToServer<CSetTargetPacket>(this, info);
}

void IServerImpl::TractorObjects(unsigned int playerID, const TractorObjectsInfo& info)
{
    SendToServer<CTractorObjectsPacket>(this, info);
}

void IServerImpl::GoTradelane(unsigned int playerID, const GoTradelaneInfo& info)
{
    SendToServer<CGoTradeLanePacket>(this, info);
}

void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2)
{
    CStopTradeLanePacket* packet = new CStopTradeLanePacket;
    packet->ShipID = shipID;
    packet->TradeLaneRing1 = tradelaneRing1;
    packet->TradeLaneRing2 = tradelaneRing2;
    PushToServer(packet);
}

void IServerImpl::JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info)
{
    SendToServer<CJettisonCargoPacket>(this, info);
}

bool IServerImpl::Startup(const StartupInfo& info)
{
    return false;
}

void IServerImpl::Shutdown()
{
}

void IServerImpl::Update()
{
}

void IServerImpl::ElapseTime(float dt)
{
}

// The exported base answers true without reading either connection.
// Retail: 0x06bd9df0
bool IServerImpl::SwapConnections(FLConnection connA, FLConnection connB)
{
    return true;
}

void IServerImpl::Connect(const char* serverName, const wchar_t* password)
{
}

void IServerImpl::DisConnect(unsigned int sessionID, FLConnection type)
{
}

void IServerImpl::OnConnect(unsigned int sessionID)
{
}

void IServerImpl::Login(const LoginInfo& info, unsigned int sessionID)
{
    CClientLoginPacket* packet = new CClientLoginPacket;
    std::wcscpy(packet->AccountName, info.AccountName);
    std::wcscpy(packet->Password, info.Password);
    packet->CreateFlag = info.CreateFlag ? 1 : 0;
    PushToServer(packet);
}

// The remote request has no body. The server dispatcher always passes false for sendEmpty.
void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty)
{
    PushToServer(new CRequestCharInfoPacket);
}

void IServerImpl::CharacterSelect(const CharacterID& charID, unsigned int sessionID)
{
    CSelectCharacterPacket* packet = new CSelectCharacterPacket;
    packet->CharID = charID;
    PushToServer(packet);
}

void IServerImpl::NewCharacterInfoReq(unsigned int sessionID)
{
    PushToServer(new CRequestNewCharInfoPacket);
}

void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID)
{
    CCreateNewCharacterPacket* packet = new CCreateNewCharacterPacket;
    std::wcsncpy(packet->Name, info.Name, _countof(packet->Name));
    packet->Name[_countof(packet->Name) - 1] = L'\0';
    packet->FactionID = info.FactionID;
    packet->BaseID = info.BaseID;
    packet->PackageID = info.PackageID;
    packet->PilotID = info.PilotID;
    PushToServer(packet);
}

void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID)
{
    CDestroyCharacterPacket* packet = new CDestroyCharacterPacket;
    packet->CharID = charID;
    PushToServer(packet);
}

void IServerImpl::CharacterSkipAutosave(unsigned int sessionID)
{
    PushToServer(new CSkipAutosavePacket);
}

void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID)
{
    SendToServer<CRequestShipArchPacket>(this, archID);
}

void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID)
{
    SendToServer<CRequestHullStatusPacket>(this, hullStatus);
}

void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID)
{
    CRequestCollisionGroupsPacket* packet = new CRequestCollisionGroupsPacket;
    packet->Groups = groups;
    PushToServer(packet);
}

// Helpers local to this file.
namespace
{

// One wire record per EquipDesc, in list order: ArchID, Count, Health (bit copy), ID and
// Equipped, and for non-internal equipment the hardpoint with its size (strlen + 1). Mission
// stays zero. False when a record or its hardpoint cannot be allocated (memory exhausted); the
// caller then sends nothing, since the server takes REQEQUIPMENT as the ship's whole equipment.
bool BuildEquipRecords(const EquipDescList& list, RPCServerEquipHandle& records)
{
    const std::list<EquipDesc>::const_iterator end = list.end();
    for (std::list<EquipDesc>::const_iterator it = list.begin(); it != end; ++it)
    {
        const EquipDesc& desc = *it;
        RPCEquipWireRecord* record = new (std::nothrow) RPCEquipWireRecord{};
        if (record == nullptr)
            return false;
        record->ArchID = desc.ArchID;
        record->Count = desc.Count;
        BitCopy(record->Health, desc.Health);
        record->ID = desc.ID;
        record->Equipped = desc.Equipped;
        if (!desc.IsInternal())
        {
            const unsigned int length = (unsigned int)std::strlen(desc.Hardpoint.Value) + 1;
            record->HardpointSize = (unsigned short)length;
            record->Hardpoint = static_cast<char*>(
                ::operator new(record->HardpointSize, std::nothrow));
            if (record->Hardpoint == nullptr)
            {
                delete record;
                return false;
            }
            std::strcpy(record->Hardpoint, desc.Hardpoint.Value);
        }
        if (!records.PushBack(record))
        {
            ::operator delete(record->Hardpoint);
            delete record;
            return false;
        }
    }
    return true;
}

} // namespace

// The server expects the full equipment list. Drop the request if either copy is incomplete.
void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID)
{
    CRequestEquipmentPacket* packet = new CRequestEquipmentPacket;
    RPCServerEquipHandle records;
    if (!BuildEquipRecords(equipment, records) || !packet->AssignEquipment(records))
    {
        packet->Release();
        return;
    }
    PushToServer(packet);
}

void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID)
{
    CRequestCargoPacket* packet = new CRequestCargoPacket;
    RPCServerEquipHandle records;
    if (!BuildEquipRecords(cargo, records) || !packet->AssignEquipment(records))
    {
        packet->Release();
        return;
    }
    PushToServer(packet);
}

void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health, bool mounted, unsigned int sessionID)
{
    CRequestAddItemPacket* packet = new CRequestAddItemPacket;
    packet->ArchID = archID;
    packet->Count = count;
    packet->Health = health;
    packet->Mounted = mounted ? 1 : 0;
    packet->CopyHardpoint(hardpoint, (unsigned int)(strlen(hardpoint) + 1));
    PushToServer(packet);
}

void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID)
{
    CRequestRemoveItemPacket* packet = new CRequestRemoveItemPacket;
    packet->EquipID = equipID;
    packet->Count = count;
    PushToServer(packet);
}

void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, bool mounted, unsigned int sessionID)
{
    CRequestModifyItemPacket* packet = new CRequestModifyItemPacket;
    packet->EquipID = equipID;
    packet->Count = count;
    packet->Health = health;
    packet->Mounted = mounted ? 1 : 0;
    packet->CopyHardpoint(hardpoint, (unsigned int)(strlen(hardpoint) + 1));
    PushToServer(packet);
}

void IServerImpl::ReqSetCash(int cash, unsigned int sessionID)
{
    SendToServer<CRequestSetCashPacket>(this, cash);
}

void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID)
{
    SendToServer<CRequestChangeCashPacket>(this, delta);
}

void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID)
{
    SendToServer<CEnterBasePacket>(this, baseID);
}

void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID)
{
    SendToServer<CExitBasePacket>(this, baseID);
}

void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID)
{
    SendToServer<CEnterLocationPacket>(this, locationID);
}

void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID)
{
    SendToServer<CExitLocationPacket>(this, locationID);
}

void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full)
{
    CRequestBaseInfoPacket* packet = new CRequestBaseInfoPacket;
    packet->ID = baseID;
    packet->Full = full;
    PushToServer(packet);
}

void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full)
{
    CRequestLocationInfoPacket* packet = new CRequestLocationInfoPacket;
    packet->ID = locationID;
    packet->Full = full;
    PushToServer(packet);
}

void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID)
{
    SendToServer<CGFSelectObjectPacket>(this, objectID);
}

void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID)
{
    SendToServer<CGFGoodVaporizedPacket>(this, info.Field_0x00, info.Field_0x04, info.Field_0x08);
}

void IServerImpl::MissionResponse(unsigned int offerID, pub::Controller::MissionOfferKind offerKind, bool accepted, unsigned int sessionID)
{
    CMissionResponsePacket* packet = new CMissionResponsePacket;
    packet->OfferID = offerID;
    packet->OfferKind = offerKind;
    packet->Accepted = accepted ? 1 : 0;
    PushToServer(packet);
}

void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID)
{
    CTradeResponsePacket* packet = new CTradeResponsePacket;
    packet->CopyData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID)
{
    SendToServer<CGFGoodBuyPacket>(this, info.BaseID, info.Field_0x04, info.GoodID, info.Count);
}

void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID)
{
    SendToServer<CGFGoodSellPacket>(this, info.BaseID, info.GoodID, info.Count);
}

void IServerImpl::SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID)
{
    SendToServer<CSystemSwitchOutCompletePacket>(this, shipObjectID);
}

void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID)
{
    SendToServer<CRequestLaunchPacket>(this, shipID);
}

void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int objectID)
{
    SendToServer<CLaunchCompletePacket>(this, baseObjID, objectID);
}

void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int objectID)
{
    SendToServer<CJumpInCompletePacket>(this, systemID, objectID);
}

void IServerImpl::Hail(unsigned int objectID, unsigned int targetID, unsigned int systemID)
{
    SendToServer<CHailPacket>(this, objectID, targetID, systemID);
}

void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID)
{
    CUpdateObjectPacket* packet = new CUpdateObjectPacket;
    // The timestamp is narrowed to float before any packet field is written.
    const float narrowedTime = (float)info.Timestamp;
    packet->State = info.State;
    packet->ObjectID = info.ObjectID;
    packet->Position = info.Position;
    packet->Orientation = info.Orientation;
    BitCopy(packet->UpdateTime, narrowedTime);
    BitCopy(packet->Throttle, info.Throttle);
    PushToServer(packet);
}

void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID)
{
    CMunitionCollisionPacket* packet = new CMunitionCollisionPacket;
    packet->ProjectileArchID = info.ProjectileArchID;
    packet->AttackerID = info.AttackerID;
    packet->ObjectID = info.ObjectID;
    packet->SubObjID = info.SubObjID;
    BitCopy(packet->HitPosition, info.HitPos);
    PushToServer(packet);
}

void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID)
{
    CBadlandsObjectCollisionPacket* packet = new CBadlandsObjectCollisionPacket;
    packet->BadLandsObjID = info.BadLandsObjID;
    packet->ObjectID = info.ObjectID;
    packet->SubObjID = info.SubObjID;
    PushToServer(packet);
}

void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID)
{
    CObjectCollisionPacket* packet = new CObjectCollisionPacket;
    packet->SourceID = info.SourceID;
    packet->SourceSubObjID = info.SourceSubObjID;
    packet->TargetID = info.TargetID;
    packet->TargetSubObjID = info.TargetSubObjID;
    BitCopy(packet->Damage, info.Damage);
    PushToServer(packet);
}

void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID)
{
    CRequestUseItemPacket* packet = new CRequestUseItemPacket;
    packet->ObjectID = info.ObjectID;
    packet->ItemID = info.ItemID;
    packet->Count = info.Count;
    PushToServer(packet);
}

void IServerImpl::SPRequestInvincibility(unsigned int shipID, bool invincible, InvincibilityReason reason, unsigned int sessionID)
{
    CRequestInvincibilityPacket* packet = new CRequestInvincibilityPacket;
    packet->ShipID = shipID;
    packet->Reason = (unsigned char)reason;
    packet->Invincible = invincible ? 1 : 0;
    PushToServer(packet);
}

void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID)
{
    CSaveGamePacket* packet = new CSaveGamePacket;
    packet->CharID = charID;
    const unsigned int descriptionCount = (unsigned int)std::wcslen(description) + 1;
    packet->CopyDescription(description, descriptionCount);
    PushToServer(packet);
}

void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID)
{
    SendToServer<CMissionSaveBPacket>(this, missionID);
}

void IServerImpl::RequestEvent(RequestEventType eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, bool noTimeout, unsigned int sessionID)
{
    CRequestEventPacket* packet = new CRequestEventPacket;
    packet->EventType = (unsigned char)eventType;
    packet->ShipID = objectID;
    packet->TargetID = targetID;
    packet->SecondID = secondID;
    packet->Flag = noTimeout ? 1 : 0;
    PushToServer(packet);
}

void IServerImpl::RequestCancel(RequestEventType eventType, unsigned int objectID, unsigned int targetID,
                                unsigned long param4, unsigned int sessionID)
{
    CRequestCancelPacket* packet = new CRequestCancelPacket;
    packet->EventType = (unsigned char)eventType;
    packet->ShipID = objectID;
    packet->TargetID = targetID;
    packet->Field_0x0c = (unsigned char)param4;
    PushToServer(packet);
}

void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID)
{
    CMineAsteroidPacket* packet = new CMineAsteroidPacket;
    packet->SystemID = systemID;
    BitCopy(packet->Position, position);
    packet->LootID = lootID;
    packet->SecondaryLoot = secondaryLoot;
    packet->Quantity = quantity;
    PushToServer(packet);
}

void IServerImpl::CommComplete(unsigned int senderID, unsigned int receiverID, unsigned int msgID, CommResult result)
{
    SendToServer<CCommCompletePacket>(this, senderID, receiverID, msgID, (unsigned int)result);
}

void IServerImpl::RequestCreateShip(unsigned int sessionID)
{
    PushToServer(new CRequestCreateShipPacket);
}

void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID)
{
    SendToServer<CCargoScanPacket>(this, scannerID, targetID);
}

void IServerImpl::SetManeuver(unsigned int sessionID, const SetManeuverInfo& info)
{
    CSetManeuverPacket* packet = new CSetManeuverPacket;
    packet->ShipFrom = info.ShipFrom;
    packet->ObjectID = info.ObjectID;
    packet->ManeuverID = info.ManeuverID;
    PushToServer(packet);
}

void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID)
{
    SendToServer<CInterfaceItemUsedPacket>(this, itemID);
}

void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID)
{
    SendToServer<CAbortMissionPacket>(this, missionID);
}

void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID)
{
    SendToServer<CRTCDonePacket>(this, rtcID);
}

// The packet borrows the buffer until PushToServer returns.
void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size)
{
    CSetWeaponGroupPacket* packet = new CSetWeaponGroupPacket;
    packet->BorrowData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int size)
{
    CSetVisitedStatePacket* packet = new CSetVisitedStatePacket;
    packet->CopyData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int size)
{
    CRequestBestPathPacket* packet = new CRequestBestPathPacket;
    packet->CopyData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size)
{
    CRequestPlayerStatsPacket* packet = new CRequestPlayerStatsPacket;
    packet->CopyData(data, (unsigned int)size);
    PushToServer(packet);
}

// The reply carries the button choice with empty title and text blocks.
void IServerImpl::PopUpDialog(unsigned int sessionID, PopUpButton button)
{
    CPopUpDialogPacket* packet = new CPopUpDialogPacket;
    packet->Buttons = button;
    PushToServer(packet);
}

void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size)
{
    CRequestGroupPositionsPacket* packet = new CRequestGroupPositionsPacket;
    packet->CopyData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int size)
{
    CSetMissionLogPacket* packet = new CSetMissionLogPacket;
    packet->CopyData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int size)
{
    CSetInterfaceStatePacket* packet = new CSetInterfaceStatePacket;
    packet->CopyData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int size)
{
    CRequestRankLevelPacket* packet = new CRequestRankLevelPacket;
    packet->CopyData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetSessionID)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_INITIATE_TRADE;
    packet->TargetPlayer = targetSessionID;
    PushToServer(packet);
}

void IServerImpl::TerminateTrade(unsigned int sessionID, TradeEndReason reason)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_TERMINATE_TRADE;
    packet->Reason = reason;
    PushToServer(packet);
}

void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_ACCEPT_TRADE;
    packet->Accepted = (unsigned char)accepted;
    PushToServer(packet);
}

void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_SET_TRADE_MONEY;
    packet->Money = (int)money;
    PushToServer(packet);
}

void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    packet->EquipArchID = equip.GetArchID();
    packet->EquipCount = equip.GetCount();
    packet->EquipHealth = equip.Health;
    packet->EquipID = equip.GetID();
    PushToServer(packet);
}

void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    packet->EquipArchID = equip.GetArchID();
    packet->EquipCount = equip.GetCount();
    packet->EquipID = equip.GetID();
    PushToServer(packet);
}

void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetSessionID)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_REQUEST_TRADE;
    packet->TargetPlayer = targetSessionID;
    PushToServer(packet);
}

// The client passes its own ID to withdraw an offer and the other player's ID to decline one.
void IServerImpl::StopTradeRequest(unsigned int sessionID)
{
    CPlayerTradePacket* packet = new CPlayerTradePacket;
    packet->Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    packet->TargetPlayer = sessionID;
    PushToServer(packet);
}

void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID)
{
    SendToServer<CRequestDifficultyScalePacket>(this, scale);
}

unsigned int IServerImpl::GetServerID()
{
    return 0;
}

const char* IServerImpl::GetServerSig()
{
    return "";
}

void IServerImpl::DumpPacketStats(const char* name)
{
    // The factory is null when its first allocation failed.
    CPacketFactory* const factory = RPCGetRemotePacketFactory();
    if (factory == nullptr)
        return;
    factory->DumpStats(name);
}

void IServerImpl::Dock(const unsigned int& baseID, const unsigned int& sessionID)
{
    SendToServer<CDockPacket>(this, baseID);
}

// The base implementation does nothing. CRemoteServerImpl sends and releases the packet.
void IServerImpl::PushToServer(CDAPacket* packet)
{
}

// Only targetID goes into the packet; senderID is not stored.
// Retail: 0x06bd9040
void IServerImpl::SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, int systemID)
{
    CChatMsgPacket* packet = new CChatMsgPacket;
    if (msgData == nullptr || size == 0)
    {
        packet->DataSize = 0;
        packet->Data = nullptr;
    }
    else
    {
        packet->DataSize = size;
        packet->Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        // A message whose copy cannot be allocated (memory exhausted) is not sent.
        if (packet->Data == nullptr)
        {
            packet->Release();
            return;
        }
        std::memcpy(packet->Data, msgData, size);
    }
    packet->TargetID = targetID.ID;
    PushToServer(packet);
}

