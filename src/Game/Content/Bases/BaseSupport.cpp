// The BaseSupport controller: news, mission vendor offers and the answers of bar characters for
// docked players; and the loader of the news table.
//
// Retail: Content.dll.

// Included first, so that the static ids are initialised before g_NewsItems and g_BaseVisits.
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

std::vector<NewsItem> g_NewsItems;

// Helpers local to this file.
namespace
{
    // Retail: 0x06eb40c0
    void __cdecl LoadNewsItemValues(INIReader* reader, NewsItem* item)
    {
        // An unknown stage name repeats the stage before it, or gives stage 0.
        StoryChapter stageValue = STORY_CHAPTER_BASE_RANK;

        while (reader->ReadValue())
        {
            if (reader->IsValue("base"))
            {
                unsigned int baseID;
                pub::GetBaseID(baseID, reader->GetValueString());
                if (std::find(item->Bases.begin(), item->Bases.end(), baseID) == item->Bases.end())
                    item->Bases.insert(item->Bases.end(), baseID);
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
                char* logo = StringAlloc(reader->GetValueString(), false);
                item->Logo.Value = logo;
                item->Desc.LogoTexture = logo;
            }
            else if (reader->IsValue("audio"))
            {
                char* audio = StringAlloc(reader->GetValueString(), false);
                item->Audio.Value = audio;
                item->Desc.AudioName = audio;
            }
        }
    }
} // namespace

