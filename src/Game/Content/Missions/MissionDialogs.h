// Mission dialogs: a mission ini's [Dialog] section as spoken comm lines between ship objects.
//
// The section becomes one MissionDialog in g_MissionDialogs. Act_StartDialog starts it: every
// speaker gets its lines as pending comms, each sent when the line before it ends, and the
// first line is sent at once.
//
// Retail: Content.dll.

#pragma once

#include "NPCs/ContentSpaceObj.h"
#include "Common/FixedString.h"

#include <cstring>
#include <map>
#include <vector>

class INIReader;
struct CSystemInfo;

// The duration of a mission comm to a player's ship; other comms take 0.5f.
constexpr float PLAYER_TARGET_COMM_DURATION = 1.0f;

// One "line = speaker, target, line nickname" value of a [Dialog] section.
struct MissionDialogLine
{
    FixedString<0x30> Speaker;
    FixedString<0x30> Target;                         // empty when absent
    // The first line of the section, sent at once.
    bool First;
    // Its Key is the id of the line before this one, 0 for the first.
    SpaceObjPendingComm Comm;
};

// Sorts by the bytes of the name, unsigned.
struct MissionDialogSpeakerLess
{
    bool operator()(FixedString<0x30> const& a, FixedString<0x30> const& b) const
    {
        return strcmp(a.Data, b.Data) < 0;
    }
};

struct MissionDialog
{
    void Load(INIReader* reader);
    // False when the player is in another system than the dialog, or when a speaker or target
    // was not found. A dialog without a system does nothing.
    bool Start(unsigned int const* playerID);

    unsigned int ControllerID;                    // of the mission
    // Speaker name -> its lines in section order.
    std::map<FixedString<0x30>, std::vector<MissionDialogLine>, MissionDialogSpeakerLess> Speakers;
    CSystemInfo* System;                          // null when absent

private:
    // The ship or solar of a speaker or target, null when it is not there. "Player" is the player
    // whose ship has the name, else the player with the id.
    CContentSpaceObj* FindParticipant(FixedString<0x30> const& name, unsigned int playerID) const;
};

// By the id of the nickname; of two dialogs with one id the first is kept. Emptied when the
// mission ends.
extern std::map<unsigned int, MissionDialog> g_MissionDialogs;

// False when there is no such dialog.
bool __cdecl StartMissionDialog(unsigned int const* dialogID, unsigned int const* playerID);
