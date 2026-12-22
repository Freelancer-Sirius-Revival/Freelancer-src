// The options of the debug menu. Freelancer 1.1 does not contain the menu, so an option keeps its
// default unless `option = <name>, <value>` in [Developer] of freelancer.ini (DeveloperSwitches.h)
// or a key of decomp_extended.ini ([Hud] hide_key, [TargetPanel] switch_to_target_toggles_top_down)
// changes it. See docs/re/freelancer.md.
//
// Retail: freelancer.exe, the option table.

#pragma once

// The _GROUP entries are the headings of the menu. The code tests them like the options, often
// together with an option below them.
enum GameOption
{
    GAME_OPT_OUTLINES_GROUP           = 0x00,
    GAME_OPT_PHYS_WIRES               = 0x01,
    GAME_OPT_PHYS_SPHERES             = 0x02,
    GAME_OPT_SHIELDS                 = 0x03,
    GAME_OPT_PHANTOMS                = 0x04,
    GAME_OPT_HOTSPOTS                = 0x05,

    GAME_OPT_INTERFACE_GROUP          = 0x06,
    GAME_OPT_BUTTONS                 = 0x07,
    GAME_OPT_TEXT                    = 0x08,
    GAME_OPT_NEURONET                = 0x09,
    GAME_OPT_HUD                     = 0x0a,
    GAME_OPT_SHIP_WIRES               = 0x0b,
    GAME_OPT_TARGET_WINDOW_LOCK        = 0x0c,
    GAME_OPT_AUTO_OPEN_TARGET_WINDOW    = 0x0d,
    GAME_OPT_DRAW_MOUSE               = 0x0e,
    GAME_OPT_DISPLAY_SHIP_IDS          = 0x0f,
    GAME_OPT_DISPLAY_INTERFACE_TIMING  = 0x10,
    GAME_OPT_DISPLAY_PLAYER_STATS      = 0x11,
    GAME_OPT_SWITCH_TARGET_CLEARS_MAN   = 0x12,
    GAME_OPT_DRAW_TEXT_CONTROLS        = 0x13,
    GAME_OPT_DRAW_BUTTON_CONTROLS      = 0x14,
    GAME_OPT_DRAW_STATIC_CONTROLS      = 0x15,
    GAME_OPT_DRAW_SCROLL_BAR_CONTROLS   = 0x16,
    GAME_OPT_INVERSE_MOUSE            = 0x17,
    GAME_OPT_LIGHTING                = 0x18,

    GAME_OPT_BACKGROUND_GROUP         = 0x19,
    GAME_OPT_STARS                   = 0x1a,

    GAME_OPT_OBJECTS_GROUP            = 0x1b,
    GAME_OPT_CHARACTERS              = 0x1c,
    GAME_OPT_SHIPS                   = 0x1d,
    GAME_OPT_PROJECTILES             = 0x1e,
    GAME_OPT_DEBRIS                  = 0x1f,
    GAME_OPT_SOLAR                   = 0x20,
    GAME_OPT_ASTEROIDS               = 0x21,
    GAME_OPT_DYN_ASTEROIDS            = 0x22,
    GAME_OPT_PLANETS                 = 0x23,
    GAME_OPT_SUN                     = 0x24,

    GAME_OPT_EFFECTS_GROUP            = 0x25,
    GAME_OPT_PARTICLES               = 0x26,
    GAME_OPT_NEBULA                  = 0x27,
    GAME_OPT_SUN_EFFECTS              = 0x28,
    GAME_OPT_FLASHLIGHTS             = 0x29,
    GAME_OPT_TRADE_LANES              = 0x2a,
    GAME_OPT_SHADOWS                 = 0x2b,
    GAME_OPT_ASTEROID_EXT             = 0x2c,

    GAME_OPT_AUDIO_GROUP              = 0x2d,
    GAME_OPT_VOL_MUSIC                = 0x2e,
    GAME_OPT_VOL_VOICE                = 0x2f,
    GAME_OPT_VOL_SFX                  = 0x30,
    GAME_OPT_VOL_INTERFACE            = 0x31,
    GAME_OPT_VOL_AMBIENCE             = 0x32,
    GAME_OPT_VOICE_PROFILE_OFFSET      = 0x33,
    GAME_OPT_PITCH_BEND_SOUNDS         = 0x34,

    GAME_OPT_PLAYER_GROUP             = 0x35,
    GAME_OPT_AUTO_AIM                 = 0x36,
    GAME_OPT_DISABLE_COLLIDE          = 0x37,
    GAME_OPT_SURFACE_HIT_EFFECTS       = 0x38,
    GAME_OPT_SPLASH_HIT_EFFECTS        = 0x39,

    GAME_OPT_MISC_GROUP               = 0x3a,
    GAME_OPT_AMBIENT                 = 0x3b,
    GAME_OPT_DETAIL_LEVELS            = 0x3c,
    GAME_OPT_CHAR_PLACES              = 0x3d,
    GAME_OPT_LIKE_PETAL               = 0x3e,
    GAME_OPT_LIGHTS_DEBUG             = 0x3f,
    GAME_OPT_ALCHEMY_LOD              = 0x40,
    GAME_OPT_COMM_LOG                 = 0x41,

    GAME_OPT_ALCHEMY_DEBUG_GROUP       = 0x42,
    GAME_OPT_BATCH_PARTICLES          = 0x43,
    GAME_OPT_USE_DYN_VB                = 0x44,
    GAME_OPT_COPY_TO_DYN_VB             = 0x45,

    GAME_OPT_COUNT                   = 0x46
};

// The rows are in the order of the menu.
struct GameOptionDesc
{
    int         Index;
    char const* Name;
    int         DefaultValue;
    int         Selectable;    // 0 for a heading
};

extern const GameOptionDesc GAME_OPTION_DESCS[];
extern const int GAME_OPTION_DESC_COUNT;

// index must not be negative. 0 for an index of GAME_OPT_COUNT or more.
int GetGameOption(int index);

// Ignores an index outside the table.
void SetGameOption(int index, int value);

// The state of the player's interface. The server saves it with the character.

enum SessionFlag
{
    SESSION_TARGET_PANEL_EXPANDED = 0x1,   // the HUD target panel is expanded
    SESSION_STATUS_PANEL_EXPANDED = 0x2,   // the HUD status panel is expanded
    SESSION_WEAPON_LIST = 0x4,            // the status panel shows the weapon list
    SESSION_FIRST_PERSON = 0x8,           // the player prefers the first person camera
};

// Also sends the new state to the server.
void SetGameSessionFlags(unsigned mask, bool set);

// Sends nothing to the server.
void AssignGameSessionFlags(unsigned value);

bool TestGameSessionFlags(unsigned mask);
