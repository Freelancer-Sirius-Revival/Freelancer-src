// PlayerData, the record of one connected client: login, characters, visits, tests for cheats,
// equipment, cash and trade requests.
//
// Retail: Server.dll, Server\PlayerDB.cpp (class PlayerData).

#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/GoodList.h"
#include "Server/PlayerDB.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "SaveGame.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Space/SrvGameObject.h"
#include "Server/CharacterSet.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"
#include "AntiCheat.h"
#include <windows.h>
#include <cstdlib>
#include <climits>
#include <cstring>
#include <cstdio>
#include <vector>
#include <list>
#include <map>
#include <io.h>
#include <wchar.h>
#include "Server/SpaceObjInfo.h"
#include "Server/Controller.h"
#include "Common/DecompExtended.h"
#include "Common/ResaleFractions.h"
#include <cstddef>

char g_RestartFileName[RESTART_FILENAME_SIZE] = "Restart";

// Constants local to this file.
namespace
{
    constexpr int CLEARED_SLOT_BYTE = 0xcd;
    constexpr int TEARDOWN_CASH = 666;
    constexpr int STACK_COUNT_LIMIT = 1000000;
    constexpr float USED_PRICE_ROUNDING = 0.4999989867f;
} // namespace

// From decomp_extended.ini.
namespace
{
    constexpr double DEFAULT_MAX_DISTANCE_FROM_ORIGIN = 750000.0;
    constexpr int DEFAULT_MAX_CASH = 999999999;

    // [Server] max_distance_from_origin, squared
    double s_MaxDistanceFromOriginSq = DEFAULT_MAX_DISTANCE_FROM_ORIGIN * DEFAULT_MAX_DISTANCE_FROM_ORIGIN;

    // [Economy] max_cash
    int s_MaxCash = DEFAULT_MAX_CASH;

    // [Saves] reuse_restart_file: single player loads an existing Restart.fl. Otherwise the file
    // is written again at each login.
    bool s_ReuseRestartFile = false;

    // [Loot] wreck_loot_once: the stored flags of a wreck count. Otherwise a visited wreck gives
    // its loot again.
    bool s_WreckLootOnce = true;

    const DecompExtended::Key PLAYER_DATA_KEYS[] = {
        DecompExtended::Double("Server", "max_distance_from_origin", &s_MaxDistanceFromOriginSq,
                             DEFAULT_MAX_DISTANCE_FROM_ORIGIN, DecompExtended::SIDE_SERVER, "m",
                             "Distance from the system origin beyond which the server destroys a "
                             "player ship in multiplayer.")
            .AtLeast(0.0)
            .Squared(),
        DecompExtended::Int("Economy", "max_cash", &s_MaxCash, DEFAULT_MAX_CASH,
                          DecompExtended::SIDE_SERVER, "credits",
                          "Maximum player balance and net worth used by the multiplayer "
                          "cheat detector. The upper limit of 1073741823 keeps the "
                          "sum of two capped amounts within a signed 32-bit integer.")
            .Range(0.0, (double)(INT_MAX / 2)),
        DecompExtended::Bool("Saves", "reuse_restart_file", &s_ReuseRestartFile, false,
                           DecompExtended::SIDE_SERVER,
                           "Single player loads the existing Restart.fl at login. Off: the old "
                           "Restart.fl is skipped and written anew from the new-game template "
                           "at every login."),
        DecompExtended::Text("Saves", "restart_file_name", g_RestartFileName, "Restart",
                           DecompExtended::SIDE_SERVER,
                           "Name, without .fl, of the save in each account folder that a new "
                           "single player game starts from; it is never offered for deletion. "
                           "A save of the old name counts as an ordinary save.")
            .FileName(),
        DecompExtended::Bool("Loot", "wreck_loot_once", &s_WreckLootOnce, true,
                           DecompExtended::SIDE_SERVER,
                           "A wreck a player has already looted drops no cargo for that player "
                           "again. Off: only the wreck's own visit value decides, so story "
                           "wrecks can be looted again in later sessions."),
    };

    DecompExtended::Registration s_PlayerDataKeysRegistration(PLAYER_DATA_KEYS);
} // namespace

// Disconnects the client in multiplayer.
// Retail: 0x06d48d20
void PlayerData::SendClientNullPacket()
{
    if (SinglePlayer()) return;
    g_ClientInterface->PushToClient(ClientID, nullptr);
}

// Loads all saved characters of the account. Single player creates a missing Restart.fl.
// In multiplayer PlayerDB::LoadUserData has registered the account.
// Retail: 0x06d48e80
LoginStatus PlayerData::LoginAccount(const char* accountDir, const LoginInfo& info,
                                        unsigned int sessionID)
{
    {
        CaseInsensitiveWString loginName(info.AccountName, wcslen(info.AccountName));
        Account = g_Players.FindAccountFromName(loginName);
    }
    CAccount* account = Account;
    if (account != nullptr)
    {
        if (account->Locked)
            return LOGIN_ACCOUNT_LOCKED;
        if (!account->NotBanned)
            return LOGIN_BANNED;
    }
    ClientID = sessionID;
    if (account != nullptr)
        account->ClientID = sessionID;
    wcscpy(AccountName, info.AccountName);

    LoginStatus result = LOGIN_NO_CHARACTER;
    if (_access(accountDir, ACCESS_READ_WRITE) == 0)
    {
        char searchPattern[MAX_PATH];
        _makepath(searchPattern, nullptr, accountDir, "*", "fl");
        struct _finddata_t findData;
        intptr_t const findHandle = _findfirst(searchPattern, &findData);
        char restartName[MAX_PATH];
        sprintf(restartName, "%s.fl", g_RestartFileName);
        bool foundRestart = false;
        if (findHandle != INVALID_FIND_HANDLE)
        {
            int findResult = 0;
            while (findResult == 0)
            {
                bool const skip = !s_ReuseRestartFile && SinglePlayer() &&
                                  _stricmp(findData.name, restartName) == 0;
                if (!skip && LoadSavedCharacter(accountDir, findData.name))
                {
                    result = LOGIN_ACCEPTED;
                    if (!foundRestart && _stricmp(findData.name, restartName) == 0)
                        foundRestart = true;
                }
                findResult = _findnext(findHandle, &findData);
            }
        }
        _findclose(findHandle);

        if (SinglePlayer())
        {
            if (!foundRestart && g_Players.CreateRestartFile(accountDir) &&
                LoadSavedCharacter(accountDir, restartName))
            {
                result = LOGIN_ACCEPTED;
            }
        }
        else
        {
            result = LOGIN_ACCEPTED;
            g_Fdump(FDUMP_NOTICE, "LOG: Login on account %S (\"%s\")\n",
                  Server_LogName(info.AccountName).c_str(), accountDir);
            Account->SetDirectoryPath(accountDir);
        }
    }

    SystemID = 0;
    ShipObjectID = 0;
    CreatedShipID = 0;
    LongEquipmentListPending = false;
    CurrentBase = 0;
    EnteredBaseID = 0;
    LastBaseID = 0;
    CurrentLocation = 0;
    CharID = 0;
    {
        CaseInsensitiveWString loginName(info.AccountName, wcslen(info.AccountName));
        Account = g_Players.FindAccountFromName(loginName);
    }
    ExitedBaseID = 0;
    return result;
}

