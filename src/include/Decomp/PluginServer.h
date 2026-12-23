/* The server part of the plugin interface (Decomp/Plugin.h): the hooks Server.dll calls on hosts
 * LOCAL_SERVER and DEDICATED_SERVER and the functions it gives a plugin in
 * DecompPluginHost::Server. Every call is on the thread that runs the server (the game's main
 * thread in single player).
 *
 * Player ids are the server's client ids (1 and up). A chat id is a client id for a player, 0 for
 * the server's console, or a channel id (universe 0x10000, system 0x10001, local 0x10002, group
 * 0x10003, group control 0x10004).
 *
 * Chat calls nest: a hook may call SubmitChat or SendChat, and the hooks run again for that line
 * inside the outer call.
 *
 * Decomp-only: no retail counterpart. */

#pragma once

#include "Decomp/Plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* The server's hook ids. */
typedef enum DecompServerHook
{
    /* AFTER: the end of IServerImpl::Startup, once the world is loaded. Payload
     * DecompServerStartupArgs. */
    DECOMP_SERVER_STARTUP_COMPLETE = 1,
    /* BEFORE and AFTER: IServerImpl::Update, every server frame. Payload DecompServerUpdateArgs. */
    DECOMP_SERVER_UPDATE = 2,
    /* BEFORE, refusable: a chat line arrives (a player's or SubmitChat's), before slash commands
     * and routing. SKIP drops the line. A hook may change Target. AFTER: the line has been
     * handled or dropped (Skipped tells which). Payload DecompServerSubmitChatArgs. */
    DECOMP_SERVER_SUBMIT_CHAT = 3,
    /* BEFORE, refusable: one chat message goes to one client. SKIP drops this delivery. Payload
     * DecompServerChatDeliverArgs. SendChat does not run these hooks. */
    DECOMP_SERVER_CHAT_DELIVER = 4,
    /* BEFORE and AFTER: a client has connected (IServerImpl::OnConnect). Payload
     * DecompServerConnectArgs. */
    DECOMP_SERVER_CONNECT = 5,
    /* The calls of a client, and the same calls the server makes for a client. BEFORE, refusable:
     * SKIP leaves out the action of the server. AFTER runs in both cases. Payload
     * DecompServerCallArgs, with the fields each comment names. Info is a record of
     * Server/IServerTypes.h. */
    /* Info LoginInfo. */
    DECOMP_SERVER_LOGIN = 6,
    /* Value FLConnection. BEFORE: the player is still there. */
    DECOMP_SERVER_DISCONNECT = 7,
    /* The client asks for its list of characters. Value 1: an empty list. */
    DECOMP_SERVER_CHARACTER_INFO_REQUEST = 8,
    /* Info CharacterID. */
    DECOMP_SERVER_CHARACTER_SELECT = 9,
    /* Info CreateCharacterInfo. */
    DECOMP_SERVER_CREATE_CHARACTER = 10,
    /* Info CharacterID. */
    DECOMP_SERVER_DESTROY_CHARACTER = 11,
    /* ObjectID the base. */
    DECOMP_SERVER_BASE_ENTER = 12,
    /* ObjectID the base. */
    DECOMP_SERVER_BASE_EXIT = 13,
    /* Info GFGoodSellInfo. */
    DECOMP_SERVER_GOOD_SELL = 14,
    /* ObjectID the new ship. */
    DECOMP_SERVER_PLAYER_LAUNCH = 15,
    /* ObjectID the ship, Value the object it left. ClientID 0. */
    DECOMP_SERVER_LAUNCH_COMPLETE = 16,
    /* ObjectID the ship, Value the system. ClientID 0. */
    DECOMP_SERVER_JUMP_IN_COMPLETE = 17,
    /* ObjectID the ship. */
    DECOMP_SERVER_SYSTEM_SWITCH_OUT_COMPLETE = 18,
    /* ObjectID the ship, Info SPObjUpdateInfo. */
    DECOMP_SERVER_SHIP_UPDATE = 19,
    /* Info SPMunitionCollisionInfo. */
    DECOMP_SERVER_MUNITION_COLLISION = 20,
    /* ObjectID the ship, Info SetTargetInfo. */
    DECOMP_SERVER_SET_TARGET = 21,
    /* ObjectID the ship, Info ActivateEquipInfo. */
    DECOMP_SERVER_ACTIVATE_EQUIP = 22,
    /* ObjectID the ship, Info ActivateCruiseInfo. */
    DECOMP_SERVER_ACTIVATE_CRUISE = 23,
    /* ObjectID the ship, Info ActivateThrustersInfo. */
    DECOMP_SERVER_ACTIVATE_THRUSTERS = 24,
    /* ObjectID the ship, Info GoTradelaneInfo. */
    DECOMP_SERVER_GO_TRADELANE = 25,
    /* ObjectID the ship, Value and SecondValue the rings. */
    DECOMP_SERVER_STOP_TRADELANE = 26,
    /* ObjectID the ship, Info TractorObjectsInfo. */
    DECOMP_SERVER_TRACTOR_OBJECTS = 27,
    /* ObjectID the ship, Info JettisonCargoInfo. */
    DECOMP_SERVER_JETTISON_CARGO = 28,
    /* Info the request, Value its size in bytes. */
    DECOMP_SERVER_REQUEST_BEST_PATH = 29,
    /* ObjectID the other client. */
    DECOMP_SERVER_INITIATE_TRADE = 30,
    /* Value TradeEndReason. */
    DECOMP_SERVER_TERMINATE_TRADE = 31,
    /* BEFORE, refusable: a hit is about to lower the hull or a shield of a ship or solar. SKIP
     * leaves this damage out. A hook may change HitPts. AFTER: the damage is in the damage list.
     * Payload DecompServerDamageArgs. */
    DECOMP_SERVER_DAMAGE_ENTRY = 32,
    /* BEFORE, refusable: an explosion reaches a ship or solar. SKIP: it does no damage there. A
     * hook may change the cause in Damage. Payload DecompServerDamageArgs without the fields of a
     * part. */
    DECOMP_SERVER_EXPLOSION_HIT = 33,
    /* BEFORE: a ship is about to be destroyed or removed. Payload DecompServerShipDestroyedArgs. */
    DECOMP_SERVER_SHIP_DESTROYED = 34,
    /* BEFORE and AFTER: a dock answers the request of a ship. Payload DecompServerDockArgs. */
    DECOMP_SERVER_DOCK = 35,
    /* BEFORE: an NPC is about to speak the call sign of a player. A hook may change it. Payload
     * DecompServerCallSignArgs. */
    DECOMP_SERVER_CALL_SIGN = 36,
    /* BEFORE: the server has written a character file or save, except for the lines that the
     * plugins add at its end. The previous file is still there. Payload
     * DecompServerCharacterSaveArgs. */
    DECOMP_SERVER_CHARACTER_SAVE = 40,
    /* BEFORE: the connection of a logged in client is gone. A hook can keep the player, with its
     * ship in space, for some time before the server logs it out. */
    DECOMP_SERVER_CONNECTION_LOST = 43,
    /* BEFORE: the server is about to shut down. The players are logged out and saved after it, with
     * all hooks, and DecompPluginDetach comes last. Payload DecompServerShutdownArgs. */
    DECOMP_SERVER_SHUTDOWN = 44,
    DECOMP_SERVER_HOOK_COUNT
} DecompServerHook;

