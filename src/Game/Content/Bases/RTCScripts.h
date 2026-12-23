// The RTC script of a bar scene: a [CharacterEncounter] ini. CMissionScript::StartRTCScript
// starts it and CContentBase::CreateBarScene puts its characters into the room.
//
// Retail: Content.dll.

#pragma once

#include "BaseDB.h"
#include "Common/FixedString.h"

#include <vector>

// The key of an action line.
enum CharacterEncounterActionType
{
    ENCOUNTER_ACTION_GREET = 0,     // "greet"
    ENCOUNTER_ACTION_WALKUP = 1,    // "walkup"
    ENCOUNTER_ACTION_ACTION = 2,    // "action"
    ENCOUNTER_ACTION_OFFER = 3,     // "offer"
    ENCOUNTER_ACTION_DECISION = 4,  // "decision"
    ENCOUNTER_ACTION_ACCEPT = 5,    // "accept"
    ENCOUNTER_ACTION_DECLINE = 6    // "decline" or "reject"
};

struct CharacterEncounterAction
{
    CharacterEncounterActionType Type;
    FixedString<0x40> Text;     // its value (max 0x40)
};

// The script of one bar scene.
struct CharacterEncounter
{
    // The room of "Location"; not set without that key.
    unsigned int LocationID;
    // The base of "Location"; not set without that key.
    unsigned int BaseID;
    bool Autoplay;
    std::vector<RTCScriptRole> Roles;
    std::vector<int> ReservedSpots;                 // placements from [Reserve]
    // 0 when the script offers no mission.
    int MissionTextID;
    int LoadedMissionTextID;                        // MissionTextID as read from the ini
    // "relocate_player": where the player goes after the script; also the location of space.
    unsigned int RelocateLocationID;
    unsigned int StartRoomLocationID;               // "start_room"
    // Names this run of the script in RTCDoneMessage; 0 before the start.
    unsigned int SequenceID;
    std::vector<CharacterEncounterAction> Actions;

    CharacterEncounter();

    // False when the file cannot be opened.
    bool Load(char const* path);

    // The value of the first action of this type, or null.
    char const* FindActionText(CharacterEncounterActionType type) const;

private:
    void LoadValue(INIReader& reader);
};
