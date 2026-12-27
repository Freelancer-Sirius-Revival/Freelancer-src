// The BaseSupport controller: news, mission vendor offers and the answers of bar characters for
// docked players; and the loader of the news table.
//
// Retail: Content.dll.

// Included first, so that the static ids are initialised before s_NewsItems and s_BaseVisits.
#include "Core/StaticIDs.h"

#include "BaseSupport.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentStageNames.h"
#include "GenericScripts.h"
#include "MissionVendorOffers.h"
#include "RandomMissions/RandomMission.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"

#include <algorithm>
#include <cstring>
#include <new>

// Refuses a mission vendor offer while the player's group is on a mission.
constexpr unsigned int ALREADY_ON_MISSION_STRID = 0x730;

// Variables and helpers local to this file.
namespace
{
    std::vector<NewsItem> s_NewsItems;
    std::map<GameClientID, BaseVisit> s_BaseVisits;

    // Retail: 0x06eb40c0
    void __cdecl LoadNewsItemValues(INIReader* reader, NewsItem* item)
    {
        // An unknown stage name repeats the stage before it, or gives stage 0.
        StoryChapter stageValue = STORY_CHAPTER_BASE_RANK;

        while (reader->ReadValue())
        {
            if (reader->IsValue("base"))
            {
                UniverseBaseID baseID;
                pub::GetBaseID(baseID, reader->GetValueString());
                if (std::find(item->Bases.begin(), item->Bases.end(), baseID) == item->Bases.end())
                    item->Bases.push_back(baseID);
            }
            else if (reader->IsValue("rank"))
            {
                stageValue = (StoryChapter)FindContentStageValue(reader->GetValueString(0), stageValue);
                item->FromStage = stageValue;
                stageValue = (StoryChapter)FindContentStageValue(reader->GetValueString(1), stageValue);
                item->ToStage = stageValue;
            }
            else if (reader->IsValue("breaking"))
            {
                item->Desc.Breaking = true;
            }
            else if (reader->IsValue("autoselect"))
            {
                item->Desc.Autoselect = true;
            }
            else if (reader->IsValue("icon"))
            {
                if (_stricmp(reader->GetValueString(), "critical") == 0)
                    item->Desc.Icon = NEWS_ICON_CRITICAL;
                else if (_stricmp(reader->GetValueString(), "world") == 0)
                    item->Desc.Icon = NEWS_ICON_WORLD;
                else if (_stricmp(reader->GetValueString(), "mission") == 0)
                    item->Desc.Icon = NEWS_ICON_MISSION;
                else if (_stricmp(reader->GetValueString(), "system") == 0)
                    item->Desc.Icon = NEWS_ICON_SYSTEM;
                else if (_stricmp(reader->GetValueString(), "faction") == 0)
                    item->Desc.Icon = NEWS_ICON_FACTION;
                else if (_stricmp(reader->GetValueString(), "universe") == 0)
                    item->Desc.Icon = NEWS_ICON_UNIVERSE;
            }
            else if (reader->IsValue("category"))
            {
                item->Desc.CategoryName.BeginMadLib(reader->GetValueInt(0));
            }
            else if (reader->IsValue("headline"))
            {
                item->Desc.Headline.BeginMadLib(reader->GetValueInt(0));
            }
            else if (reader->IsValue("text"))
            {
                FmtStr& text = item->Desc.Text;
                text.BeginMadLib(reader->GetValueInt(0));
                for (unsigned int index = 1; !reader->IsValueEmpty(index); ++index)
                    text.AppendString(reader->GetValueInt(index));
            }
            else if (reader->IsValue("logo"))
            {
                char const* logo = StringAlloc(reader->GetValueString(), false);
                item->Logo.Value = logo;
                item->Desc.LogoTexture = logo;
            }
            else if (reader->IsValue("audio"))
            {
                char const* audio = StringAlloc(reader->GetValueString(), false);
                item->Audio.Value = audio;
                item->Desc.AudioName = audio;
            }
        }
    }
} // namespace