typedef struct DecompServerStartupArgs
{
    unsigned int Size;
    /* 1 when the data loaded, 0 when the data configuration failed. */
    int Result;
} DecompServerStartupArgs;

typedef struct DecompServerShutdownArgs
{
    unsigned int Size;
} DecompServerShutdownArgs;

typedef struct DecompServerUpdateArgs
{
    unsigned int Size;
} DecompServerUpdateArgs;

typedef struct DecompServerSubmitChatArgs
{
    unsigned int Size;
    /* The chat id of the sender: a player's client id, or 0 for the console. */
    unsigned int Sender;
    /* The chat id the line goes to. Writable in BEFORE. */
    unsigned int Target;
    /* The system of a system line from the console, else -1. */
    int SystemID;
    /* The binary display list of the line and its size in bytes; for target 0x10004 a group
     * control {verb, player id} instead. */
    const void* Data;
    unsigned int DataSize;
    /* The plain text of the line; null for a group control or a payload that is not whole
     * display list records. */
    const wchar_t* Text;
    /* AFTER: 1 when a BEFORE hook dropped the line. */
    int Skipped;
} DecompServerSubmitChatArgs;

typedef struct DecompServerChatDeliverArgs
{
    unsigned int Size;
    /* The client that receives the message. */
    unsigned int Target;
    /* For a private message the other player (the sender at the receiver, the receiver in the
     * sender's copy); else the channel id the message came through (0 the console). */
    unsigned int Partner;
    /* 0 when Data is not a binary display list (a group control, Partner 0x10004). */
    int IsRdl;
    /* The bytes the client receives and their size. */
    const void* Data;
    unsigned int DataSize;
} DecompServerChatDeliverArgs;