// Ends the trade requests, frees the reputation and the account, and clears the slot.
// Retail: 0x06d49230
void PlayerData::Teardown()
{
    PlayerDB& db = g_Players;

    // The request of this player.
    if (TradeRequestPartner != 0)
    {
        unsigned int const partner = TradeRequestPartner;
        g_ClientInterface->SendCommonPlayerTradeStopTradeRequest(partner,
                                                                  db[ClientID].ShipObjectID);
        std::vector<unsigned int>& partnerInbound = db[partner].InboundTradeRequests;
        for (size_t index = 0; index < partnerInbound.size();)
        {
            if (partnerInbound[index] == ClientID)
            {
                partnerInbound.erase(partnerInbound.begin()
                                     + (std::ptrdiff_t)index);
            }
            else
            {
                ++index;
            }
        }
        TradeRequestPartner = 0;
    }

    // The requests of other players.
    for (size_t index = 0; index < InboundTradeRequests.size(); ++index)
    {
        PlayerData& requesterSlot = db[InboundTradeRequests[index]];
        if (requesterSlot.TradeRequestPartner == 0) continue;
        g_ClientInterface->SendCommonPlayerTradeStopTradeRequest(requesterSlot.TradeRequestPartner,
                                                                  db[requesterSlot.ClientID].ShipObjectID);
        requesterSlot.TradeRequestPartner = 0;
    }
    InboundTradeRequests.clear();

    if (RepVibe != NO_VIBE_ID)
    {
        pub::Reputation::Free(RepVibe);
        RepVibe = NO_VIBE_ID;
    }

    std::memset(AccountName, CLEARED_SLOT_BYTE, sizeof(AccountName));
    SavedCharacters.clear();
    ShipArchetype = 0;
    RelativeHealth = 0.0f;
    Equipment.Clear();
    CollisionGroups.clear();
    std::memset(&ComCostume, CLEARED_SLOT_BYTE, sizeof(ComCostume));
    Voice[0] = '\0';
    std::memset(&BaseCostume, CLEARED_SLOT_BYTE, sizeof(BaseCostume));
    InitialPos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(InitialOrnt);
    Cash = TEARDOWN_CASH;
    NumKills = 0;
    NumMissionSuccesses = 0;
    NumMissionFailures = 0;
    AutosaveSkipPending = false;
    SaveFailureCount = 0;
    ClientID = 0;
    CheatReported = false;

    // Account itself stays.
    CAccount* account = Account;
    if (account != nullptr)
    {
        account->ClientID = 0;
    }

    EquipIDGenerator.Reset();

    SystemID = 0;
    ShipObjectID = 0;
    CreatedShipID = 0;
    LongEquipmentListPending = false;
    CurrentBase = 0;
    EnteredBaseID = 0;
    LastBaseID = 0;
    CurrentLocation = 0;
    CharID = 0;
    ExitedBaseID = 0;
    StartingRing.ID = CreateID("NO WHERE");
    SelectedCharacter.Invalidate();
    // GroupMissionID stays.
    Group = nullptr;
    GroupMissionSetBy = 0;
    VisitMap.clear();
    // Some fields keep their values: RankLevel, MoneyNeededToNextRank, TotalEarned, the equipment
    // snapshot, WeaponGroupName, MissionLog, InterfaceState, the pending visits, DifficultyScale,
    // TradeOffer and GroupMissionID.
}

// Retail: 0x06d494f0
PlayerData::PlayerData()
    : CurrentLocation(0), CurrentBase(0), Cash(0), SystemID(0), ShipArchetype(0),
      EnteredBaseID(0), Equipment(), CollisionGroups(), EquipSnapshotArch(0),
      EquipSnapshot(), RankLevel(0), MoneyNeededToNextRank(0),
      DifficultyScale(1.0f), NumKills(0), NumMissionSuccesses(0),
      NumMissionFailures(0), RepVibe(NO_VIBE_ID), RelativeHealth(0.0f), Group(nullptr),
      GroupMissionID(0), GroupMissionSetBy(0), TotalEarned(0), ClientID(0),
      CheatReported(false), AutosaveSkipPending(false), SaveFailureCount(0), StartingRing{0},
      SelectedCharacter(), WeaponGroupName(), InterfaceState(0), MissionLog(),
      VisitMap(), PendingVisits(), EquipIDGenerator(), TradeOffer(nullptr),
      TradeRequestPartner(0), InboundTradeRequests(), ShipObjectID(0),
      LastBaseID(0), Account(nullptr), SavedCharacters(), CreatedShipID(0), LongEquipmentListPending(false),
      CharID(0), ExitedBaseID(0)
{
    for (int part = 0; part < COSTUME_PART_COUNT; ++part)
    {
        ComCostume.PartIDs[part] = 0;
        BaseCostume.PartIDs[part] = 0;
    }
    ComCostume.AccessoryCount = 0;
    BaseCostume.AccessoryCount = 0;
    Voice[0] = '\0';
    for (int accessory = 0; accessory < (int)COSTUME_ACCESSORY_CAPACITY; ++accessory)
    {
        ComCostume.AccessoryIDs[accessory] = 0;
        BaseCostume.AccessoryIDs[accessory] = 0;
    }
    for (size_t index = 1; index < sizeof(Voice); ++index)
        Voice[index] = '\0';
    for (size_t index = 0; index < sizeof(AccountName) / sizeof(AccountName[0]); ++index)
        AccountName[index] = L'\0';
    InitialPos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(InitialOrnt);
}

