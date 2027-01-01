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
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <list>
#include <vector>
#include <cstring>

using pub::Controller::Message;
using pub::Controller::SendToAll;

#pragma comment(lib, "winmm.lib")

IClient* g_ClientInterface = nullptr;
// Stays set after Shutdown.
IChatClient* g_ChatClientInterface = nullptr;

// The record of TRADE_RESPONSE, which no controller of the game reads.
struct TradeResponseMessage
{
    CGoodDescList OfferedGoods;
    CGoodDescList RequestedGoods;
    GameClientID SessionID = NO_CLIENT_ID;
};

namespace
{
    constexpr float MAX_DIFFICULTY_SCALE = 2.0f;

    // The time of the server in seconds is s_Uptime + s_TimeBase. s_Uptime counts since the DLL was
    // loaded and is never reset; the base comes from the save or the world file.
    double s_Uptime = 0.0;
    double s_TimeBase = 0.0;
    Timing::Delta s_TimingDelta;

    // [Freelancer] initial_world.
    char s_InitialWorldFile[MAX_PATH] = {0};
} // namespace

double Server_GetTime()
{
    return s_Uptime + s_TimeBase;
}

double Server_GetUptime()
{
    return s_Uptime;
}

// Writes [Time], the feelings and what the controllers add. Single player only.
// Retail: 0x06d447c0
void Server_SaveSinglePlayerState(ISave* writer)
{
    writer->WriteSection("Time");
    writer->WriteFloat("seconds", (float)Server_GetTime());
    ::Reputation::Save(writer);
    SendToAll<Message::SAVE_GAME>(*writer->GetFile());
}

namespace
{
    // Reads [Time] and the feelings, then the controllers read their sections.
    void LoadServerState(INIReader& reader)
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
        s_TimeBase = time;
        s_TimingDelta.Start();
        ::Reputation::FreeFeelings();
        ::Reputation::LoadFeelings(reader);
        SendToAll<Message::LOAD_GAME>(reader);
    }
} // namespace

// Retail: 0x06d44810
void Server_LoadSinglePlayerState(INIReader& reader)
{
    LoadServerState(reader);
}

// Counted since the start of the server.
ServerStats g_ServerStats = {};

namespace
{
    void ReadWorldINI(const char* configPath);
    void LoadWorldState();
} // namespace

// The client interface starts even when the configuration has failed.
// Retail: 0x06d44b70
bool IServerImpl::Startup(const StartupInfo& info)
{
    s_TimeBase = 0.0;                   // s_Uptime is not reset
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
        ReadWorldINI(info.INIPath);
        Server_LoadInitialDlls(info.INIPath);
        RefreshLoadingProgress();
        if (!SinglePlayer())
            LoadWorldState();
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
    s_Uptime += realDt;

    Server_UpdateSpace(dt);
    Server_UpdateBases(dt);
    Server_UpdateControllers(dt);
    Server_ExpireTimers(dt);
}

void IServerImpl::Connect(const char* serverName, const wchar_t* password) {}

namespace
{
    // The player leaves the room, and the base if he has entered it. A changed client can enter a room
    // and get the lists without a report that it enters the base. The next client gets the same
    // session id, so the id must not stay in any list.
    void LeaveRoomAndBase(GameClientID sessionID)
    {
        GetBaseDB()->RemoveSession(sessionID);
        const BaseRoomID roomID = g_Players[sessionID].CurrentLocation;
        if (IsSetID(roomID))
            g_Server.LocationExit(roomID, sessionID);
        // BaseExit disconnects a client that has not entered a base.
        const UniverseBaseID baseID = g_Players[sessionID].EnteredBaseID;
        if (IsSetID(baseID))
            g_Server.BaseExit(baseID, sessionID);
    }
} // namespace

// The player leaves the room and the base before the logout.
// Retail: 0x06d44fd0
void IServerImpl::DisConnect(GameClientID sessionID, FLConnection type)
{
    (void)type;
    if (!g_Players.IsValid(sessionID)) return;
    LeaveRoomAndBase(sessionID);
    g_Players.Logout(sessionID);
}

