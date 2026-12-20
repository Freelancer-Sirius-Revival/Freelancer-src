/* The server part of the plugin interface (Decomp/Plugin.h): the hooks Server.dll calls on hosts
 * LOCAL_SERVER and DEDICATED_SERVER and the functions it gives a plugin in
 * DecompPluginHost::Server. Every call is on the thread that runs the server (the game's main
 * thread in single player).
 *
 * Player ids are the server's client ids (1 and up). A chat id is a client id for a player, 0 for
 * the server's console, or a channel id (universe 0x10000, system 0x10001, local 0x10002, group
 * 0x10003).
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
     * handled. Payload DecompServerSubmitChatArgs. */
    DECOMP_SERVER_SUBMIT_CHAT = 3,
    /* BEFORE, refusable: one chat message goes to one client. SKIP drops this delivery. Payload
     * DecompServerChatDeliverArgs. SendChat does not run these hooks. */
    DECOMP_SERVER_CHAT_DELIVER = 4,
    /* BEFORE and AFTER: a client has connected (IServerImpl::OnConnect). Payload
     * DecompServerConnectArgs. */
    DECOMP_SERVER_CONNECT = 5,
    DECOMP_SERVER_HOOK_COUNT
} DecompServerHook;

typedef struct DecompServerStartupArgs
{
    unsigned int Size;
    /* 1 when the data loaded, 0 when the data configuration failed. */
    int Result;
} DecompServerStartupArgs;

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
    /* The binary display list of the line and its size in bytes. */
    const void* Data;
    unsigned int DataSize;
    /* The plain text of the line. */
    const wchar_t* Text;
} DecompServerSubmitChatArgs;

typedef struct DecompServerChatDeliverArgs
{
    unsigned int Size;
    /* The chat id of the receiving client and of the sender. */
    unsigned int Target;
    unsigned int Sender;
    /* The binary display list the client receives and its size in bytes. */
    const void* Data;
    unsigned int DataSize;
} DecompServerChatDeliverArgs;

typedef struct DecompServerConnectArgs
{
    unsigned int Size;
    unsigned int ClientID;
} DecompServerConnectArgs;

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
    /* The account has admin rights (always 1 in single player). */
    int Admin;
    /* The character's name, cut to fit; empty before a character is selected. */
    wchar_t Name[DECOMP_PLAYER_NAME_CHARS];
} DecompPlayerInfo;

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
     * systemID; the client is told. Returns 0 when the player has no ship in space or systemID is
     * another system than the ship's. */
    int(__cdecl* MovePlayer)(unsigned int clientID, unsigned int systemID,
                             const float position[3], const float orientation[9]);
    /* The ship archetype the archetype line of loadout loadoutID names, else 0. */
    unsigned int(__cdecl* GetLoadoutArchetype)(unsigned int loadoutID);
} DecompServerApi;

#ifdef __cplusplus
}
#endif