// Destroys the ship of a multiplayer player who is too far from the origin of the system, and
// returns false.
// Retail: 0x06d498f0
bool PlayerData::CheckPositionBound(Vector const* position)
{
    if (SinglePlayer())
        return true;
    CSrvGameObject* const shipObj = Server_LookupLiveObject(ShipObjectID);
    if (shipObj == nullptr)
        return true;
    double const x = position->x;
    double const y = position->y;
    double const z = position->z;
    double const distSq = x * x + y * y + z * z;
    if (!(distSq > s_MaxDistanceFromOriginSq))
        return true;
    shipObj->Destroy(DESTROY_FUSE, ShipObjectID);
    return false;
}

// Helpers local to this file.
namespace
{
    // Restart.fl comes first, then AutoSave.fl, then the latest save.
    // Retail: 0x06d49960
    bool CharacterInfoGoesBefore(CharacterSet::CharacterInfo const& newObject,
                                  CharacterSet::CharacterInfo const& existing)
    {
        if (newObject.IsRestart != existing.IsRestart)
            return newObject.IsRestart;
        if (newObject.IsAutoSave != existing.IsAutoSave)
            return newObject.IsAutoSave;
        FILETIME newTime;
        newTime.dwLowDateTime = newObject.TimestampLow;
        newTime.dwHighDateTime = newObject.TimestampHigh;
        FILETIME existingTime;
        existingTime.dwLowDateTime = existing.TimestampLow;
        existingTime.dwHighDateTime = existing.TimestampHigh;
        LONG const order = CompareFileTime(&newTime, &existingTime);
        return order == 1;
    }
} // namespace

// Saves the selected multiplayer character, and the player leaves the world.
// Retail: 0x06d499c0
void PlayerData::BuildCharacterSet(CharacterSet& out)
{
    if (IsMPServer() && SelectedCharacter.Buffer[0] != '\0')
    {
        AutoSave();

        unsigned int const sessionID = ClientID;
        PlayerData& owner = g_Players[sessionID];

        PlayerDB_LeaveSystem(owner, sessionID);
        PlayerDB_LeaveBase(owner, sessionID);

        unsigned int const systemField = owner.SystemID;
        if (IsSetID(systemField))
        {
            pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
            Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
        }

        if (owner.TradeOffer != nullptr)
            GetServerInterface()->TerminateTrade(sessionID, TRADE_END_INTERRUPTED);
    }

    char restartName[MAX_PATH];
    char autoSaveName[MAX_PATH];
    sprintf(restartName, "%s.fl", g_RestartFileName);
    sprintf(autoSaveName, "%s.fl", "AutoSave");

    for (auto const& [characterID, saved] : SavedCharacters)
    {
        CharacterSet::CharacterInfo* info = new CharacterSet::CharacterInfo();

        info->ID = characterID;
        info->IsRestart = _stricmp(restartName, saved.FileName) == 0;
        info->IsAutoSave = _stricmp(autoSaveName, saved.FileName) == 0;
        info->Name = saved.Name;
        info->Description = saved.Description;
        info->DescripStrID = saved.DescripStrID;
        info->TimestampLow = saved.TimestampLow;
        info->TimestampHigh = saved.TimestampHigh;

        // The client shows the text of the id.
        if (info->IsAutoSave)
        {
            info->Description = L"";
            info->DescripStrID = CharacterSet::CharacterInfo::AUTOSAVE_DESCRIP_STRID;
        }

        info->ShipArchetype = saved.ShipArchetype;
        info->Money = saved.Money;
        info->NumKills = saved.NumKills;
        info->NumMissionSuccesses = saved.NumMissionSuccesses;
        info->NumMissionFailures = saved.NumMissionFailures;
        info->HullStatus = saved.HullStatus;
        info->Equipment = saved.Equipment;
        info->CollisionGroups = saved.CollisionGroups;
        info->SystemID = saved.SystemID;
        info->BaseID = saved.BaseID;
        info->LocationID = saved.LocationID;
        info->VoiceID = CreateID(saved.Voice.Data);
        info->Rank = saved.Rank;
        info->BaseCostume.CopyFrom(&saved.BaseCostume);
        info->ComCostume.CopyFrom(&saved.ComCostume);

        // Inserts by CharacterInfoGoesBefore.
        MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
        MetaNode<CharacterSet::CharacterInfo>* previous = nullptr;
        bool placed = false;
        while (out.Characters.Traverse(node, true))
        {
            if (CharacterInfoGoesBefore(*info, *node->Data))
            {
                out.Characters.InsertAfter(previous, info);
                placed = true;
                break;
            }
            previous = node;
        }
        if (!placed)
            out.Characters.Append(info);
    }

    out.SaveFailureCount = SaveFailureCount;
    SaveFailureCount = 0;
}

// false for Restart.fl, which cannot be deleted. The selected character is deselected first.
// Retail: 0x06d49f60
bool PlayerData::DestroyCharacter(CharacterID const& id, unsigned int sessionID)
{
    if (SelectedCharacter == id)
        DeselectCharacter(sessionID);

    std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
        SavedCharacters.find(id);
    if (it == SavedCharacters.end())
        return false;
    PlayerData::SavedCharacter& record = it->second;

    char restartName[sizeof(record.FileName)];
    sprintf(restartName, "%s.fl", g_RestartFileName);
    if (_stricmp(record.FileName, restartName) == 0)
        return false;

    char accountDirName[MAX_PATH];
    if (IsMPServer())
    {
        Server_AccountDirName(accountDirName, AccountName);
    }
    else
    {
        wcstombs(accountDirName, AccountName, MAX_PATH);
    }
    char accountDir[MAX_PATH];
    _makepath(accountDir, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);
    char path[MAX_PATH];
    _makepath(path, nullptr, accountDir, record.FileName, nullptr);

    // record.FileName changes too.
    _strlwr(record.FileName);

    CaseInsensitiveString characterKey(record.FileName);
    g_Players.DeleteCharacterFromID(characterKey);

    _unlink(path);

    SavedCharacters.erase(it);

    if (!SinglePlayer())
    {
        g_Fdump(FDUMP_NOTICE, "LOG: Delete character on account %S (\"%s\")\n",
              Server_LogName(AccountName).c_str(), path);
    }
    return true;
}

