// The UI sound table: loads the sound archetype of each UI slot, plays, rewinds and stops
// them, and releases them at shutdown. Declared in UISounds.h.
//
// Retail: freelancer.exe, UI sound table.

#include "UISounds.h"

#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Graphics/ShapeDB.h"
#include "Win3DEngineSubmit.h"

#include "Core/ClientState.h"
#include "Common/FLIDMaker.h"
#include "Core/FrameTimer.h"
#include "DALib/DALib.h"
#include "SoundStreamer/SoundStreamer.h"
#include "DACOM/DACOM.h"
#include "Space/Cameras/SpaceCamera.h"

#include <io.h>
#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    constexpr int UI_SOUND_TABLE_COUNT = UI_SOUND_HUD_COMM_WINDOW + 1;

    const char* s_UISoundNames[UI_SOUND_TABLE_COUNT] = {
        "ui_select_item",                    // 0
        "ui_item_select",                    // 1
        "ui_window_open",                    // 2
        "ui_open_infocard",                  // 3
        "ui_filter_select",                  // 4
        "ui_nav_map_expand",                 // 5
        "hud_zoom_in",                       // 6
        "hud_zoom_out",                      // 7
        "ui_nav_map_fade",                   // 8
        "ui_nav_map_submenu",                // 9
        "hud_waypoint",                      // 10
        "ui_typing_characters",              // 11
        "ui_nn_expansioncontraction",        // 12
        "ui_begin_scan",                     // 13
        "ui_end_scan",                       // 14
        "ui_new_story_star",                 // 15
        "ui_load_cargo",                     // 16
        "ui_equip_detach",                   // 17
        "ui_equip_mount01",                  // 18
        "ui_equip_mount02",                  // 19
        "ui_equip_mount03",                  // 20
        "ui_equip_mount04",                  // 21
        "ui_equip_mount05",                  // 22
        "hud_weapon_select",                 // 23
        "hud_subtarget",                     // 24
        "ui_incoming_missile",               // 25
        "ui_execute_transaction",            // 26
        "ui_motion_swish",                   // 27
        "ui_toggle_mouse_flight",            // 28
        "ui_rollover",                       // 29
        "ui_voice_test",                     // 30
        "ui_effects_test",                   // 31
        "ui_music_test",                     // 32
        "ui_interface_test",                 // 33
        "ui_ambiance_test",                  // 34
        "ui_target_change",                  // 35
        "ui_target_expand_brackets",         // 36
        "ui_buy_commodity",                  // 37
        "ui_receive_money",                  // 38
        "ui_gain_level",                     // 39
        "ui_use_nanobots_success",           // 40
        "ui_use_shield_battery_success",     // 41
        "ui_use_nanobots_failure",           // 42
        "ui_use_shield_battery_failure",     // 43
        "hud_comm_window",                   // 44
    };

    // Cached SoundArch pointers.
    Archetype::ISound* s_UISoundTable[UI_SOUND_TABLE_COUNT] = {};

} // namespace

// Retail: 0x00564520
void InitUISoundTable()
{
    for (int index = 0; index < UI_SOUND_TABLE_COUNT; ++index)
        s_UISoundTable[index] = nullptr;
}

// Retail: 0x00564610
int FindUISoundSlot(const char* name)
{
    for (int index = 0; index < UI_SOUND_TABLE_COUNT; ++index)
    {
        if (_stricmp(s_UISoundNames[index], name) == 0)
            return index;
    }
    return -1;
}

// Acquire the archetype on first use and start only when no source is playing it.
// Retail: 0x00564570
void PlayUISoundSlot(unsigned int slot)
{
    // No range check and no init latch. An empty cache slot is filled lazily.
    if (s_UISoundTable[slot] == nullptr)
    {
        char const* const name = s_UISoundNames[slot];
        IDString nicknameID;
        nicknameID.ID = CreateID(name);
        s_UISoundTable[slot] = LookupClientSoundArch(&nicknameID);
        AcquireClientSoundArch(s_UISoundTable[slot]);
    }
    PlayClientSoundArchIfIdle(s_UISoundTable[slot], nullptr, nullptr);
}

// Retail: 0x00564650
void PlayUISoundSlotLooped(unsigned int slot)
{
    // The play key's Flags has bit 0 set. The other bits of Flags and the bytes after it are
    // zero.
    if (s_UISoundTable[slot] == nullptr)
    {
        char const* const name = s_UISoundNames[slot];
        IDString nicknameID;
        nicknameID.ID = CreateID(name);
        s_UISoundTable[slot] = LookupClientSoundArch(&nicknameID);
        AcquireClientSoundArch(s_UISoundTable[slot]);
    }
    SoundPlayKey key = {};
    key.Flags = 1;
    PlayClientSoundArchIfIdle(s_UISoundTable[slot], &key, nullptr);
}

// Retail: 0x005645c0
void PlayOrRewindUISoundSlot(unsigned int slot)
{
    // No range check, no init latch.
    if (s_UISoundTable[slot] == nullptr)
    {
        char const* const name = s_UISoundNames[slot];
        IDString nicknameID;
        nicknameID.ID = CreateID(name);
        s_UISoundTable[slot] = LookupClientSoundArch(&nicknameID);
        AcquireClientSoundArch(s_UISoundTable[slot]);
    }
    // It never stops anything.
    PlayOrRewindClientSoundArch(s_UISoundTable[slot], nullptr, nullptr);
}

void PlayButtonClickSound(int slot, std::string const& soundName)
{
    if (slot != -1)
    {
        PlayOrRewindUISoundSlot((unsigned)slot);
    }
    else if (!soundName.empty())
    {
        IDString soundID;
        soundID.ID = CreateID(soundName.c_str());
        PlayClientSoundArchIfIdle(LookupClientSoundArch(&soundID), nullptr, nullptr);
    }
}

// Retail: 0x005646e0
void StopUISoundSlot(unsigned int slot)
{
    // No lazy fill, no range check.
    StopClientSoundArch(s_UISoundTable[slot]);
}

// Start a fresh rollover sound only in the intro or while the local server tick is paused.
// Retail: 0x00564700
void PlayUIRolloverSound()
{
    // A plain start, not the if-idle variant.
    if (!IsClientIntroEnvironment() && !IsClientServerTickPaused())
        return;
    unsigned int const slot = UI_SOUND_ROLLOVER;
    if (s_UISoundTable[slot] == nullptr)
    {
        char const* const name = s_UISoundNames[slot];
        IDString nicknameID;
        nicknameID.ID = CreateID(name);
        s_UISoundTable[slot] = LookupClientSoundArch(&nicknameID);
        AcquireClientSoundArch(s_UISoundTable[slot]);
    }
    PlayClientSoundArch(s_UISoundTable[slot], nullptr, nullptr, false);
}

// Retail: 0x00564760
bool IsAnyUISoundPlaying()
{
    for (int index = 0; index < UI_SOUND_TABLE_COUNT; ++index)
    {
        if (s_UISoundTable[index] == nullptr)
            continue;
        if (CountClientSoundArchSources(s_UISoundTable[index]) != 0)
            return true;
    }
    return false;
}

// No init latch: the table is static storage, zero before InitUISoundTable runs.
// Retail: 0x00564540
void ShutdownUISoundTable()
{
    for (int index = 0; index < UI_SOUND_TABLE_COUNT; ++index)
    {
        if (s_UISoundTable[index] == nullptr)
            continue;
        ReleaseClientSoundArch(s_UISoundTable[index]);
        s_UISoundTable[index] = nullptr;
    }
}
