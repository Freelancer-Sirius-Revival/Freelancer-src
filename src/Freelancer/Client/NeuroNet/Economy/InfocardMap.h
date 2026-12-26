// The table of interface\InfocardMap.ini: a second text for an info card and the base sections that
// the card shows.
//
// Retail: freelancer.exe.

#pragma once

// [InfocardMapTable] has lines "map = ids_info, second ids, equipment, commodities, ships". The
// last three are 0 or 1; the default is 1.

#include <map>

struct InfocardMapEntry
{
    // Shown with visit flag 2.
    int ExtraIDs = 0;
    // Needs visit flag 8.
    bool ShowEquipment = true;
    // Needs visit flag 4.
    bool ShowCommodities = true;
    // Needs visit flag 0x10.
    bool ShowShips = true;
};

struct InfocardMap
{
    void Load();

    std::map<unsigned, InfocardMapEntry> Entries;
};

void InfocardMapCreate();
void InfocardMapDestroy();
// Null without an entry. The entry stays valid until InfocardMapDestroy.
const InfocardMapEntry* InfocardMapFind(unsigned key);
