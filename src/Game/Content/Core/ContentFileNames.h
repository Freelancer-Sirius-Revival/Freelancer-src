// The names in the files of Content that give no warning although the checking reader does not ask
// for them. One table per kind of file, see INIReader::WarnUnknownNames.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/INIReader.h"

// For a reader that checks only the keys of its own sections: another reader of the same file warns
// about sections.
inline constexpr UnreadName KEYS_ONLY[] = {
    {READ_ELSEWHERE, EVERY_SECTION, WHOLE_SECTION},
};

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

// Mission scripts. Two passes read a script, the objects first (MissionObjectLoad.cpp), then the
// triggers, the NPCs and the speakers of the dialogs (MissionScript.cpp).
inline constexpr UnreadName MISSION_NAMES[] = {
    {READ_NOWHERE, "Constants", WHOLE_SECTION},
    // Only a line before the nickname, for example in two triggers of m13.ini.
    {READ_NOWHERE, "Trigger", "repeatable"},
    {READ_NOWHERE, "Trigger", "system"},
    {READ_NOWHERE, "Trigger", "system St02"},

    {READ_ELSEWHERE, "NPC", WHOLE_SECTION},
    {READ_ELSEWHERE, "Trigger", WHOLE_SECTION},

    {READ_ELSEWHERE, "MetaBehavior", WHOLE_SECTION},
    {READ_ELSEWHERE, "Mission", WHOLE_SECTION},
    {READ_ELSEWHERE, "MsnFormation", WHOLE_SECTION},
    {READ_ELSEWHERE, "MsnLoot", WHOLE_SECTION},
    {READ_ELSEWHERE, "MsnRandEnc", WHOLE_SECTION},
    {READ_ELSEWHERE, "MsnShip", WHOLE_SECTION},
    {READ_ELSEWHERE, "MsnSolar", WHOLE_SECTION},
    {READ_ELSEWHERE, "NNObjective", WHOLE_SECTION},
    {READ_ELSEWHERE, "ObjList", WHOLE_SECTION},
    {READ_ELSEWHERE, "Dialog", "nickname"},
    {READ_ELSEWHERE, "Dialog", "system"},

    // CRandEncTLPopulator and CRandEncSPPopulator read the other keys of the section.
    {READ_ELSEWHERE, "MsnRandEnc", "encounter_type"},
    {READ_ELSEWHERE, "MsnRandEnc", "nickname"},
};
