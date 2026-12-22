// The petal database: the mesh and further names of the objects in rooms, by category and nickname.
// See docs/re/common.md (Petal).
//
// Retail: Common.dll, Common\PetalDB.cpp.

#pragma once

#include "Exports.h"

#include <map>
#include <string>
#include <vector>

// The [ObjectTable] keys "room", "cart" and "prop" fill three of the categories. GetCategory takes
// the names "Room", "Spaceship", "Solar", "Asteroid", "Equipment", "Equipment Cart" and "Prop", in
// this case.

enum PetalCategory : int
{
    PETAL_CATEGORY_ROOM = 0,
    PETAL_CATEGORY_SPACESHIP = 1,
    PETAL_CATEGORY_SOLAR = 2,
    PETAL_CATEGORY_ASTEROID = 3,
    PETAL_CATEGORY_EQUIPMENT = 4,
    PETAL_CATEGORY_EQUIPMENT_CART = 5,
    PETAL_CATEGORY_PROP = 6,
    PETAL_CATEGORY_COUNT = 7,
    // An unknown name.
    PETAL_CATEGORY_NONE = -1,
};

class COMMON_API PetalInterfaceDatabase
{
public:
    PetalInterfaceDatabase();
    ~PetalInterfaceDatabase();

    void LoadFromINI(char const* relPath);  // retail: load_from_ini
    void Destroy();  // retail: destroy

    static PetalCategory __cdecl GetCategory(char const* name);  // retail: get_category
    // The StringCache owns the strings of Extras.
    struct PetalRecord  // retail: petal_record
    {
        unsigned NicknameID;
        std::string Mesh;
        std::vector<char const*> Extras;
    };

    // retail: find_record
    PetalRecord const* FindRecord(PetalCategory category, unsigned long nicknameID) const;

private:
    // retail: add_record
    void AddRecord(PetalCategory category, char const* nickname, char const* mesh,
                   char** extraNames, int extraCount);

    std::map<unsigned, PetalRecord> m_Categories[PETAL_CATEGORY_COUNT];
};

COMMON_API void __cdecl PetalDBLoad(char const* relPath);  // retail: PetalDB_load
COMMON_API void __cdecl PetalDBDestroy();  // retail: PetalDB_destroy
COMMON_API PetalInterfaceDatabase const* __cdecl PetalDBGet();  // retail: PetalDB_get
