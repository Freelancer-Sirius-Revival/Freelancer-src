// second_player.cpp -- A second or third player on the server of a multiplayer run: connects to the
// FLServer on this machine, logs in with an account of its own, selects or creates a character
// and carries out a list of steps. It draws nothing and simulates no world.
//
// The network part is the decomp's own remoteserver.dll, the module through which the game talks
// to a server: the calls of IServer and IChatServer become the packets of the game, and the
// packets of the server arrive as calls of IClient and IChatClient (NullClient,
// second_player_client.h). remoteserver.dll imports the client object g_Client from
// freelancer.exe; second_player_module.cpp, built under that name, supplies the memory for it.
//
// Packets name an archetype by its place in the loaded tables, so the program reads the game data
// of freelancer.ini as FLServer does.
//
// The program loads fl_probe.dll first (role second_player), whose network guard refuses every
// destination outside 127.0.0.0/8 and this machine's own addresses. The host is 127.0.0.1,
// fixed here.
//
// The steps come from the [second_step_N] or [third_step_N] sections; the runner writes them to a
// text file, one step per line: the action, then key=value fields, separated by tabs. README.md
// describes them. A step that fails ends the program with exit code 1.
//
// Every event is one JSON line in the log. All have t_ms (from the start of the program) and
// step (the current step, -1 before the first):
//   connected      client: the id of the player on the server
//   login          kind = accepted | banned | already_logged_in | no_account | no_character |
//                  account_locked | unknown
//   characters     count, names: the characters of the account
//   selected       name, base, system
//   entered_base   base
//   launched       ship, x, y, z
//   arrived        x, y, z: the end of fly_to
//   chat           kind = console | universe | system | local | group | private,
//                  player (private: the other player), text
//   chat_sent      kind = the channel or private, player, text
//   group          kind = the name of the BaseGroupMessage in lower case, player
//   player_joined, player_left     player, client
//   ship_created, ship_destroyed   the ships of players: kind = own | other, player, ship
//   ship_action    kind = fire | target | equip | cruise | thrusters, player, value: what the server
//                  tells about the ship of another player; the number of launchers that fire, the
//                  target, or 1 (on) and 0 (off)
//   money          amount
//   affiliation    kind = own | other, player (of another ship), value: the id of the new faction
//   popup          buttons
//   trade          kind = requested | started | ended | accepted | not_accepted | money | item |
//                  item_back | request_stopped, player, value (money, the count of an item or the
//                  TradeEndReason), health (of an item)
//   item_added     count, health: the server has put an item on the own ship
//   damage         the server has damaged the own ship
//   room_entered   room: the server has sent the persons of the room that enter_room or request_lists
//                  has named
//   base_lists     base: the server has sent the missions and the news of the base
//   offers         value: the persons with an offer that this player sees; lost: how many fewer than
//                  at the count_offers before
//   mark           kind = set | cleared, player (of a ship), object: a mark on an object in space
//   sound          sound: the id of a sound effect
//   equipment      kind = mine | countermeasure | tractor | item, player: the ship that has launched or
//                  used it, count (tractor: the units taken, item: the units used)
//   loot_created   loot in space
//   closed         kind = server | helper
//   data_loaded    the game data have been read
//   fatal          text: a fatal error of the game modules, which ends the program
//   step_done      kind = the action
//   step_failed    kind = the action, reason
//   summary        steps, steps_done, kind = finished | failed | stopped
//
// The runner closes the standard input of the program to end it.
//
// Usage: second_player.exe <fl_probe.dll> <module file freelancer.exe> <port> <steps file>
//                          <log.jsonl> <account name> <server log> <client log>

#include <windows.h>

#include "group_message_names.h"
#include "second_player_client.h"

#include "Common/CmnMisc.h"
#include "Common/DataConfig.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/MarshalBuffer.h"
#include "Common/RenderDisplayList.h"
#include "Common/ScriptBehavior.h"
#include "DACOM/DACOM.h"
#include "DALib/Core.h"
#include "RPC/IClientArgs.h"
#include "Server/CharacterSet.h"
#include "Server/Controller.h"
#include "Server/CreateInfo.h"
#include "Server/GroupChat.h"
#include "Server/IServer.h"
#include "Server/Pub.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <new>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr int kExitStepFailed = 1;
constexpr int kExitUsage = 2;
constexpr DWORD kPumpMs = 10;
constexpr double kDefaultTimeout = 30.0;
constexpr size_t kModuleClientSize = 256;  // g_Client of second_player_module.cpp
constexpr double kDefaultSpeed = 80.0;
constexpr DWORD kMovingReportMs = 100;
constexpr DWORD kStillReportMs = 1000;
constexpr unsigned kChatBufferSize = 1024;  // the server accepts no longer message
constexpr DWORD kFlushMs = 500;

using Fields = std::map<std::string, std::string>;

struct Step {
    std::string action;
    Fields fields;
};

// ---------------------------------------------------------------------------------- the log

DWORD g_Start = 0;
FILE* g_Log = nullptr;
int g_CurrentStep = -1;

std::string ToUtf8(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) {
        return std::string();
    }
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &result[0], size, nullptr, nullptr);
    result.resize(static_cast<size_t>(size) - 1);
    return result;
}

std::wstring ToWide(const std::string& text) {
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (size <= 1) {
        return std::wstring();
    }
    std::wstring result(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &result[0], size);
    result.resize(static_cast<size_t>(size) - 1);
    return result;
}

std::string JsonEscape(const std::string& text) {
    std::string result;
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            result += '\\';
            result += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char code[8];
            std::snprintf(code, sizeof(code), "\\u%04x", static_cast<unsigned>(c));
            result += code;
        } else {
            result += c;
        }
    }
    return result;
}

