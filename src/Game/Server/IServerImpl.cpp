// The first part of IServerImpl: start and shutdown, login, characters, bases, trade and saves.
// The requests from space are in IServerS.cpp.
//
// Retail: Server.dll, class IServerImpl.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/IServerImpl.h"
#include "Space/SrvGameObject.h"
#include "Common/DataConfig.h"
#include "Common/Timing.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Server/PlayerData.h"
#include "Server/ISave.h"
#include "Server/CharacterSet.h"
#include "Common/CmnMisc.h"
#include "Server/Controller.h"
#include "Server/StarSystem.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "DALib/DALib.h"
#include "ReadFile/ReadFile.h"
#include "Common/PhySys.h"
#include "Common/AsteroidSystem.h"
#include "Common/AnimDB.h"
#include "ServerInternal.h"
#include "AntiCheat.h"
#include "ServerPlugins.h"
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <list>
#include <vector>
#include <cstring>

#pragma comment(lib, "winmm.lib")

IClient* g_ClientInterface = nullptr;
// Stays set after Shutdown.
IChatClient* g_ChatClientInterface = nullptr;
// Constants and variables local to this file.
namespace
{
    constexpr float MAX_DIFFICULTY_SCALE = 2.0f;

    // The time of the server in seconds is g_ElapsedTimeAccum + g_ServerTimeBase.
    // g_ElapsedTimeAccum counts since the process was started and is never reset; the base comes
    // from the save or the world file.
    Timing::Delta s_TimingDelta;
} // namespace
double g_ElapsedTimeAccum = 0.0;
double g_ServerTimeBase = 0.0;

// Writes [Time], the feelings and what the controllers add. Single player only.
// Retail: 0x06d447c0
void Server_SaveSinglePlayerState(ISave* writer)
{
    writer->WriteSection("Time");
    writer->WriteFloat("seconds", (float)(g_ElapsedTimeAccum + g_ServerTimeBase));
    ::Reputation::Save(writer);
    Server_ControllerDispatch(0, pub::Controller::Message::SAVE_GAME, writer->GetFile());
}

// Helpers local to this file.
namespace
{
    // Reads [Time] and the feelings, then the controllers read their sections.
    void Server_LoadState(INIReader& reader)
    {
        INIReader::State saved;
        reader.GetState(saved);
        double time = 0.0;
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Time"))
                continue;
            reader.ReadValue();
            time = reader.GetValueFloat(0);
            break;
        }
        reader.SetState(saved);
        g_ServerTimeBase = time;
        s_TimingDelta.Start();
        ::Reputation::FreeFeelings();
        ::Reputation::LoadFeelings(reader);
        Server_ControllerDispatch(0, pub::Controller::Message::LOAD_GAME, &reader);
    }
} // namespace

// Retail: 0x06d44810
void Server_LoadSinglePlayerState(INIReader& reader)
{
    Server_LoadState(reader);
}

// Counted since the start of the server.
ServerStats g_ServerStats = {};
// [Freelancer] initial_world.
char g_InitialWorldPath[MAX_PATH] = {0};

// Helpers local to this file.
namespace
{
    void Server_ReadWorldINI(const char* configPath);
    void Server_LoadWorldState();
} // namespace

