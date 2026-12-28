// The NPC guides: the long-running behaviour of an NPC ship. A guide gives its ship [ObjList]
// directives and reacts to the ship's events. CreateGuide builds it from a CGuideDesc or from a
// [MetaBehavior] of a mission.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentRef.h"
#include "Missions/ObjListDirective.h"
#include "Common/PubAI.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"

#include <list>
#include <vector>

class CContentGuide;
class INIReader;
class CContentNpcShip;
struct CContentBase;
struct NNPathLeg;
struct PatrolPath;

// The guide types, named after the behavior names of the encounter files. CreateGuide has no
// guide for GUIDE_TYPE_PATROL_GUIDE.
enum GuideType
{
    GUIDE_TYPE_NONE = 0,           // the empty name
    GUIDE_TYPE_NOTHING = 1,        // also any unknown name
    GUIDE_TYPE_TRADE = 2,
    GUIDE_TYPE_PATROL_PATH = 3,
    GUIDE_TYPE_WANDER = 4,
    GUIDE_TYPE_GOTO = 5,           // MB_GOTOGUIDE
    GUIDE_TYPE_DOCK = 6,           // MB_DOCKGUIDE
    GUIDE_TYPE_PATROL_GUIDE = 7,
};

// Case-sensitive.
GuideType __cdecl ParseGuideBehavior(char const* name);

// What a guide is built from.
class CGuideDescBase : public CContentRefObject
{
public:
    GuideType Type;
    CContentNpcShip* Ship;                       // set by the constructor of the ship

    CGuideDescBase(GuideType type, CContentNpcShip* ship)
        : Type(type)
        , Ship(ship)
    {
    }
};

// Holds one reference.
using GuideDescHandle = RefHandle<CGuideDescBase>;
using ContentGuideHandle = RefHandle<CContentGuide>;

// Where and how the ships of an encounter arrive. PlaceSpawnFormation fills it. The trade lane,
// cruise and buzz values equal the ArrivalMethod; every arrival from an object is
// SPAWN_PLAN_DOCK.
enum SpawnPlanKind
{
    SPAWN_PLAN_NONE = 0,         // not placed
    SPAWN_PLAN_TRADELANE = 1,
    SPAWN_PLAN_DOCK = 2,         // launch from DockTarget
    SPAWN_PLAN_CRUISE = 7,
    SPAWN_PLAN_BUZZ = 8,
};

struct SpawnPlan
{
    SpawnPlanKind Kind = SPAWN_PLAN_NONE;
    WorldObjectID RingID = NO_OBJECT_ID;      // SPAWN_PLAN_TRADELANE: where the ships leave the lane
    WorldObjectID NextRingID = NO_OBJECT_ID;  // SPAWN_PLAN_TRADELANE: where they were heading
    WorldObjectID DockTarget = NO_OBJECT_ID;  // SPAWN_PLAN_DOCK
    // SPAWN_PLAN_CRUISE and SPAWN_PLAN_BUZZ: of the leader, and its first goal.
    Vector Position = {0.0f, 0.0f, 0.0f};
    Vector Destination = {0.0f, 0.0f, 0.0f};
    // SPAWN_PLAN_CRUISE of a patrol: the path, the point the ships fly to first, and the
    // direction along the path (1 or -1).
    PatrolPath* Path = nullptr;
    int PathEndPoint = -1;              // the point where the patrol ends
    int PathTargetPoint = -1;
    int PathDirection = 0;
};

// The description of a nothing, trade, patrol_path or wander guide.
struct CGuideDesc : public CGuideDescBase
{
    SpawnPlan Plan;
    // Points to the id of the zone in which the ship wanders; null for no limit.
    SpaceZoneID const* WanderZone = nullptr;
    // The good the ship brings to its destination and the good it takes back. They change
    // places on the way back.
    TradeGoodID TradeGood = NO_GOOD_ID;
    TradeGoodID ReturnGood = NO_GOOD_ID;
    // Where the ship comes from and where it goes, and the bases there. The bases can be null.
    WorldObjectID OriginID = NO_OBJECT_ID;
    WorldObjectID DestinationID = NO_OBJECT_ID;
    CContentBase* OriginBase = nullptr;
    CContentBase* DestinationBase = nullptr;

    CGuideDesc()
        : CGuideDescBase(GUIDE_TYPE_NONE, nullptr)
    {
    }

    CGuideDesc(GuideType type, CContentNpcShip* ship)
        : CGuideDescBase(type, ship)
    {
    }

    // The base pointers can be null; outDestinationBase is filled only together with
    // outOriginBase.
    void GetTargets(WorldObjectID* outOriginID, WorldObjectID* outDestinationID,
                    CContentBase** outOriginBase, CContentBase** outDestinationBase) const
    {
        *outOriginID = OriginID;
        *outDestinationID = DestinationID;
        if (outOriginBase == nullptr)
            return;
        *outOriginBase = OriginBase;
        if (outDestinationBase == nullptr)
            return;
        *outDestinationBase = DestinationBase;
    }