char LowerLetter(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string ToLower(std::string text) {
    for (char& c : text) {
        c = LowerLetter(c);
    }
    return text;
}

struct Event {
    std::string name;
    std::string kind;
    std::string player;
    std::string text;
    int step = -1;
};

std::vector<Event> g_Events;

// One log line. kind, player and text are written when they are not empty; `more` is JSON that
// starts with a comma. wait_event reads the same fields from g_Events.
void Log(const char* name, const std::string& kind = std::string(), const std::string& player = std::string(),
         const std::string& text = std::string(), const std::string& more = std::string()) {
    Event event;
    event.name = name;
    event.kind = kind;
    event.player = player;
    event.text = text;
    event.step = g_CurrentStep;
    std::string line = "{\"event\":\"" + event.name + "\"";
    if (!kind.empty()) line += ",\"kind\":\"" + JsonEscape(kind) + "\"";
    if (!player.empty()) line += ",\"player\":\"" + JsonEscape(player) + "\"";
    if (!text.empty()) line += ",\"text\":\"" + JsonEscape(text) + "\"";
    line += more + ",\"step\":" + std::to_string(g_CurrentStep) +
            ",\"t_ms\":" + std::to_string(GetTickCount() - g_Start) + "}\n";
    g_Events.push_back(std::move(event));
    std::fputs(line.c_str(), stdout);
    std::fflush(stdout);
    std::fputs(line.c_str(), g_Log);
    std::fflush(g_Log);
}

std::string Format(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    return buffer;
}

// ------------------------------------------------------------------- what the server has sent

struct Player {
    std::wstring name;
    WorldObjectID shipID = NO_OBJECT_ID;
    // The last position report of the ship and the way it made per second before it.
    Vector position = {0.0f, 0.0f, 0.0f};
    Vector velocity = {0.0f, 0.0f, 0.0f};
    DWORD reportedAt = 0;
};

struct Character {
    CharacterID id;
    std::wstring name;
    UniverseBaseID baseID = NO_BASE_ID;
    unsigned systemID = 0;
    BaseRoomID locationID = NO_ROOM_ID;
    EquipDescList equipment;     // with the cargo
};

// A person in the room that this player sees.
struct Person {
    unsigned characterID = 0;
    bool hasOffer = false;
};

struct Session {
    bool connected = false;
    bool connectFailed = false;
    long connectError = 0;
    bool loginAnswered = false;
    unsigned char loginStatus = 0;
    bool charactersReceived = false;
    std::vector<Character> characters;
    bool selectVerified = false;
    bool inCharacter = false;
    std::wstring characterName;
    GameClientID clientID = NO_CLIENT_ID;
    UniverseBaseID baseID = NO_BASE_ID;         // the base of the character, 0 in space
    BaseRoomID locationID = NO_ROOM_ID;
    bool baseEntered = false;
    bool createShipAnswered = false;
    WorldObjectID createdShipID = NO_OBJECT_ID;
    bool launched = false;
    ServerLaunchInfo launch = {};
    GameClientID lastInviter = NO_CLIENT_ID;
    GameClientID lastTrader = NO_CLIENT_ID;  // the player of the last trade request
    std::map<GameClientID, Player> players;
    std::map<unsigned, Person> persons;      // by the id of their script
    int offersCounted = 0;                   // by the last count_offers
    EquipDescList equipment;     // of the character when it was selected, with the cargo
};

Session g_Session;

std::string PlayerName(GameClientID playerID) {
    const auto it = g_Session.players.find(playerID);
    if (it != g_Session.players.end()) {
        return ToUtf8(it->second.name.c_str());
    }
    return playerID == g_Session.clientID ? ToUtf8(g_Session.characterName.c_str())
                                          : "#" + std::to_string((unsigned)playerID);
}

// NO_CLIENT_ID for a ship of no player.
GameClientID OwnerOfShip(WorldObjectID shipID) {
    if (shipID == NO_OBJECT_ID) {
        return NO_CLIENT_ID;
    }
    for (const auto& entry : g_Session.players) {
        if (entry.second.shipID == shipID) {
            return entry.first;
        }
    }
    return NO_CLIENT_ID;
}

const char* LoginStatusName(unsigned char status) {
    switch (status) {
    case 0: return "banned";
    case 1: return "already_logged_in";
    case 2: return "no_account";
    case 3: return "accepted";
    case 6: return "no_character";
    case 7: return "account_locked";
    default: return "unknown";
    }
}

struct Channel {
    const char* name;
    unsigned id;
};

const Channel kChannels[] = {
    {"console", ChatAddress::CONSOLE}, {"universe", ChatAddress::UNIVERSE}, {"system", ChatAddress::SYSTEM},
    {"local", ChatAddress::LOCAL},     {"group", ChatAddress::GROUP},
};

const char* ChannelName(unsigned id) {
    for (const Channel& channel : kChannels) {
        if (channel.id == id) {
            return channel.name;
        }
    }
    return "private";
}

// The text of every text node of a BinaryRDL message.
std::string ChatText(const void* data, unsigned long size) {
    CBinaryRDLReader reader;
    RenderDisplayList list;
    reader.ReadBuffer(list, static_cast<const char*>(data), size);
    std::wstring text;
    for (const auto& entry : list.GetNodes()) {
        const CRDLNode& node = *entry;
        if (const CTextNode* const textNode = dynamic_cast<const CTextNode*>(&node)) {
            text += textNode->GetText();
        }
    }
    return ToUtf8(text.c_str());
}

// ------------------------------------------------------------------------- the own ship

// The client moves its own ship and tells the server where it is.
struct Ship {
    bool active = false;
    WorldObjectID id = NO_OBJECT_ID;
    Vector position = {0.0f, 0.0f, 0.0f};
    Quaternion orientation = {1.0f, 0.0f, 0.0f, 0.0f};
    bool moving = false;
    Vector destination = {0.0f, 0.0f, 0.0f};
    double speed = 0.0;
    DWORD createdAt = 0;
    DWORD movedAt = 0;
    DWORD reportedAt = 0;
};

Ship g_Ship;

// ---------------------------------------------------------------------------- the client object

void NotePosition(Player& player, const Vector& position) {
    const DWORD now = GetTickCount();
    const float seconds = static_cast<float>(now - player.reportedAt) / 1000.0f;
    if (seconds > 0.0f) {
        player.velocity.x = (position.x - player.position.x) / seconds;
        player.velocity.y = (position.y - player.position.y) / seconds;
        player.velocity.z = (position.z - player.position.z) / seconds;
    }
    player.position = position;
    player.reportedAt = now;
}

// The place of a player's ship when it goes on as before its last report.
Vector PositionNow(const Player& player) {
    const float seconds = static_cast<float>(GetTickCount() - player.reportedAt) / 1000.0f;
    Vector position = player.position;
    position.x += player.velocity.x * seconds;
    position.y += player.velocity.y * seconds;
    position.z += player.velocity.z * seconds;
    return position;
}

class RecordingClient : public NullClient {
public:
    void OnConnect(GameClientID clientID) override {
        g_Session.connected = true;
        g_Session.clientID = clientID;
        Log("connected", "", "", "", Format(",\"client\":%u", (unsigned)clientID));
    }

    void DisconnectClient(GameClientID) override {
        if (g_Session.connected) {
            g_Session.connected = false;
            g_Session.inCharacter = false;
            g_Ship.active = false;
            Log("closed", "server");
        }
    }

    void SendServerLoginResponse(GameClientID, const unsigned char& status) override {
        g_Session.loginAnswered = true;
        g_Session.loginStatus = status;
        Log("login", LoginStatusName(status), "", "", Format(",\"status\":%u", static_cast<unsigned>(status)));
    }

    void SendServerCharacterInfo(GameClientID, const CharacterSet& set) override {
        g_Session.characters.clear();
        std::string names;
        MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
        while (set.Characters.Traverse(node, true)) {
            const CharacterSet::CharacterInfo& info = *node->Data;
            Character character;
            character.id = info.ID;
            character.name = info.Name;
            character.baseID = info.BaseID;
            character.systemID = (unsigned)info.SystemID;
            character.locationID = info.LocationID;
            character.equipment = info.Equipment;
            names += (names.empty() ? "\"" : ",\"") + JsonEscape(ToUtf8(info.Name.c_str())) + "\"";
            g_Session.characters.push_back(character);
        }
        g_Session.charactersReceived = true;
        Log("characters", "", "", "", Format(",\"count\":%u,\"names\":[", static_cast<unsigned>(g_Session.characters.size())) +
                                          names + "]");
    }

    void SendServerCharSelectVerified(GameClientID, const ServerCharSelectVerifiedInfo&) override {
        g_Session.selectVerified = true;
    }

    void SendServerRequestCreateShipResp(GameClientID, bool success, WorldObjectID shipID) override {
        g_Session.createShipAnswered = true;
        g_Session.createdShipID = success ? shipID : NO_OBJECT_ID;
    }

    void SendServerLaunch(GameClientID, const ServerLaunchInfo& info) override {
        if (info.ShipID == g_Session.createdShipID) {
            g_Session.launched = true;
            g_Session.launch = info;
        }
    }

    void SendServerCreateShip(GameClientID, const CShipCreateInfo& info) override {
        if (info.OwnerPlayer == NO_CLIENT_ID) {
            return;
        }
        Player& player = g_Session.players[info.OwnerPlayer];
        player.shipID = info.ObjID;
        player.position = info.Position;
        player.velocity = {0.0f, 0.0f, 0.0f};
        player.reportedAt = GetTickCount();
        Log("ship_created", info.OwnerPlayer == g_Session.clientID ? "own" : "other", PlayerName(info.OwnerPlayer), "",
            Format(",\"ship\":%u", (unsigned)info.ObjID));
    }

    void SendCommonUpdateObject(GameClientID, const CommonUpdateObjectInfo& info) override {
        const GameClientID owner = OwnerOfShip(info.ObjectID);
        if (owner != NO_CLIENT_ID) {
            NotePosition(g_Session.players[owner], info.Position);
        }
    }

    // The server sends these five only for a request of the ship's player that it has accepted.
    void SendCommonFireWeapon(GameClientID, const FireWeaponInfo& info) override {
        LogShipAction("fire", info.ObjectID, static_cast<unsigned>(info.Hardpoints.size()));
    }
    void SendCommonSetTarget(GameClientID, const SetTargetInfo& info) override {
        LogShipAction("target", info.ObjectID, static_cast<unsigned>(info.TargetObjectID));
    }
    void SendCommonActivateEquip(GameClientID, const ActivateEquipInfo& info) override {
        LogShipAction("equip", info.ObjectID, info.Activate ? 1u : 0u);
    }
    void SendCommonActivateCruise(GameClientID, const ActivateCruiseInfo& info) override {
        LogShipAction("cruise", info.ObjectID, info.Activate ? 1u : 0u);
    }
    void SendCommonActivateThrusters(GameClientID, const ActivateThrustersInfo& info) override {
        LogShipAction("thrusters", info.ObjectID, info.Activate ? 1u : 0u);
    }

    void SendServerDestroyObject(GameClientID, const ServerDestroyObjectInfo& info) override {
        const bool own = g_Ship.active && info.ObjectID == g_Ship.id;
        const GameClientID owner = own ? g_Session.clientID : OwnerOfShip(info.ObjectID);
        if (owner == NO_CLIENT_ID) {
            return;
        }
        if (own) {
            g_Ship.active = false;
        }
        const auto it = g_Session.players.find(owner);
        if (it != g_Session.players.end()) {
            it->second.shipID = NO_OBJECT_ID;
        }
        Log("ship_destroyed", own ? "own" : "other", PlayerName(owner), "",
            Format(",\"ship\":%u,\"destroy_type\":%u", (unsigned)info.ObjectID, info.DestroyType));
    }

    void SendServerPlayerListAdd(GameClientID, const wchar_t* name, GameClientID playerID, bool present) override {
        g_Session.players[playerID].name = name;
        Log("player_joined", "", ToUtf8(name), "",
            Format(",\"client\":%u,\"already_present\":%s", (unsigned)playerID, present ? "true" : "false"));
    }

    void SendServerPlayerListRemove(GameClientID, GameClientID playerID) override {
        Log("player_left", "", PlayerName(playerID), "", Format(",\"client\":%u", (unsigned)playerID));
        g_Session.players.erase(playerID);
    }

    void SendServerPlayerListClear(GameClientID) override {
        g_Session.players.clear();
    }

    void SendServerMiscObjUpdateAffiliation(GameClientID, WorldObjectID objectID, ReputationGroupID affiliation) override {
        const GameClientID owner = OwnerOfShip(objectID);
        const bool other = owner != NO_CLIENT_ID && owner != g_Session.clientID;
        Log("affiliation", other ? "other" : "own", other ? PlayerName(owner) : "", "",
            Format(",\"value\":%u", (unsigned)affiliation));
    }

    void SendServerMiscObjUpdateTerritory(GameClientID, GameClientID playerID, int territoryStrid) override {
        const bool own = playerID == g_Session.clientID;
        Log("territory", own ? "own" : "other", own ? "" : PlayerName(playerID), Format("%d", territoryStrid));
    }

    void SendServerSetAddItem(GameClientID, int, const EquipDesc& item) override {
        Log("item_added", "", "", "", Format(",\"count\":%d,\"health\":%.2f", item.Count, item.Health));
    }

    void SendServerDamageObject(GameClientID, WorldObjectID objectID, const DamageList&) override {
        if (g_Ship.active && objectID == g_Ship.id) {
            Log("damage");
        }
    }

    void SendServerSetCash(GameClientID, int cash) override {
        Log("money", "", "", "", Format(",\"amount\":%d", cash));
    }

    void SendCommonPopUpDialog(GameClientID, const FmtStr&, const FmtStr&, unsigned int buttons) override {
        Log("popup", "", "", "", Format(",\"buttons\":%u", buttons));
    }

    void SendServerMarkObj(GameClientID, WorldObjectID objectID, MarkObjMode markType) override {
        const GameClientID owner = OwnerOfShip(objectID);
        Log("mark", markType == MARK_OBJ_UNMARK ? "cleared" : "set", owner != NO_CLIENT_ID ? PlayerName(owner) : "", "",
            Format(",\"object\":%u", (unsigned)objectID));
    }

    void SendServerPlaySoundEffect(GameClientID, unsigned int soundID) override {
        Log("sound", "", "", "", Format(",\"sound\":%u", soundID));
    }

    void SendServerCreateMine(GameClientID, const ServerCreateProjectileInfo& info) override {
        LogEquipment("mine", info.OwnerID, 1);
    }
    void SendServerCreateCounter(GameClientID, const ServerCreateProjectileInfo& info) override {
        LogEquipment("countermeasure", info.OwnerID, 1);
    }
    void SendServerCreateLoot(GameClientID, const ServerCreateLootRequest&) override {
        Log("loot_created");
    }
    void SendServerItemTractored(GameClientID, const PayloadServerItemTractored& info) override {
        LogEquipment("tractor", info.ShipID, info.UnitsTaken);
    }
    void SendServerUseItem(GameClientID, const PayloadServerUseItem& info) override {
        LogEquipment("item", info.ObjectID, info.Count);
    }

    // The trade messages name the ship of the player.
    void SendCommonPlayerTradeRequestTrade(GameClientID, WorldObjectID ship) override {
        g_Session.lastTrader = OwnerOfShip(ship);
        LogTrade("requested", ship, 0);
    }
    void SendCommonPlayerTradeInitiateTrade(GameClientID, WorldObjectID ship) override {
        LogTrade("started", ship, 0);
    }
    void SendCommonPlayerTradeTerminateTrade(GameClientID, int reason) override {
        LogTrade("ended", NO_OBJECT_ID, reason);
    }
    void SendCommonPlayerTradeAcceptTrade(GameClientID, WorldObjectID ship, bool accepted) override {
        LogTrade(accepted ? "accepted" : "not_accepted", ship, 0);
    }
    void SendCommonPlayerTradeSetTradeMoney(GameClientID, WorldObjectID ship, unsigned long money) override {
        LogTrade("money", ship, static_cast<long>(money));
    }
    void SendCommonPlayerTradeStopTradeRequest(GameClientID, WorldObjectID ship) override {
        LogTrade("request_stopped", ship, 0);
    }
    void SendCommonPlayerTradeAddTradeEquip(GameClientID, WorldObjectID ship, const EquipDesc& item) override {
        LogTrade("item", ship, item.Count, Format(",\"health\":%.2f", item.Health));
    }
    void SendCommonPlayerTradeDelTradeEquip(GameClientID, WorldObjectID ship, const EquipDesc& item) override {
        LogTrade("item_back", ship, item.Count);
    }

    void SendServerGFCompleteCharList(GameClientID, BaseRoomID roomID) override {
        Log("room_entered", "", "", "", Format(",\"room\":%u", (unsigned)roomID));
    }
    void SendServerGFCompleteNewsBroadcastList(GameClientID, UniverseBaseID baseID) override {
        Log("base_lists", "", "", "", Format(",\"base\":%u", (unsigned)baseID));
    }
    void SendServerGFScriptBehavior(GameClientID, const unsigned char* data, unsigned int size) override {
        MarshalBuffer buffer;
        buffer.UseReadBuffer(data, static_cast<int>(size));
        ScriptBehavior behavior;
        behavior.Unmarshal(&buffer);
        if (behavior.OfferKind == pub::Controller::MISSION_OFFER_BAR_CHARACTER) {
            g_Session.persons[static_cast<unsigned>(behavior.BehaviorID)] = {
                behavior.OfferID, behavior.DialogType != DIALOG_BLOWOFF};
        }
    }
    void SendServerGFDestroyScriptBehavior(GameClientID, BaseRoomID, unsigned int behaviorID) override {
        g_Session.persons.erase(behaviorID);
    }

    void SendCommonChatMsg(ChatID, ChatID sender, unsigned long size, const void* data) override {
        if (sender.ID == ChatAddress::GROUP_CONTROL) {
            unsigned message[2];
            if (data == nullptr || size != sizeof(message)) {
                return;
            }
            std::memcpy(message, data, sizeof(message));
            const GameClientID player = (GameClientID)message[1];
            if (message[0] == BaseGroupMessage::INVITE_RECEIVED) {
                g_Session.lastInviter = player;
            }
            Log("group", GroupMessageName(message[0]), PlayerName(player));
            return;
        }
        const std::string kind = ChannelName(sender.ID);
        Log("chat", kind, kind == "private" ? PlayerName(sender.GetPlayerID()) : "", ChatText(data, size));
    }

private:
    // Not for the ships of NPCs.
    static void LogShipAction(const char* kind, WorldObjectID ship, unsigned value) {
        const GameClientID player = OwnerOfShip(ship);
        if (player != NO_CLIENT_ID) {
            Log("ship_action", kind, PlayerName(player), "", Format(",\"value\":%u", value));
        }
    }

    static void LogEquipment(const char* kind, WorldObjectID ship, int count) {
        const GameClientID player = OwnerOfShip(ship);
        Log("equipment", kind, player != NO_CLIENT_ID ? PlayerName(player) : "", "", Format(",\"count\":%d", count));
    }

    static void LogTrade(const char* kind, WorldObjectID ship, long value, const std::string& more = std::string()) {
        const GameClientID player = OwnerOfShip(ship);
        Log("trade", kind, player != NO_CLIENT_ID ? PlayerName(player) : "", "",
            Format(",\"value\":%ld", value) + more);
    }
};

IClient* g_Client = nullptr;
IChatClient* g_ChatClient = nullptr;
IServer* g_Server = nullptr;
IChatServer* g_ChatServer = nullptr;
HMODULE g_RemoteServerModule = nullptr;
bool g_ServerStarted = false;

// ------------------------------------------------------------------------------- the game data

// Errors of the game modules go to the standard output.
void __cdecl WriteDump(int flags, const char* format, ...) {
    if (flags > FDUMP_ERROR) {
        return;
    }
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    std::fflush(stdout);
}

void __cdecl LogFatalError(const char* text) {
    Log("fatal", "", "", text);
}

// Reads freelancer.ini in the folder of the program, with the engine set up as in FLServer.
bool LoadGameData() {
    g_Fdump = &WriteDump;
    DACOM_SetFatalErrorDisplay(&LogFatalError);
    if (!DALib::Startup(nullptr, "DACOMsrv.ini")) {
        std::fprintf(stderr, "the engine does not start (DACOMsrv.ini)\n");
        return false;
    }
    const char* const iniPath = "freelancer.ini";
    INIReader reader;
    bool opened = false;
    if (reader.Open(iniPath, false)) {
        while (reader.ReadHeader()) {
            while (reader.IsHeader("Freelancer") && reader.ReadValue()) {
                if (reader.IsValue("Data path")) {
                    DALib::OpenData(reader.GetValueString());
                    opened = true;
                }
            }
        }
    }
    if (!opened || DataConfig::Startup(iniPath, nullptr, nullptr) != 0) {
        std::fprintf(stderr, "cannot read the game data of %s\n", iniPath);
        return false;
    }
    Log("data_loaded");
    return true;
}

// ------------------------------------------------------------------------------ remoteserver.dll

void __cdecl NoRunPermission() {}

// IServer::Update waits for the permission of the server thread, named events of Common.dll that
// the game and FLServer on this machine use too. This program takes no part in that.
void RemoveRunPermission(HMODULE module) {
    const auto base = reinterpret_cast<unsigned char*>(module);
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    void* const targets[] = {reinterpret_cast<void*>(&GiveServerRunPermission),
                             reinterpret_cast<void*>(&WaitForClientRunPermission)};
    for (auto entry = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress);
         entry->Name != 0; ++entry) {
        for (auto slot = reinterpret_cast<void**>(base + entry->FirstThunk); *slot != nullptr; ++slot) {
            if (*slot != targets[0] && *slot != targets[1]) {
                continue;
            }
            DWORD oldProtect = 0;
            VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &oldProtect);
            *slot = reinterpret_cast<void*>(&NoRunPermission);
            VirtualProtect(slot, sizeof(*slot), oldProtect, &oldProtect);
        }
    }
}