// Retail: 0x06d45090
void IServerImpl::OnConnect(GameClientID sessionID)
{
    ServerPluginsConnect(sessionID, DECOMP_HOOK_BEFORE);
    g_ClientInterface->SendServerMiscObjUpdateMotd(sessionID, g_Players.GetMOTD());
    ServerPluginsConnect(sessionID, DECOMP_HOOK_AFTER);
}

// The controllers know the player before the client gets the answer.
void IServerImpl::Login(const LoginInfo& info, GameClientID sessionID)
{
    // A second login of the same session is ignored.
    bool isSP = SinglePlayer();
    if (!isSP)
    {
        const PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
        if (player && player->ClientID != NO_CLIENT_ID) return;
    }
    const LoginStatus result = g_Players.Login(info, sessionID);
    if (result == LOGIN_ACCEPTED) AntiCheat::ResetSession(sessionID);
    if (result == LOGIN_ACCEPTED) SendToAll<Message::PLAYER_LOGIN>(sessionID);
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

// In multiplayer the play of the current character ends. A client that does not report the exit
// from the base must not stay there for the controllers.
void IServerImpl::CharacterInfoReq(GameClientID sessionID, bool sendEmpty)
{
    if (!g_Players.IsValid(sessionID)) return;
    if (!SinglePlayer() && !sendEmpty) LeaveRoomAndBase(sessionID);

    CharacterSet set;

    // sendEmpty is the answer to a failed creation.
    if (!sendEmpty)
        g_Players[sessionID].BuildCharacterSet(set);

    g_ClientInterface->SendServerCharacterInfo(sessionID, set);
}

// The reputation must reach all players before the player enters the system.
void IServerImpl::CharacterSelect(const CharacterID& charID, GameClientID sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerData& slot = g_Players[sessionID];
    if (!SinglePlayer()) LeaveRoomAndBase(sessionID);

    if (!slot.SelectCharacter(charID, sessionID)) return;
    // Also when the character is selected again without a login.
    AntiCheat::ResetSession(sessionID);
    AntiCheat::ExpectBase(sessionID, slot.CurrentBase);

    Server_SendReputationToAll(slot.RepVibe);

    // ArrivalObjID and Position stay 0.
    pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
    enterEvent.SystemID = slot.SystemID;
    enterEvent.OtherSystemID = NO_SYSTEM_ID;
    enterEvent.PlayerID = sessionID;
    SendToAll<Message::SYSTEM_ENTER>(enterEvent);

    ServerCharSelectVerifiedInfo verified;
    verified.VibeHandle = slot.RepVibe;
    verified.ServerTime = Server_GetTime();
    g_ClientInterface->SendServerCharSelectVerified(sessionID, verified);

    int affiliationVibe = slot.RepVibe;
    ReputationGroupID affiliation = NO_AFFILIATION;
    ::Reputation::Vibe::GetAffiliation(affiliationVibe, affiliation, false);

    g_ClientInterface->SendServerMiscObjUpdateAffiliation(sessionID, slot.ShipObjectID, affiliation);
}

// Retail: 0x06ce1050
void IServerImpl::NewCharacterInfoReq(GameClientID /*session_id*/) {}

// Sends the new list, or an empty one on a failure.
// Retail: 0x06d45670
void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, GameClientID sessionID)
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
void IServerImpl::DestroyCharacter(const CharacterID& charID, GameClientID sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];

    player->DestroyCharacter(charID, sessionID);

    CharacterInfoReq(sessionID, false);
}

// Retail: 0x06d45380
void IServerImpl::CharacterSkipAutosave(GameClientID sessionID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    player->SkipNextAutosave();
}

namespace
{
    // Changes of ship, equipment and cash. In multiplayer they are ignored unless the player is on
    // a base.
    bool CanChangeShip(GameClientID sessionID)
    {
        return SinglePlayer() || g_Players[sessionID].EnteredBaseID != NO_BASE_ID;
    }