// Retail: 0x06eb5f50
void NewsBroadcastDescription::Init()
{
    BaseID = NO_BASE_ID;
    Breaking = false;
    Autoselect = false;
    Icon = 0;
    CategoryName.Reset();
    Headline.Reset();
    Text.Reset();
    LogoTexture = nullptr;
    AudioName = nullptr;
    Filter = NO_CLIENT_ID;
}

NewsItem::NewsItem()
    : FromStage(STORY_CHAPTER_BASE_RANK), ToStage(STORY_CHAPTER_COMPLETE)
{
    Audio.Clear();
    Logo.Clear();
    Desc.Init();
}

// Audio and Logo are not freed.
// Retail: 0x06eb4680
NewsItem::~NewsItem()
{
    Desc.CategoryName.Destroy();
    Desc.Headline.Destroy();
    Desc.Text.Destroy();
}

// Retail: 0x06eb44c0
void __cdecl LoadNewsItems(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("NewsItem"))
        {
            NewsItem item;
            LoadNewsItemValues(reader, &item);
            s_NewsItems.push_back(item);
        }
    }
}

// Types and helpers local to this file.
namespace
{
    struct CBaseSupport : IDLL
    {
    public:
        CBaseSupport();
        ~CBaseSupport() override;
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        void OnBaseEnter(pub::Controller::BaseMessage const* msg);
        void OnBaseExit(pub::Controller::BaseMessage const* msg);
        void OnCharacterSelect(pub::Controller::BarCharacterSelectMessage const* msg);
        void OnMissionResponse(pub::Controller::MissionResponseMessage const* msg);
    };

    // Retail: 0x06eb4ad0
    CBaseSupport::CBaseSupport()
    {
        LoadGenericScripts("scripts\\gcs\\genericScripts.ini");
    }

    // Retail: 0x06eb4b50
    CBaseSupport::~CBaseSupport()
    {
        // The missions of the offers use the message router, which CGameSupport deletes.
        s_BaseVisits.clear();
        UnloadGenericScripts();
    }

    // Restarts the scripts of every character in the player's room.
    void StartRoomCharacterScripts(CContentPlayerState const* state)
    {
        CContentBase* base = state->GetBaseRecord();
        if (base == nullptr)
            return;
        BaseRoomState* room = base->FindRoomState(state->GetLocationID());
        if (room == nullptr)
            return;
        for (BarCharacterList::iterator it = room->Characters.begin();
             it != room->Characters.end(); ++it)
            StartBarCharacterScript(it);
    }

    // The other characters of the room that offer the same rumor lose their offer.
    // Retail: 0x06eb4a00
    void __cdecl OnRumorTold(CContentPlayerState const* state, BarCharacterList::iterator teller)
    {
        CContentBase* base = state->GetBaseRecord();
        BaseRoomState* room = base->FindRoomState(state->GetLocationID());
        if (room == nullptr)
            return;
        int const rumorID = teller->Offer.Rumor->IDs[0];
        for (BarCharacterList::iterator it = room->Characters.begin();
             it != room->Characters.end(); ++it)
        {
            if (it->Offer.Kind != BAR_OFFER_RUMOR || it->Offer.Rumor->IDs[0] != rumorID)
                continue;
            if (it != teller)
            {
                BarOffer noOffer;
                it->SetOffer(&noOffer);
            }
            StartBarCharacterScript(it);
        }
    }

    // A player without a ship gets no mission offers.
    void CBaseSupport::OnBaseEnter(pub::Controller::BaseMessage const* msg)
    {
        CContentPlayerState* state = FindContentPlayerState(msg->PlayerID);
        CContentBase* base = FindContentBaseInfo(msg->BaseID);
        if (state == nullptr || base == nullptr)
            return;
        GameArchetypeID shipArchID = NO_ARCHETYPE_ID;
        pub::Player::GetShipID(msg->PlayerID, shipArchID);
        BaseVisit visit;
        if (shipArchID != NO_ARCHETYPE_ID)
            BuildMissionVendorOffers(base, &visit, state);
        UniverseBaseID const baseID = base->BaseID;
        for (NewsItem& item : s_NewsItems)
        {
            if (std::find(item.Bases.begin(), item.Bases.end(), baseID) == item.Bases.end())
                continue;
            int const stage = (int)state->GetMissionNumber();
            if (stage < item.FromStage || stage > item.ToStage)
                continue;
            item.Desc.BaseID = baseID;
            unsigned long const handle = pub::GF::NewsBroadcastCreate(item.Desc);
            visit.NewsHandles.push_back(handle);
        }
        // The visit takes over the offers of the local copy.
        s_BaseVisits.insert(std::pair<GameClientID const, BaseVisit>(msg->PlayerID, visit));
    }