// The client interface starts even when the configuration has failed.
// Retail: 0x06d44b70
bool IServerImpl::Startup(const StartupInfo& info)
{
    g_ServerTimeBase = 0.0;             // g_ElapsedTimeAccum is not reset
    s_TimingDelta.Start();
    srand(timeGetTime());
    RefreshLoadingProgress();
    if (CreateID("Freelancer") == 0)
        return false;
    g_Players.Init(info.MaxPlayers, info.AllowNewPlayers);
    RefreshLoadingProgress();
    Server_LoadClientDll(info.ModulePath);
    g_ClientInterface = Server_GetLoadedClientInterface();
    // Decomp-only: chat for the clients passes the hooks of the plugins.
    g_ChatClientInterface = ServerPluginsWrapChatClient(Server_GetLoadedChatClientInterface());
    RefreshLoadingProgress();
    memset(&g_ServerStats, 0, sizeof(g_ServerStats));
    // 0 is success.
    const bool configOk = (DataConfig::Startup(info.INIPath, nullptr, nullptr) == 0);
    if (configOk)
    {
        // Decomp-only: needs decomp_extended.ini.
        ServerPluginsAttach();
        Server_ReadWorldINI(info.INIPath);
        Server_LoadInitialDlls(info.INIPath);
        RefreshLoadingProgress();
        if (!SinglePlayer())
            Server_LoadWorldState();
        RefreshLoadingProgress();
        Server_InitBases();
        RefreshLoadingProgress();
        Server_PlayerSubsystemInit(info.AllowPvp);
        RefreshLoadingProgress();
        if (!SinglePlayer())
            SysDB_PreloadSystems();
    }
    g_ClientInterface->Startup(info.MaxPlayers, info.Port);
    RefreshLoadingProgress();
    ServerPluginsStartupComplete(configOk);
    return configOk;
}

// The players must be logged out while the controllers and the client interface still work.
void IServerImpl::Shutdown()
{
    // Decomp-only: the plugins still take part in the logout and its saves.
    ServerPluginsShutdown();
    g_Players.LogoutAll();
    ServerPluginsDetach();
    Server_CleanupPhysics();
    CObject::ShrinkHeaps();
    Server_ShutdownBases();
    Server_ControllerCleanup();
    DataConfig::Shutdown();
    if (g_ClientInterface)
    {
        g_ClientInterface->Shutdown();
        Server_FreeClientDll();
        g_ClientInterface = nullptr;
    }
    g_Players.Free();
}

// Handles the packets of the clients; for RemoteClient that is where the requests arrive.
void IServerImpl::Update()
{
    ServerPluginsUpdate(DECOMP_HOOK_BEFORE);
    g_ClientInterface->Update();
    ServerPluginsUpdate(DECOMP_HOOK_AFTER);
}

// The clock of the server uses the measured time, all others use dt.
void IServerImpl::ElapseTime(float dt)
{
    double realDt = s_TimingDelta.ReadDt();
    if (realDt < 0.0)
        realDt = 0.0;
    g_ElapsedTimeAccum += realDt;

    Server_UpdateSpace(dt);
    Server_UpdateBases(dt);
    Server_UpdateControllers(dt);
    Server_ExpireTimers(dt);
}

void IServerImpl::Connect(const char* serverName, const wchar_t* password) {}

// The player leaves the room and the base before the logout.
// Retail: 0x06d44fd0
void IServerImpl::DisConnect(unsigned int sessionID, FLConnection type)
{
    (void)type;
    if (!g_Players.IsValid(sessionID)) return;
    if (IsSetID(g_Players[sessionID].CurrentLocation))
    {
        g_Server.LocationInfoRequest(g_Players[sessionID].CurrentLocation, sessionID, false);
        g_Server.LocationExit(g_Players[sessionID].CurrentLocation, sessionID);
    }
    if (IsSetID(g_Players[sessionID].CurrentBase))
    {
        g_Server.BaseInfoRequest(g_Players[sessionID].CurrentBase, sessionID, false);
        g_Server.BaseExit(g_Players[sessionID].CurrentBase, sessionID);
    }
    g_Players.Logout(sessionID);
}

// Retail: 0x06d45090
void IServerImpl::OnConnect(unsigned int sessionID)
{
    ServerPluginsConnect(sessionID, DECOMP_HOOK_BEFORE);
    g_ClientInterface->SendServerMiscObjUpdateMotd(sessionID, g_Players.GetMOTD());
    ServerPluginsConnect(sessionID, DECOMP_HOOK_AFTER);
}