    // A damaged packet can contain infinity or NaN. The request is then ignored.
    template <typename List>
    bool HasFiniteHealth(const List& items)
    {
        return std::all_of(items.begin(), items.end(),
                           [](const auto& item) { return std::isfinite(item.Health); });
    }

    // A negative count takes away hold space and worth, so it would hide other goods.
    bool HasNegativeCount(const EquipDescList& items)
    {
        return std::any_of(items.begin(), items.end(), [](const EquipDesc& item) { return item.Count < 0; });
    }

    // Whether the player would have more units of an item than an int can count.
    bool ExceedsCountLimit(const EquipDescList& items, GameArchetypeID archID, int added)
    {
        long long total = added;
        for (const EquipDesc& item : items)
        {
            if (item.ArchID == archID)
                total += item.Count;
        }
        return total > INT_MAX;
    }
} // namespace

// Only for the purchase of a ship, so the id must be that of a ship. A mission can take the ship
// away with pub::Player::SetShipAndLoadout.
// Retail: 0x06d17300
void IServerImpl::ReqShipArch(GameArchetypeID archID, GameClientID sessionID)
{
    if (!CanChangeShip(sessionID) || Archetype::GetShip(archID) == nullptr) return;
    if (!AntiCheat::AcceptShipArch(archID, sessionID)) return;
    g_Players[sessionID].SetShipArch(archID);
}
// Negative values become 0.
// Retail: 0x06d17340
void IServerImpl::ReqHullStatus(float hullStatus, GameClientID sessionID)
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
void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, GameClientID sessionID)
{
    if (!CanChangeShip(sessionID) || !HasFiniteHealth(groups)) return;
    if (!AntiCheat::AcceptCollisionGroups(sessionID)) return;
    g_Players[sessionID].SetCollisionGroups(groups);
}
// Retail: 0x06d17420
void IServerImpl::ReqEquipment(const EquipDescList& equipment, GameClientID sessionID)
{
    if (!CanChangeShip(sessionID) || !HasFiniteHealth(equipment) || HasNegativeCount(equipment)) return;
    if (!AntiCheat::AcceptEquipment(equipment, sessionID)) return;
    g_Players[sessionID].LoadEquipment(equipment);
}

// Does nothing: cargo comes with ReqAddItem, ReqRemoveItem and ReqEquipment.
// Retail: 0x06d28880
void IServerImpl::ReqCargo(const EquipDescList& cargo, GameClientID sessionID)
{
    (void)cargo;
    (void)sessionID;
}
// The client gets the id of the new item. An item that the ship does not take on the hardpoint goes
// into the hold.
// Retail: 0x06d17460
void IServerImpl::ReqAddItem(GameArchetypeID archID, const char* hardpoint, int count, float health,
                    bool mounted, GameClientID sessionID)
{
    if (!CanChangeShip(sessionID) || !std::isfinite(health) || count <= 0) return;
    if (ExceedsCountLimit(g_Players[sessionID].Equipment, archID, count)) return;
    if (!AntiCheat::AcceptAddItem(archID, sessionID)) return;
    const bool toHold = mounted && !AntiCheat::AcceptMount(archID, hardpoint, sessionID);
    CacheString hp;
    hp.Value = StringAlloc(toHold ? EquipDesc::CARGO_BAY_HP_NAME.Value : hardpoint, false);
    const unsigned short equipID = g_Players[sessionID].AddEquipment(archID, hp, count, health, mounted && !toHold,
                                                                     /*mission*/false, /*notify*/true);
    AntiCheat::OnAddItem(archID, equipID != 0 ? count : 0, sessionID);
}
// The client has removed the item already, so it is not told. A sale is paid before. When the sale is
// refused, the client gets the list with the item again; it has not changed its cash. A negative
// count other than REMOVE_WHOLE_STACK would add units.
// Retail: 0x06d174e0
void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, GameClientID sessionID)
{
    if (!CanChangeShip(sessionID) || count < REMOVE_WHOLE_STACK) return;
    if (!AntiCheat::AcceptRemoveItem(equipID, count, sessionID))
    {
        g_ClientInterface->SendServerSetEquipment(sessionID, EquipDescVector(g_Players[sessionID].Equipment));
        return;
    }
    g_Players[sessionID].RemoveEquipment(equipID, count, /*notify*/false);
}
// Retail: 0x06d17530
void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health,
                       bool mounted, GameClientID sessionID)
{
    if (!CanChangeShip(sessionID) || !std::isfinite(health) || count < 0) return;
    if (!AntiCheat::AcceptModifyItem(equipID, hardpoint, count, mounted, sessionID)) return;
    CacheString hp;
    hp.Value = StringAlloc(hardpoint, false);
    g_Players[sessionID].ModifyEquipment(equipID, hp, count, health, mounted);
}