// Puts the client object into the g_Client of the module, where remoteserver.dll finds it under
// the module name freelancer.exe.
bool CreateClient(const char* modulePath) {
    const HMODULE module = LoadLibraryA(modulePath);
    if (module == nullptr) {
        std::fprintf(stderr, "cannot load %s (error %lu)\n", modulePath, GetLastError());
        return false;
    }
    void* const storage = reinterpret_cast<void*>(GetProcAddress(module, "g_Client"));
    static_assert(sizeof(RecordingClient) <= kModuleClientSize, "g_Client of second_player_module.cpp is too small");
    if (storage == nullptr) {
        std::fprintf(stderr, "%s has no g_Client\n", modulePath);
        return false;
    }
    RecordingClient* const client = new (storage) RecordingClient;
    g_Client = client;
    g_ChatClient = client;
    return true;
}

// Every connection needs a new copy of the module, as in the game: after its Shutdown it does not
// start again.
bool LoadRemoteServer() {
    const HMODULE remote = LoadLibraryA("remoteserver.dll");
    if (remote == nullptr) {
        std::fprintf(stderr, "cannot load remoteserver.dll (error %lu)\n", GetLastError());
        return false;
    }
    RemoveRunPermission(remote);
    using GetServerFn = IServer*(__cdecl*)();
    using GetChatServerFn = void*(__cdecl*)();
    const auto getServer = reinterpret_cast<GetServerFn>(GetProcAddress(remote, "GetServerInterface"));
    const auto getChatServer = reinterpret_cast<GetChatServerFn>(GetProcAddress(remote, "GetChatServerInterface"));
    if (getServer == nullptr || getChatServer == nullptr) {
        std::fprintf(stderr, "remoteserver.dll lacks an interface function\n");
        return false;
    }
    g_RemoteServerModule = remote;
    g_Server = getServer();
    g_ChatServer = static_cast<IChatServer*>(getChatServer());
    return true;
}

