// The loader of the [CharacterEncounter] scripts declared in RTCScripts.h.
//
// Retail: Content.dll.

#include "RTCScripts.h"

#include "Core/ContentFileNames.h"
#include "Core/ContentInternal.h"
#include "Core/StaticIDs.h"
#include "NPCs/NpcArchetypes.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/ScriptBehavior.h"
#include "Server/Pub.h"

#include <cstring>
#include <stdlib.h>

// Helpers local to this file.
namespace
{
    struct ActionKey
    {
        char const* Key;
        CharacterEncounterActionType Type;
    };

    constexpr ActionKey ACTION_KEYS[] = {
        {"action", ENCOUNTER_ACTION_ACTION},
        {"walkup", ENCOUNTER_ACTION_WALKUP},
        {"greet", ENCOUNTER_ACTION_GREET},
        {"offer", ENCOUNTER_ACTION_OFFER},
        {"decision", ENCOUNTER_ACTION_DECISION},
        {"accept", ENCOUNTER_ACTION_ACCEPT},
        {"decline", ENCOUNTER_ACTION_DECLINE},
        {"reject", ENCOUNTER_ACTION_DECLINE},
    };

    // The room of the first value. The second value is its base; without one it is baseID.
    BaseRoomID ReadRoom(INIReader& reader, UniverseBaseID baseID)
    {
        FixedString<0x40> roomName;
        roomName = reader.GetValueString(0);
        if (!reader.IsValueEmpty(1))
            pub::GetBaseID(baseID, reader.GetValueString(1));
        return pub::GF::FindLocation(baseID, roomName.Data);
    }

    // Null when no such character is loaded.
    NpcCharacterDesc const* FindSpecificNpc(char const* nickname)
    {
        NpcCharacterDescMap::const_iterator const found = g_SpecificNpcs.find(CreateID(nickname));
        return found != g_SpecificNpcs.end() ? &found->second : nullptr;
    }

    // Reads a [Char] section.
    RTCScriptRole ReadRole(INIReader& reader, BaseRoomID locationID)
    {
        RTCScriptRole role;
        role.Role.Clear();
        role.Character = nullptr;
        role.Spot = -1;
        while (reader.ReadValue())
        {
            if (reader.IsValue("actor"))
            {
                // "actor" also gives the character unless one is already set.
                role.Role = reader.GetValueString();
                if (role.Character == nullptr)
                    role.Character = FindSpecificNpc(reader.GetValueString());
            }
            else if (reader.IsValue("spot"))
            {
                pub::GF::GetCharacterPlacementByName(locationID, reader.GetValueString(),
                                                     role.Spot);
            }
            else if (reader.IsValue("npc"))
            {
                // "npc" replaces the character of "actor".
                NpcCharacterDesc const* character = FindSpecificNpc(reader.GetValueString());
                if (character != nullptr)
                    role.Character = character;
            }
            else if (reader.IsValue("fidget"))
            {
                role.Fidget = reader.GetValueString();
            }
        }
        return role;
    }
} // namespace

// Retail: 0x06ed4420
CharacterEncounter::CharacterEncounter()
    : Autoplay(false)
    , MissionTextID(0)
    , LoadedMissionTextID(0)
    , RelocateLocationID(NO_ROOM_ID)
    , StartRoomLocationID(NO_ROOM_ID)
    , SequenceID(0)
{
}

// Retail: 0x06ed4470
char const* CharacterEncounter::FindActionText(CharacterEncounterActionType type) const
{
    for (CharacterEncounterAction const& action : Actions)
    {
        if (action.Type == type)
            return action.Text.Data;
    }
    return nullptr;
}

// A line of the [CharacterEncounter] section.
void CharacterEncounter::LoadValue(INIReader& reader)
{
    for (ActionKey const& key : ACTION_KEYS)
    {
        if (reader.IsValue(key.Key))
        {
            CharacterEncounterAction action;
            action.Type = key.Type;
            action.Text = reader.GetValueString();
            Actions.push_back(action);
            return;
        }
    }
    if (reader.IsValue("Location"))
    {
        FixedString<0x20> baseName;
        baseName = reader.GetValueString(0);
        FixedString<0x40> roomName;
        roomName = reader.GetValueString(1);
        pub::GetBaseID(BaseID, baseName.Data);
        LocationID = pub::GF::FindLocation(BaseID, roomName.Data);
    }
    else if (reader.IsValue("autoplay"))
    {
        Autoplay = true;
    }
    else if (reader.IsValue("mission_text_id"))
    {
        LoadedMissionTextID = reader.GetValueInt(0);
        MissionTextID = LoadedMissionTextID;
    }
    else if (reader.IsValue("relocate_player"))
    {
        bool const toSpace = _stricmp(reader.GetValueString(0), "Spaceflight") == 0;
        RelocateLocationID =
            toSpace ? pub::GF::GetSpaceflightLocation() : ReadRoom(reader, BaseID);
    }
    else if (reader.IsValue("start_room"))
    {
        StartRoomLocationID = ReadRoom(reader, BaseID);
    }
}

// The spots are looked up in the room of the "Location" line before them. An empty file also
// counts as loaded.
// Retail: 0x06ed44a0
bool CharacterEncounter::Load(char const* path)
{
    INIReader reader;
    if (!OpenContentDataINI(path, &reader))
        return false;
    reader.WarnUnknownNames(SCENE_NAMES);
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("CharacterEncounter"))
        {
            while (reader.ReadValue())
                LoadValue(reader);
        }
        else if (reader.IsHeader("Reserve"))
        {
            int spot;
            while (reader.ReadValue())
            {
                if (reader.IsValue("spot") &&
                    pub::GF::GetCharacterPlacementByName(LocationID, reader.GetValueString(),
                                                         spot) == 0)
                {
                    ReservedSpots.push_back(spot);
                }
            }
        }
        else if (reader.IsHeader("Char"))
        {
            RTCScriptRole const role = ReadRole(reader, LocationID);
            if (Roles.size() >= BEHAVIOR_ID_SLOTS)
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: a scene takes %d [Char] sections at most; %s is "
                        "left out\n",
                        __FILE__, __LINE__, reader.GetFileName(), BEHAVIOR_ID_SLOTS,
                        role.Role.Data);
                continue;
            }
            Roles.push_back(role);
        }
    }
    return true;
}
