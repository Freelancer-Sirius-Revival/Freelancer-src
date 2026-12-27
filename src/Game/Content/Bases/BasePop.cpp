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

using pub::Controller::Message;
using pub::Controller::ReadMessage;

// Types and helpers local to this file.
namespace
{
    class CBasePop;
    CBasePop* s_BasePopInstance = nullptr;

    class CBasePop : public IDLL
    {
    public:
        explicit CBasePop(ContentControllerID controllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        bool HasPlayer(GameClientID playerID) const { return m_PlayerNpcs.find(playerID) != m_PlayerNpcs.end(); }

    private:
        void OnLocationEnter(GameClientID playerID, BaseRoomID roomID);
        void OnLocationExit(GameClientID playerID);
        // Player id -> the characters created for the room the player is in.
        std::map<GameClientID, std::vector<BarCharacterList::iterator>> m_PlayerNpcs;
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
    void CollectBasePopPlacements(BaseRoomID roomID, std::vector<int>* out)
    {
        int const count = pub::GF::GetNumCharacterPlacements(roomID);
        for (int index = 0; index < count; ++index)
        {
            PlacementNameState state = MATCHED_NONE;
            char* name = _strdup(pub::GF::GetCharacterPlacementName(roomID, index));
            for (char const* token = std::strtok(name, "\\/"); token != nullptr;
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

    // Draws an element and removes it. values must not be empty. Does not call rand for a single
    // value.
    template <typename T>
    T TakeRandom(std::vector<T>* values)
    {
        int const count = (int)values->size();
        int const index = count == 1 ? 0 : RandomIndex(count);
        T const value = (*values)[index];
        values->erase(values->begin() + index);
        return value;
    }

    // Creates a bar character for the player with an offer and a script. Its role is the
    // nickname of the npc.
    // Retail: 0x06eb2b10
    BarCharacterList::iterator CreateBasePopCharacter(CContentPlayerState const* player,
                                                       CContentBase* base, BaseRoomID roomID,
                                                       int placement, BaseNpc const* npc)
    {
        BarCharacterDesc desc(npc->Desc, player->GetPlayerID(), roomID, placement);
        desc.Nickname = npc->Desc.Nickname;
        desc.Role = npc->Desc.Nickname.GetString();

        BarCharacterList::iterator character = base->AddBarCharacter(&desc);
        BarOffer offer;
        npc->ChooseOffer(&offer, player);
        character->SetOffer(&offer);
        StartBarCharacterScript(character);
        return character;
    }

    // The factions with a weight, each with its npcs that may be in this room.
    std::vector<BaseFaction> CollectRoomFactions(CContentBase const& base, BaseRoomID roomID)
    {
        std::vector<BaseFaction> factions;
        for (BaseFaction const& baseFaction : base.Factions)
        {
            if (baseFaction.Weight <= 0.0f)
                continue;
            BaseFaction faction = baseFaction;
            faction.Npcs.clear();
            for (unsigned int npcID : baseFaction.Npcs)
            {
                std::vector<BaseRoomID> const& rooms = base.Npcs.find(npcID)->second.Rooms;
                if (rooms.empty() || std::find(rooms.begin(), rooms.end(), roomID) != rooms.end())
                    faction.Npcs.push_back(npcID);
            }
            if (!faction.Npcs.empty())
                factions.push_back(faction);
        }
        return factions;
    }

    // Adds characters until the room has its character_density. The characters the player
    // already sees count too.
    // Retail: 0x06eb2ca0
    void SpawnBasePopCharacters(std::vector<int>* placements, CContentPlayerState const* player,
                                CContentBase* base, BaseRoomID roomID,
                                std::vector<BarCharacterList::iterator>* out)
    {
        int present = 0;
        BaseRoomState const* roomState = base->FindRoomState(roomID);
        if (roomState != nullptr)
            present = roomState->CountCharacters(player->GetPlayerID());
        int wanted = base->GetRoomDensity(roomID) - present;
        if (wanted <= 0 || placements->empty())
            return;
        out->reserve(wanted);

        // Each npc and each placement is used once.
        std::vector<BaseFaction> factions = CollectRoomFactions(*base, roomID);
        while (!factions.empty() && wanted > 0 && !placements->empty())
        {
            std::vector<BaseFaction>::iterator const faction =
                PickByWeight(factions, &BaseFaction::Weight);
            unsigned int const npcID = TakeRandom(&faction->Npcs);
            int const placement = TakeRandom(placements);
            BaseNpc const* npc = &base->Npcs.find(npcID)->second;
            out->push_back(CreateBasePopCharacter(player, base, roomID, placement, npc));
            --wanted;
            if (faction->Npcs.empty())
                factions.erase(faction);
        }
        ReleaseRmDestSystems();
    }

    // Retail: 0x06eb2870
    CBasePop::CBasePop(ContentControllerID controllerID)
    {
        pub::Controller::SetHeartbeatInterval(controllerID, pub::Controller::HEARTBEAT_OFF);
        s_BasePopInstance = this;
    }

    void CBasePop::OnLocationEnter(GameClientID playerID, BaseRoomID roomID)
    {
        CContentPlayerState const* state = FindContentPlayerState(playerID);
        if (state == nullptr)
            return;
        CContentBase* base = state->GetBaseRecord();
        if (base == nullptr)
            return;
        std::vector<int> placements;
        CollectBasePopPlacements(roomID, &placements);

        // Skips placements where the player already has a character or a reservation.
        BaseRoomState const* roomState = base->FindRoomState(roomID);
        if (roomState != nullptr)
        {
            auto const isTaken = [roomState, playerID](int placement)
            {
                return roomState->HasCharacter(playerID, placement) ||
                       roomState->HasLock(playerID, placement);
            };
            placements.erase(std::remove_if(placements.begin(), placements.end(), isTaken),
                             placements.end());
        }

        std::vector<BarCharacterList::iterator> characters;
        SpawnBasePopCharacters(&placements, state, base, roomID, &characters);
        if (!characters.empty())
            m_PlayerNpcs.insert(std::make_pair(playerID, characters));
    }

    // The characters of the room fixtures stay until the player leaves the base.
    void CBasePop::OnLocationExit(GameClientID playerID)
    {
        std::map<GameClientID, std::vector<BarCharacterList::iterator>>::iterator found =
            m_PlayerNpcs.find(playerID);
        if (found == m_PlayerNpcs.end())
            return;
        CContentBase* base = FindContentPlayerState(playerID)->GetBaseRecord();
        for (BarCharacterList::iterator character : found->second)
        {
            character->SetBehavior(NO_BASE_DB_HANDLE);
            BarOffer noOffer;
            character->SetOffer(&noOffer);
            base->RemoveBarCharacter(-1, character, nullptr);
        }
        m_PlayerNpcs.erase(found);
    }

    // Retail: 0x06eb30d0
    void CBasePop::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        if (messageID == Message::LOCATION_ENTER)
        {
            pub::Controller::LocationMessage const& location = ReadMessage<Message::LOCATION_ENTER>(parms);
            OnLocationEnter(location.PlayerID, location.LocationID);
        }
        else if (messageID == Message::LOCATION_EXIT)
        {
            OnLocationExit(ReadMessage<Message::LOCATION_EXIT>(parms).PlayerID);
        }
    }
} // namespace

// Retail: 0x06eb3390
bool __cdecl BasePopHasPlayer(GameClientID playerID)
{
    CBasePop const* instance = s_BasePopInstance;
    if (instance == nullptr)
        return false;
    return instance->HasPlayer(playerID);
}

IDLL* CreateBasePop(char const* /*Name*/, ContentControllerID controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CBasePop(controllerID);
}
