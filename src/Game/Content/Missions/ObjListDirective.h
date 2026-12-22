// The base of the [ObjList] directives, which an NPC ship keeps in its directive list. The
// classes derived from it are in MissionObjList.h.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentRef.h"
#include "Common/FixedString.h"

#include <cstdio>
#include <list>

class INIReader;
class CContentShipBase;

// The priorities a script names. The AI reads NORMAL as DIR_PRI_LOW.
enum ScriptPriority
{
    SCRIPT_PRIORITY_ALWAYS_EXECUTE = 0,
    SCRIPT_PRIORITY_NORMAL = 1
};

// The directive types, named after the [ObjList] keys. OBJLIST_TRACTOR_BEAM has no key.
enum ObjListDirectiveType
{
    OBJLIST_UNKNOWN = -1,
    OBJLIST_AVOIDANCE = 0x0,
    OBJLIST_DELAY = 0x1,
    OBJLIST_IDLE = 0x2,
    OBJLIST_GOTO_SHIP = 0x3,
    OBJLIST_GOTO_SPLINE = 0x4,
    OBJLIST_GOTO_VEC = 0x5,
    OBJLIST_TRAIL = 0x6,
    OBJLIST_FOLLOW = 0x7,
    OBJLIST_GUIDE = 0x8,
    OBJLIST_GUIDE_SHIP = 0x9,
    OBJLIST_FACE = 0xa,
    OBJLIST_SET_LIFE_TIME = 0xb,
    OBJLIST_SET_PRIORITY = 0xc,
    OBJLIST_STAY_IN_RANGE = 0xd,
    OBJLIST_STAY_OUT_OF_RANGE = 0xe,
    OBJLIST_MAKE_NEW_FORMATION = 0xf,
    OBJLIST_FOLLOW_PLAYER = 0x10,
    OBJLIST_BREAK_FORMATION = 0x11,
    OBJLIST_CANCEL_OBJECTIVE = 0x12,
    OBJLIST_DOCK = 0x13,
    OBJLIST_INSTANT_TRADELANE = 0x14,
    OBJLIST_LAUNCH = 0x15,
    OBJLIST_WAIT_FOR_PLAYER_MANEUVER = 0x16,
    OBJLIST_TRACTOR_BEAM = 0x19,
};

// The fail text id that stands for the default failure text "You failed to follow your guide."
constexpr int DEFAULT_FAIL_TEXT_ID = 1;

// The base of every [ObjList] directive, reference-counted through CContentRefObject.
class CObjListDirective : public CContentRefObject
{
private:
    FixedString<0x100> m_Name;

public:
    CObjListDirective()
    {
        m_Name.Clear();
    }

    ~CObjListDirective() override = default;

    void SetName(char const* name) { m_Name = name; }

    // False when the directive could not start; the ship then goes on to the next one.
    virtual bool Execute(CContentShipBase* ship) = 0;

    virtual void Parse(INIReader* reader)
    {
        (void)reader;
    }

    virtual ObjListDirectiveType GetType() = 0;

    virtual void Save(FILE* file)
    {
        if (m_Name.Length != 0)
            fprintf(file, "%s\n", m_Name.Data);
    }

    // The text the mission fails with when the player does not follow the ship while this is
    // its first directive.
    virtual int GetFailTextID() const
    {
        return DEFAULT_FAIL_TEXT_ID;
    }
};

// A list of [ObjList] directives that holds one reference on each.
class MissionDirectiveList
{
public:
    MissionDirectiveList() = default;
    MissionDirectiveList(MissionDirectiveList const& other);
    MissionDirectiveList& operator=(MissionDirectiveList const& other);
    ~MissionDirectiveList();

    void Clear();

    std::list<CObjListDirective*> Items;
};

inline MissionDirectiveList::MissionDirectiveList(MissionDirectiveList const& other)
    : Items(other.Items)
{
    for (CObjListDirective* directive : Items)
        directive->AddRef();
}

// Assigning a list to itself empties it.
inline MissionDirectiveList& MissionDirectiveList::operator=(MissionDirectiveList const& other)
{
    Clear();
    Items = other.Items;
    for (CObjListDirective* directive : Items)
        directive->AddRef();
    return *this;
}

inline MissionDirectiveList::~MissionDirectiveList()
{
    Clear();
}

inline void MissionDirectiveList::Clear()
{
    for (CObjListDirective* directive : Items)
        directive->Release();
    Items.clear();
}
