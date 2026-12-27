// The names in the files of Content that give no warning although the checking reader does not ask
// for them. One table per kind of file, see INIReader::WarnUnknownNames.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/INIReader.h"

// Pilots (PilotPersonalities.cpp).
inline constexpr UnreadName PILOT_NAMES[] = {
    {READ_NOWHERE, "BuzzPassByBlock", "buzz_break_direction_cone_angle"},
    {READ_NOWHERE, "JobBlock", "attack_subtarget_order"},
    {READ_NOWHERE, "MineBlock", "mine_launch_interval"},
    {READ_NOWHERE, "MissileBlock", "missile_launch_allow_out_of_range"},
};

// lootprops.ini. Two functions read it one after the other (LootProps.cpp).
inline constexpr UnreadName LOOT_PROPS_NAMES[] = {
    {READ_ELSEWHERE, "mLootProps", WHOLE_SECTION},
    {READ_ELSEWHERE, "PhantomLoot", WHOLE_SECTION},
};

// mbases.ini. All [MBase] and [BaseFaction] sections are read at the start, the others of a base
// when a player enters it (BaseDB.cpp).
inline constexpr UnreadName MBASES_NAMES[] = {
    {READ_NOWHERE, "BaseFaction", "offers_missions"},
    {READ_NOWHERE, "GF_NPC", "knowdb"},
    {READ_NOWHERE, "GF_NPC", "rumorknowdb"},

    {READ_ELSEWHERE, "BaseFaction", WHOLE_SECTION},
    {READ_ELSEWHERE, "GF_NPC", WHOLE_SECTION},
    {READ_ELSEWHERE, "mRoom", WHOLE_SECTION},
    {READ_ELSEWHERE, "MVendor", WHOLE_SECTION},
};

// Scenes with characters in a room, started by Act_AddRTC (RTCScripts.cpp).
inline constexpr UnreadName SCENE_NAMES[] = {
    {READ_NOWHERE, "CharacterEncounter", "nooffer_text_id"},
};