    void CBaseSupport::OnBaseExit(pub::Controller::BaseMessage const* msg)
    {
        std::map<GameClientID, BaseVisit>::iterator visit = s_BaseVisits.find(msg->PlayerID);
        if (visit != s_BaseVisits.end())
        {
            for (unsigned long& handle : visit->second.NewsHandles)
                pub::GF::NewsBroadcastDestroy(&handle);
            visit->second.NewsHandles.clear();
            ClearMissionVendorOffers(&visit->second);
            s_BaseVisits.erase(visit);
        }
        CContentBase* base = FindContentBaseInfo(msg->BaseID);
        if (base != nullptr)
            base->Unload();
    }

    // The player starts to talk to a character. A rumor counts as heard at once.
    void CBaseSupport::OnCharacterSelect(pub::Controller::BarCharacterSelectMessage const* msg)
    {
        CContentPlayerState* state = FindContentPlayerState(msg->PlayerID);
        if (state == nullptr)
            return;
        CContentBase* base = state->GetBaseRecord();
        if (base == nullptr)
            return;
        BarCharacterList::iterator character;
        BaseRoomState* room = nullptr;
        if (!base->FindBarCharacter(&character, &room, msg->CharacterID) ||
            !character->IsSeenBy(msg->PlayerID))
            return;
        state->RecordVnpcTalk(base->BaseID, character->Nickname.ID);
        character->CountTalk();
        if (character->Offer.Kind != BAR_OFFER_RUMOR)
        {
            StartRoomCharacterScripts(state);
            return;
        }
        state->AddRumor((unsigned int)character->Offer.Rumor->IDs[0]);
        pub::Controller::RumorHeardMessage rumorMsg;
        rumorMsg.PlayerID = msg->PlayerID;
        rumorMsg.Role = character->Role.Data;
        unsigned int const noController = 0;
        pub::Controller::_SendMessage(noController, pub::Controller::Message::RUMOR_HEARD, &rumorMsg);
        OnRumorTold(state, character);
    }

    // Starts the mission of a vendor offer for the player's group. False, with a reason for the
    // player, when the group cannot take it.
    bool StartVendorMission(BaseVendorOffer const& offer, CContentPlayerState* state,
                            pub::Controller::MissionResponseMessage const& response,
                            FmtStr* outReason)
    {
        if (state->GetGroupLiveMission() != 0)
        {
            outReason->BeginMadLib(ALREADY_ON_MISSION_STRID);
            return false;
        }
        int code = 0;
        if (!offer.Data.Loader->CanAccept(offer.Data.Mission, outReason, &code))
            return false;

        unsigned int const controller = pub::Controller::Create(
            "content.dll", offer.Data.Type.Data, offer.Data.Mission,
            pub::Controller::ABOVE_NORMAL);
        IDString noVnpc;
        noVnpc.Clear();
        state->JoinMissionAsGroup(controller, NO_BASE_ID, &noVnpc, false, 0);
        pub::Controller::MissionResponseMessage forward = response;
        pub::Controller::_SendMessage(controller, pub::Controller::Message::MISSION_RESPONSE, &forward);
        return true;
    }

