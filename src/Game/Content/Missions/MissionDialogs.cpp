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
            std::map<FixedString<0x30>, std::vector<MissionDialogLine>, MissionDialogSpeakerLess>::iterator
                it = Speakers.find(speakerName);
            if (it == Speakers.end())
            {
                std::vector<MissionDialogLine> noLines;
                Speakers.insert(std::pair<FixedString<0x30> const, std::vector<MissionDialogLine>>(
                    speakerName, noLines));
                it = Speakers.find(speakerName);
            }
            MissionDialogLine line;
            line.Speaker = speakerName.Data;
            line.Target = reader->GetValueString(1);
            line.Comm.Key = prevLineID;
            line.Comm.TextID = pub::GetNicknameID(reader->GetValueString(2));
            line.Comm.TargetID = 0;
            line.First = !IsSetID(prevLineID);
            it->second.push_back(line);
            prevLineID = line.Comm.TextID;
        }
        else if (reader->IsValue("system"))
        {
            unsigned int systemID;
            pub::GetSystemID(systemID, reader->GetValueString(0));
            System = FindSystemInfo(&systemID);
        }
    }
}

// The lines are queued even when a target is missing. The last line marked First with a found
// target is the opening comm.
// Retail: 0x06ef2610
bool MissionDialog::Start(unsigned int const* playerID)
{
    bool result = true;
    CContentPlayerState* playerState = FindContentPlayerState(*playerID);
    if (playerState != nullptr)
    {
        CSystemInfo* playerSystem = playerState->GetSystemRecord();
        if (playerSystem != nullptr && System != nullptr && playerSystem->GetSystemID() != System->GetSystemID())
            return false;
    }
    if (System == nullptr)
        return result;

    CContentSpaceObj* speaker = nullptr;
    unsigned int targetID = 0;
    unsigned int textID = 0;
    for (auto& [speakerName, lines] : Speakers)
    {
        std::vector<SpaceObjPendingComm> comms;
        for (MissionDialogLine& line : lines)
        {
            // "Player" is the player with the found ship, else the mission's player. Without a
            // target the line keeps its old target id.
            unsigned int lineTargetID = System->FindObjectIDByName(&line.Target, ControllerID);
            bool targetFound = false;
            if (line.Target == "Player")
            {
                CContentPlayerState* targetPlayer = FindContentPlayerStateByShip(&lineTargetID);
                if (targetPlayer == nullptr)
                    targetPlayer = FindContentPlayerState(*playerID);
                if (targetPlayer != nullptr && targetPlayer->GetShipObject() != nullptr)
                {
                    lineTargetID = targetPlayer->GetShipObject()->SpaceObjID;
                    targetFound = true;
                }
            }
            else
            {
                targetFound = System->FindShipOrSolar(lineTargetID) != nullptr;
            }

            if (!targetFound)
            {
                result = false;
            }
            else
            {
                line.Comm.TargetID = lineTargetID;
                if (line.First)
                {
                    // A missing player state keeps the previous speaker; a player without a
                    // ship or a missing object sets it to null.
                    unsigned int speakerID = System->FindObjectIDByName(&line.Speaker, ControllerID);
                    if (line.Speaker == "Player")
                    {
                        CContentPlayerState* speakerPlayer = FindContentPlayerStateByShip(&speakerID);
                        if (speakerPlayer == nullptr)
                            speakerPlayer = FindContentPlayerState(*playerID);
                        if (speakerPlayer == nullptr)
                        {
                            result = false;
                        }
                        else
                        {
                            speaker = speakerPlayer->GetShipObject();
                            if (speaker == nullptr)
                                result = false;
                        }
                    }
                    else
                    {
                        speaker = System->FindShipOrSolar(speakerID);
                        if (speaker == nullptr)
                            result = false;
                    }
                    targetID = line.Comm.TargetID;
                    textID = line.Comm.TextID;
                }
            }
            comms.push_back(line.Comm);
        }

        unsigned int ownerID = System->FindObjectIDByName(&speakerName, ControllerID);
        CContentSpaceObj* owner = nullptr;
        if (speakerName == "Player")
        {
            CContentPlayerState* ownerPlayer = FindContentPlayerStateByShip(&ownerID);
            if (ownerPlayer == nullptr)
                ownerPlayer = FindContentPlayerState(*playerID);
            if (ownerPlayer != nullptr && ownerPlayer->GetShipObject() != nullptr)
                owner = ownerPlayer->GetShipObject();
        }
        else
        {
            owner = System->FindShipOrSolar(ownerID);
        }
        if (owner != nullptr)
            owner->PendingComms = comms;
        else
            result = false;
    }

    if (speaker == nullptr)
        return result;
    float duration = 0.5f;
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players = GetContentPlayerStates();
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
bool __cdecl StartMissionDialog(unsigned int const* dialogID, unsigned int const* playerID)
{
    std::map<unsigned int, MissionDialog>::iterator it = g_MissionDialogs.find(*dialogID);
    if (it == g_MissionDialogs.end())
        return false;
    return it->second.Start(playerID);
}
