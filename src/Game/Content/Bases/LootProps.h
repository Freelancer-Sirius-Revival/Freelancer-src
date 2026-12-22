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
    IDString Nickname;
    float DropChance;                                        // 0 to 1
    // drop_properties values 1 to 5. (worth - MinWorth) / WorthPerUnit + BonusCount items can
    // drop, at most MaxCandidates and at most the items present. Each drops with DropChance, up
    // to MaxDrops. A WorthPerUnit of 0 counts all items.
    int MinWorth;                                             // below it nothing drops
    int WorthPerUnit;
    int BonusCount;
    int MaxCandidates;
    int MaxDrops;
};

// One [PhantomLoot] section.
struct PhantomLoot
{
    IDString Nickname;
    int ToughnessMin;                                        // "toughness_range"
    int ToughnessMax;                                         // INT_MAX for -1
    float PercentChance;                                      // 0 to 1
    int NumToDropMin;                                         // "num_to_drop"
    int NumToDropMax;
};

void __cdecl LoadLootProps(INIReader* reader);
void __cdecl LoadPhantomLoot(INIReader* reader);

// "default_commodity", or null.
FLootProps* __cdecl FindDefaultCommodityLootProps();
// "default_equipment", or null.
FLootProps* __cdecl FindDefaultEquipmentLootProps();
// Null for an unknown nickname.
FLootProps* __cdecl FindLootProps(unsigned int const* nickname);

// Appends every [PhantomLoot] whose toughness range holds *toughness, both ends included.
void __cdecl CollectPhantomLoot(int const* toughness, std::vector<PhantomLoot const*>* out);
