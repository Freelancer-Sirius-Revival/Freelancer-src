// The BasePop controller: fills a base room with bar characters when a player enters it and
// removes them when the player leaves.
//
// Retail: Content.dll.

#include "BasePop.h"

#include "BaseDB.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "GenericScripts.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"
#include "Server/Controller.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
    class CBasePop;
    CBasePop* s_BasePopInstance = nullptr;

    class CBasePop : public IDLL
    {
    public:
        explicit CBasePop(unsigned int controllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        bool HasPlayer(unsigned int playerID) const { return m_PlayerNpcs.find(playerID) != m_PlayerNpcs.end(); }

    private:
        // Player id -> the characters created for the room the player is in.
        std::map<unsigned int, std::vector<BarCharacterList::iterator>> m_PlayerNpcs;
    };

    // The part of a placement name found so far.
    enum PlacementNameState
    {
        MATCHED_NONE = 0,
        MATCHED_ZG = 1,
        MATCHED_NPC = 2,
        MATCHED_M = 3,
        MATCHED_A = 4,
    };

    // Collects the placements for BasePop: those whose name holds the parts "zg", "npc", one
    // starting with 'm', and "a", in this order. '\' and '/' separate the parts.
    // Retail: 0x06eb4720
    void CollectBasePopPlacements(unsigned int roomID, std::vector<int>* out)
    {
        int const count = pub::GF::GetNumCharacterPlacements(roomID);
        for (int index = 0; index < count; ++index)
        {
            PlacementNameState state = MATCHED_NONE;
            char* name = _strdup(pub::GF::GetCharacterPlacementName(roomID, index));
            for (char* token = std::strtok(name, "\\/"); token != nullptr;
                 token = std::strtok(nullptr, "\\/"))
            {
                switch (state)
                {
                case MATCHED_NONE:
                    if (_stricmp(token, "zg") == 0)
                        state = MATCHED_ZG;
                    break;
                case MATCHED_ZG:
                    if (_stricmp(token, "npc") == 0)
                        state = MATCHED_NPC;
                    break;
                case MATCHED_NPC:
                    if (std::tolower(*token) == 'm')
                        state = MATCHED_M;
                    break;
                case MATCHED_M:
                    if (_stricmp(token, "a") == 0)
                    {
                        state = MATCHED_A;
                        out->push_back(index);
                    }
                    break;
                default:
                    break;
                }
            }
            std::free(name);
        }
    }

    // Null for an empty vector. Does not call rand for a single value.
    template <typename T>
    T* PickUniform(std::vector<T>* values)
    {
        int const count = (int)values->size();
        if (count == 0)
            return values->data() + values->size();
        if (count == 1)
            return values->data();
        return values->data() + RandomIndex(count);
    }

    // Creates a bar character for the player with an offer and a script. Its role is the
    // nickname of the npc.
    // Retail: 0x06eb2b10
    BarCharacterList::iterator CreateBasePopCharacter(CContentPlayerState* player,
                                                       CContentBase* base, unsigned int roomID,
                                                       int placement, BaseNpc const* npc)
    {
        BarCharacterDesc desc;
        desc.PlayerID = player->GetPlayerID();
        desc.Affiliation = npc->Desc.Affiliation;
        desc.IndividualName = npc->Desc.IndividualName;
        desc.Appearance.CopyFrom(&npc->Desc.Appearance);
        desc.Voice = npc->Desc.Voice;
        desc.RoomID = roomID;
        desc.Placement = placement;
        desc.Nickname = npc->Desc.Nickname;
        desc.Role = npc->Desc.Nickname.GetString();

        BarCharacterList::iterator character = base->AddBarCharacter(&desc);
        BarOffer offer;
        npc->ChooseOffer(&offer, player);
        character->SetOffer(&offer);
        StartBarCharacterScript(character);
        return character;
    }

    // Adds characters until the room has its character_density. The characters the player
    // already sees count too.
    // Retail: 0x06eb2ca0
    void SpawnBasePopCharacters(std::vector<int>* placements, CContentPlayerState* player,
                                CContentBase* base, unsigned int roomID,
                                std::vector<BarCharacterList::iterator>* out)
    {
        int present = 0;
        BaseRoomState* roomState = base->FindRoomState(&roomID);
        if (roomState != nullptr)
            present = roomState->CountCharacters(player->GetPlayerID());
        int wanted = base->GetRoomDensity(roomID) - present;
        if (wanted <= 0 || placements->empty())
            return;
        out->reserve(wanted);

        // The factions with a weight, each with its npcs that may be in this room.
        std::vector<BaseFaction> factions = base->Factions;
        std::vector<BaseFaction>::iterator faction = factions.begin();
        while (faction != factions.end())
        {
            if (!(faction->Weight <= 0.0f) && !faction->Npcs.empty())
            {
                std::vector<unsigned int>::iterator id = faction->Npcs.begin();
                while (id != faction->Npcs.end())
                {
                    std::vector<unsigned int> const& rooms = base->Npcs.find(*id)->second.Rooms;
                    if (!rooms.empty() && std::find(rooms.begin(), rooms.end(), roomID) == rooms.end())
                        id = faction->Npcs.erase(id);
                    else
                        ++id;
                }
                if (!faction->Npcs.empty())
                {
                    ++faction;
                    continue;
                }
            }
            faction = factions.erase(faction);
        }

        // Each npc and each placement is used once.
        while (!factions.empty() && wanted > 0 && !placements->empty())
        {
            BaseFaction* picked = PickByWeight(
                factions.data(), factions.data() + factions.size(),
                [](BaseFaction const& entry) { return entry.Weight; });
            std::vector<unsigned int>* npcs = &picked->Npcs;
            unsigned int* npcID = PickUniform(npcs);
            BaseNpc const* npc = &base->Npcs.find(*npcID)->second;
            int* placement = PickUniform(placements);
            out->push_back(CreateBasePopCharacter(player, base, roomID, *placement, npc));
            placements->erase(placements->begin() + (placement - placements->data()));
            --wanted;
            npcs->erase(npcs->begin() + (npcID - npcs->data()));
            if (npcs->empty())
                factions.erase(factions.begin() + (picked - factions.data()));
        }
        ReleaseRmDestSystems();
    }

    // Retail: 0x06eb2870
    CBasePop::CBasePop(unsigned int controllerID)
    {
        pub::Controller::SetHeartbeatInterval(controllerID, pub::Controller::HEARTBEAT_OFF);
        s_BasePopInstance = this;
    }

    // The characters of the room fixtures stay until the player leaves the base.
    // Retail: 0x06eb30d0
    void CBasePop::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        pub::Controller::LocationMessage const* msg =
            static_cast<pub::Controller::LocationMessage const*>(parms);
        if (messageID == pub::Controller::Message::LOCATION_ENTER)
        {
            CContentPlayerState* state = FindContentPlayerState(msg->PlayerID);
            if (state == nullptr)
                return;
            CContentBase* base = state->GetBaseRecord();
            if (base == nullptr)
                return;
            std::vector<int> placements;
            CollectBasePopPlacements(msg->LocationID, &placements);

            // Skips placements where the player already has a character or a reservation.
            unsigned int roomID = msg->LocationID;
            BaseRoomState* roomState = base->FindRoomState(&roomID);
            if (roomState != nullptr)
            {
                std::vector<int>::iterator placement = placements.begin();
                while (placement != placements.end())
                {
                    if (roomState->HasCharacter(state->GetPlayerID(), *placement)
                        || roomState->HasLock(state->GetPlayerID(), *placement))
                        placement = placements.erase(placement);
                    else
                        ++placement;
                }
            }

            std::vector<BarCharacterList::iterator> characters;
            SpawnBasePopCharacters(&placements, state, base, msg->LocationID, &characters);
            if (!characters.empty())
                m_PlayerNpcs.insert(std::make_pair(msg->PlayerID, characters));
        }
        else if (messageID == pub::Controller::Message::LOCATION_EXIT)
        {
            std::map<unsigned int, std::vector<BarCharacterList::iterator>>::iterator found =
                m_PlayerNpcs.find(msg->PlayerID);
            if (found == m_PlayerNpcs.end())
                return;
            CContentBase* base = FindContentPlayerState(msg->PlayerID)->GetBaseRecord();
            for (BarCharacterList::iterator character : found->second)
            {
                character->SetBehavior(NO_BASE_DB_HANDLE);
                BarOffer noOffer;
                character->SetOffer(&noOffer);
                base->RemoveBarCharacter(-1, character, nullptr);
            }
            m_PlayerNpcs.erase(found);
        }
    }
} // namespace

// Retail: 0x06eb3390
bool __cdecl BasePopHasPlayer(unsigned int playerID)
{
    CBasePop* instance = s_BasePopInstance;
    if (instance == nullptr)
        return false;
    return instance->HasPlayer(playerID);
}

IDLL* CreateBasePop(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CBasePop(controllerID);
}