// In multiplayer the cash can only be set by the purchase of a ship, up to a limit
// (AntiCheat::AcceptSetCash).
// Retail: 0x06d175a0
void IServerImpl::ReqSetCash(int cash, GameClientID sessionID)
{
    if (!CanChangeShip(sessionID)) return;
    if (!AntiCheat::AcceptSetCash(cash, sessionID)) return;
    g_Players[sessionID].SetCash(cash);
}

// In multiplayer the server computes the amount of a purchase itself, and a sale is paid when the
// item is removed (AntiCheat::CashChange).
// Retail: 0x06d175e0
void IServerImpl::ReqChangeCash(int delta, GameClientID sessionID)
{
    if (!CanChangeShip(sessionID)) return;
    if (!AntiCheat::CashChange(delta, sessionID)) return;
    g_Players[sessionID].AdjustCash(delta, false);
}

// Landing on another base than the one left last counts as a change of the system. In multiplayer
// the test for cheats starts again from this ship and equipment.
// Retail: 0x06d17630
void IServerImpl::BaseEnter(UniverseBaseID baseID, GameClientID sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerData& slot = g_Players[sessionID];
    // Without a character Content has no state for the player.
    if (!slot.HasSelectedCharacter()) return;
    slot.SendLongEquipmentList();
    if (IsSetID(slot.EnteredBaseID)) return;

    const UniverseBaseID exitedBase = slot.ExitedBaseID;
    const Universe::IBase* base = Universe::GetBase(baseID);
    if (base == nullptr) return;

    if (exitedBase != NO_BASE_ID && baseID != NO_BASE_ID && exitedBase != baseID)
    {
        const StarSystemID oldSystem = slot.SystemID;
        const StarSystemID newSystem = base->SystemID;
        pub::Controller::SystemExitMessage leaveEvent = { oldSystem, newSystem, sessionID };
        SendToAll<Message::SYSTEM_EXIT>(leaveEvent);
        slot.SystemID = newSystem;
        // ArrivalObjID and Position stay 0.
        pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
        enterEvent.SystemID = newSystem;
        enterEvent.OtherSystemID = oldSystem;
        enterEvent.PlayerID = sessionID;
        SendToAll<Message::SYSTEM_ENTER>(enterEvent);
    }

    slot.CurrentBase = baseID;
    slot.LastBaseID = baseID;
    slot.EnteredBaseID = baseID;

    GetBaseDB()->LoadBase(baseID);

    pub::Controller::BaseMessage baseEvent = { baseID, sessionID };
    SendToAll<Message::BASE_ENTER>(baseEvent);

    if (!SinglePlayer())
    {
        g_Players[sessionID].ResetTotalEarned();
        g_Players[sessionID].SnapshotEquipment();
        AntiCheat::OnBaseEnter(sessionID);
    }
}

