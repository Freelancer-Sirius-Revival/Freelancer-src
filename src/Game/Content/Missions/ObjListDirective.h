// The abstract base of the [ObjList] directive objects, kept in the NPC ship's directive list.
//
// CreateObjListDirective builds the derived classes into CContentShipBase's directive list.
// The derived classes are in MissionObjList.h; only this base is here because
// CContentShipBase calls its virtual functions.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentRef.h"
#include "Common/FixedString.h"

#include <cstdio>
#include <list>

class INIReader;
class CContentShipBase;

// Act_SetPriority and the SetPriority directive share these script values.
// Script NORMAL passes 1 to SetPriority, which the AI reads as DIR_PRI_LOW.
enum ScriptPriority
{
    SCRIPT_PRIORITY_ALWAYS_EXECUTE = 0,   // ALWAYS_EXECUTE
    SCRIPT_PRIORITY_NORMAL = 1           // NORMAL
};

// The directive types of CreateObjListDirective, named after the [ObjList] keys LoadObjList
// maps to them. OBJLIST_TRACTOR_BEAM has no key (only the patrol guide creates it); the two
// values below it make nothing.
enum ObjListDirectiveType
{
    OBJLIST_UNKNOWN = -1,
    OBJLIST_AVOIDANCE = 0x0,                  // "Avoidance"
    OBJLIST_DELAY = 0x1,                      // "Delay"
    OBJLIST_IDLE = 0x2,                       // "Idle"
    OBJLIST_GOTO_SHIP = 0x3,                  // "GotoShip"
    OBJLIST_GOTO_SPLINE = 0x4,                // "GotoSpline"
    OBJLIST_GOTO_VEC = 0x5,                   // "GotoVec"
    OBJLIST_TRAIL = 0x6,                      // "Trail"
    OBJLIST_FOLLOW = 0x7,                     // "Follow"
    OBJLIST_GUIDE = 0x8,                      // "Guide"
    OBJLIST_GUIDE_SHIP = 0x9,                 // "GuideShip"
    OBJLIST_FACE = 0xa,                       // "Face"
    OBJLIST_SET_LIFE_TIME = 0xb,              // "SetLifeTime"
    OBJLIST_SET_PRIORITY = 0xc,               // "SetPriority"
    OBJLIST_STAY_IN_RANGE = 0xd,              // "StayInRange"
    OBJLIST_STAY_OUT_OF_RANGE = 0xe,          // "StayOutOfRange"
    OBJLIST_MAKE_NEW_FORMATION = 0xf,         // "MakeNewFormation"
    OBJLIST_FOLLOW_PLAYER = 0x10,             // "FollowPlayer"
    OBJLIST_BREAK_FORMATION = 0x11,           // "BreakFormation"
    OBJLIST_CANCEL_OBJECTIVE = 0x12,          // "CancelObjective"
    OBJLIST_DOCK = 0x13,                      // "Dock"
    OBJLIST_INSTANT_TRADELANE = 0x14,         // "InstantTradelane"
    OBJLIST_LAUNCH = 0x15,                    // "Launch"
    OBJLIST_WAIT_FOR_PLAYER_MANEUVER = 0x16,  // "WaitForPlayerManeuver"
    OBJLIST_TRACTOR_BEAM = 0x19,              // CObjListTractorBeam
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

    // false = finished at once (the ship advances to the next one).
    virtual bool Execute(CContentShipBase* ship) = 0;

    virtual void Parse(INIReader* reader)
    {
        (void)reader;
    }

    virtual ObjListDirectiveType GetType() = 0;

    // Writes the directive's ini line back.
    virtual void Save(FILE* file)
    {
        if (m_Name.Length != 0)
            fprintf(file, "%s\n", m_Name.Data);
    }

    // The text the mission fails with when the player does not follow the ship while this is
    // its first directive (GUIDE_NOT_FOLLOWED, CContentNpcShip::OnCommLineDone). The goto,
    // follow and guide directives give their own.
    virtual int GetFailTextID() const
    {
        return DEFAULT_FAIL_TEXT_ID;
    }
};

// A list of [ObjList] directives holding one reference on each element. Used by the mission
// ship slot, the [ObjList] map, the guides' directive lists and CContentShipBase's directive
// queue. Lives here rather than in MissionObject.h so that
// ContentShipBase.h can hold one.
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
    std::list<CObjListDirective*>::iterator it = Items.begin();
    for (; it != Items.end(); ++it)
        (*it)->AddRef();
}

// Only the list copy skips a self-assignment; Clear runs first, so a = a releases and drops
// every directive.
inline MissionDirectiveList& MissionDirectiveList::operator=(MissionDirectiveList const& other)
{
    Clear();
    Items = other.Items;
    std::list<CObjListDirective*>::iterator it = Items.begin();
    for (; it != Items.end(); ++it)
        (*it)->AddRef();
    return *this;
}

inline MissionDirectiveList::~MissionDirectiveList()
{
    Clear();
}

inline void MissionDirectiveList::Clear()
{
    std::list<CObjListDirective*>::iterator it = Items.begin();
    for (; it != Items.end(); ++it)
        (*it)->Release();
    Items.clear();
}
