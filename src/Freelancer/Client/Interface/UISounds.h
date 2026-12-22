// The sounds of the user interface.
//
// Retail: freelancer.exe, UI sound table.

#pragma once

#include <string>

// s_UISoundNames has the nicknames.
enum UISoundSlot
{
    UI_SOUND_SELECT_ITEM = 0,
    UI_SOUND_ITEM_SELECT = 1,
    UI_SOUND_WINDOW_OPEN = 2,
    UI_SOUND_OPEN_INFOCARD = 3,
    UI_SOUND_FILTER_SELECT = 4,
    UI_SOUND_NAV_MAP_EXPAND = 5,
    UI_SOUND_HUD_ZOOM_IN = 6,
    UI_SOUND_HUD_ZOOM_OUT = 7,
    UI_SOUND_NAV_MAP_FADE = 8,
    UI_SOUND_NAV_MAP_SUBMENU = 9,
    UI_SOUND_HUD_WAYPOINT = 10,
    UI_SOUND_TYPING_CHARACTERS = 11,
    UI_SOUND_NN_EXPANSIONCONTRACTION = 12,
    UI_SOUND_BEGIN_SCAN = 13,
    UI_SOUND_END_SCAN = 14,
    UI_SOUND_NEW_STORY_STAR = 15,
    UI_SOUND_LOAD_CARGO = 16,
    UI_SOUND_EQUIP_DETACH = 17,
    UI_SOUND_EQUIP_MOUNT01 = 18,
    UI_SOUND_EQUIP_MOUNT02 = 19,
    UI_SOUND_EQUIP_MOUNT03 = 20,
    UI_SOUND_EQUIP_MOUNT04 = 21,
    UI_SOUND_EQUIP_MOUNT05 = 22,
    UI_SOUND_HUD_WEAPON_SELECT = 23,
    UI_SOUND_HUD_SUBTARGET = 24,
    UI_SOUND_INCOMING_MISSILE = 25,
    UI_SOUND_EXECUTE_TRANSACTION = 26,
    UI_SOUND_MOTION_SWISH = 27,
    UI_SOUND_TOGGLE_MOUSE_FLIGHT = 28,
    UI_SOUND_ROLLOVER = 29,
    UI_SOUND_VOICE_TEST = 30,
    UI_SOUND_EFFECTS_TEST = 31,
    UI_SOUND_MUSIC_TEST = 32,
    UI_SOUND_INTERFACE_TEST = 33,
    UI_SOUND_AMBIANCE_TEST = 34,
    UI_SOUND_TARGET_CHANGE = 35,
    UI_SOUND_TARGET_EXPAND_BRACKETS = 36,
    UI_SOUND_BUY_COMMODITY = 37,
    UI_SOUND_RECEIVE_MONEY = 38,
    UI_SOUND_GAIN_LEVEL = 39,
    UI_SOUND_USE_NANOBOTS_SUCCESS = 40,
    UI_SOUND_USE_SHIELD_BATTERY_SUCCESS = 41,
    UI_SOUND_USE_NANOBOTS_FAILURE = 42,
    UI_SOUND_USE_SHIELD_BATTERY_FAILURE = 43,
    UI_SOUND_HUD_COMM_WINDOW = 44
};

void InitUISoundTable();
int FindUISoundSlot(const char* name);
// Does nothing while the sound plays.
void PlayUISoundSlot(unsigned int slot);
void PlayUISoundSlotLooped(unsigned int slot);
// Starts a playing sound again.
void PlayOrRewindUISoundSlot(unsigned int slot);
// Plays the sound of slot, or for slot -1 the sound with the nickname soundName.
void PlayButtonClickSound(int slot, std::string const& soundName);
void StopUISoundSlot(unsigned int slot);
// Only in the intro menu and while the local server is paused.
void PlayUIRolloverSound();
bool IsAnyUISoundPlaying();
void ShutdownUISoundTable();
