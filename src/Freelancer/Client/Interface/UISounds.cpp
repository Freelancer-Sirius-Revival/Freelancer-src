// The sounds of the user interface. Each archetype is loaded on first use.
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

namespace
{
    constexpr int UI_SOUND_TABLE_COUNT = UI_SOUND_HUD_COMM_WINDOW + 1;

    // In the order of UISoundSlot.
    const char* s_UISoundNames[UI_SOUND_TABLE_COUNT] = {
        "ui_select_item",
        "ui_item_select",
        "ui_window_open",
        "ui_open_infocard",
        "ui_filter_select",
        "ui_nav_map_expand",
        "hud_zoom_in",
        "hud_zoom_out",
        "ui_nav_map_fade",
        "ui_nav_map_submenu",
        "hud_waypoint",
        "ui_typing_characters",
        "ui_nn_expansioncontraction",
        "ui_begin_scan",
        "ui_end_scan",
        "ui_new_story_star",
        "ui_load_cargo",
        "ui_equip_detach",
        "ui_equip_mount01",
        "ui_equip_mount02",
        "ui_equip_mount03",
        "ui_equip_mount04",
        "ui_equip_mount05",
        "hud_weapon_select",
        "hud_subtarget",
        "ui_incoming_missile",
        "ui_execute_transaction",
        "ui_motion_swish",
        "ui_toggle_mouse_flight",
        "ui_rollover",
        "ui_voice_test",
        "ui_effects_test",
        "ui_music_test",
        "ui_interface_test",
        "ui_ambiance_test",
        "ui_target_change",
        "ui_target_expand_brackets",
        "ui_buy_commodity",
        "ui_receive_money",
        "ui_gain_level",
        "ui_use_nanobots_success",
        "ui_use_shield_battery_success",
        "ui_use_nanobots_failure",
        "ui_use_shield_battery_failure",
        "hud_comm_window",
    };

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

// Retail: 0x00564570
void PlayUISoundSlot(unsigned int slot)
{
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
    if (s_UISoundTable[slot] == nullptr)
    {
        char const* const name = s_UISoundNames[slot];
        IDString nicknameID;
        nicknameID.ID = CreateID(name);
        s_UISoundTable[slot] = LookupClientSoundArch(&nicknameID);
        AcquireClientSoundArch(s_UISoundTable[slot]);
    }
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
    StopClientSoundArch(s_UISoundTable[slot]);
}

// Retail: 0x00564700
void PlayUIRolloverSound()
{
    // Also while the sound still plays.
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