// The controllers know the player before the client gets the answer.
void IServerImpl::Login(const LoginInfo& info, unsigned int sessionID)
{
    // A second login of the same session is ignored.
    bool isSP = SinglePlayer();
    if (!isSP)
    {
        const PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
        if (player && player->ClientID != 0) return;
    }
    const LoginStatus result = g_Players.Login(info, sessionID);
    if (result == LOGIN_ACCEPTED) AntiCheat::ResetSession(sessionID);
    if (result == LOGIN_ACCEPTED) Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGIN, &sessionID);
    g_ClientInterface->SendServerLoginResponse(sessionID, result);
    if (result == LOGIN_ACCEPTED)
    {
        g_ServerStats.LoginSuccessCount++;
    }
    else
    {
        g_ServerStats.LoginFailCount++;
    }
}

void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty)
{
    if (!g_Players.IsValid(sessionID)) return;

    CharacterSet set;

    // sendEmpty is the answer to a failed creation.
    if (!sendEmpty)
        g_Players[sessionID].BuildCharacterSet(set);

    g_ClientInterface->SendServerCharacterInfo(sessionID, set);
}

// The reputation must reach all players before the player enters the system.
void IServerImpl::CharacterSelect(const CharacterID& charID, unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerData& slot = g_Players[sessionID];

    if (!slot.SelectCharacter(charID, sessionID)) return;
    // Also when the character is selected again without a login.
    AntiCheat::ResetSession(sessionID);

    ServerSetReputationInfo info;
    info.Attitude = 0.0f;
    info.Affiliation = 0;
    info.Rank = 0;
    info.RelationCount = 0;
    info.VibeHandle = slot.RepVibe;
    std::vector< ::Reputation::Relation> relations(VIBE_RELATION_CAPACITY);
    info.Relations = relations.data();
    const wchar_t* vibeName = nullptr;
    ::Reputation::Vibe::Get(info.VibeHandle, info.Affiliation, info.Rank,
                            info.RelationCount, info.Relations, info.NameA,
                            info.NameB, vibeName);
    if (vibeName == nullptr)
    {
        info.DisplayName[0] = L'\0';
    }
    else
    {
        wcscpy(info.DisplayName, vibeName);  // a reputation keeps at most 23 characters of a name
    }

    for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
         active = g_Players.TraverseActive(active))
    {
        g_ClientInterface->SendServerSetReputation(active->ClientID, info);
    }

    // ArrivalObjID and Position stay 0.
    pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
    enterEvent.SystemID = slot.SystemID;
    enterEvent.OtherSystemID = 0;
    enterEvent.PlayerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &enterEvent);

    ServerCharSelectVerifiedInfo verified;
    verified.VibeHandle = info.VibeHandle;
    verified.ServerTime = g_ElapsedTimeAccum + g_ServerTimeBase;
    g_ClientInterface->SendServerCharSelectVerified(sessionID, verified);

    int affiliationVibe = slot.RepVibe;
    unsigned int affiliation = NO_AFFILIATION;
    ::Reputation::Vibe::GetAffiliation(affiliationVibe, affiliation, false);

    g_ClientInterface->SendServerMiscObjUpdateAffiliation(sessionID, slot.ShipObjectID, affiliation);
}

// Retail: 0x06ce1050
void IServerImpl::NewCharacterInfoReq(unsigned int /*session_id*/) {}

// Sends the new list, or an empty one on a failure.
// Retail: 0x06d45670
void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID)
{
    // A session without a login is refused.
    if (!g_Players.IsValid(sessionID)) return;
    if (g_Players.CreateNewCharacter(info, sessionID))
    {
        CharacterInfoReq(sessionID, false);
    }
    else
    {
        CharacterInfoReq(sessionID, true);
    }
}

// Sends the list even when the character was not deleted.
void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];

    player->DestroyCharacter(charID, sessionID);

    CharacterInfoReq(sessionID, false);
}

// Retail: 0x06d45380
void IServerImpl::CharacterSkipAutosave(unsigned int sessionID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    player->SkipNextAutosave();
}

// Helpers local to this file.
namespace
{
    // Changes of ship, equipment and cash. In multiplayer they are ignored unless the player is on
    // a base.
    bool CanChangeShip(unsigned int sessionID)
    {
        return SinglePlayer() || g_Players[sessionID].EnteredBaseID != 0;
    }

