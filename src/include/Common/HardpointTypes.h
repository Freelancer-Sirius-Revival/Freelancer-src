// The hardpoint types of ships and equipment, and the display of hardpoints with several types,
// read from hardpoint_types.ini.
//
// Implemented in Archetypes/HardpointTypes.cpp.
//
// Not in the original.

#pragma once

#include "Exports.h"

#include <map>
#include <set>
#include <vector>

// The inventory page that shows a hardpoint. The commodity page has no hardpoints.
enum HardpointFilter
{
    HARDPOINT_FILTER_WEAPONS,
    HARDPOINT_FILTER_EQUIPMENT,
    HARDPOINT_FILTER_AMMO,
    HARDPOINT_FILTER_CARGO_BAY,
};

// How the inventory shows a hardpoint.
struct HardpointDisplay
{
    HardpointFilter Filter;
    int IDsName;  // 0: the inventory hides the hardpoint
    int IDsInfo;  // description of the empty hardpoint
};

// One hp_type line of [HardpointTypes].
struct HardpointType
{
    unsigned NicknameID;  // CreateID of the key, which ignores case
    HardpointDisplay Display;
    int IDsClass;  // class text without brackets, 0: none
};

// The hp_combination lines of [HpTypeCombinedDisplay] by the nickname ids of their types.
typedef std::map<std::set<unsigned>, HardpointDisplay> HardpointCombinationMap;

COMMON_API void __cdecl HardpointTypesLoad(const char* path);
COMMON_API void __cdecl HardpointTypesDestroy();

// In file order.
COMMON_API const std::vector<HardpointType>& __cdecl HardpointTypesGet();
COMMON_API const HardpointCombinationMap& __cdecl HardpointCombinationsGet();
// Null for an unknown type.
COMMON_API const HardpointType* __cdecl HardpointTypeFind(unsigned nicknameID);
// How the inventory shows a hardpoint with these types: as the hp_combination line of exactly
// these types, else as the type that comes last in the file. Null if none of them is in the file.
COMMON_API const HardpointDisplay* __cdecl HardpointDisplayFind(const std::set<unsigned>& typeIDs);
// The list position of a hardpoint with these types: the index of the type that comes last in the
// file, -1 if none of them is in the file.
COMMON_API int __cdecl HardpointDisplayOrder(const std::set<unsigned>& typeIDs);