    // Also finds the bases.
    void SetTargets(WorldObjectID originID, WorldObjectID destinationID, int rep);
    // The base an object docks to. For a jump gate a random base of the next system that
    // accepts the affiliation of rep. Null for none.
    CContentBase* FindTargetBase(WorldObjectID objectID, int rep) const;
};

// One MB_GOTOGUIDE or MB_DOCKGUIDE line of a [MetaBehavior], the description of a goto or dock
// guide.
class CMetaBehavior : public CGuideDescBase
{
public:
    FixedString<0x100> Line;                         // the line as in the ini; the save writes it

    CMetaBehavior(GuideType type, CContentNpcShip* ship)
        : CGuideDescBase(type, ship)
    {
        Line.Clear();
    }

    virtual void Parse(INIReader* reader)
    {
        (void)reader;
    }
};

// "MB_GOTOGUIDE = name, x1, y1, z1, x2, y2, z2, range, start following, NORMAL or
// ALWAYS_EXECUTE". The last two values are optional.
class CMbGotoGuide : public CMetaBehavior
{
public:
    CMbGotoGuide();
    ~CMbGotoGuide() override;

    void Parse(INIReader* reader) override;

    // The priority of the guide's directives; the last value.
    ScriptPriority Priority = SCRIPT_PRIORITY_ALWAYS_EXECUTE;
    std::list<NNPathLeg> Legs;                  // path of the guide
    Vector FirstPosition = {};                   // values 1 to 3, where the target follows
    Vector Destination = {};                     // values 4 to 6, not used by a dock guide
    float Range = 0.0f;                          // value 7, of a dock guide value 5
    FixedString<0x30> TargetName;                    // value 0
    // No value of the line sets these two.
    bool Cruise = false;
    bool NoCruise = false;
    bool StartFollowing = true;               // value 8
};

// "MB_DOCKGUIDE = name, x, y, z, dock target, range".
class CMbDockGuide : public CMbGotoGuide
{
public:
    CMbDockGuide() = default;

    void Parse(INIReader* reader) override;

    WorldObjectID DockTargetID = NO_OBJECT_ID;   // value 4
};

using MissionMetaBehaviorList = std::list<RefHandle<CMetaBehavior>>;

// Appends one object per MB_GOTOGUIDE or MB_DOCKGUIDE line. *outNickname keeps its value without
// a "nickname".
void __cdecl LoadMetaBehavior(INIReader* reader, MissionMetaBehaviorList* list,
                              unsigned int* outNickname);

// The NPC ship owns its guide and sends it its events.
class CContentGuide : public CContentRefObject
{
protected:
    CContentNpcShip* m_Ship;

private:
    GuideType m_Type;

protected:
    bool m_Done = false;

public:
    explicit CContentGuide(CGuideDescBase const* desc)
        : m_Ship(desc->Ship)
        , m_Type(desc->Type)
    {
    }
    // The copy has no ship until SetShip, so that SetShip does not end the messages for the ship
    // of the original.
    CContentGuide(CContentGuide const& other)
        : CContentRefObject(other)
        , m_Ship(nullptr)
        , m_Type(other.m_Type)
        , m_Done(other.m_Done)
    {
    }

    ~CContentGuide() override = default;
    virtual CContentGuide* Clone() = 0;
    // Gives the ship its next directives. Called when the ship has none.
    virtual void Start() = 0;
    virtual void Reset() = 0;
    // The ship has finished its directives.
    virtual void OnDirectivesDone()
    {
        Start();
    }
    // A message of SpaceSupport.
    virtual void HandleEvent(pub::Controller::Message msgID, void const* parms)
    {
        (void)msgID;
        (void)parms;
    }
    virtual void SetShip(CContentNpcShip* ship)
    {
        m_Ship = ship;
    }
    bool IsDone() const
    {
        return m_Done;
    }
    GuideType GetType() const
    {
        return m_Type;
    }
    virtual void OnScanStateChange(bool scanning)
    {
        (void)scanning;
    }
    virtual bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                        Vector& outPosition, WorldObjectID& outObjectID,
                                        float& outArrivalRange)
    {
        (void)outType;
        (void)outPosition;
        (void)outObjectID;
        (void)outArrivalRange;
        return false;
    }
    virtual void GetTargets(WorldObjectID* outOriginID, WorldObjectID* outDestinationID,
                            CContentBase** outOriginBase, CContentBase** outDestinationBase)
    {
        *outDestinationID = NO_OBJECT_ID;
        *outOriginID = NO_OBJECT_ID;
        if (outOriginBase != nullptr)
            *outOriginBase = nullptr;
        if (outDestinationBase != nullptr)
            *outDestinationBase = nullptr;
    }
    // The goto and dock guides look the target up again by its name.
    virtual void RefreshTarget()
    {
    }
};

// *outGuide gets a new guide, which the caller owns. False, with *outGuide null, for a type
// without a guide.
bool __cdecl CreateGuide(CGuideDescBase const* desc, CContentGuide** outGuide);
