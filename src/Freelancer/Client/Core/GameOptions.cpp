// The option table and the state of the player's interface.
//
// Retail: freelancer.exe, the option table.

#include "GameOptions.h"
#include "Globals.h"
#include "Network/LoginMgr.h"
#include "Space/PlayerSpawn.h"

#include "Server/Pub.h"
#include "Server/IServer.h"

#include <cstring>

// In the order of the menu.
const GameOptionDesc GAME_OPTION_DESCS[] =
{
    {GAME_OPT_OUTLINES_GROUP, "[OUTLINES]", 0},
    {GAME_OPT_PHYS_WIRES, "PHYS WIRES", 0},
    {GAME_OPT_PHYS_SPHERES, "PHYS SPHERES", 0},
    {GAME_OPT_SHIELDS, "SHIELDS", 0},
    {GAME_OPT_PHANTOMS, "PHANTOMS", 0},
    {GAME_OPT_HOTSPOTS, "HOTSPOTS", 0},

    {GAME_OPT_INTERFACE_GROUP, "[INTERFACE]", 1},
    {GAME_OPT_BUTTONS, "BUTTONS", 0},
    {GAME_OPT_TEXT, "TEXT", 1},
    {GAME_OPT_NEURONET, "NEURONET", 2},
    {GAME_OPT_HUD, "HUD", 1},
    {GAME_OPT_TARGET_WINDOW_LOCK, "TARGET WINDOW LOCK", 0},
    {GAME_OPT_AUTO_OPEN_TARGET_WINDOW, "AUTO OPEN TARGET WINDOW", 1},
    {GAME_OPT_DRAW_MOUSE, "DRAW MOUSE", 1},
    {GAME_OPT_DISPLAY_SHIP_IDS, "DISPLAY SHIP IDS", 0},
    {GAME_OPT_DISPLAY_INTERFACE_TIMING, "DISPLAY INTERFACE TIMING", 0},
    {GAME_OPT_DISPLAY_PLAYER_STATS, "DISPLAY PLAYER STATS", 0},
    {GAME_OPT_SWITCH_TARGET_CLEARS_MAN, "SWITCHING TARGETS CLEARS MANEUVER", 1},

    {GAME_OPT_SHIP_WIRES, "SHIP WIRES", 1},

    {GAME_OPT_DRAW_TEXT_CONTROLS, "DRAW TEXT CONTROLS", 1},
    {GAME_OPT_DRAW_BUTTON_CONTROLS, "DRAW BUTTON CONTROLS", 1},
    {GAME_OPT_DRAW_STATIC_CONTROLS, "DRAW STATIC CONTROLS", 1},
    {GAME_OPT_DRAW_SCROLL_BAR_CONTROLS, "DRAW SCROLL BAR CONTROLS", 1},
    {GAME_OPT_INVERSE_MOUSE, "INVERSE MOUSE", 0},

    {GAME_OPT_LIGHTING, "LIGHTING", 2},

    {GAME_OPT_BACKGROUND_GROUP, "[BACKGROUND]", 1},
    {GAME_OPT_STARS, "STARS", 1},

    {GAME_OPT_OBJECTS_GROUP, "[OBJECTS]", 1},
    {GAME_OPT_CHARACTERS, "CHARACTERS", 1},
    {GAME_OPT_SHIPS, "SHIPS", 1},
    {GAME_OPT_PROJECTILES, "PROJECTILES", 1},
    {GAME_OPT_DEBRIS, "DEBRIS", 1},
    {GAME_OPT_SOLAR, "SOLAR", 1},
    {GAME_OPT_ASTEROIDS, "ASTEROIDS", 1},
    {GAME_OPT_DYN_ASTEROIDS, "DYN_ASTEROIDS", 1},
    {GAME_OPT_PLANETS, "PLANETS", 1},
    {GAME_OPT_SUN, "SUN", 1},

    {GAME_OPT_EFFECTS_GROUP, "[EFFECTS]", 1},
    {GAME_OPT_PARTICLES, "PARTICLES", 1},
    {GAME_OPT_NEBULA, "NEBULA", 1},
    {GAME_OPT_SUN_EFFECTS, "SUN_EFFECTS", 1},
    {GAME_OPT_FLASHLIGHTS, "FLASHLIGHTS", 1},
    {GAME_OPT_TRADE_LANES, "TRADE_LANES", 1},
    {GAME_OPT_SHADOWS, "SHADOWS", 1},
    {GAME_OPT_ASTEROID_EXT, "ASTEROID_EXT", 2},

    {GAME_OPT_AUDIO_GROUP, "[AUDIO]", 1},

    {GAME_OPT_VOL_MUSIC, "VOL_MUSIC", 0},
    {GAME_OPT_VOL_VOICE, "VOL_VOICE", 0},

    {GAME_OPT_VOL_SFX, "VOL_SFX", 0},
    {GAME_OPT_VOL_INTERFACE, "VOL_INTERFACE", 0},
    {GAME_OPT_VOL_AMBIENCE, "VOL_AMBIENCE", 0},
    {GAME_OPT_VOICE_PROFILE_OFFSET, "VOICE PROFILE OFFSET", 0},
    {GAME_OPT_PITCH_BEND_SOUNDS, "PITCH_BEND_SOUNDS", 1},

    {GAME_OPT_PLAYER_GROUP, "[PLAYER]", 0},
    {GAME_OPT_AUTO_AIM, "AUTO_AIM", 0},
    {GAME_OPT_DISABLE_COLLIDE, "DISABLE_COLLIDE", 0},
    {GAME_OPT_SURFACE_HIT_EFFECTS, "SURFACE_HIT_EFFECTS", 1},
    {GAME_OPT_SPLASH_HIT_EFFECTS, "SPLASH_HIT_EFFECTS", 0},

    {GAME_OPT_MISC_GROUP, "[MISC]", 0},
    {GAME_OPT_AMBIENT, "AMBIENT", 0},
    {GAME_OPT_DETAIL_LEVELS, "DETAIL_LEVELS", 0},
    {GAME_OPT_CHAR_PLACES, "CHAR_PLACES", 0},
    {GAME_OPT_LIKE_PETAL, "LIKE_PETAL", 0},
    {GAME_OPT_LIGHTS_DEBUG, "LIGHTS_DEBUG", 0},
    {GAME_OPT_ALCHEMY_LOD, "ALCHEMY_LOD", 1},
    {GAME_OPT_COMM_LOG, "COMM_LOG", 0},

    {GAME_OPT_ALCHEMY_DEBUG_GROUP, "[ALCHEMY_DEBUG]", 1},
    {GAME_OPT_BATCH_PARTICLES, "BATCH_PARTICLES", 0},
    {GAME_OPT_USE_DYN_VB, "USE_DYN_VB", 1},
    {GAME_OPT_COPY_TO_DYN_VB, "COPY_TO_DYN_VB", 1},
};