typedef struct DecompServerConnectArgs
{
    unsigned int Size;
    unsigned int ClientID;
} DecompServerConnectArgs;

typedef struct DecompServerCallArgs
{
    unsigned int Size;
    /* The client, or 0 for the two calls that name only a ship. */
    unsigned int ClientID;
    unsigned int ObjectID;
    unsigned int Value;
    unsigned int SecondValue;
    const void* Info;
    /* AFTER: 1 when a BEFORE hook refused the call. */
    int Skipped;
} DecompServerCallArgs;

typedef struct DecompServerDamageArgs
{
    unsigned int Size;
    /* The ship or solar, and its player or 0. */
    unsigned int ObjectID;
    unsigned int ClientID;
    /* The DamageList of Common/DamageList.h, only valid during the call. EXPLOSION_HIT: writable. */
    void* Damage;
    /* The part: 1 is the hull, else the id of a shield. */
    unsigned int SubObjectID;
    /* The hit points of the part before and after this damage. HitPts is writable in BEFORE. */
    float PreviousHitPts;
    float HitPts;
} DecompServerDamageArgs;

typedef struct DecompServerShipDestroyedArgs
{
    unsigned int Size;
    /* The ship, and its player or 0. */
    unsigned int ObjectID;
    unsigned int ClientID;
    /* 0 the ship vanishes, 1 it explodes. */
    unsigned int Kind;
    /* The object that destroys it, or 0. */
    unsigned int KillerID;
    /* The DamageList of Common/DamageList.h that destroys the ship, only valid during the call;
     * null when a fuse or a call of the server destroys it. */
    const void* Damage;
    /* Writable. 1: the server does not tell the players that this player has died. */
    int HideDeathMessage;
} DecompServerShipDestroyedArgs;

typedef struct DecompServerDockArgs
{
    unsigned int Size;
    unsigned int ShipID;
    unsigned int TargetID;
    /* -1 without a port. */
    int DockPort;
    /* DockHostResponse of Server/Pub.h; 4: the ship may dock. */
    int Response;
} DecompServerDockArgs;

#define DECOMP_FACTION_NAME_CHARS 64

typedef struct DecompServerCallSignArgs
{
    unsigned int Size;
    unsigned int ClientID;
    /* The number of the formation name, 1 to 29, and the two numbers after it. A negative Number
     * stands for the number of the player. */
    int Formation;
    int Number;
    int SecondNumber;
    /* The nickname of a faction, "player", or empty for the faction of the player. */
    char Faction[DECOMP_FACTION_NAME_CHARS];
} DecompServerCallSignArgs;

typedef struct DecompServerCharacterSaveArgs
{
    unsigned int Size;
    unsigned int ClientID;
    /* The first parameter of WriteLine. */
    void* File;
    /* Adds a line, such as "[section]" or "key = value". Returns 0 and writes nothing for a line
     * with a control character or with more than DECOMP_SAVE_LINE_CHARS characters. */
    int(__cdecl* WriteLine)(void* file, const char* line);
} DecompServerCharacterSaveArgs;