    // A damaged packet can contain infinity or NaN. The request is then ignored.
    template <typename List>
    bool HasFiniteHealth(const List& items)
    {
        return std::all_of(items.begin(), items.end(),
                           [](const auto& item) { return std::isfinite(item.Health); });
    }
} // namespace

// Retail: 0x06d17300
void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID)
{
    if (!CanChangeShip(sessionID)) return;
    if (!AntiCheat::AcceptShipArch(archID, sessionID)) return;
    g_Players[sessionID].SetShipArch(archID);
}
// Negative values become 0.
// Retail: 0x06d17340
void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID) || !std::isfinite(hullStatus)) return;
    if (!CanChangeShip(sessionID)) return;
    if (!IsSetID(g_Players[sessionID].CurrentBase)) return;
    if (!AntiCheat::AcceptHullStatus(sessionID)) return;
    if (hullStatus < 0.0f) hullStatus = 0.0f;
    AntiCheat::ObserveHullStatus(sessionID, g_Players[sessionID].GetRelativeHealth(), hullStatus);
    g_Players[sessionID].SetRelativeHealth(hullStatus, true);
}
// Retail: 0x06d173e0
void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID)
{
    if (!CanChangeShip(sessionID) || !HasFiniteHealth(groups)) return;
    if (!AntiCheat::AcceptCollisionGroups(sessionID)) return;
    g_Players[sessionID].SetCollisionGroups(groups);
}
// Retail: 0x06d17420
void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID)
{
    if (!CanChangeShip(sessionID) || !HasFiniteHealth(equipment)) return;
    if (!AntiCheat::AcceptEquipment(equipment, sessionID)) return;
    g_Players[sessionID].LoadEquipment(equipment);
}

// Does nothing: cargo comes with ReqAddItem, ReqRemoveItem and ReqEquipment.
// Retail: 0x06d28880
void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID)
{
    (void)cargo;
    (void)sessionID;
}
// The client gets the id of the new item. An item that the ship does not take on the hardpoint goes
// into the hold.
// Retail: 0x06d17460
void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health,
                    bool mounted, unsigned int sessionID)
{
    if (!CanChangeShip(sessionID) || !std::isfinite(health)) return;
    if (!AntiCheat::AcceptAddItem(archID, sessionID)) return;
    const bool toHold = mounted && !AntiCheat::AcceptMount(archID, hardpoint, sessionID);
    CacheString hp;
    hp.Value = StringAlloc(toHold ? EquipDesc::CARGO_BAY_HP_NAME.Value : hardpoint, false);
    const unsigned short equipID = g_Players[sessionID].AddEquipment(archID, hp, count, health, mounted && !toHold,
                                                                     /*mission*/false, /*notify*/true);
    AntiCheat::OnAddItem(archID, equipID != 0 ? count : 0, sessionID);
}
// The client has removed the item already, so it is not told. A sale is paid before.
// Retail: 0x06d174e0
void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID)
{
    if (!CanChangeShip(sessionID)) return;
    AntiCheat::OnRemoveItem(equipID, count, sessionID);
    g_Players[sessionID].RemoveEquipment(equipID, count, /*notify*/false);
}
// Retail: 0x06d17530
void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health,
                       bool mounted, unsigned int sessionID)
{
    if (!CanChangeShip(sessionID) || !std::isfinite(health)) return;
    if (!AntiCheat::AcceptModifyItem(equipID, hardpoint, count, mounted, sessionID)) return;
    CacheString hp;
    hp.Value = StringAlloc(hardpoint, false);
    g_Players[sessionID].ModifyEquipment(equipID, hp, count, health, mounted);
}

// In multiplayer the cash can only be set by the purchase of a ship, up to a limit
// (AntiCheat::AcceptSetCash).
// Retail: 0x06d175a0
void IServerImpl::ReqSetCash(int cash, unsigned int sessionID)
{
    if (!CanChangeShip(sessionID)) return;
    if (!AntiCheat::AcceptSetCash(cash, sessionID)) return;
    g_Players[sessionID].SetCash(cash);
}