// A player who is not on this base is disconnected in multiplayer.
// Retail: 0x06d177b0
void IServerImpl::BaseExit(UniverseBaseID baseID, GameClientID sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    if (!IsSetID(g_Players[sessionID].EnteredBaseID) || baseID != g_Players[sessionID].EnteredBaseID)
    {
        g_Players[sessionID].DisconnectForCheat();
        return;
    }
    AntiCheat::OnBaseExit(sessionID);
    if (IsSetID(g_Players[sessionID].CurrentLocation))
    {
        LocationInfoRequest(g_Players[sessionID].CurrentLocation, sessionID, false);
        LocationExit(g_Players[sessionID].CurrentLocation, sessionID);
    }

    pub::Controller::BaseMessage exitEvent = { baseID, sessionID };
    SendToAll<Message::BASE_EXIT>(exitEvent);
    GetBaseDB()->UnloadBase(baseID);
    g_Players[sessionID].AutoSave();

    g_Players[sessionID].ExitedBaseID = g_Players[sessionID].CurrentBase;
    g_Players[sessionID].CurrentBase = NO_BASE_ID;
    g_Players[sessionID].EnteredBaseID = NO_BASE_ID;
}

// Ignored when the player is in a room already or not on a base, in multiplayer also when the room is
// on another base. In single player the start_room of a story scene can be on another base.
// Retail: 0x06d17970
void IServerImpl::LocationEnter(BaseRoomID locationID, GameClientID sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    if (IsSetID(g_Players[sessionID].CurrentLocation)) return;
    if (!IsSetID(g_Players[sessionID].CurrentBase)) return;
    const RoomEntry* const room = GetBaseDB()->FindLocation(locationID);
    if (room == nullptr) return;
    if (!SinglePlayer() && room->BaseID != g_Players[sessionID].CurrentBase) return;
    g_Players[sessionID].CurrentLocation = locationID;
    GetBaseDB()->EnterLocation(sessionID, locationID);
    pub::Controller::LocationMessage roomEvent = { locationID, sessionID };
    SendToAll<Message::LOCATION_ENTER>(roomEvent);
}

// A player who is not in this room is disconnected in multiplayer.
// Retail: 0x06d17a10
void IServerImpl::LocationExit(BaseRoomID locationID, GameClientID sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    if (!IsSetID(g_Players[sessionID].CurrentBase) ||
        !IsSetID(g_Players[sessionID].CurrentLocation) ||
        g_Players[sessionID].CurrentLocation != locationID)
    {
        g_Players[sessionID].DisconnectForCheat();
        return;
    }
    pub::Controller::LocationMessage roomEvent = { locationID, sessionID };
    SendToAll<Message::LOCATION_EXIT>(roomEvent);
    GetBaseDB()->ExitLocation(sessionID, locationID);
    g_Players[sessionID].CurrentLocation = NO_ROOM_ID;
}

// full starts the updates of the base, otherwise they stop.
// Retail: 0x06d17ad0
void IServerImpl::BaseInfoRequest(UniverseBaseID baseID, GameClientID sessionID, bool full)
{
    if (!g_Players.IsValid(sessionID)) return;
    const PlayerSlot* player = &g_Players[sessionID];
    // Only for the base where the player is.
    if (full && baseID != player->CurrentBase) return;

    GetBaseDB()->BaseInfo(sessionID, baseID, full);
}
// Retail: 0x06d17b40
void IServerImpl::LocationInfoRequest(BaseRoomID locationID, GameClientID sessionID, bool full)
{
    if (!g_Players.IsValid(sessionID)) return;
    const PlayerSlot* player = &g_Players[sessionID];
    // Only for the room where the player is.
    if (full && locationID != player->CurrentLocation) return;

    GetBaseDB()->LocationInfo(sessionID, locationID, full);
}
// The session is not tested.
// Retail: 0x06d45710
void IServerImpl::GFObjSelect(unsigned int characterID, GameClientID sessionID)
{
    const UniverseBaseID currentBase = g_Players[sessionID].CurrentBase;
    if (!IsSetID(currentBase)) return;
    if (Universe::GetBase(currentBase) == nullptr) return;
    pub::Controller::BarCharacterSelectMessage selectEvent = { characterID, sessionID };
    SendToAll<Message::GF_OBJ_SELECT>(selectEvent);
}
// Retail: 0x06d17c30
void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& /*info*/, GameClientID sessionID)
{
    pub::Controller::GoodVaporizedMessage msgData = { sessionID };
    SendToAll<Message::GF_GOOD_VAPORIZED>(msgData);
}
// Retail: 0x06d45770
void IServerImpl::MissionResponse(unsigned int offerID, pub::Controller::MissionOfferKind offerKind,
                                 bool accepted, GameClientID sessionID)
{
    pub::Controller::MissionResponseMessage message;
    message.Kind = offerKind;
    message.OfferID = offerID;
    message.Accepted = accepted;
    message.PlayerID = sessionID;
    SendToAll<Message::MISSION_RESPONSE>(message);
}
// The session and the size are not tested.
// Retail: 0x06d45840
void IServerImpl::TradeResponse(const unsigned char* data, int size, GameClientID sessionID)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, size);
    TradeResponseInfo info;
    info.Unmarshal(&buffer);

    TradeResponseMessage message;
    message.OfferedGoods = info.OfferedGoods;                     // adds the goods to the empty list
    message.RequestedGoods = info.RequestedGoods;
    message.SessionID = sessionID;
    SendToAll<Message::TRADE_RESPONSE>(message);
}