/* The server splits a longer line of a character file. */
#define DECOMP_SAVE_LINE_CHARS 1000

typedef struct DecompServerConnectionLostArgs
{
    unsigned int Size;
    unsigned int ClientID;
    /* Writable. Milliseconds until the logout (DISCONNECT), at most 600000. No other client gets
     * the client id before that. Set to 0 before the first hook: at once. */
    unsigned int DelayMs;
} DecompServerConnectionLostArgs;

#define DECOMP_PLAYER_NAME_CHARS 32

typedef struct DecompPlayerInfo
{
    unsigned int Size;
    unsigned int ClientID;
    unsigned int SystemID;
    /* The base the player is docked at, else 0. */
    unsigned int BaseID;
    /* The player's ship in space, else 0. */
    unsigned int ShipID;
    /* The player's group, else 0. */
    unsigned int GroupID;
    /* The account has admin rights (always 1 in single player). */
    int Admin;
    /* The character's name, cut to fit; empty before a character is selected. */
    wchar_t Name[DECOMP_PLAYER_NAME_CHARS];
} DecompPlayerInfo;

#define DECOMP_CLIENT_ADDRESS_CHARS 64

/* A copy of the state of one client's connection. The counters start with the connection. */
typedef struct DecompConnectionInfo
{
    unsigned int Size;
    unsigned int ClientID;
    unsigned int RoundTripMs;
    unsigned int ThroughputBytesPerSecond;
    unsigned int PeakThroughputBytesPerSecond;
    unsigned int BytesSentGuaranteed;
    unsigned int PacketsSentGuaranteed;
    unsigned int BytesSentNonGuaranteed;
    unsigned int PacketsSentNonGuaranteed;
    unsigned int BytesRetried;
    unsigned int PacketsRetried;
    unsigned int BytesDropped;
    unsigned int PacketsDropped;
    unsigned int BytesReceivedGuaranteed;
    unsigned int PacketsReceivedGuaranteed;
    unsigned int BytesReceivedNonGuaranteed;
    unsigned int PacketsReceivedNonGuaranteed;
    /* What waits to be sent. */
    unsigned int QueuedMessages;
    unsigned int QueuedBytes;
    /* The mean of the waiting bytes in the last three seconds, times 0.0005. */
    double LinkSaturation;
    /* The remote IP address without the port; empty when it is not known. */
    wchar_t Address[DECOMP_CLIENT_ADDRESS_CHARS];
} DecompConnectionInfo;