// In multiplayer the server computes the amount of a purchase itself, and a sale is paid when the
// item is removed (AntiCheat::CashChange).
// Retail: 0x06d175e0
void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID)
{
    if (!CanChangeShip(sessionID)) return;
    if (!AntiCheat::CashChange(delta, sessionID)) return;
    g_Players[sessionID].AdjustCash(delta, false);
}

// Landing on another base than the one left last counts as a change of the system. In multiplayer
// the test for cheats starts again from this ship and equipment.
// Retail: 0x06d17630
void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerData& slot = g_Players[sessionID];
    // Without a character Content has no state for the player.
    if (!slot.HasSelectedCharacter()) return;
    slot.SendLongEquipmentList();
    if (IsSetID(slot.EnteredBaseID)) return;

    const unsigned int exitedBase = slot.ExitedBaseID;
    const Universe::IBase* base = Universe::GetBase(baseID);
    if (base == nullptr) return;

    if (exitedBase != 0 && baseID != 0 && exitedBase != baseID)
    {
        const unsigned int oldSystem = slot.SystemID;
        const unsigned int newSystem = base->SystemID;
        pub::Controller::SystemExitMessage leaveEvent = { oldSystem, newSystem, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &leaveEvent);
        slot.SystemID = newSystem;
        // ArrivalObjID and Position stay 0.
        pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
        enterEvent.SystemID = newSystem;
        enterEvent.OtherSystemID = oldSystem;
        enterEvent.PlayerID = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &enterEvent);
    }

    slot.CurrentBase = baseID;
    slot.LastBaseID = baseID;
    slot.EnteredBaseID = baseID;

    GetBaseDB()->LoadBase(baseID);

    pub::Controller::BaseMessage baseEvent = { baseID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::BASE_ENTER, &baseEvent);

    if (!SinglePlayer())
    {
        g_Players[sessionID].ResetTotalEarned();
        g_Players[sessionID].SnapshotEquipment();
        AntiCheat::OnBaseEnter(sessionID);
    }
}

// A player who is not on this base is disconnected in multiplayer.
// Retail: 0x06d177b0
void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    if (!IsSetID(g_Players[sessionID].EnteredBaseID))
    {
        g_Players[sessionID].SendClientNullPacket();
        return;
    }
    if (baseID != g_Players[sessionID].EnteredBaseID)
    {
        g_Players[sessionID].SendClientNullPacket();
        return;
    }
    AntiCheat::OnBaseExit(sessionID);
    if (IsSetID(g_Players[sessionID].CurrentLocation))
    {
        LocationInfoRequest(g_Players[sessionID].CurrentLocation, sessionID, false);
        LocationExit(g_Players[sessionID].CurrentLocation, sessionID);
    }

    pub::Controller::BaseMessage exitEvent = { baseID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::BASE_EXIT, &exitEvent);
    GetBaseDB()->UnloadBase(baseID);
    g_Players[sessionID].AutoSave();

    g_Players[sessionID].ExitedBaseID = g_Players[sessionID].CurrentBase;
    g_Players[sessionID].CurrentBase = 0;
    g_Players[sessionID].EnteredBaseID = 0;
}

// Ignored when the player is in a room already or not on a base.
// Retail: 0x06d17970
void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    if (IsSetID(g_Players[sessionID].CurrentLocation)) return;
    if (!IsSetID(g_Players[sessionID].CurrentBase)) return;
    if (GetBaseDB()->FindLocation(locationID) == nullptr) return;
    g_Players[sessionID].CurrentLocation = locationID;
    GetBaseDB()->EnterLocation(sessionID, locationID);
    pub::Controller::LocationMessage roomEvent = { locationID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::LOCATION_ENTER, &roomEvent);
}

