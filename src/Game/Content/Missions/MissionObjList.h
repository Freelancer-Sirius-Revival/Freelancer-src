// The [ObjList] directives: the commands a mission ini or a guide gives an NPC ship (goto,
// dock, formation, ...), one class per [ObjList] key. The ship runs them one after the other
// through Execute; a directive whose object does not exist is finished at once.
//
// Retail: Content.dll.

#pragma once

#include "ObjListDirective.h"
#include "Common/PubAI.h"
#include "Common/FixedString.h"

#include <list>
#include <vector>

class INIReader;
class CContentShipBase;
struct Formation;

// False, with *out null, for a type without a class.
bool __cdecl CreateObjListDirective(ObjListDirectiveType type, CObjListDirective** out);

// Appends a new directive for every directive key; the list holds one reference on each.
// *outNickname is the id of the "nickname" key.
void __cdecl LoadObjList(INIReader* reader, std::list<CObjListDirective*>* list,
                         unsigned int* outNickname);

// "Avoidance": turns collision avoidance on or off for the ship and its formation mates.
class CObjListAvoidance : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;
    void SetAvoidance(bool avoid);

private:
    pub::AI::CSetFlagParams m_Op;
};

// "Delay": the ship waits a number of seconds.
class CObjListDelay : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;
    void SetDelay(float seconds);

    pub::AI::CDirectiveDelayOp Op;
};

// "Idle": the ship idles.
class CObjListIdle : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    ObjListDirectiveType GetType() override;

private:
    pub::AI::CDirectiveIdleOp m_Op;
};

// "GotoShip": the ship flies to an object.
class CObjListGotoShip : public CObjListDirective
{
public:
    CObjListGotoShip();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;
    // Goes to the object *targetID without flying through it.
    void SetTarget(unsigned int const* targetID, float range, float maxSpeed);

    int GetFailTextID() const override { return m_FailTextID; }

    pub::AI::CDirectiveGotoOp Op;
private:
    // The mission fails with this text when the player does not follow the ship;
    // DEFAULT_FAIL_TEXT_ID stands for the default text.
    int m_FailTextID = 0;
    FixedString<0x30> m_TargetName;
    FixedString<0x30> m_ObjectName;
};

// "GotoSpline": the ship flies along a spline of four points.
class CObjListGotoSpline : public CObjListDirective
{
public:
    CObjListGotoSpline();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

    int GetFailTextID() const override { return m_FailTextID; }

private:
    pub::AI::CDirectiveGotoOp m_Op;
    int m_FailTextID = 0;
    FixedString<0x30> m_ObjectName;
};

// "GotoVec": the ship flies to a point.
class CObjListGotoVec : public CObjListDirective
{
public:
    CObjListGotoVec();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;
    // Goes to the point without flying through it. The object becomes the tether object when
    // the id is set.
    void SetDestination(Vector const* destination, float range, float maxSpeed,
                        unsigned int objectID, bool noCruise, bool cruise);

    int GetFailTextID() const override { return m_FailTextID; }

    pub::AI::CDirectiveGotoOp Op;
private:
    int m_FailTextID = 0;
    FixedString<0x30> m_ObjectName;
};

// "Trail": the ship trails a target at a distance.
class CObjListTrail : public CObjListDirective
{
public:
    CObjListTrail();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;
    void SetTarget(unsigned int const* targetID, float distance);

    void SetOpPriority(uint32_t priority) { m_Op.Priority = priority; }

private:
    pub::AI::CDirectiveTrailOp m_Op;
    FixedString<0x30> m_TargetName;
};

// "Follow": the ship follows a target at an offset.
class CObjListFollow : public CObjListDirective
{
public:
    CObjListFollow();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

    int GetFailTextID() const override { return m_FailTextID; }

private:
    int m_FailTextID = 0;
    FixedString<0x30> m_TargetName;
    pub::AI::CDirectiveFollowOp m_Op;
};

// "Guide": the ship leads a target to a point while the target follows it.
class CObjListGuide : public CObjListDirective
{
public:
    CObjListGuide();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;
    void SetGuide(unsigned int const* targetID, Vector const* followOffset,
                  Vector const* destination, float range, bool noCruise, bool cruise,
                  bool startFollowing, bool flyThrough);

    void SetOpPriority(uint32_t priority) { m_Op.Priority = priority; }
    int GetFailTextID() const override { return m_FailTextID; }

private:
    pub::AI::CDirectiveGuideOp m_Op;
    int m_FailTextID = DEFAULT_FAIL_TEXT_ID;
    FixedString<0x30> m_TargetName;                        // the ship that follows
};

