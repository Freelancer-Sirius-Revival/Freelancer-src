// The news table (missions\news.ini) and the visits of docked players with their mission vendor
// offers, kept by the BaseSupport controller.
//
// Retail: Content.dll.

#pragma once

#include "BaseDB.h"
#include "Content/Content.h"
#include "Common/Archetype.h"
#include "Common/BaseProperties.h"

#include <list>
#include <map>
#include <vector>

class INIReader;
struct CContentPlayerState;

// One [NewsItem] record of missions\news.ini.
struct NewsItem
{
    NewsItem();
    NewsItem(NewsItem const& other) = default;
    NewsItem& operator=(NewsItem const& other) = default;
    ~NewsItem();

    std::vector<unsigned int> Bases;
    StoryChapter FromStage;                                         // "rank" value 0
    StoryChapter ToStage;                                           // "rank" value 1
    CacheString Audio;                                     // owned text of Desc.AudioName
    CacheString Logo;                                      // owned text of Desc.LogoTexture
    NewsBroadcastDescription Desc;
};

extern std::vector<NewsItem> g_NewsItems;

void __cdecl LoadNewsItems(INIReader* reader);

// A mission vendor offer of a docked player. The record owns the mission and one reference on
// the loader.
struct BaseVendorOffer
{
    unsigned long VendorHandle;
    // The id the client answers with.
    unsigned int OfferID;
    BarMissionOfferData Data;
};

// What a docked player gets for the time on the base.
struct BaseVisit
{
    std::vector<unsigned long> NewsHandles;
    std::list<BaseVendorOffer> VendorOffers;
};

// By player id.
extern std::map<unsigned int, BaseVisit> g_BaseVisits;

// Builds the player's mission vendor offers again, after a bribe changed the reputation.
void __cdecl RefreshMissionVendorOffers(CContentPlayerState* state);