typedef struct DecompServerApi
{
    unsigned int Size;

    /* Sends a binary display list (RdlFromXml) as a chat message from sender to the client
     * clientID, as it is: no name before it, no SUBMIT_CHAT or CHAT_DELIVER hooks. */
    void(__cdecl* SendChat)(unsigned int clientID, unsigned int sender, const void* rdl,
                            unsigned int size);
    /* Submits a chat line as if sender had typed it (sender 0: the console), with the server's
     * routing and the SUBMIT_CHAT hooks. systemID is the system of a system line from the
     * console, else -1. */
    void(__cdecl* SubmitChat)(unsigned int sender, unsigned int target, const void* rdl,
                              unsigned int size, int systemID);
    /* The connected player after clientID (0 starts); 0 after the last one. */
    unsigned int(__cdecl* NextPlayer)(unsigned int clientID);
    /* Fills info (info->Size set by the caller). Returns 0 when clientID is not connected. */
    int(__cdecl* GetPlayer)(unsigned int clientID, DecompPlayerInfo* info);

    /* Saves the player's game to fileName (a base name; the server adds the folder and, in
     * single player, ".fl") with the description shown in the load list. Returns 1 when the
     * file was written. */
    int(__cdecl* SaveGame)(unsigned int clientID, const char* fileName,
                           const wchar_t* description);
    /* Moves the player's ship in space to position and orientation (three rows of three) in
     * systemID; the client is told. A move to another system is a system switch without a gate:
     * it completes when the client reports the switch, a moment after the call, and needs a
     * client of the decomp. Returns 0 when the player has no ship in space or systemID is 0, and
     * for another system also when the system does not exist, the ship is leaving through a dock
     * or gate or another such move of the player waits. */
    int(__cdecl* MovePlayer)(unsigned int clientID, unsigned int systemID,
                             const float position[3], const float orientation[9]);
    /* The ship archetype the archetype line of loadout loadoutID names, else 0. */
    unsigned int(__cdecl* GetLoadoutArchetype)(unsigned int loadoutID);
    /* 1 when the server handles text, a chat line without its leading '/', as one of its own
     * chat commands (such as invite, join or teleport), else 0. */
    int(__cdecl* IsChatCommand)(const wchar_t* text);
    /* Writes the file name of a character, without a folder and ".fl", to fileName (size in bytes).
     * The character need not exist. Returns 0 when the name is empty or does not fit. */
    int(__cdecl* GetCharacterFileName)(const wchar_t* characterName, char* fileName,
                                       unsigned int size);
    /* Writes the ids of all goods that the base sells, equipment and ships too, to goods and
     * returns their number. Goods past capacity are left out. */
    unsigned int(__cdecl* GetGoodsForSale)(unsigned int baseID, unsigned int* goods,
                                           unsigned int capacity);

    /* Fills info (info->Size set by the caller). Returns 0 when the client has no network
     * connection: not connected, or in single player. */
    int(__cdecl* GetConnection)(unsigned int clientID, DecompConnectionInfo* info);
    /* The time that FLServer's last frame took, in milliseconds, as its window shows it. */
    unsigned int(__cdecl* GetFrameTime)(void);
    /* Gives a player on a base count units of the equipment archetype archID, with health from 0 to
     * 1. hardpoint is where the item is mounted, null for cargo. The client is told, and the cheat
     * test before a save takes the item as rightly owned; it still refuses a ship with more cargo
     * than its hold takes. Returns the id of the item or of the stack it joined, or 0 when the
     * player is not on a base or the archetype does not exist. */
    unsigned int(__cdecl* AddEquipment)(unsigned int clientID, unsigned int archID, int count,
                                        float health, const char* hardpoint, int mission);
    /* Replaces the whole equipment and cargo of a player on a base with equipment, an EquipDescList
     * (Common/EquipDesc.h). Items with the id 0 get a new one. The client is told, and the cheat test
     * before a save takes the items as rightly owned. Returns 0 when the player is not on a base. */
    int(__cdecl* SetEquipment)(unsigned int clientID, const void* equipment);

    /* Character files of the multiplayer server. A fileName is one of GetCharacterFileName. Not
     * for use in a CHARACTER_SAVE hook, except ReadCharacterFile. */
    /* Saves the selected character of the player now. Returns 0 when nothing was saved. */
    int(__cdecl* SaveCharacter)(unsigned int clientID);
    /* Copies the text of a character file to text, decoded and with "\n" line ends. Returns the
     * size with the terminator, 0 for an unknown character or a file that cannot be read. With
     * a smaller size nothing is copied. */
    unsigned int(__cdecl* ReadCharacterFile)(const char* fileName, char* text, unsigned int size);
    /* Replaces the text of the file of an existing character. The next save of a character in
     * the game overwrites it. Returns 0 on a failure; the file is then unchanged. */
    int(__cdecl* WriteCharacterFile)(const char* fileName, const char* text);
    /* Gives a character another name and, when accountName is not null, another account. Nobody
     * may be logged in on the accounts. Returns 0 on a failure, for example when the new name is
     * taken; the character is then unchanged. */
    int(__cdecl* MoveCharacter)(const wchar_t* name, const wchar_t* newName,
                                const wchar_t* accountName);
    /* Creates a character in an account on which nobody is logged in. info is the
     * CreateCharacterInfo of Server/IServerTypes.h. */
    int(__cdecl* CreateCharacter)(const wchar_t* accountName, const void* info);
} DecompServerApi;

#ifdef __cplusplus
}
#endif
