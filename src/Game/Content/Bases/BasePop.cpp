// The BasePop controller: when a player enters a base room it fills the room with the bar
// characters of the base's GF_NPCs, and it removes them again when the player leaves.
//
// The SpacePop controller is in SpaceSupport/SpacePop.cpp.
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
    // The BasePop controller: bar characters for the rooms players enter.
    class CBasePop;
    // The BasePop instance is process-wide.
    CBasePop* s_BasePopInstance = nullptr;

    class CBasePop : public IDLL
    {
    public:
        explicit CBasePop(unsigned int controllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        bool HasPlayer(unsigned int playerID) const { return m_PlayerNpcs.find(playerID) != m_PlayerNpcs.end(); }

    private:
        unsigned int m_ControllerID;
        // Player id -> the bar characters BasePop created for that player's room visit. The
        // destructor only destroys this map.
        std::map<unsigned int, std::vector<BarCharacterList::iterator>> m_PlayerNpcs;
    };

    // The tokens of a placement name CollectBasePopPlacements has matched so far.
    enum PlacementNameState
    {
        MATCHED_NONE = 0,
        MATCHED_ZG = 1,
        MATCHED_NPC = 2,
        MATCHED_M = 3,
        MATCHED_A = 4,
    };

    // out receives the index of every character placement of the room whose name, split at
    // '\' and '/' (strtok on a _strdup copy), holds the tokens "zg", "npc", one starting
    // with 'm' (tolower) and "a" in this order (stricmp; other tokens are skipped); each
    // placement is added once, at the "a".
    // Retail: 0x06eb4720
    void CollectBasePopPlacements(unsigned int roomID, std::vector<int>* out)
    {
        int const count = pub::GF::GetNumCharacterPlacements(roomID);
        for (int index = 0; index < count; ++index)
        {
            int state = MATCHED_NONE;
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

    // Used twice in SpawnBasePopCharacters: an element uniformly -- none: the end (no rand); one: the
    // first (no rand); otherwise (rand() * n) / 32768 (signed division).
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

    // A bar character of npc for player on placement of roomID -- the description from the
    // GF_NPC (its nickname's string as the role, no fidget), created at the front of the room
    // (CContentBase::AddBarCharacter), given the GF_NPC's offer for the player
    // (BaseNpc::ChooseOffer / BarCharacter::SetOffer) and its script
    // (StartBarCharacterScript).
    // Retail: 0x06eb2b10
    BarCharacterList::iterator CreateBasePopCharacter(CContentPlayerState* player,
                                                       CContentBase* base, unsigned int roomID,
                                                       int placement, BaseNpc const* npc)
    {
        BarCharacterDesc desc;
        desc.PlayerID = player->GetPlayerID();
        desc.Affiliation = npc->Desc.Affiliation;
        desc.IndividualName = npc->Desc.IndividualName;
        // The count is cut to the accessory slots.
        desc.Appearance.CopyFrom(&npc->Desc.Appearance);
        desc.Voice = npc->Desc.Voice;
        desc.RoomID = roomID;
        desc.Placement = placement;
        desc.Nickname = npc->Desc.Nickname;
        // The nickname's string, clamped to 31 characters (null -> empty).
        desc.Role = npc->Desc.Nickname.GetString();

        BarCharacterList::iterator character = base->AddBarCharacter(&desc);
        BarOffer offer;
        npc->ChooseOffer(&offer, player);
        character->SetOffer(&offer);
        StartBarCharacterScript(character);
        return character;
    }

    // Fill the room up to its character_density (less
    // the player's characters already there) with GF_NPCs of the base's factions, each on a
    // placement of placements (used placements are removed); the created characters go to out.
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

        // A copy of the factions without the ones of weight <= 0 (NaN stays) or with no
        // GF_NPC; each kept faction's GF_NPCs lose the ones whose room list is non-empty and
        // lacks roomID.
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

        // A faction by weight, one of its GF_NPCs and a placement uniformly;
        // the character is created, the placement and the GF_NPC are used up (an emptied
        // faction is dropped).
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
        // Only after the draw (the early returns above skip it).
        ReleaseRmDestSystems();
    }

    // Retail: 0x06eb2870
    CBasePop::CBasePop(unsigned int controllerID)
        : m_ControllerID(controllerID)
    {
        pub::Controller::SetHeartbeatInterval(m_ControllerID, -1.0f);
        if (s_BasePopInstance != nullptr)
        {
            // A second BasePop takes over s_BasePopInstance.
        }
        s_BasePopInstance = this;
    }

    // Track only the extra characters spawned for this room visit. Base fixtures
    // remain until the player leaves the base.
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

            // Placements the player already has a character or a lock on are dropped.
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

            // The characters, kept per player when there are any (insert: an existing entry
            // stays as it is).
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
            // Neither the state nor its base is tested.
            CContentBase* base = FindContentPlayerState(msg->PlayerID)->GetBaseRecord();
            for (std::vector<BarCharacterList::iterator>::iterator it = found->second.begin();
                 it != found->second.end(); ++it)
            {
                (*it)->SetBehavior(NO_BASE_DB_HANDLE);
                BarOffer noOffer;
                (*it)->SetOffer(&noOffer);
                base->RemoveBarCharacter(-1, *it, nullptr);
            }
            m_PlayerNpcs.erase(found);
        }
    }
} // namespace

// True when the BasePop instance exists and tracks
// room NPCs for this player.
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
