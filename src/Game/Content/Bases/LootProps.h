// Loot properties (missions\lootprops.ini): [mLootProps] for the cargo and equipment of a
// destroyed ship, [PhantomLoot] for goods it did not carry.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"

#include <vector>

class INIReader;

// One [mLootProps] section.
struct FLootProps
{
    IDString Nickname{};
    float DropChance = 0.0f;                                  // 0 to 1
    // drop_properties values 1 to 5. (worth - MinWorth) / WorthPerUnit + BonusCount items can
    // drop, at most MaxCandidates and at most the items present. Each drops with DropChance, up
    // to MaxDrops. A WorthPerUnit of 0 counts all items.
    int MinWorth = 0;                                         // below it nothing drops
    int WorthPerUnit = 0;
    int BonusCount = 0;
    int MaxCandidates = 0;
    int MaxDrops = 0;
};

// One [PhantomLoot] section.
struct PhantomLoot
{
    IDString Nickname{};
    int ToughnessMin = 0;                                     // "toughness_range"
    int ToughnessMax = 0;                                     // INT_MAX for -1
    float PercentChance = 0.0f;                               // 0 to 1
    int NumToDropMin = 0;                                     // "num_to_drop"
    int NumToDropMax = 0;
};

void __cdecl LoadLootProps(INIReader* reader);
void __cdecl LoadPhantomLoot(INIReader* reader);

// "default_commodity", or null.
FLootProps* __cdecl FindDefaultCommodityLootProps();
// "default_equipment", or null.
FLootProps* __cdecl FindDefaultEquipmentLootProps();
// Null for an unknown nickname.
FLootProps* __cdecl FindLootProps(TradeGoodID goodID);

// Appends every [PhantomLoot] whose toughness range holds toughness, both ends included.
void __cdecl CollectPhantomLoot(int toughness, std::vector<const PhantomLoot*>* out);
