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
    int ExtraIDs;
    // Needs visit flag 8.
    bool ShowEquipment;
    // Needs visit flag 4.
    bool ShowCommodities;
    // Needs visit flag 0x10.
    bool ShowShips;
};

struct InfocardMap
{
    void Load();

    std::map<unsigned, InfocardMapEntry> Entries;
};

extern InfocardMap* g_InfocardMap;

void InfocardMapCreate();
void InfocardMapDestroy();
// *outEntry stays valid until InfocardMapDestroy. False without an entry.
bool InfocardMapFind(unsigned key, InfocardMapEntry const** outEntry);