// Always true outside a multiplayer server.
// Retail: 0x06d4a1e0
bool PlayerData::HasSelectedCharacter() const
{
    if (!IsMPServer())
        return true;
    return SelectedCharacter.Buffer[0] != '\0';
}

// Constants local to this file.
namespace
{
    const wchar_t CHAT_BAD_NAME[] = L">>>BAD   NAME<<<";
} // namespace

// Belongs to the reputation of the player.
// Retail: 0x06d4eda0
const wchar_t* PlayerData::GetCharacterName() const
{
    const wchar_t* displayName = CHAT_BAD_NAME;
    FmtStr name1;
    FmtStr name2;
    ::Reputation::Vibe::GetName(RepVibe, name1, name2, displayName);
    return displayName;
}

// After a death: the ship comes back with the hull and the mounted equipment of the last save on
// a base, and keeps what it carries of shield batteries, repair kits, ammunition, mines and
// countermeasures. The result is also the new state of the saved character. Multiplayer only.
// Retail: 0x06d4a200
void PlayerData::ReloadShipData()
{
    if (!IsMPServer())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "reload_ship_data() is not valid in singleplayer\n");
    }
    CurrentBase = LastBaseID;

    PlayerData::SavedCharacter& record =
        SavedCharacters[SelectedCharacter];

    RelativeHealth = record.BaseHullStatus;
    CollisionGroups = record.BaseCollisionGroups;

    std::list<EquipDesc> kept;
    std::list<EquipDesc>::const_iterator base;
    for (base = record.BaseEquipment.begin(); base != record.BaseEquipment.end();
         ++base)
    {
        if (base->Equipped)
            kept.push_back(*base);
    }
    std::list<EquipDesc>::const_iterator cur;
    for (cur = Equipment.begin(); cur != Equipment.end(); ++cur)
    {
        if (cur->Equipped)
            continue;
        Archetype::CEquipmentArchetype const* const arch = Archetype::GetEquipment(cur->ArchID);
        // The id comes from a save or a client and can be unknown.
        if (arch == nullptr)
            continue;
        Archetype::AClassType const aClassType = arch->GetClassType();
        if (aClassType == Archetype::A_CLASS_SHIELD_BATTERY ||
            aClassType == Archetype::A_CLASS_REPAIR_KIT ||
            aClassType == Archetype::A_CLASS_MUNITION ||
            aClassType == Archetype::A_CLASS_MINE ||
            aClassType == Archetype::A_CLASS_COUNTER_MEASURE)
        {
            kept.push_back(*cur);
        }
    }

    Equipment.Clear();
    Equipment.Assign(kept.begin(), kept.end());
    record.BaseEquipment = Equipment;
    record.Equipment = Equipment;
}

// The player leaves the world without a logout. Multiplayer only.
// Retail: 0x06d4a4a0
void PlayerData::DeselectCharacter(unsigned int sessionID)
{
    if (SinglePlayer())
        return;
    PlayerData& owner = g_Players[sessionID];
    if (!SelectedCharacter.IsValid())
        return;

    PlayerDB_LeaveSystem(owner, sessionID);
    PlayerDB_LeaveBase(owner, sessionID);

    // Never true, as in PlayerDB::Cleanup.
    unsigned int const systemField = owner.SystemID;
    if (IsSetID(systemField))
    {
        pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    if (owner.TradeOffer != nullptr)
        GetServerInterface()->TerminateTrade(sessionID, TRADE_END_INTERRUPTED);

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &sessionID);

    if (owner.Group != nullptr)
        owner.Group->HandleClientLogout(sessionID);

    unsigned int const maxPlayers = g_Players.GetMaxPlayerCount();
    for (unsigned int other = 1; other <= maxPlayers; ++other)
    {
        if (!g_Players.IsValid(other) || other == sessionID)
            continue;
        g_ClientInterface->SendServerPlayerListRemove(other, sessionID);
    }

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGIN, &sessionID);

    SelectedCharacter.Buffer[0] = '\0';
}

// In multiplayer the player first leaves the world with the old character, then he and the other
// players get each other's names, groups, ranks and systems.
// Retail: 0x06d4a5d0
bool PlayerData::SelectCharacter(CharacterID const& id, unsigned int sessionID)
{
    std::map<CharacterID, PlayerData::SavedCharacter>::iterator found =
        SavedCharacters.find(id);
    if (found == SavedCharacters.end())
        return false;
    PlayerData::SavedCharacter const& record = found->second;

    if (!SinglePlayer())
    {
        PlayerData& owner = g_Players[sessionID];

        unsigned int ownGroupID = 0;
        if (g_Players.IsValid(sessionID) && owner.Group != nullptr)
            ownGroupID = owner.Group->GetID();

        if (SelectedCharacter.Buffer[0] != '\0')
        {
            PlayerDB_LeaveSystem(owner, sessionID);
            PlayerDB_LeaveBase(owner, sessionID);

            unsigned int const systemField = owner.SystemID;
            if (IsSetID(systemField))
            {
                pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
                Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
            }

            if (owner.TradeOffer != nullptr)
                GetServerInterface()->TerminateTrade(sessionID, TRADE_END_INTERRUPTED);

            // Selecting the same character again does not remove the player from the lists.
            if (id != SelectedCharacter)
            {
                Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &sessionID);

                // The player leaves the group.
                if (owner.Group != nullptr)
                {
                    owner.Group->HandleClientLogout(sessionID);
                    ownGroupID = 0;
                }

                unsigned int const maxPlayers = g_Players.GetMaxPlayerCount();
                for (unsigned int other = 1; other <= maxPlayers; ++other)
                {
                    if (!g_Players.IsValid(other) || other == sessionID)
                        continue;
                    g_ClientInterface->SendServerPlayerListRemove(other, sessionID);
                }

                Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGIN, &sessionID);
            }
        }

        SelectedCharacter = id;

        g_ClientInterface->SendServerPlayerListClear(sessionID);

        wchar_t const* const recordName = record.Name.c_str();

        unsigned int const maxPlayers = g_Players.GetMaxPlayerCount();
        for (unsigned int other = 1; other <= maxPlayers; ++other)
        {
            if (!g_Players.IsValid(other))
                continue;
            PlayerData& otherSlot = g_Players[other];
            // Players without a character are not in the lists.
            if (IsMPServer() && otherSlot.SelectedCharacter.Buffer[0] == '\0')
                continue;

            int otherVibe = otherSlot.RepVibe;
            unsigned int otherRank;
            ::Reputation::Vibe::GetRank(otherVibe, otherRank);

            unsigned int otherGroupID = 0;
            if (otherSlot.Group != nullptr)
                otherGroupID = otherSlot.Group->GetID();

            if (other != sessionID)
            {
                wchar_t const* otherName = otherSlot.GetCharacterName();
                g_ClientInterface->SendServerPlayerListAdd(sessionID, otherName, other, true);
                g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(sessionID, other, otherGroupID);
                g_ClientInterface->SendServerMiscObjUpdateRank(sessionID, other,
                                                                (int)otherRank);
                g_ClientInterface->SendServerMiscObjUpdateSystem(sessionID, other,
                                                                  otherSlot.SystemID);
            }

            // Also to the player himself.
            g_ClientInterface->SendServerPlayerListAdd(other, recordName, sessionID, false);
            g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(other, sessionID, ownGroupID);
            g_ClientInterface->SendServerMiscObjUpdateRank(other, sessionID,
                                                            (int)record.Rank);
            g_ClientInterface->SendServerMiscObjUpdateSystem(other, sessionID, record.SystemID);
        }
    }

    return LoadSelectedCharacter(record, sessionID);
}