void FreeRemoteServer() {
    g_Server = nullptr;
    g_ChatServer = nullptr;
    FreeLibrary(g_RemoteServerModule);
    g_RemoteServerModule = nullptr;
}

// ---------------------------------------------------------------------------------- the pump

// True once the runner has closed the standard input.
bool StopRequested() {
    static const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD available = 0;
    return GetFileType(input) == FILE_TYPE_PIPE && !PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr);
}

struct Stopped {};

void ReportShip(DWORD now) {
    if (g_Ship.moving) {
        const double elapsed = static_cast<double>(now - g_Ship.movedAt) / 1000.0;
        const double dx = g_Ship.destination.x - g_Ship.position.x;
        const double dy = g_Ship.destination.y - g_Ship.position.y;
        const double dz = g_Ship.destination.z - g_Ship.position.z;
        const double left = std::sqrt(dx * dx + dy * dy + dz * dz);
        const double way = g_Ship.speed * elapsed;
        if (left <= way) {
            g_Ship.position = g_Ship.destination;
            g_Ship.moving = false;
        } else {
            const double part = way / left;
            g_Ship.position.x += static_cast<float>(dx * part);
            g_Ship.position.y += static_cast<float>(dy * part);
            g_Ship.position.z += static_cast<float>(dz * part);
        }
    }
    g_Ship.movedAt = now;
    SPObjUpdateInfo info = {};
    info.ObjectID = g_Ship.id;
    info.Orientation = g_Ship.orientation;
    info.Position = g_Ship.position;
    info.Timestamp = static_cast<double>(now - g_Ship.createdAt) / 1000.0;
    info.Throttle = g_Ship.moving ? 1.0f : 0.0f;
    g_Server->SPObjUpdate(info, g_Session.clientID);
    g_Ship.reportedAt = now;
}

// One round: the packets of the server and the position of the own ship.
void Pump() {
    if (g_ServerStarted) {
        g_Server->Update();
        const DWORD now = GetTickCount();
        if (g_Ship.active && now - g_Ship.reportedAt >= (g_Ship.moving ? kMovingReportMs : kStillReportMs)) {
            ReportShip(now);
        }
    }
    if (StopRequested()) {
        throw Stopped();
    }
    Sleep(kPumpMs);
}

bool WaitUntil(const std::function<bool()>& condition, double seconds) {
    const DWORD start = GetTickCount();
    for (;;) {
        if (condition()) {
            return true;
        }
        if (static_cast<double>(GetTickCount() - start) >= seconds * 1000.0) {
            return false;
        }
        Pump();
    }
}

// ----------------------------------------------------------------------- the logs of the others

// The JSON lines that another process appends to its log.
class FollowedLog {
public:
    explicit FollowedLog(const char* path) : m_Path(path) {}