    // False when the player has left the base before the answer arrived.
    bool AcceptVendorOffer(pub::Controller::MissionResponseMessage const& response,
                           CContentPlayerState* state)
    {
        std::map<GameClientID, BaseVisit>::iterator visit = s_BaseVisits.find(response.PlayerID);
        if (visit == s_BaseVisits.end())
            return false;
        std::list<BaseVendorOffer>& offers = visit->second.VendorOffers;
        std::list<BaseVendorOffer>::iterator const offer = std::find_if(
            offers.begin(), offers.end(), [&response](BaseVendorOffer const& candidate)
            { return candidate.OfferID == response.OfferID; });
        if (offer == offers.end())
            return true;

        FmtStr reason;
        bool const accept = StartVendorMission(*offer, state, response, &reason);
        pub::GF::MissionVendorAcceptance(offer->VendorHandle, accept, reason, response.PlayerID);
        if (accept)
        {
            // The mission belongs to its controller now.
            pub::GF::MissionVendorOfferDestroy(&offer->VendorHandle);
            offers.erase(offer);
        }
        return true;
    }

    // False when the player has left the base or the room before the answer arrived.
    bool AcceptCharacterOffer(unsigned int characterID, CContentPlayerState* state)
    {
        CContentBase* base = state->GetBaseRecord();
        if (base == nullptr)
            return false;
        BaseRoomState* room = base->FindRoomState(state->GetLocationID());
        if (room == nullptr)
            return false;
        for (BarCharacter& character : room->Characters)
        {
            if (character.CharacterID != characterID || !character.IsSeenBy(state->GetPlayerID()) ||
                !character.Offer.Accept(state, &character))
                continue;
            character.SetBehavior(NO_BASE_DB_HANDLE);
            BarOffer noOffer;
            character.SetOffer(&noOffer);
        }
        return true;
    }

    void CBaseSupport::OnMissionResponse(pub::Controller::MissionResponseMessage const* msg)
    {
        if (!msg->Accepted)
            return;
        CContentPlayerState* state = FindContentPlayerState(msg->PlayerID);
        if (state == nullptr)
            return;
        if (msg->Kind == pub::Controller::MISSION_OFFER_VENDOR && !AcceptVendorOffer(*msg, state))
            return;
        if (msg->Kind == pub::Controller::MISSION_OFFER_BAR_CHARACTER &&
            !AcceptCharacterOffer(msg->OfferID, state))
            return;
        StartRoomCharacterScripts(state);
    }

    // Retail: 0x06eb4ba0
    void CBaseSupport::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        switch (messageID)
        {
        case pub::Controller::Message::BASE_ENTER:
            OnBaseEnter(static_cast<pub::Controller::BaseMessage const*>(parms));
            break;

        case pub::Controller::Message::BASE_EXIT:
            OnBaseExit(static_cast<pub::Controller::BaseMessage const*>(parms));
            break;

        case pub::Controller::Message::GF_OBJ_SELECT:
            OnCharacterSelect(static_cast<pub::Controller::BarCharacterSelectMessage const*>(parms));
            break;

        case pub::Controller::Message::LOCATION_ENTER:
        case pub::Controller::Message::PLAYER_MISSION_CHANGED:
        {
            // Both messages start with the player id.
            GameClientID const playerID =
                static_cast<pub::Controller::LocationMessage const*>(parms)->PlayerID;
            CContentPlayerState const* state = FindContentPlayerState(playerID);
            if (state != nullptr)
                StartRoomCharacterScripts(state);
            break;
        }

        case pub::Controller::Message::MISSION_RESPONSE:
            OnMissionResponse(static_cast<pub::Controller::MissionResponseMessage const*>(parms));
            break;

        default:
            break;
        }
    }
} // namespace

// Retail: 0x06eb55c0
void __cdecl RefreshMissionVendorOffers(CContentPlayerState* state)
{
    std::map<GameClientID, BaseVisit>::iterator visit = s_BaseVisits.find(state->GetPlayerID());
    if (visit == s_BaseVisits.end())
        return;
    ClearMissionVendorOffers(&visit->second);
    BuildMissionVendorOffers(state->GetBaseRecord(), &visit->second, state);
}

IDLL* CreateBaseSupport(char const* /*Name*/, unsigned int /*ControllerID*/, void const* /*Parms*/)
{
    return new (std::nothrow) CBaseSupport();
}