// Pending visits do not count: otherwise the first dropped item would block the others of the
// wreck.
// Retail: 0x06d4b200
bool PlayerData::ShouldQueueVisit(unsigned int solarID, unsigned char flags) const
{
    std::map<unsigned int, unsigned char>::const_iterator found = VisitMap.find(solarID);
    if (found != VisitMap.end())
    {
        unsigned char const stored = s_WreckLootOnce ? found->second : (unsigned char)VISIT_SHIPS;
        flags = (unsigned char)(flags | stored);
    }
    if ((flags & VISIT_SHIPS) != 0 && (flags & VISIT_EQUIPMENT) != 0)
        return false;
    return true;
}

// Retail: 0x06d4b270
void PlayerData::QueueVisit(unsigned int solarID, unsigned char flags)
{
    PendingSolarVisit visit;
    visit.SolarID = solarID;
    visit.VisitFlags = flags;
    PendingVisits.push_back(visit);
}

// Retail: 0x06d508a0
void PlayerData::MergeVisitFlags(unsigned int id, unsigned char visitFlags)
{
    VisitMap[id] |= visitFlags;
}

void PlayerData::SetGroupMission(unsigned int missionID, unsigned int setBy)
{
    GroupMissionID = missionID;
    GroupMissionSetBy = setBy;
}

// The visit also gets VISIT_EQUIPMENT.
// Retail: 0x06d4b450
void PlayerData::FlushPendingVisits()
{
    for (PendingSolarVisit const& visit : PendingVisits)
    {
        MergeVisitFlags(visit.SolarID, (unsigned char)(visit.VisitFlags | VISIT_EQUIPMENT));
    }
    PendingVisits.clear();
}

// The tests before a save, for a multiplayer player on a base. true means: do not save. A hit is
// reported once and disconnects the player.

// Helpers local to this file.
namespace
{

    HPAttachmentType const* GunSpecialChain(unsigned int& outCount)
    {
        // The best comes first.
        static HPAttachmentType const CHAIN[] = {
            HP_TYPE_GUN_SPECIAL10, HP_TYPE_TURRET_SPECIAL10,
            HP_TYPE_GUN_SPECIAL9,  HP_TYPE_TURRET_SPECIAL9,
            HP_TYPE_GUN_SPECIAL8,  HP_TYPE_TURRET_SPECIAL8,
            HP_TYPE_GUN_SPECIAL7,  HP_TYPE_TURRET_SPECIAL7,
            HP_TYPE_GUN_SPECIAL6,  HP_TYPE_TURRET_SPECIAL6,
            HP_TYPE_GUN_SPECIAL5,  HP_TYPE_TURRET_SPECIAL5,
            HP_TYPE_GUN_SPECIAL4,  HP_TYPE_TURRET_SPECIAL4,
            HP_TYPE_GUN_SPECIAL3,  HP_TYPE_TURRET_SPECIAL3,
            HP_TYPE_GUN_SPECIAL2,  HP_TYPE_TURRET_SPECIAL2,
            HP_TYPE_GUN_SPECIAL1,  HP_TYPE_TURRET_SPECIAL1};
        outCount = sizeof(CHAIN) / sizeof(CHAIN[0]);
        return CHAIN;
    }

    // The place in the chain, or count when type is not in it.
    unsigned int HPChainRank(HPAttachmentType const* chain, unsigned int count, HPAttachmentType type)
    {
        for (unsigned int index = 0; index < count; ++index)
        {
            if (chain[index] == type)
                return index;
        }
        return count;
    }

    // The best type of the hull, or HP_TYPE_NONE.
    HPAttachmentType BestLegalHP(Archetype::CShipArchetype const& hull, HPAttachmentType const* chain,
                                 unsigned int count)
    {
        for (unsigned int index = 0; index < count; ++index)
        {
            if (hull.GetLegalHps(chain[index]) != nullptr)
                return chain[index];
        }
        return HP_TYPE_NONE;
    }

    HPAttachmentType const* ShieldSpecialChain(unsigned int& outCount)
    {
        // The best comes first.
        static HPAttachmentType const CHAIN[] = {
            HP_TYPE_FIGHTER_SHIELD_SPECIAL10, HP_TYPE_ELITE_SHIELD_SPECIAL10, HP_TYPE_FREIGHTER_SHIELD_SPECIAL10,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL9,  HP_TYPE_ELITE_SHIELD_SPECIAL9,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL9,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL8,  HP_TYPE_ELITE_SHIELD_SPECIAL8,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL8,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL7,  HP_TYPE_ELITE_SHIELD_SPECIAL7,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL7,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL6,  HP_TYPE_ELITE_SHIELD_SPECIAL6,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL6,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL5,  HP_TYPE_ELITE_SHIELD_SPECIAL5,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL5,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL4,  HP_TYPE_ELITE_SHIELD_SPECIAL4,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL4,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL3,  HP_TYPE_ELITE_SHIELD_SPECIAL3,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL3,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL2,  HP_TYPE_ELITE_SHIELD_SPECIAL2,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL2,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL1,  HP_TYPE_ELITE_SHIELD_SPECIAL1,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL1};
        outCount = sizeof(CHAIN) / sizeof(CHAIN[0]);
        return CHAIN;
    }