    const std::vector<Event>& Read() {
        if (m_File == INVALID_HANDLE_VALUE) {
            m_File = CreateFileA(m_Path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (m_File == INVALID_HANDLE_VALUE) {
                return m_Events;
            }
        }
        char chunk[16384];
        DWORD got = 0;
        while (ReadFile(m_File, chunk, sizeof(chunk), &got, nullptr) && got > 0) {
            m_Partial.append(chunk, got);
        }
        size_t start = 0;
        for (size_t end = m_Partial.find('\n'); end != std::string::npos; end = m_Partial.find('\n', start)) {
            const std::string line = m_Partial.substr(start, end - start);
            start = end + 1;
            Event event;
            event.name = Field(line, "event");
            if (event.name.empty()) {
                continue;
            }
            event.kind = Field(line, "kind");
            event.text = Field(line, "text");
            event.step = g_CurrentStep;
            m_Events.push_back(std::move(event));
        }
        m_Partial.erase(0, start);
        return m_Events;
    }

private:
    // A string field of a JSON line, still with its escapes.
    static std::string Field(const std::string& line, const char* key) {
        const std::string head = std::string("\"") + key + "\":\"";
        const size_t at = line.find(head);
        if (at == std::string::npos) {
            return std::string();
        }
        const size_t start = at + head.size();
        size_t end = start;
        while (end < line.size() && line[end] != '"') {
            end += line[end] == '\\' ? 2 : 1;
        }
        return line.substr(start, end - start);
    }

    std::string m_Path;
    HANDLE m_File = INVALID_HANDLE_VALUE;
    std::string m_Partial;
    std::vector<Event> m_Events;
};

// ---------------------------------------------------------------------------------- the steps

struct StepFailure {
    std::string reason;
};

[[noreturn]] void Fail(const std::string& reason) {
    throw StepFailure{reason};
}

std::string Get(const Step& step, const char* key, const std::string& fallback = std::string()) {
    const auto it = step.fields.find(key);
    return it == step.fields.end() ? fallback : it->second;
}

double GetNumber(const Step& step, const char* key, double fallback) {
    const std::string value = Get(step, key);
    if (value.empty()) {
        return fallback;
    }
    char* end = nullptr;
    const double number = std::strtod(value.c_str(), &end);
    if (*end != '\0') {
        Fail(std::string(key) + " is not a number: " + value);
    }
    return number;
}

double Timeout(const Step& step) {
    return GetNumber(step, "timeout", kDefaultTimeout);
}

bool GetFlag(const Step& step, const char* key, bool fallback) {
    const std::string value = ToLower(Get(step, key));
    return value.empty() ? fallback : value == "true";
}

// As in [expect]: * is any text, ? one character, without case.
bool Matches(const char* pattern, const char* text) {
    for (; *pattern != '\0'; ++pattern, ++text) {
        if (*pattern == '*') {
            for (const char* rest = text;; ++rest) {
                if (Matches(pattern + 1, rest)) {
                    return true;
                }
                if (*rest == '\0') {
                    return false;
                }
            }
        }
        if (*text == '\0' || (*pattern != '?' && LowerLetter(*pattern) != LowerLetter(*text))) {
            return false;
        }
    }
    return *text == '\0';
}

void RequireCharacter() {
    if (!g_Session.inCharacter) {
        Fail("no character is selected");
    }
}

// The player with this name; waits until the server has listed it.
GameClientID FindPlayer(const std::string& name, double timeout) {
    GameClientID found = NO_CLIENT_ID;
    WaitUntil([&] {
        for (const auto& entry : g_Session.players) {
            if (_stricmp(ToUtf8(entry.second.name.c_str()).c_str(), name.c_str()) == 0) {
                found = entry.first;
                return true;
            }
        }
        return false;
    }, timeout);
    if (found == NO_CLIENT_ID) {
        Fail("no player with the name " + name);
    }
    return found;
}

void CloseConnection() {
    if (!g_ServerStarted) {
        return;
    }
    // Shutdown drops messages that are not sent yet.
    const DWORD until = GetTickCount() + kFlushMs;
    while (g_Session.connected && static_cast<int>(until - GetTickCount()) > 0) {
        g_Server->Update();
        Sleep(kPumpMs);
    }
    const bool wasOpen = g_Session.connected;
    g_Session.connected = false;
    g_ServerStarted = false;
    g_Ship.active = false;
    g_Server->Shutdown();
    FreeRemoteServer();
    g_Session = Session();
    if (wasOpen) {
        Log("closed", "helper");
    }
}

struct Program {
    unsigned port = 0;
    std::string account;
    FollowedLog serverLog;
    FollowedLog clientLog;
};

void Login(Program& program, const Step& step) {
    CloseConnection();
    if (g_Server == nullptr && !LoadRemoteServer()) {
        Fail("remoteserver.dll cannot be loaded");
    }
    StartupInfo startup = {};
    GetModuleFileNameA(nullptr, startup.ModulePath, sizeof(startup.ModulePath));
    startup.MaxPlayers = 1;
    startup.Port = DEFAULT_GAME_SERVER_PORT;
    if (!g_Server->Startup(startup)) {
        Fail("remoteserver.dll does not start");
    }
    g_ServerStarted = true;
    g_Server->Connect(Format("tcpip, 127.0.0.1:%u", program.port).c_str(), nullptr);
    if (!WaitUntil([] { return g_Session.connected || g_Session.connectFailed; }, Timeout(step))) {
        Fail("no answer to the connection");
    }
    if (g_Session.connectFailed) {
        Fail(Format("the connection failed (0x%08lx)", static_cast<unsigned long>(g_Session.connectError)));
    }
    LoginInfo login = {};
    const std::wstring account = ToWide(Get(step, "account", program.account));
    if (account.size() >= sizeof(login.AccountName) / sizeof(login.AccountName[0])) {
        Fail("the account name is too long");
    }
    std::wcscpy(login.AccountName, account.c_str());
    login.CreateFlag = true;
    g_Server->Login(login, g_Session.clientID);
    if (!WaitUntil([] { return g_Session.loginAnswered || !g_Session.connected; }, Timeout(step)) ||
        !g_Session.loginAnswered) {
        Fail("no answer to the login");
    }
    const std::string expected = Get(step, "expect", "accepted");
    if (expected != LoginStatusName(g_Session.loginStatus)) {
        Fail(std::string("the login result is ") + LoginStatusName(g_Session.loginStatus));
    }
}

void RequestCharacters(double timeout) {
    g_Session.charactersReceived = false;
    g_Server->CharacterInfoReq(g_Session.clientID, false);
    if (!WaitUntil([] { return g_Session.charactersReceived || !g_Session.connected; }, timeout) ||
        !g_Session.charactersReceived) {
        Fail("no list of characters");
    }
}

const Character* FindCharacter(const std::string& name) {
    for (const Character& character : g_Session.characters) {
        if (name.empty() || _stricmp(ToUtf8(character.name.c_str()).c_str(), name.c_str()) == 0) {
            return &character;
        }
    }
    return nullptr;
}

// The first entry of each table of newcharacter.ini is the default.
void CreateCharacter(const Step& step, const std::string& name) {
    CreateCharacterInfo info = {};
    const std::wstring wide = ToWide(name);
    if (wide.empty() || wide.size() >= sizeof(info.Name) / sizeof(info.Name[0])) {
        Fail("a character name has 1 to 23 letters: " + name);
    }
    std::wcscpy(info.Name, wide.c_str());
    info.FactionID = CreateID(Get(step, "faction", "new_player").c_str());
    info.BaseID = (UniverseBaseID)CreateID(Get(step, "base", "Li01_01_Base").c_str());
    info.PackageID = CreateID(Get(step, "package", "ge_fighter").c_str());
    info.PilotID = CreateID(Get(step, "pilot", "trent").c_str());
    g_Session.charactersReceived = false;
    g_Server->CreateNewCharacter(info, g_Session.clientID);
    if (!WaitUntil([] { return g_Session.charactersReceived || !g_Session.connected; }, Timeout(step)) ||
        FindCharacter(name) == nullptr) {
        Fail("the server did not create the character " + name);
    }
}

void SelectCharacter(const Step& step) {
    if (!g_Session.connected) {
        Fail("not logged in");
    }
    RequestCharacters(Timeout(step));
    const std::string name = Get(step, "name");
    const Character* character = FindCharacter(name);
    if (character == nullptr) {
        if (!GetFlag(step, "create", true)) {
            Fail("the account has no character " + name);
        }
        CreateCharacter(step, name.empty() ? "fl_probe_second" : name);
        character = FindCharacter(name);
    }
    const Character selected = *character;
    g_Session.selectVerified = false;
    g_Server->CharacterSelect(selected.id, g_Session.clientID);
    if (!WaitUntil([] { return g_Session.selectVerified || !g_Session.connected; }, Timeout(step)) ||
        !g_Session.selectVerified) {
        Fail("the server did not confirm the character");
    }
    g_Session.inCharacter = true;
    g_Session.characterName = selected.name;
    g_Session.baseID = selected.baseID;
    g_Session.locationID = selected.locationID;
    g_Session.equipment = selected.equipment;
    g_Session.baseEntered = false;
    Log("selected", "", "", "", ",\"name\":\"" + JsonEscape(ToUtf8(selected.name.c_str())) +
                                    Format("\",\"base\":%u,\"system\":%u", (unsigned)selected.baseID, selected.systemID));
}

void EnterBase(const Step& step) {
    RequireCharacter();
    const std::string base = Get(step, "base");
    const UniverseBaseID baseID = base.empty() ? g_Session.baseID : (UniverseBaseID)CreateID(base.c_str());
    if (baseID == NO_BASE_ID) {
        Fail("the character is in space");
    }
    g_Session.baseID = baseID;
    g_Server->BaseEnter(baseID, g_Session.clientID);
    // The server ignores a room that the base does not have and one after the first.
    const std::string room = Get(step, "room");
    if (!room.empty()) {
        g_Server->LocationEnter(MakeLocationID(baseID, room.c_str()), g_Session.clientID);
    } else {
        if (g_Session.locationID != NO_ROOM_ID) {
            g_Server->LocationEnter(g_Session.locationID, g_Session.clientID);
        }
        for (const char* const name : {"Cityscape", "Deck"}) {
            g_Server->LocationEnter(MakeLocationID(baseID, name), g_Session.clientID);
        }
    }
    g_Session.baseEntered = true;
    Log("entered_base", "", "", "", Format(",\"base\":%u", (unsigned)baseID));
}

// Leaves the room and asks for the persons of another one, also of another base with `base`.
void EnterRoom(const Step& step) {
    RequireCharacter();
    const std::string base = Get(step, "base");
    const UniverseBaseID baseID = base.empty() ? g_Session.baseID : (UniverseBaseID)CreateID(base.c_str());
    const std::string from = Get(step, "from");
    if (!from.empty()) {
        g_Server->LocationExit(MakeLocationID(g_Session.baseID, from.c_str()), g_Session.clientID);
    }
    const BaseRoomID room = MakeLocationID(baseID, Get(step, "room").c_str());
    g_Server->LocationEnter(room, g_Session.clientID);
    g_Server->LocationInfoRequest(room, g_Session.clientID, true);
}

// Asks for the lists of the character's base and of a room there, as the game's client does after the
// report that it enters the base. A changed client can leave that report out.
void RequestLists(const Step& step) {
    RequireCharacter();
    const BaseRoomID room = MakeLocationID(g_Session.baseID, Get(step, "room").c_str());
    g_Server->BaseInfoRequest(g_Session.baseID, g_Session.clientID, true);
    g_Server->LocationEnter(room, g_Session.clientID);
    g_Server->LocationInfoRequest(room, g_Session.clientID, true);
}

void CountOffers(const Step&) {
    RequireCharacter();
    int count = 0;
    for (const auto& entry : g_Session.persons) {
        count += entry.second.hasOffer ? 1 : 0;
    }
    Log("offers", "", "", "", Format(",\"value\":%d,\"lost\":%d", count, g_Session.offersCounted - count));
    g_Session.offersCounted = count;
}

// Accepts the offers of the persons that this player does not see. Their ids count from 1 for all
// players together.
void AcceptForeignOffers(const Step& step) {
    RequireCharacter();
    std::set<unsigned> own;
    for (const auto& entry : g_Session.persons) {
        own.insert(entry.second.characterID);
    }
    const unsigned last = static_cast<unsigned>(GetNumber(step, "last", 200));
    for (unsigned id = 1; id <= last; ++id) {
        if (own.count(id) == 0) {
            g_Server->MissionResponse(id, pub::Controller::MISSION_OFFER_BAR_CHARACTER, true, g_Session.clientID);
        }
    }
}

// The server leaves the room of the player in BaseExit. A changed client can leave out the report of
// the base exit (leave_base = false) or of the end of the launch (complete = false).
void Launch(const Step& step) {
    RequireCharacter();
    if (g_Ship.active) {
        Fail("the player is in space already");
    }
    if (g_Session.baseEntered) {
        if (GetFlag(step, "leave_base", true)) {
            g_Server->BaseExit(g_Session.baseID, g_Session.clientID);
        }
        g_Session.baseEntered = false;
        g_Session.baseID = NO_BASE_ID;
    }
    g_Session.createShipAnswered = false;
    g_Session.launched = false;
    g_Server->RequestCreateShip(g_Session.clientID);
    if (!WaitUntil([] { return g_Session.createShipAnswered; }, Timeout(step)) || g_Session.createdShipID == NO_OBJECT_ID) {
        Fail("the server gave no ship id");
    }
    g_Server->PlayerLaunch(g_Session.createdShipID, g_Session.clientID);
    if (!WaitUntil([] { return g_Session.launched; }, Timeout(step))) {
        Fail("the server did not launch the ship");
    }
    const ServerLaunchInfo& launch = g_Session.launch;
    if (GetFlag(step, "complete", true)) {
        g_Server->LaunchComplete(launch.LaunchObjID, launch.ShipID);
    }
    g_Ship = Ship();
    g_Ship.id = launch.ShipID;
    g_Ship.position = launch.Position;
    g_Ship.orientation = launch.Orientation;
    g_Ship.createdAt = g_Ship.movedAt = g_Ship.reportedAt = GetTickCount();
    g_Ship.active = true;
    g_Session.players[g_Session.clientID].shipID = launch.ShipID;
    Log("launched", "", "", "", Format(",\"ship\":%u,\"x\":%.1f,\"y\":%.1f,\"z\":%.1f", (unsigned)launch.ShipID,
                                       launch.Position.x, launch.Position.y, launch.Position.z));
}

// The rotation that turns the forward axis -Z to the direction (dx, dy, dz) of length 1.
Quaternion FacingRotation(double dx, double dy, double dz) {
    double w = 1.0 - dz;
    double x = dy;
    double y = -dx;
    if (w < 1e-6) {  // straight back: half a turn about Y
        w = 0.0;
        x = 0.0;
        y = 1.0;
    }
    const double length = std::sqrt(w * w + x * x + y * y);
    return {static_cast<float>(w / length), static_cast<float>(x / length), static_cast<float>(y / length), 0.0f};
}

// The player whose ship the server has shown to this client; waits for it.
Player FindShipOf(const std::string& name, double timeout) {
    const GameClientID id = FindPlayer(name, timeout);
    Player result;
    if (!WaitUntil([&] {
            const auto it = g_Session.players.find(id);
            if (it != g_Session.players.end()) {
                result = it->second;
            }
            return result.shipID != NO_OBJECT_ID;
        }, timeout)) {
        Fail("no ship of " + name + " in sight");
    }
    return result;
}

// In a straight line to a position or to `distance` meters before the ship of a player.
void FlyTo(const Step& step) {
    if (!g_Ship.active) {
        Fail("the player is not in space");
    }
    Vector target = {0.0f, 0.0f, 0.0f};
    double keepAway = 0.0;
    const std::string player = Get(step, "player");
    if (!player.empty()) {
        target = PositionNow(FindShipOf(player, Timeout(step)));
        keepAway = GetNumber(step, "distance", 200.0);
    } else if (std::sscanf(Get(step, "position").c_str(), "%f ,%f ,%f", &target.x, &target.y, &target.z) != 3) {
        Fail("fly_to needs player or position = x, y, z");
    }
    const double dx = target.x - g_Ship.position.x;
    const double dy = target.y - g_Ship.position.y;
    const double dz = target.z - g_Ship.position.z;
    const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (length > keepAway + 1.0) {
        const double part = (length - keepAway) / length;
        g_Ship.speed = GetNumber(step, "speed", kDefaultSpeed);
        if (g_Ship.speed <= 0.0) {
            Fail("speed must be above 0");
        }
        g_Ship.destination.x = static_cast<float>(g_Ship.position.x + dx * part);
        g_Ship.destination.y = static_cast<float>(g_Ship.position.y + dy * part);
        g_Ship.destination.z = static_cast<float>(g_Ship.position.z + dz * part);
        g_Ship.orientation = FacingRotation(dx / length, dy / length, dz / length);
        g_Ship.movedAt = GetTickCount();
        g_Ship.moving = true;
        const double timeout = GetNumber(step, "timeout", kDefaultTimeout + (length - keepAway) / g_Ship.speed);
        if (!WaitUntil([] { return !g_Ship.moving || !g_Ship.active; }, timeout)) {
            g_Ship.moving = false;
            Fail("the ship did not arrive in time");
        }
        if (!g_Ship.active) {
            Fail("the ship was lost on the way");
        }
    }
    Log("arrived", "", "", "", Format(",\"x\":%.1f,\"y\":%.1f,\"z\":%.1f", g_Ship.position.x, g_Ship.position.y,
                                      g_Ship.position.z));
}

void SetTarget(const Step& step) {
    if (!g_Ship.active) {
        Fail("the player is not in space");
    }
    WorldObjectID target = NO_OBJECT_ID;
    const std::string player = Get(step, "player");
    const std::string object = Get(step, "object");
    if (!player.empty()) {
        target = FindShipOf(player, Timeout(step)).shipID;
    } else if (!object.empty()) {
        target = (WorldObjectID)CreateID(object.c_str());
    }
    SetTargetInfo info = {};
    info.ObjectID = g_Ship.id;
    info.SubObjID = SUBOBJ_ID_NONE;
    info.TargetObjectID = target;
    info.TargetSubObjID = SUBOBJ_ID_NONE;
    g_Server->SetTarget(g_Session.clientID, info);
}

// Asks for a place in formation behind the ship of a player.
void JoinFormation(const Step& step) {
    if (!g_Ship.active) {
        Fail("the player is not in space");
    }
    const WorldObjectID leader = FindShipOf(Get(step, "player"), Timeout(step)).shipID;
    g_Server->RequestEvent(REQUEST_EVENT_FORMATION, g_Ship.id, leader, NO_OBJECT_ID, false, g_Session.clientID);
}

// Asks the server to jettison cargo of the own ship.
void Jettison(const Step& step) {
    if (!g_Ship.active) {
        Fail("the player is not in space");
    }
    const std::string item = Get(step, "item");
    const EquipDesc* const cargo = g_Session.equipment.TraverseEquipmentType((GameArchetypeID)CreateID(item.c_str()), nullptr);
    if (cargo == nullptr) {
        Fail("the ship has no " + item);
    }
    JettisonCargoInfo info = {};
    info.ObjectID = g_Ship.id;
    info.ItemID = cargo->ID;
    info.Count = static_cast<unsigned>(GetNumber(step, "count", 1));
    g_Server->JettisonCargo(g_Session.clientID, info);
}

// Reports hits on the ship of a player, as the client of the shooter does for its projectiles.
// The step ends early when the ship is destroyed.
void Hit(const Step& step) {
    if (!g_Ship.active) {
        Fail("the player is not in space");
    }
    const std::string player = Get(step, "player");
    const WorldObjectID shipID = FindShipOf(player, Timeout(step)).shipID;
    const auto inSpace = [shipID] { return g_Ship.active && OwnerOfShip(shipID) != NO_CLIENT_ID; };
    const int count = static_cast<int>(GetNumber(step, "count", 1));
    const double interval = GetNumber(step, "interval", 0.2);
    SPMunitionCollisionInfo info = {};
    info.ProjectileArchID = (GameArchetypeID)CreateID(Get(step, "munition", "li_gun01_mark01_ammo").c_str());
    info.AttackerID = g_Ship.id;
    info.ObjectID = shipID;
    info.SubObjID = SUBOBJ_ID_ROOT;
    for (int i = 0; i < count && inSpace(); ++i) {
        info.HitPos = PositionNow(g_Session.players[OwnerOfShip(shipID)]);
        g_Server->SPMunitionCollision(info, g_Session.clientID);
        WaitUntil([&] { return !inSpace(); }, interval);
    }
}

// A chat line as the chat input of the game encodes it.
void Chat(const Step& step) {
    if (!g_Session.connected) {
        Fail("not logged in");
    }
    const std::string text = Get(step, "text");
    if (text.empty()) {
        Fail("chat needs text");
    }
    const std::string to = Get(step, "to", text[0] == '/' ? "console" : "system");
    ChatID target;
    bool isChannel = false;
    for (const Channel& channel : kChannels) {
        if (ToLower(to) == channel.name) {
            target = ChatID(channel.id);
            isChannel = true;
        }
    }
    if (!isChannel) {
        target = ChatIDForPlayer(FindPlayer(to, Timeout(step)));
    }

    RenderDisplayList list;
    list.Append(CTextNode(ToWide(text), TEXT_TO_TERMINATOR));

    char buffer[kChatBufferSize];
    unsigned size = 0;
    CBinaryRDLWriter writer;
    if (!writer.WriteBuffer(list, buffer, sizeof(buffer), size)) {
        Fail("the text is too long");
    }
    g_ChatServer->SubmitChat(ChatIDForPlayer(g_Session.clientID), size, buffer, target, NO_CHAT_SYSTEM_ID);
    Log("chat_sent", isChannel ? ToLower(to) : "private", isChannel ? "" : to, text);
}

void SendGroupMessage(unsigned type, GameClientID playerID) {
    const unsigned message[2] = {type, (unsigned)playerID};
    g_ChatServer->SubmitChat(ChatIDForPlayer(g_Session.clientID), sizeof(message), message,
                             ChatID(ChatAddress::GROUP_CONTROL), NO_CHAT_SYSTEM_ID);
}

void GroupInvite(const Step& step) {
    RequireCharacter();
    SendGroupMessage(BaseGroupMessage::INVITE, FindPlayer(Get(step, "player"), Timeout(step)));
}

// Without `player` the invitation that came last.
void GroupAccept(const Step& step) {
    RequireCharacter();
    GameClientID inviter = NO_CLIENT_ID;
    if (Get(step, "player").empty()) {
        if (!WaitUntil([] { return g_Session.lastInviter != NO_CLIENT_ID; }, Timeout(step))) {
            Fail("no invitation arrived");
        }
        inviter = g_Session.lastInviter;
    } else {
        inviter = FindPlayer(Get(step, "player"), Timeout(step));
    }
    g_Session.lastInviter = NO_CLIENT_ID;
    SendGroupMessage(BaseGroupMessage::JOIN, inviter);
}

void GroupLeave(const Step&) {
    RequireCharacter();
    SendGroupMessage(BaseGroupMessage::LEAVE, g_Session.clientID);
}

// The game asks for the characters when the player goes to the character menu; the server then
// ends the play of the current character.
void CharacterMenu(const Step& step) {
    if (!g_Session.connected) {
        Fail("not logged in");
    }
    g_Ship.active = false;
    g_Session.inCharacter = false;
    g_Session.baseEntered = false;
    RequestCharacters(Timeout(step));
}

void WaitForEvent(Program& program, const Step& step) {
    std::string name = Get(step, "event");
    if (name.empty()) {
        Fail("wait_event needs event");
    }
    FollowedLog* followed = nullptr;
    if (name.compare(0, 7, "server.") == 0) {
        followed = &program.serverLog;
        name.erase(0, 7);
    } else if (name.compare(0, 7, "client.") == 0) {
        followed = &program.clientLog;
        name.erase(0, 7);
    }
    std::string kind = Get(step, "kind");
    const size_t dot = name.find('.');
    if (dot != std::string::npos) {
        kind = name.substr(dot + 1);
        name.erase(dot);
    }
    const std::string player = Get(step, "player");
    const std::string text = Get(step, "text");
    const int count = static_cast<int>(GetNumber(step, "count", 1));
    const bool sinceStep = GetFlag(step, "since_step", false);
    int seen = 0;
    if (followed != nullptr) {
        // The lines read here belong to the time before this step.
        const int thisStep = g_CurrentStep;
        g_CurrentStep = thisStep - 1;
        followed->Read();
        g_CurrentStep = thisStep;
    }
    const bool reached = WaitUntil([&] {
        const std::vector<Event>& events = followed != nullptr ? followed->Read() : g_Events;
        seen = 0;
        for (const Event& event : events) {
            if (event.name == name && (kind.empty() || event.kind == kind) &&
                (player.empty() || _stricmp(event.player.c_str(), player.c_str()) == 0) &&
                (text.empty() || Matches(text.c_str(), event.text.c_str())) &&
                (!sinceStep || event.step >= g_CurrentStep)) {
                ++seen;
            }
        }
        return seen >= count;
    }, Timeout(step));
    if (!reached) {
        Fail(Format("%d of %d events %s", seen, count, Get(step, "event").c_str()));
    }
}

void Wait(const Step& step) {
    WaitUntil([] { return false; }, GetNumber(step, "seconds", 1.0));
}

void TradeRequest(const Step& step) {
    RequireCharacter();
    g_Server->RequestTrade(g_Session.clientID, FindPlayer(Get(step, "player"), Timeout(step)));
}

// Accepts the last trade request, which starts the trade.
void TradeStart(const Step& step) {
    RequireCharacter();
    if (!WaitUntil([] { return g_Session.lastTrader != NO_CLIENT_ID; }, Timeout(step))) {
        Fail("no trade request arrived");
    }
    g_Server->InitiateTrade(g_Session.clientID, g_Session.lastTrader);
    g_Session.lastTrader = NO_CLIENT_ID;
}

// Ends the request of a player, without `player` the own one. The game's client sends its own id to
// withdraw a request and the id of the other player to refuse one.
void TradeStop(const Step& step) {
    RequireCharacter();
    const std::string player = Get(step, "player");
    g_Server->StopTradeRequest(player.empty() ? g_Session.clientID : FindPlayer(player, Timeout(step)));
}

// Without `pick` the item has no id. The game's client sends the id and the health of the own item, as
// with `pick`; `health` is another health than that of the item.
void TradeItem(const Step& step) {
    RequireCharacter();
    EquipDesc item;
    item.SetArchID((GameArchetypeID)CreateID(Get(step, "item").c_str()));
    item.SetStatus(1.0f);
    const std::string pick = Get(step, "pick");
    if (!pick.empty()) {
        const EquipDesc* picked = nullptr;
        for (const EquipDesc& own : g_Session.equipment) {
            if (own.ArchID != item.ArchID || own.Equipped) {
                continue;
            }
            if (picked == nullptr || (pick == "damaged" ? own.Health < picked->Health : own.Health > picked->Health)) {
                picked = &own;
            }
        }
        if (picked == nullptr) {
            Fail("the ship has no " + Get(step, "item"));
        }
        item = *picked;
    }
    item.SetStatus(static_cast<float>(GetNumber(step, "health", item.Health)));
    item.SetCount(static_cast<int>(GetNumber(step, "count", 1)));
    g_Server->AddTradeEquip(g_Session.clientID, item);
}

void TradeMoney(const Step& step) {
    RequireCharacter();
    g_Server->SetTradeMoney(g_Session.clientID, static_cast<unsigned long>(GetNumber(step, "amount", 0.0)));
}

void TradeAccept(const Step& step) {
    RequireCharacter();
    g_Server->AcceptTrade(g_Session.clientID, GetFlag(step, "accept", true));
}

void TradeCancel(const Step&) {
    RequireCharacter();
    g_Server->TerminateTrade(g_Session.clientID, TRADE_END_CANCELLED);
}

// Hails with the ship of a player, as the game's client does with its own.
void Hail(const Step& step) {
    RequireCharacter();
    const std::string player = Get(step, "player");
    const WorldObjectID shipID = player.empty() ? g_Ship.id : FindShipOf(player, Timeout(step)).shipID;
    g_Server->Hail(shipID, (WorldObjectID)CreateID(Get(step, "target").c_str()),
                   (StarSystemID)CreateID(Get(step, "system", "Li01").c_str()));
}

// Reports the end of a launch and of a jump for an object, the ship of a player or the own ship.
void LaunchComplete(const Step& step) {
    RequireCharacter();
    WorldObjectID object = g_Ship.id;
    if (!Get(step, "object").empty()) {
        object = (WorldObjectID)CreateID(Get(step, "object").c_str());
    } else if (!Get(step, "player").empty()) {
        object = FindShipOf(Get(step, "player"), Timeout(step)).shipID;
    }
    g_Server->LaunchComplete(NO_OBJECT_ID, object);
    g_Server->JumpInComplete((StarSystemID)CreateID(Get(step, "system", "Li01").c_str()), object);
}

// Reports that the own ship has hit something, as the game's client does.
void Collide(const Step& step) {
    if (!g_Ship.active) {
        Fail("the player is not in space");
    }
    SPObjCollisionInfo info = {};
    info.SourceID = g_Ship.id;
    info.SourceSubObjID = SUBOBJ_ID_ROOT;
    info.TargetID = g_Ship.id;
    info.TargetSubObjID = SUBOBJ_ID_ROOT;
    info.Damage = static_cast<float>(GetNumber(step, "damage", 20.0));
    g_Server->SPObjCollision(info, g_Session.clientID);
}

// Asks for the invincibility of a camera scene.
void CameraScene(const Step&) {
    if (!g_Ship.active) {
        Fail("the player is not in space");
    }
    g_Server->SPRequestInvincibility(g_Ship.id, true, INVINCIBILITY_CAMERA, g_Session.clientID);
}

// Puts an item into the hold, as the game's client does after a purchase.
void AddItem(const Step& step) {
    RequireCharacter();
    g_Server->ReqAddItem((GameArchetypeID)CreateID(Get(step, "item").c_str()), "BAY",
                         static_cast<int>(GetNumber(step, "count", 1)), 1.0f, false, g_Session.clientID);
}

// Asks for another ship, as the game's client does after a purchase, and for its damage: one part.
void ChangeShip(const Step& step) {
    RequireCharacter();
    const std::string ship = Get(step, "ship");
    g_Server->ReqShipArch(ship.empty() ? NO_ARCHETYPE_ID : (GameArchetypeID)CreateID(ship.c_str()), g_Session.clientID);
    CollisionGroupDesc group = {};
    group.ID = 1;
    group.Health = 1.0f;
    g_Server->ReqCollisionGroups({group}, g_Session.clientID);
}

void RunStep(Program& program, const Step& step) {
    struct Action {
        const char* name;
        void (*run)(const Step&);
    };
    static const Action ACTIONS[] = {
        {"select_character", SelectCharacter}, {"enter_base", EnterBase},       {"launch", Launch},
        {"fly_to", FlyTo},                     {"set_target", SetTarget},       {"hit", Hit},
        {"chat", Chat},                        {"group_invite", GroupInvite},   {"group_accept", GroupAccept},
        {"group_leave", GroupLeave},           {"trade_request", TradeRequest}, {"trade_start", TradeStart},
        {"trade_money", TradeMoney},           {"trade_accept", TradeAccept},   {"trade_cancel", TradeCancel},
        {"character_menu", CharacterMenu},     {"wait", Wait},
        {"jettison", Jettison},                {"trade_stop", TradeStop},       {"trade_item", TradeItem},
        {"enter_room", EnterRoom},             {"hail", Hail},                  {"launch_complete", LaunchComplete},
        {"join_formation", JoinFormation},
        {"count_offers", CountOffers},         {"accept_foreign_offers", AcceptForeignOffers},
        {"collide", Collide},                  {"camera_scene", CameraScene},   {"add_item", AddItem},
        {"change_ship", ChangeShip},
        {"request_lists", RequestLists},
    };
    if (step.action == "login") {
        Login(program, step);
        return;
    }
    if (step.action == "disconnect") {
        CloseConnection();
        return;
    }
    if (step.action == "wait_event") {
        WaitForEvent(program, step);
        return;
    }
    for (const Action& action : ACTIONS) {
        if (step.action == action.name) {
            action.run(step);
            return;
        }
    }
    Fail("unknown action");
}

bool ReadSteps(const char* path, std::vector<Step>& steps) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty()) {
            continue;
        }
        Step step;
        size_t start = 0;
        for (bool first = true; start <= line.size(); first = false) {
            size_t end = line.find('\t', start);
            if (end == std::string::npos) {
                end = line.size();
            }
            const std::string field = line.substr(start, end - start);
            start = end + 1;
            const size_t equals = field.find('=');
            if (first) {
                step.action = field;
            } else if (equals != std::string::npos) {
                step.fields[field.substr(0, equals)] = field.substr(equals + 1);
            }
        }
        steps.push_back(step);
    }
    return true;
}

} // namespace