// Retail: 0x06eb5f50
void NewsBroadcastDescription::Init()
{
    BaseID = 0;
    Breaking = false;
    Autoselect = false;
    Icon = 0;
    CategoryName.Reset();
    Headline.Reset();
    Text.Reset();
    LogoTexture = nullptr;
    AudioName = nullptr;
    Filter = 0;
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
            g_NewsItems.push_back(item);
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
        UnloadGenericScripts();
    }

    // Restarts the scripts of every character in the player's room.
    void StartRoomCharacterScripts(CContentPlayerState* state)
    {
        CContentBase* base = state->GetBaseRecord();
        if (base == nullptr)
            return;
        unsigned int roomID = state->GetLocationID();
        BaseRoomState* room = base->FindRoomState(&roomID);
        if (room == nullptr)
            return;
        for (BarCharacterList::iterator it = room->Characters.begin();
             it != room->Characters.end(); ++it)
            StartBarCharacterScript(it);
    }

    // The other characters of the room that offer the same rumor lose their offer.
    // Retail: 0x06eb4a00
    void __cdecl OnRumorTold(CContentPlayerState* state, BarCharacterList::iterator teller)
    {
        CContentBase* base = state->GetBaseRecord();
        unsigned int roomID = state->GetLocationID();
        BaseRoomState* room = base->FindRoomState(&roomID);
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
        CContentBase* base = FindContentBaseInfo(&msg->BaseID);
        if (state == nullptr || base == nullptr)
            return;
        unsigned int shipID = 0;
        pub::Player::GetShipID(msg->PlayerID, shipID);
        BaseVisit visit;
        if (shipID != 0)
            BuildMissionVendorOffers(base, &visit, state);
        unsigned int const baseID = base->BaseID;
        for (NewsItem& item : g_NewsItems)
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
        g_BaseVisits.insert(std::pair<unsigned int const, BaseVisit>(msg->PlayerID, visit));
    }

    void CBaseSupport::OnMissionResponse(pub::Controller::MissionResponseMessage const* msg)
    {
        if (!msg->Accepted)
            return;
        CContentPlayerState* state = FindContentPlayerState(msg->PlayerID);
        if (msg->Kind == pub::Controller::MISSION_OFFER_VENDOR)
        {
            // An answer can arrive after the player has left the base.
            std::map<unsigned int, BaseVisit>::iterator visit =
                g_BaseVisits.find(msg->PlayerID);
            if (visit == g_BaseVisits.end() || state == nullptr)
                return;
            std::list<BaseVendorOffer>& offers = visit->second.VendorOffers;
            std::list<BaseVendorOffer>::iterator offer = offers.begin();
            for (; offer != offers.end(); ++offer)
            {
                if (offer->OfferID == msg->OfferID)
                    break;
            }
            if (offer != offers.end())
            {
                FmtStr reason;
                bool accept = false;
                if (state->GetGroupLiveMission() == 0)
                {
                    int code = 0;
                    accept = offer->Data.Loader->CanAccept(offer->Data.Mission, &reason,
                                                             &code);
                    if (accept)
                    {
                        unsigned int controller = pub::Controller::Create(
                            "content.dll", offer->Data.Type.Data, offer->Data.Mission,
                            pub::Controller::ABOVE_NORMAL);
                        IDString noVnpc;
                        noVnpc.Clear();
                        state->JoinMissionAsGroup(controller, 0, &noVnpc, false, 0);
                        pub::Controller::MissionResponseMessage forward = *msg;
                        pub::Controller::_SendMessage(controller, pub::Controller::Message::MISSION_RESPONSE, &forward);
                    }
                }
                else
                {
                    reason.BeginMadLib(ALREADY_ON_MISSION_STRID);
                }
                pub::GF::MissionVendorAcceptance(offer->VendorHandle, accept, reason,
                                                 msg->PlayerID);
                if (accept)
                {
                    // The mission belongs to its controller now.
                    pub::GF::MissionVendorOfferDestroy(&offer->VendorHandle);
                    offer->Data.Loader->Release();
                    offers.erase(offer);
                }
            }
        }
        else if (msg->Kind == pub::Controller::MISSION_OFFER_BAR_CHARACTER)
        {
            // An answer can arrive after the player has left the base or the room.
            if (state == nullptr)
                return;
            CContentBase* base = state->GetBaseRecord();
            if (base == nullptr)
                return;
            unsigned int roomID = state->GetLocationID();
            BaseRoomState* room = base->FindRoomState(&roomID);
            if (room == nullptr)
                return;
            for (BarCharacterList::iterator it = room->Characters.begin();
                 it != room->Characters.end(); ++it)
            {
                if (it->CharacterID != msg->OfferID)
                    continue;
                if (it->Offer.Accept(state, &*it))
                {
                    it->SetBehavior(NO_BASE_DB_HANDLE);
                    BarOffer noOffer;
                    it->SetOffer(&noOffer);
                }
            }
        }
        if (state == nullptr)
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
        {
            pub::Controller::BaseMessage const* msg =
                static_cast<pub::Controller::BaseMessage const*>(parms);
            CContentBase* base = FindContentBaseInfo(&msg->BaseID);
            std::map<unsigned int, BaseVisit>::iterator visit = g_BaseVisits.find(msg->PlayerID);
            if (visit != g_BaseVisits.end())
            {
                for (unsigned long& handle : visit->second.NewsHandles)
                    pub::GF::NewsBroadcastDestroy(&handle);
                visit->second.NewsHandles.clear();
                ClearMissionVendorOffers(&visit->second);
                g_BaseVisits.erase(visit);
            }
            if (base == nullptr)
                break;
            base->Unload();
            break;
        }

        case pub::Controller::Message::GF_OBJ_SELECT:
        {
            pub::Controller::BarCharacterSelectMessage const* select =
                static_cast<pub::Controller::BarCharacterSelectMessage const*>(parms);
            CContentPlayerState* state = FindContentPlayerState(select->PlayerID);
            if (state == nullptr)
                break;
            CContentBase* base = state->GetBaseRecord();
            if (base == nullptr)
                break;
            BarCharacterList::iterator character;
            BaseRoomState* room = nullptr;
            if (!base->FindBarCharacter(&character, &room, select->CharacterID))
                break;
            state->RecordVnpcTalk(base->BaseID, character->Nickname.ID);
            character->CountTalk();
            if (character->Offer.Kind != BAR_OFFER_RUMOR)
            {
                StartRoomCharacterScripts(state);
                break;
            }
            state->AddRumor((unsigned int)character->Offer.Rumor->IDs[0]);
            pub::Controller::RumorHeardMessage rumorMsg;
            rumorMsg.PlayerID = select->PlayerID;
            rumorMsg.Role = character->Role.Data;
            unsigned int const noController = 0;
            pub::Controller::_SendMessage(noController, pub::Controller::Message::RUMOR_HEARD, &rumorMsg);
            OnRumorTold(state, character);
            break;
        }

        case pub::Controller::Message::LOCATION_ENTER:
        case pub::Controller::Message::PLAYER_MISSION_CHANGED:
        {
            // Both messages start with the player id.
            unsigned int const playerID =
                static_cast<pub::Controller::LocationMessage const*>(parms)->PlayerID;
            CContentPlayerState* state = FindContentPlayerState(playerID);
            if (state == nullptr)
                break;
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

std::map<unsigned int, BaseVisit> g_BaseVisits;

// Retail: 0x06eb55c0
void __cdecl RefreshMissionVendorOffers(CContentPlayerState* state)
{
    std::map<unsigned int, BaseVisit>::iterator visit = g_BaseVisits.find(state->GetPlayerID());
    if (visit == g_BaseVisits.end())
        return;
    ClearMissionVendorOffers(&visit->second);
    BuildMissionVendorOffers(state->GetBaseRecord(), &visit->second, state);
}

IDLL* CreateBaseSupport(char const* /*Name*/, unsigned int /*ControllerID*/, void const* /*Parms*/)
{
    return new (std::nothrow) CBaseSupport();
}