    // Items with an invalid count do not count.
    int CountArchInList(std::list<EquipDesc> const& items, unsigned int archID)
    {
        int total = 0;
        for (EquipDesc const& item : items)
        {
            if (item.ArchID != archID)
                continue;
            int const count = item.Count;
            if (count > 0 && count < STACK_COUNT_LIMIT)
                total += count;
        }
        return total;
    }

    // The ship package with this hull that the base sells, or null.
    CGoodInfo const* BaseShipPackage(BaseData const& data, unsigned int shipArch)
    {
        for (auto const& [goodID, marketGood] : data.Market)
        {
            if (marketGood.Type != TRANSACTION_BUY_AND_SELL &&
                marketGood.Type != TRANSACTION_SALE_ONLY)
                continue;
            CGoodInfo const* good = GoodList::FindByID(marketGood.GoodID);
            if (good == nullptr)
                continue;
            if (good->Category != (unsigned)GOOD_CATEGORY_SHIP)
                continue;
            // A package can name no hull in a modified goods file.
            CGoodInfo const* hull = GoodList::FindByID(good->HullGoodID);
            if (hull == nullptr)
                continue;
            if (hull->ShipArchID == shipArch)
                return good;
        }
        return nullptr;
    }

    // The dealers of the client pay the full price for stackable goods and for everything in
    // their commodity filter (NNItemFilterMode), and the used price for the rest. This must match
    // the client.
    bool ValuedAtFullPrice(unsigned int archID)
    {
        if (ArchIsCombinable(archID))
            return true;
        Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(archID);
        if (equip == nullptr || equip->IDsName == 0)
            return false;
        int const hpType = (int)equip->GetHPType();
        return hpType < HP_TYPE_INTERNAL || hpType == HP_TYPE_CARGO_POD ||
               hpType > HP_TYPE_FREIGHTER_SHIELD_SPECIAL10;
    }

} // namespace

// Retail: 0x06d4faa0
bool PlayerData::HoldOverCapacity() const
{
    Archetype::CShipArchetype* hull = Archetype::GetShip(ShipArchetype);
    if (hull == nullptr)
        return false;
    return Equipment.GetCargoSpaceOccupied() > hull->HoldSize;
}

// The cash and the value of the ship and its equipment at this base, as the dealers of the client
// pay for them. The sum stops at s_MaxCash. A value above TotalEarned is a cheat.
// Retail: 0x06d4faf0
int PlayerData::TotalEquipmentValue() const
{
    if (CurrentBase == 0)
        return 0;

    int total = Cash;

    for (EquipDesc const& item : Equipment)
    {
        unsigned int const goodID = Arch2Good(item.ArchID);
        if (goodID == 0)
            continue;

        float price = 0.0f;
        pub::Market::GetPrice(CurrentBase, goodID, price);

        int value;
        if (ValuedAtFullPrice(item.ArchID))
        {
            value = item.Count * (int)price;
        }
        else
        {
            value = (int)(Resale::g_UsedEquipmentFraction * price + USED_PRICE_ROUNDING) * item.Count;
        }

        if (value > s_MaxCash || total > s_MaxCash)
        {
            total = s_MaxCash;
        }
        else
        {
            total += value;
        }
    }

    int hullValue = 0;
    if (IsSetID(ShipArchetype))
    {
        GoodInfoList* goods = GoodListGet();
        CGoodInfo const* shipGood = (goods != nullptr)
            ? goods->FindByShipArch(ShipArchetype)
            : nullptr;
        if (shipGood != nullptr)
        {
            float hullPrice = 0.0f;
            // the good of the hull, not the ship package
            pub::Market::GetPrice(CurrentBase, shipGood->ID, hullPrice);
            hullValue = (int)(Resale::g_ShipFraction * hullPrice);
            if (hullValue > s_MaxCash)
                return s_MaxCash;
        }
    }

    if (total > s_MaxCash)
        return s_MaxCash;
    return total + hullValue;
}

// The best hardpoint type of each shield generator and gun must not be better than the best one
// of the hull. Cargo and unknown equipment are skipped.
// Retail: 0x06d50120
bool PlayerData::EquipmentExceedsShipSpecs() const
{
    Archetype::CShipArchetype* hull = Archetype::GetShip(ShipArchetype);
    if (hull == nullptr)
        return false;

    unsigned int shieldCount;
    HPAttachmentType const* shieldChain = ShieldSpecialChain(shieldCount);
    unsigned int gunCount;
    HPAttachmentType const* gunChain = GunSpecialChain(gunCount);

    unsigned int const hullShieldRank =
        HPChainRank(shieldChain, shieldCount, BestLegalHP(*hull, shieldChain, shieldCount));
    unsigned int const hullGunRank =
        HPChainRank(gunChain, gunCount, BestLegalHP(*hull, gunChain, gunCount));

    CacheString const& cargoBayHP = EquipDesc::CARGO_BAY_HP_NAME;

    for (EquipDesc const& item : Equipment)
    {
        // by address; hardpoint names are shared strings
        if (item.Hardpoint.Value == cargoBayHP.Value)
            continue;

        Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(item.ArchID);
        if (equip == nullptr)
            continue;

        Archetype::AClassType const aClassType = equip->GetClassType();

        if (aClassType == Archetype::A_CLASS_SHIELD_GENERATOR)
        {
            unsigned int const rank =
                HPChainRank(shieldChain, shieldCount, equip->GetHPType());
            if (rank < hullShieldRank)
                return true;
        }

        if (aClassType != Archetype::A_CLASS_GUN)
            continue;
        Archetype::CGunArchetype const* gunArch = static_cast<Archetype::CGunArchetype const*>(equip);
        HPAttachmentType best = HP_TYPE_NONE;
        int const types = gunArch->GetNumberOfHPTypes();
        for (int typeIndex = 0; typeIndex < types; ++typeIndex)
        {
            HPAttachmentType const candidate = gunArch->GetHPTypeByIndex(typeIndex);
            if (candidate > best)
                best = candidate;
        }
        unsigned int const rank = HPChainRank(gunChain, gunCount, best);
        if (rank < hullGunRank)
            return true;
    }

    return false;
}