// The cash request comes next. A purchase for which the reputation is too low is refused as a whole.
// Retail: 0x06d17bb0
void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, GameClientID sessionID)
{
    if (!AntiCheat::OnGoodBuy(info, sessionID)) return;
    pub::Controller::GoodBuyMessage msgData = { info.BaseID, info.GoodID, info.Count, sessionID };
    SendToAll<Message::GF_GOOD_BUY>(msgData);
}
// The removal of the item comes next.
// Retail: 0x06d17bf0
void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, GameClientID sessionID)
{
    AntiCheat::OnGoodSell(info, sessionID);
    pub::Controller::GoodSellMessage msgData = { info.BaseID, info.GoodID, info.Count, sessionID };
    SendToAll<Message::GF_GOOD_SELL>(msgData);
}

// Retail: 0x06d459d0
void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description,
                  GameClientID sessionID)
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
void IServerImpl::MissionSaveB(GameClientID sessionID, unsigned long missionID)
{
    if (!SinglePlayer()) return;
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    player->MissionSave((unsigned int)missionID);
}

// Retail: 0x06d457b0
void IServerImpl::InterfaceItemUsed(GameClientID sessionID, unsigned int itemID)
{
    pub::Controller::InterfaceItemUsedMessage msgData = { sessionID, itemID };
    SendToAll<Message::INTERFACE_ITEM_USED>(msgData);
}
void IServerImpl::AbortMission(GameClientID sessionID, unsigned int missionType)
{
    pub::Controller::AbortMissionMessage msgData = { sessionID, missionType };
    SendToAll<Message::ABORT_MISSION>(msgData);
    g_ServerStats.AbortMissionCount++;
}
void IServerImpl::RTCDone(GameClientID sessionID, unsigned int rtcID)
{
    pub::Controller::RTCDoneMessage msgData = { sessionID, rtcID };
    SendToAll<Message::RTC_DONE>(msgData);
}

// Single player only; between 0 and 2.
// Retail: 0x06d45a90
void IServerImpl::ReqDifficultyScale(float scale, GameClientID sessionID)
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
    outStats.PlayerCount = 0;
    for ([[maybe_unused]] const PlayerData& player : g_Players.ActivePlayers())
        ++outStats.PlayerCount;
}

namespace
{
    // Retail: 0x06d448d0
    void ReadWorldINI(const char* configPath)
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
                strncpy_s(s_InitialWorldFile, sizeof(s_InitialWorldFile), val, _TRUNCATE);
                return;
            }
        }
    }

    // Reads the time and the feelings from initial_world. Multiplayer only.
    // Retail: 0x06d44ca0
    void LoadWorldState()
    {
        INIReader reader;
        reader.Open(Server_InitialWorldPath().c_str(), false);

        LoadServerState(reader);
    }
} // namespace

std::string Server_InitialWorldPath()
{
    char dataPath[MAX_PATH];
    DALib::g_DataFileSystem->GetFileSysPath(dataPath, MAX_PATH);
    char worldPath[MAX_PATH];
    _makepath(worldPath, nullptr, dataPath, s_InitialWorldFile, nullptr);
    return worldPath;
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
