/* The client part of the plugin interface (Decomp/Plugin.h): the hooks freelancer.exe calls on
 * host GAME and the functions it gives a plugin in DecompPluginHost::Client. Every call is on the
 * game's main thread.
 *
 * Decomp-only: no retail counterpart. */

#pragma once

#include "Decomp/Plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* The client's hook ids. */
typedef enum DecompClientHook
{
    /* BEFORE, refusable: Enter in the chat input line with a non-empty line, before the line is
     * sent. SKIP: the line is not sent (history, clearing and closing go on). Payload
     * DecompChatSubmitArgs; a hook may change Target. */
    DECOMP_CLIENT_CHAT_SUBMIT = 1,
    /* AFTER: a session has started; the server module of the session is loaded. Payload
     * DecompSessionArgs. Before the hooks of a multiplayer session the host writes back the
     * values plugins changed in single player (SetSetting, SetValue). */
    DECOMP_CLIENT_SESSION_START = 2,
    /* BEFORE: the session ends; its server module is still loaded. Payload DecompSessionArgs. */
    DECOMP_CLIENT_SESSION_END = 3,
    /* AFTER: the end of every client frame. Payload DecompFrameArgs. */
    DECOMP_CLIENT_FRAME = 4,
    DECOMP_CLIENT_HOOK_COUNT
} DecompClientHook;

typedef struct DecompChatSubmitArgs
{
    unsigned int Size;
    /* The plain text of the line. */
    const wchar_t* Text;
    /* The chat id the line goes to; 0 is the console channel of the server. Writable. */
    unsigned int Target;
} DecompChatSubmitArgs;

typedef struct DecompSessionArgs
{
    unsigned int Size;
    int SinglePlayer;
} DecompSessionArgs;

typedef struct DecompFrameArgs
{
    unsigned int Size;
    float DeltaSeconds;
} DecompFrameArgs;

typedef struct DecompClientPlayerState
{
    unsigned int Size;
    int SinglePlayer;
    /* The player's ship is in space (not docked, not between states). */
    int InSpace;
    unsigned int ShipID;
    unsigned int SystemID;
    /* The base the player is docked at, else 0. */
    unsigned int BaseID;
    /* The last base the player was docked at (for the respawn), else 0. */
    unsigned int LastBaseID;
    /* A letterboxed sequence (cut scene) is running. */
    int InCutscene;
    /* The player has set a waypoint in the current system. */
    int HasWaypoint;
    float Waypoint[3];
} DecompClientPlayerState;

/* The direction of a ship animation (ShipAnimation). */
typedef enum DecompAnimationDirection
{
    /* Forward when the script has not played or last played backward, else backward. */
    DECOMP_ANIMATION_TOGGLE = 0,
    DECOMP_ANIMATION_FORWARD = 1,
    DECOMP_ANIMATION_BACKWARD = 2
} DecompAnimationDirection;

typedef struct DecompClientApi
{
    unsigned int Size;

    /* Chat in single player: the chat key opens the input line and the message window shows,
     * as in multiplayer. No effect in multiplayer. */
    void(__cdecl* SetChatInSinglePlayer)(int enabled);
    /* Shows a binary display list (RdlFromXml) in the chat message window. */
    void(__cdecl* PostChat)(const void* rdl, unsigned int size);
    /* Sends text to the server as a chat line to target (0: the server's console channel).
     * Returns 0 when there is no session or the text does not fit. */
    int(__cdecl* SubmitChat)(unsigned int target, const wchar_t* text);

    void(__cdecl* GetPlayerState)(DecompClientPlayerState* state);

    /* A runtime value of the client that is not a setting, by name (see ClientValues.cpp:
     * collisions_off, no_damage, cruise_speed, cruise_accel_time, anomaly_max_velocity,
     * visit_all, house_labels, patrol_path_filter). GetValue returns the length of the value's
     * text or -1 for an unknown name; SetValue returns 1, or 0 for an unknown name or a value
     * the name does not take. */
    int(__cdecl* GetValue)(const char* name, char* buffer, unsigned int capacity);
    int(__cdecl* SetValue)(const char* name, const char* value);

    /* Single player: loads the save fileName of the player's save folder, null the autosave.
     * Returns 0 when it is not single player or the file does not exist. */
    int(__cdecl* LoadGame)(const char* fileName);
    /* Docked: launches as the nav bar's launch button does. Returns 0 when it cannot. */
    int(__cdecl* Launch)(void);
    /* Plays the sounds.ini sound, or with voice the message sound of that voice, unless the
     * same sound is still playing. Returns 0 when the sound or voice is not found. */
    int(__cdecl* PlayGameSound)(const char* sound, const char* voice);
    /* In space: opens or closes the bay of the player's ship (script null; opening keeps the
     * shield up), or plays the ship's animation script. Returns 0 when there is no ship in
     * space or the script is not found, 1 when it plays forward, 2 when backward. */
    int(__cdecl* ShipAnimation)(const char* script, DecompAnimationDirection direction);
    /* The id the game gives a nickname (case ignored), as INI files' nicknames get. */
    unsigned int(__cdecl* NicknameID)(const char* nickname);
} DecompClientApi;

#ifdef __cplusplus
}
#endif