// A new ship must be sold here. Every item must be on board since the landing, be sold here,
// belong to the new ship or come from a ship package bought during this visit. The dealer moves
// the equipment of a package to the next ship.
// Retail: 0x06d4fd20
bool PlayerData::EquipmentNotSoldOnBase() const
{
    if (CurrentBase == 0)
        return false;
    BaseEntry* base = GetBaseDB()->FindBase(CurrentBase);
    if (base == nullptr)
        return false;
    BaseData const& data = *base->Data;

    bool const shipUnchanged = (EquipSnapshotArch == ShipArchetype);

    // Empty when the ship did not change.
    std::list<EquipDesc> shipAddons;

    if (!shipUnchanged)
    {
        CGoodInfo const* const shipGood = BaseShipPackage(data, ShipArchetype);
        if (shipGood == nullptr)
            return true;
        shipAddons.assign(shipGood->AddonLow.begin(), shipGood->AddonLow.end());
    }

    EquipDescList work(Equipment);

    if (shipUnchanged)
    {
        for (EquipDesc const& item : Equipment)
        {
            unsigned short const id = item.ID;
            if (EquipSnapshot.FindEquipmentItem(id) != nullptr)
                work.RemoveEquipmentItem(id, REMOVE_WHOLE_STACK);
        }
    }

    for (EquipDesc const& item : work)
    {
        unsigned int const archID = item.ArchID;

        if (Archetype::GetEquipment(archID) == nullptr)
            return true;

        unsigned int const goodID = Arch2Good(archID);
        if (goodID != 0)
        {
            std::map<unsigned int, MarketGoodInfo>::const_iterator it = data.Market.find(goodID);
            if (it != data.Market.end() &&
                (it->second.Type == TRANSACTION_BUY_AND_SELL ||
                 it->second.Type == TRANSACTION_SALE_ONLY))
            {
                continue;
            }
        }

        int const accounted = CountArchInList(EquipSnapshot.GetItems(), archID);
        int const onBoard = CountArchInList(Equipment.GetItems(), archID);
        if (onBoard <= accounted)
            continue;

        if (onBoard - accounted <= AntiCheat::PackageCountThisVisit(ClientID, archID))
            continue;

        if (!shipUnchanged && CountArchInList(shipAddons, archID) > 0)
            continue;
        return true;
    }

    return false;
}

// After a hit the player cannot save until the logout.
bool PlayerData::CheckForCheats()
{
    if (SinglePlayer())
        return false;

    if (CheatReported)
        return true;

    // the prices need a base
    if (CurrentBase == 0)
        return false;

    CheatReason reason;
    char const* reasonName;
    if (EquipmentExceedsShipSpecs())
    {
        reason = CHEAT_REASON_EXCEEDS_SHIP_SPECS;
        reasonName = "exceeds_ship_specs";
    }
    else if (EquipmentNotSoldOnBase())
    {
        reason = CHEAT_REASON_NOT_SOLD_ON_BASE;
        reasonName = "not_sold_on_base";
    }
    else if (TotalEquipmentValue() > TotalEarned)
    {
        reason = CHEAT_REASON_SHIP_RELATED;
        reasonName = "worth_over_earned";
    }
    else if (HoldOverCapacity())
    {
        reason = CHEAT_REASON_SHIP_CAPACITY_EXCEEDED;
        reasonName = "hold_over_capacity";
    }
    else
    {
        return false;
    }

    ReportCheat(reason);
    // Writes a second line with details.
    AntiCheat::ReportDetector(*this, reasonName, (long long)TotalEquipmentValue() - (long long)TotalEarned);
    CheatReported = true;

    if (!SinglePlayer())
        ::g_ClientInterface->PushToClient(ClientID, nullptr);
    return true;
}

// In multiplayer the equipment changes only with a selected character.
bool PlayerData::EquipGateOpen() const
{
    if (!IsMPServer())
        return true;
    return SelectedCharacter.IsValid();
}

// CollisionGroups gets the undamaged groups of the new ship. An unknown ship changes nothing.
// Retail: 0x06d4ec10
void PlayerData::SetShipArch(unsigned int shipArch)
{
    if (shipArch != 0 && Archetype::GetShip(shipArch) == nullptr)
        return;

    if (ShipArchetype != shipArch)
    {
        CollisionGroups.clear();

        if (IsSetID(shipArch))
        {
            Archetype::CShipArchetype* const arch = Archetype::GetShip(shipArch);
            if (arch != nullptr)
            {
                arch->GetUndamagedCollisionGroupList(CollisionGroups);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error retrieving ship type %u",
                      __FILE__, __LINE__, shipArch);
            }
        }
    }

    ShipArchetype = shipArch;

    g_ClientInterface->SendServerSetShipArch(ClientID, shipArch);
    // Not PLAYER_WORTH_CHANGED as in the other functions.
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_SHIP_ARCH_SET, &ClientID);
}

// The client is not told.
// Retail: 0x06d4f170
void PlayerData::ModifyEquipment(unsigned short id, CacheString const& hardpoint, int count,
                                  float health, bool equipped)
{
    if (!EquipGateOpen())
        return;

    EquipDesc* item = Equipment.FindEquipmentItem(id);
    if (item == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: PlayerData::modify_item(): CLI(%d) ID(0x%X) NEW_STATUS(%f). "
              "Couldn't find item, expect strange inventory behavior",
              __FILE__, __LINE__, ClientID,
              (unsigned int)id, (double)health);
        return;
    }

    item->SetHardpoint(hardpoint);
    item->SetCount(count);
    item->SetStatus(health);
    item->SetEquipped(equipped);

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

// notify tells the client.
// Retail: 0x06d4ed10
void PlayerData::SetRelativeHealth(float relativeHealth, bool notify)
{
    RelativeHealth = relativeHealth;
    if (notify)
    {
        g_ClientInterface->SendServerSetHullStatus(ClientID, relativeHealth);
    }
}