const int GAME_OPTION_DESC_COUNT = (int)(sizeof(GAME_OPTION_DESCS) / sizeof(GAME_OPTION_DESCS[0]));

// Retail: 0x005792b0
int GetGameOption(int index)
{
    if (index >= GAME_OPT_COUNT)
        return 0;

    return g_Display.Options[index];
}

void SetGameOption(int index, int value)
{
    if (index < 0 || index >= GAME_OPT_COUNT)
        return;

    g_Display.Options[index] = value;
}

namespace
{
    unsigned s_SessionFlags = SESSION_TARGET_PANEL_EXPANDED | SESSION_STATUS_PANEL_EXPANDED;
} // namespace

// Sends the state even when nothing has changed.
// Retail: 0x004c8120
void SetGameSessionFlags(unsigned mask, bool set)
{
    if (!set)
        s_SessionFlags &= ~mask;
    else
        s_SessionFlags |= mask;

    unsigned flags = s_SessionFlags;
    if (g_Server != nullptr)
        g_Server->SetInterfaceState(GetPlayerConnectionID(), reinterpret_cast<unsigned char*>(&flags),
                                    sizeof(flags));
}

// Retail: 0x004c8190
void AssignGameSessionFlags(unsigned value)
{
    s_SessionFlags = value;
}

// Retail: 0x004c8110
bool TestGameSessionFlags(unsigned mask)
{
    return (s_SessionFlags & mask) != 0;
}