// A player who is not in this room is disconnected in multiplayer.
// Retail: 0x06d17a10
void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    if (!IsSetID(g_Players[sessionID].CurrentBase) ||
        !IsSetID(g_Players[sessionID].CurrentLocation) ||
        g_Players[sessionID].CurrentLocation != locationID)
    {
        g_Players[sessionID].SendClientNullPacket();
        return;
    }
    pub::Controller::LocationMessage roomEvent = { locationID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::LOCATION_EXIT, &roomEvent);
    GetBaseDB()->ExitLocation(sessionID, locationID);
    g_Players[sessionID].CurrentLocation = 0;
}

// full starts the updates of the base, otherwise they stop.
// Retail: 0x06d17ad0
void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full)
{
    if (!g_Players.IsValid(sessionID)) return;
    const PlayerSlot* player = &g_Players[sessionID];
    // Only for the base where the player is.
    if (full && baseID != player->CurrentBase) return;

    GetBaseDB()->BaseInfo(sessionID, baseID, full);
}
// Retail: 0x06d17b40
void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full)
{
    if (!g_Players.IsValid(sessionID)) return;
    const PlayerSlot* player = &g_Players[sessionID];
    // Only for the room where the player is.
    if (full && locationID != player->CurrentLocation) return;

    GetBaseDB()->LocationInfo(sessionID, locationID, full);
}
// The session is not tested.
// Retail: 0x06d45710
void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID)
{
    const unsigned int currentBase = g_Players[sessionID].CurrentBase;
    if (!IsSetID(currentBase)) return;
    if (Universe::GetBase(currentBase) == nullptr) return;
    pub::Controller::BarCharacterSelectMessage selectEvent = { objectID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_OBJ_SELECT, &selectEvent);
}
// Retail: 0x06d17c30
void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& /*info*/, unsigned int sessionID)
{
    pub::Controller::GoodVaporizedMessage msgData = { sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_VAPORIZED, &msgData);
}
// Retail: 0x06d45770
void IServerImpl::MissionResponse(unsigned int offerID, pub::Controller::MissionOfferKind offerKind,
                                 bool accepted, unsigned int sessionID)
{
    pub::Controller::MissionResponseMessage message;
    message.Kind = offerKind;
    message.OfferID = offerID;
    message.Accepted = accepted;
    message.PlayerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::MISSION_RESPONSE, &message);
}
// The session and the size are not tested.
// Retail: 0x06d45840
void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, size);
    TradeResponseInfo info;
    info.Unmarshal(&buffer);

    struct TradeResponseMessage
    {
        CGoodDescList OfferedGoods;
        CGoodDescList RequestedGoods;
        unsigned int SessionID;
    };
    TradeResponseMessage message;
    message.OfferedGoods = info.OfferedGoods;                     // adds the goods to the empty list
    message.RequestedGoods = info.RequestedGoods;
    message.SessionID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::TRADE_RESPONSE, &message);
}

// The cash request comes next. A purchase for which the reputation is too low is refused as a whole.
// Retail: 0x06d17bb0
void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID)
{
    if (!AntiCheat::OnGoodBuy(info, sessionID)) return;
    pub::Controller::GoodBuyMessage msgData = { info.BaseID, info.GoodID, info.Count, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_BUY, &msgData);
}
// The removal of the item comes next.
// Retail: 0x06d17bf0
void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID)
{
    AntiCheat::OnGoodSell(info, sessionID);
    pub::Controller::GoodSellMessage msgData = { info.BaseID, info.GoodID, info.Count, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_SELL, &msgData);
}

// Retail: 0x06d459d0
void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description,
                  unsigned int sessionID)
{
    // Single player only, and not in space.
    if (!SinglePlayer()) return;
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    if (IsSetID(player->ShipObjectID)) return;
    player->SaveGame(charID.Buffer, description, 0);
}
// Single player only. missionID is the description of the save.
// Retail: 0x06d45a30
void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID)
{
    if (!SinglePlayer()) return;
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    player->MissionSave((unsigned int)missionID);
}

