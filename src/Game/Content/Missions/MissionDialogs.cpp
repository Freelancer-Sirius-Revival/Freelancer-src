// Loading of the [Dialog] section and StartMissionDialog. See MissionDialogs.h.
//
// Retail: Content.dll.

#include "MissionDialogs.h"

#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Universe/SystemInfo.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <memory>
#include <utility>

std::map<unsigned int, MissionDialog> g_MissionDialogs;

// The id of the previous line carries over from speaker to speaker.
// Retail: 0x06ef2380
void MissionDialog::Load(INIReader* reader)
{
    unsigned int prevLineID = 0;
    while (reader->ReadValue())
    {
        if (reader->IsValue("line"))
        {
            FixedString<0x30> speakerName;
            speakerName = reader->GetValueString(0);
            MissionDialogLine line;
            line.Speaker = speakerName.Data;
            line.Target = reader->GetValueString(1);
            line.Comm.Key = prevLineID;
            line.Comm.TextID = pub::GetNicknameID(reader->GetValueString(2));
            line.Comm.TargetID = NO_OBJECT_ID;
            line.First = !IsSetID(prevLineID);
            Speakers[speakerName].push_back(line);
            prevLineID = line.Comm.TextID;
        }
        else if (reader->IsValue("system"))
        {
            StarSystemID systemID;
            pub::GetSystemID(systemID, reader->GetValueString(0));
            System = FindSystemInfo(systemID);
        }
    }
}

CContentSpaceObj* MissionDialog::FindParticipant(FixedString<0x30> const& name,
                                                 GameClientID playerID) const
{
    WorldObjectID const objectID = System->FindObjectIDByName(name, ControllerID);
    if (name == "Player")
    {
        CContentPlayerState const* player = FindContentPlayerStateByShip(objectID);
        if (player == nullptr)
            player = FindContentPlayerState(playerID);
        return player != nullptr ? player->GetShipObject() : nullptr;
    }
    return System->FindShipOrSolar(objectID);
}

// The lines are queued even when a target is missing. The last line marked First with a found
// target is the opening comm.
// Retail: 0x06ef2610
bool MissionDialog::Start(GameClientID playerID)
{
    bool result = true;
    CContentPlayerState const* playerState = FindContentPlayerState(playerID);
    if (playerState != nullptr)
    {
        CSystemInfo const* playerSystem = playerState->GetSystemRecord();
        if (playerSystem != nullptr && System != nullptr && playerSystem->GetSystemID() != System->GetSystemID())
            return false;
    }
    if (System == nullptr)
        return result;

    CContentSpaceObj const* speaker = nullptr;
    WorldObjectID targetID = NO_OBJECT_ID;
    unsigned int textID = 0;
    for (auto& [speakerName, lines] : Speakers)
    {
        std::vector<SpaceObjPendingComm> comms;
        for (MissionDialogLine& line : lines)
        {
            // Without a target the line keeps its old target id.
            CContentSpaceObj const* const target = FindParticipant(line.Target, playerID);
            if (target == nullptr)
            {
                result = false;
            }
            else
            {
                line.Comm.TargetID = target->SpaceObjID;
                if (line.First)
                {
                    speaker = FindParticipant(line.Speaker, playerID);
                    if (speaker == nullptr)
                        result = false;
                    targetID = line.Comm.TargetID;
                    textID = line.Comm.TextID;
                }
            }
            comms.push_back(line.Comm);
        }

        CContentSpaceObj* const owner = FindParticipant(speakerName, playerID);
        if (owner != nullptr)
            owner->SetPendingComms(comms);
        else
            result = false;
    }

    if (speaker == nullptr)
        return result;
    float duration = 0.5f;
    std::map<GameClientID, std::unique_ptr<CContentPlayerState>> const& players = GetContentPlayerStates();
    for (auto const& [otherPlayerID, otherPlayer] : players)
    {
        if (targetID == otherPlayer->GetShipID())
        {
            duration = PLAYER_TARGET_COMM_DURATION;
            break;
        }
    }
    System->SendComm(speaker->SpaceObjID, targetID, textID, 0, 0, nullptr, duration);
    return result;
}

// Retail: 0x06ef2a10
bool __cdecl StartMissionDialog(unsigned int dialogID, GameClientID playerID)
{
    std::map<unsigned int, MissionDialog>::iterator it = g_MissionDialogs.find(dialogID);
    if (it == g_MissionDialogs.end())
        return false;
    return it->second.Start(playerID);
}