// "GuideShip": the ship leads a target to an object while the target follows it.
class CObjListGuideShip : public CObjListDirective
{
public:
    CObjListGuideShip();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

    int GetFailTextID() const override { return m_FailTextID; }

private:
    pub::AI::CDirectiveGuideOp m_Op;
    int m_FailTextID = DEFAULT_FAIL_TEXT_ID;
    FixedString<0x30> m_ObjectName;                        // the destination
    FixedString<0x30> m_TargetName;                        // the ship that follows
};

// "Face": the ship turns to face an object or a point.
class CObjListFace : public CObjListDirective
{
public:
    CObjListFace();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

private:
    pub::AI::CDirectiveFaceOp m_Op;
    FixedString<0x30> m_TargetName;
};

// "SetLifeTime": sets the lifetime of the ship and its formation mates.
class CObjListSetLifeTime : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

private:
    int m_LifeTime = 0;
};

// "SetPriority": sets the ship's directive priority.
class CObjListSetPriority : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

private:
    ScriptPriority m_Priority = SCRIPT_PRIORITY_ALWAYS_EXECUTE;
};

// "StayInRange" and "StayOutOfRange": keep the ship and its formation mates inside or outside a
// box, a sphere, or a sphere around a named object.
class CObjListStayInRange : public CObjListDirective
{
public:
    CObjListStayInRange();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;
    // The ship stays inside the sphere.
    void SetSphere(Vector const* center, float radius);

private:
    pub::AI::CSetZoneBehaviorParams m_Op;
    FixedString<0x30> m_ObjectName;
};

class CObjListStayOutOfRange : public CObjListDirective
{
public:
    CObjListStayOutOfRange();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

private:
    pub::AI::CSetZoneBehaviorParams m_Op;
    FixedString<0x30> m_ObjectName;
};

// "MakeNewFormation": forms a formation of the ship and the named ships.
class CObjListMakeNewFormation : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

private:
    Formation* m_Formation = nullptr;
    std::vector<FixedString<0x30>> m_MemberNames;
    bool m_AddFollowers = false;
};

// "FollowPlayer": the named ships follow the ship at the offsets of their formation slots.
class CObjListFollowPlayer : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

private:
    Formation* m_Formation = nullptr;
    std::vector<FixedString<0x30>> m_MemberNames;
};

// "BreakFormation": the ship leaves its formation.
class CObjListBreakFormation : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    ObjListDirectiveType GetType() override;
};

// "CancelObjective": cancels the ship's directives, or takes it out of its formation.
class CObjListCancelObjective : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    ObjListDirectiveType GetType() override;
};

// "Dock": the ship docks with an object.
class CObjListDock : public CObjListDirective
{
public:
    CObjListDock();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;
    void SetTarget(unsigned int const* dockObjectID, unsigned int const* nextRingID);

    pub::AI::CDirectiveDockOp Op;
private:
    FixedString<0x30> m_ObjectName;
};

// "InstantTradelane": puts the ship into a trade lane at once.
class CObjListInstantTradelane : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    // Returns OBJLIST_DOCK.
    ObjListDirectiveType GetType() override;
    void SetLane(unsigned int const* tradeLaneID, float offset,
                 unsigned int const* nextRingID);


    pub::AI::CDirectiveInstantTradelaneOp Op;
};

// "Launch": the ship launches from a dock object.
class CObjListLaunch : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;
    void SetLaunch(unsigned int const* launchObjectID, int dockIndex, TerminalType terminalType);

    void SetOpPriority(uint32_t priority) { m_Op.Priority = priority; }

private:
    pub::AI::CDirectiveLaunchOp m_Op;
};

// "WaitForPlayerManeuver": the ship waits until the player flies in its formation.
class CObjListWaitForPlayerManeuver : public CObjListDirective
{
public:
    CObjListWaitForPlayerManeuver();
    bool Execute(CContentShipBase* ship) override;
    void Parse(INIReader* reader) override;
    ObjListDirectiveType GetType() override;

private:
    pub::AI::CDirectiveWaitForPlayerManeuverOp m_Op;
    char m_BehaviorName[0x20];
};

// A tractor beam on one target. No [ObjList] key creates it.
class CObjListTractorBeam : public CObjListDirective
{
public:
    bool Execute(CContentShipBase* ship) override;
    ObjListDirectiveType GetType() override;
    void SetTarget(unsigned int targetID, bool param2);

    void SetOpPriority(uint32_t priority) { m_Op.Priority = priority; }

private:
    pub::AI::CDirectiveTractorBeamOp m_Op;
};