// remoteserver.dll looks these up in the program.
extern "C" __declspec(dllexport) IClient* __cdecl GetClientInterface() {
    return g_Client;
}

extern "C" __declspec(dllexport) IChatClient* __cdecl GetChatClientInterface() {
    return g_ChatClient;
}

extern "C" __declspec(dllexport) void __cdecl HandleConnectError(long result) {
    g_Session.connectFailed = true;
    g_Session.connectError = result;
}

int main(int argc, char** argv) {
    if (argc != 9) {
        std::fprintf(stderr, "usage: second_player.exe <fl_probe.dll> <module file freelancer.exe> <port> <steps file> "
                             "<log.jsonl> <account name> <server log> <client log>\n");
        return kExitUsage;
    }
    Program program = {static_cast<unsigned>(std::strtoul(argv[3], nullptr, 10)), argv[6], FollowedLog(argv[7]),
                       FollowedLog(argv[8])};
    std::vector<Step> steps;
    if (program.port == 0 || program.port > 65535 || !ReadSteps(argv[4], steps)) {
        std::fprintf(stderr, "port 1..65535 and a readable steps file: %s, %s\n", argv[3], argv[4]);
        return kExitUsage;
    }
    g_Start = GetTickCount();
    g_Log = std::fopen(argv[5], "wb");
    if (g_Log == nullptr) {
        std::fprintf(stderr, "cannot write %s\n", argv[5]);
        return kExitUsage;
    }

    SetEnvironmentVariableA("FL_PROBE_ROLE", "second_player");
    SetEnvironmentVariableA("FL_PROBE_SCENARIO", "second_player (no scenario)");
    if (GetEnvironmentVariableA("FL_PROBE_LOG", nullptr, 0) == 0) {
        std::fprintf(stderr, "FL_PROBE_LOG has to name the probe log\n");
        return kExitUsage;
    }
    // The guard writes `net_guard` to the probe log; a guard that does not install ends the
    // process inside LoadLibrary.
    if (LoadLibraryA(argv[1]) == nullptr) {
        std::fprintf(stderr, "cannot load %s (error %lu)\n", argv[1], GetLastError());
        return kExitUsage;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    SetMultiPlayer(true);
    if (!LoadGameData() || !CreateClient(argv[2])) {
        return kExitUsage;
    }

    const char* result = "finished";
    size_t done = 0;
    try {
        for (; done < steps.size(); ++done) {
            const Step& step = steps[done];
            g_CurrentStep = static_cast<int>(done);
            try {
                RunStep(program, step);
            } catch (const StepFailure& failure) {
                Log("step_failed", step.action, "", "", ",\"reason\":\"" + JsonEscape(failure.reason) + "\"");
                result = "failed";
                break;
            }
            Log("step_done", step.action);
        }
        // The connection stays open until the runner ends the program.
        while (done == steps.size() && g_Session.connected) {
            Pump();
        }
    } catch (const Stopped&) {
        if (done < steps.size()) {
            result = "stopped";
        }
    }
    CloseConnection();
    Log("summary", result, "", "",
        Format(",\"steps\":%u,\"steps_done\":%u", static_cast<unsigned>(steps.size()), static_cast<unsigned>(done)));
    std::fclose(g_Log);
    return done == steps.size() ? 0 : kExitStepFailed;
}