// Items without an id get one. The client gets the whole list.
// Retail: 0x06d4eeb0
void PlayerData::LoadEquipment(EquipDescList const& newList)
{
    if (!EquipGateOpen())
        return;

    Equipment = newList;

    for (EquipDesc& item : Equipment)
    {
        if (item.ID == SUBOBJ_ID_NONE)
        {
            item.SetID(NextEquipID());
        }
    }

    EquipDescVector wire(Equipment);
    g_ClientInterface->SendServerSetEquipment(ClientID, wire);
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

void PlayerData::SendLongEquipmentList()
{
    if (!LongEquipmentListPending)
        return;
    LongEquipmentListPending = false;
    g_ClientInterface->SendServerSetEquipment(ClientID, EquipDescVector(Equipment));
}

// The first id is 0x22.
unsigned short PlayerData::NextEquipID()
{
    return EquipIDGenerator.CreateEquipID();
}

// Stackable goods that do not belong to a mission join a stack on board and return its id.
// SUBOBJ_ID_NONE when the item is refused.
// Retail: 0x06d4efc0
unsigned short PlayerData::AddEquipment(unsigned int archID, CacheString const& hardpoint,
                                         int count, float health, bool equipped,
                                         bool mission, bool notify)
{
    if (!EquipGateOpen())
        return SUBOBJ_ID_NONE;

    unsigned short equipID;
    bool combine = false;

    if (ArchIsCombinable(archID) && !mission)
    {
        // Also without a stack on board.
        combine = true;
        EquipDesc const* existing = Equipment.FindMatchingCargo(archID, 0, 1.0f);
        if (existing != nullptr)
        {
            equipID = existing->ID;
        }
        else
        {
            equipID = NextEquipID();
        }
    }
    else
    {
        equipID = NextEquipID();
    }

    EquipDesc desc;
    desc.SetArchID(archID);
    desc.SetID(equipID);
    desc.SetHardpoint(hardpoint);
    desc.SetCount(count);
    desc.SetStatus(health);
    desc.SetEquipped(equipped);
    desc.Mission = mission;

    int const combined = Equipment.AddEquipmentItem(desc, combine);

    if (notify)
    {
        g_ClientInterface->SendServerSetAddItem(ClientID, combined, desc);
    }

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
    return equipID;
}

// notify only affects the client. The controllers get their message even when nothing was
// removed.
// Retail: 0x06d4f100
void PlayerData::RemoveEquipment(unsigned short id, int count, bool notify)
{
    if (!EquipGateOpen())
        return;

    int const result = Equipment.RemoveEquipmentItem(id, count);

    if (notify)
    {
        g_ClientInterface->SendServerSetRemoveItem(ClientID, result, id, count);
    }

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

// Nothing happens when the player does not have the cargo.
// Retail: 0x06d4f260
void PlayerData::RemoveCargo(unsigned int archID, int count, float health, bool notify)
{
    EquipDesc const* found = Equipment.FindMatchingCargo(archID, count, health);
    if (found == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              __FILE__, __LINE__,
              "Tried to remove cargo player doesn't have!");
        return;
    }
    RemoveEquipment(found->ID, count, notify);
}

// The controllers are not told.
// Retail: 0x06d4f320
void PlayerData::SetCollisionGroups(std::list<CollisionGroupDesc> const& groups)
{
    if (&CollisionGroups == &groups)
        return;
    CollisionGroups = groups;
    g_ClientInterface->SendServerSetCollisionGroups(ClientID, CollisionGroups);
}

// health is relative. An unknown group is ignored.
// Retail: 0x06d4f430
void PlayerData::SetCollisionGroupHealth(unsigned short groupID, float health)
{
    for (CollisionGroupDesc& group : CollisionGroups)
    {
        if (group.ID == groupID)
        {
            group.Health = health;
            return;
        }
    }
}

// Between 0 and s_MaxCash.
// Retail: 0x06d4f460
int PlayerData::GetCash() const
{
    int cash = Cash;
    if (cash < 0)
        return 0;
    if (cash > s_MaxCash)
        cash = s_MaxCash;
    return cash;
}

// Limits the amount to 0..s_MaxCash. In multiplayer only with a selected character.
// Retail: 0x06d4f480
void PlayerData::SetCash(int cash)
{
    if (IsMPServer() && !SelectedCharacter.IsValid())
        return;
    if (cash < 0)
        cash = 0;
    else if (cash > s_MaxCash)
        cash = s_MaxCash;
    Cash = cash;
    g_ClientInterface->SendServerSetCash(ClientID, cash);
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

// countEarned adds the amount to TotalEarned, even when the cash does not change.
// Retail: 0x06d4f4e0
void PlayerData::AdjustCash(int amount, bool countEarned)
{
    if (countEarned)
        TotalEarned += amount;
    int newCash = Cash + amount;
    if (IsMPServer() && !SelectedCharacter.IsValid())
        return;
    if (newCash < 0)
        newCash = 0;
    else if (newCash > s_MaxCash)
        newCash = s_MaxCash;
    Cash = newCash;
    g_ClientInterface->SendServerSetCash(ClientID, newCash);
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

// Retail: 0x06d4f560
void PlayerData::ResetTotalEarned()
{
    TotalEarned = TotalEquipmentValue();
}

// The state at the landing, for EquipmentNotSoldOnBase.
// Retail: 0x06d4fc30
void PlayerData::SnapshotEquipment()
{
    EquipSnapshotArch = ShipArchetype;
    EquipSnapshot = Equipment;
}

// Replaces an earlier request. targetID is not tested.
// Retail: 0x06d50920
void PlayerData::SetTradeRequest(unsigned int targetID)
{
    CancelTradeRequest(true);

    PlayerData& target = g_Players[targetID];
    if (target.ClientID == 0)
        return;

    target.InboundTradeRequests.push_back(ClientID);
    TradeRequestPartner = targetID;
    g_ClientInterface->SendCommonPlayerTradeRequestTrade(targetID, ShipObjectID);
}

// dropPartnerEntry also removes the request from the list of the partner.
// Retail: 0x06d50a40
void PlayerData::CancelTradeRequest(bool dropPartnerEntry)
{
    if (TradeRequestPartner == 0)
        return;

    // the ship of this player
    g_ClientInterface->SendCommonPlayerTradeStopTradeRequest(TradeRequestPartner,
                                                                ShipObjectID);

    if (dropPartnerEntry)
    {
        PlayerSlot* const partner = PlayerDB_GetPlayer(TradeRequestPartner);
        if (partner != nullptr)
        {
            std::vector<unsigned int>& requests = partner->InboundTradeRequests;
            for (std::vector<unsigned int>::iterator it = requests.begin();
                 it != requests.end(); )
            {
                if (*it == ClientID)
                    it = requests.erase(it);
                else
                    ++it;
            }
        }
    }

    TradeRequestPartner = 0;
}

// Retail: 0x06d50af0
void PlayerData::TerminateTrade()
{
    if (TradeOffer == nullptr)
        return;
    GetServerInterface()->TerminateTrade(ClientID, TRADE_END_CANCELLED);
}