// Retail: 0x06d457b0
void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID)
{
    pub::Controller::InterfaceItemUsedMessage msgData = { sessionID, itemID };
    Server_ControllerDispatch(0, pub::Controller::Message::INTERFACE_ITEM_USED, &msgData);
}
void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID)
{
    pub::Controller::AbortMissionMessage msgData = { sessionID, missionID };
    Server_ControllerDispatch(0, pub::Controller::Message::ABORT_MISSION, &msgData);
    g_ServerStats.AbortMissionCount++;
}
void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID)
{
    pub::Controller::RTCDoneMessage msgData = { sessionID, rtcID };
    Server_ControllerDispatch(0, pub::Controller::Message::RTC_DONE, &msgData);
}

// Single player only; between 0 and 2.
// Retail: 0x06d45a90
void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID)
{
    if (!SinglePlayer()) return;
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    // NaN becomes 0.
    if (!(scale > 0.0f)) scale = 0.0f;
    if (scale >= MAX_DIFFICULTY_SCALE) scale = MAX_DIFFICULTY_SCALE;
    player->DifficultyScale = scale;
}
// Retail: 0x06d453d0
unsigned int IServerImpl::GetServerID() const { return g_Players.GetServerID(); }
// Retail: 0x06d453e0
const char* IServerImpl::GetServerSig() const { return g_Players.GetServerSig(); }

// Retail: 0x06ce1050
void IServerImpl::PushToServer(CDAPacket* /*packet*/) {}

// Counts the players now.
// Retail: 0x06d45af0
void IServerImpl::GetServerStats(ServerStats& outStats)
{
    outStats = g_ServerStats;
    unsigned int playerCount = 0;
    PlayerData* slot = g_Players.TraverseActive(nullptr);
    while (slot != nullptr)
    {
        ++playerCount;
        slot = g_Players.TraverseActive(slot);
    }
    outStats.PlayerCount = playerCount;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06d448d0
    void Server_ReadWorldINI(const char* configPath)
    {
        INIReader reader;
        if (!reader.Open(configPath, false)) return;
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Freelancer"))
                continue;
            while (reader.ReadValue())
            {
                if (!reader.IsValue("initial_world"))
                    continue;
                const char* val = reader.GetValueString();
                strncpy_s(g_InitialWorldPath, sizeof(g_InitialWorldPath), val, _TRUNCATE);
                return;
            }
        }
    }

    // Reads the time and the feelings from initial_world. Multiplayer only.
    // Retail: 0x06d44ca0
    void Server_LoadWorldState()
    {
        char dataPath[MAX_PATH];
        DALib::g_DataFileSystem->GetFileSysPath(dataPath, MAX_PATH);
        char worldPath[MAX_PATH];
        _makepath(worldPath, nullptr, dataPath, g_InitialWorldPath, nullptr);

        INIReader reader;
        reader.Open(worldPath, false);

        Server_LoadState(reader);
    }
} // namespace

bool g_AllowPvp = true;

// The text must be shorter than 256 characters; this is not tested.
// Retail: 0x06d5f040
void Server_FormatTString256(FixedString<256>* out, const char* fmt, ...)
{
    char local[sizeof(out->Data)];
    va_list args;
    va_start(args, fmt);
    vsprintf(local, fmt, args);
    va_end(args);
    unsigned int len = (unsigned int)strlen(local);
    if (len >= sizeof(local))
        len = sizeof(local) - 1;
    memcpy(out->Data, local, len);
    out->Data[len] = '\0';
    out->Length = len;
}

// Exported for FLServer.exe and RemoteClient.dll.
extern "C" SERVER_API IServerImpl g_Server;
IServerImpl g_Server;

extern "C" {
    // Retail: 0x06d44760
    SERVER_API IServer* __cdecl GetServerInterface() { return ServerPluginsClientInterface(); }
    // Retail: 0x06d44770
    SERVER_API void* __cdecl GetChatServerInterface()
    {
        return static_cast<IChatServer*>(&g_Server);
    }
}

BOOL WINAPI DllMain(HMODULE module, DWORD fdwReason, LPVOID reserved)
{
    if (fdwReason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(module);
    return TRUE;
}
