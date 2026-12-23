// An idea is a small step of a behavior: fly to a point, turn, dodge and so on. The base class and
// the small ideas are here, the others have their own headers.
//
// A behavior binds its ideas with SetContext and calls Update while it uses them.
//
// Retail: Common.dll, class BaseIdea and its subclasses.

#pragma once

#include "Common/Exports.h"
#include "Common/Csys.h"
#include "Common/Watchable.h"
#include "Common/INIReader.h"

#include <cstddef>

class SystemManager;
struct IObjRW;
class IBehaviorManager;

enum IdeaResult
{
    IDEA_RESULT_RUNNING = 0,    // not at the target yet
    IDEA_RESULT_DONE = 1,       // at the target
    IDEA_RESULT_FAILED = 2,     // the target is gone, or the throttle did not change
    IDEA_RESULT_NO_TARGET = 3,  // without a ship or a target
};

// A behavior holds its ideas by value. They are never deleted through this class.
class CBaseIdea  // retail: BaseIdea
{
public:
    CBaseIdea();

    // False if object or handle is null.
    virtual bool SetContext(IObjRW* object, SystemManager* handle, IBehaviorManager* context);

    // An IdeaResult.
    virtual int Update(float deltaTime) = 0;

    // Follows the cruise engine of the watched ship.
    virtual void SyncCruise(float deltaTime) { (void)deltaTime; }

    // Some classes have the same number.
    virtual short GetKind() const = 0;

    // Ends the maneuver and clears what Update has set.
    virtual void Commit() = 0;

    // The obstacle avoidance ignores this object.
    void PublishTargetID(unsigned int id);

    IBehaviorManager* GetContext() const { return m_Context; }

protected:
    // Turns the ship to the way out of a zone that it must avoid, with full engine throttle. False
    // if there is no such zone.
    bool SteerOutOfZone();

    IObjRW* m_Object;            // the ship
    SystemManager* m_Handle;
    IBehaviorManager* m_Context;
};

// Does nothing.
class CStopIdea : public CBaseIdea  // retail: StopIdea
{
public:
    CStopIdea();

    bool SetContext(IObjRW* object, SystemManager* handle, IBehaviorManager* context) override;

    int Update(float deltaTime) override;

    short GetKind() const override { return 2; }

    void Commit() override {}
};

// Full throttle with the afterburner.
class CAfterburnerIdea : public CBaseIdea  // retail: AfterburnerIdea
{
public:
    CAfterburnerIdea();

    int Update(float deltaTime) override;

    short GetKind() const override { return 2; }

    void Commit() override;
};

// The ship does not move.
class CIdleIdea : public CBaseIdea  // retail: IdleIdea
{
public:
    CIdleIdea();

    int Update(float deltaTime) override;

    short GetKind() const override { return 0x12; }

    void Commit() override {}
};

// 0 before the first choice.
enum DodgeDirection
{
    DODGE_DIR_LEFT = 1,
    DODGE_DIR_RIGHT = 2,
    DODGE_DIR_UP = 3,
    DODGE_DIR_DOWN = 4,
};

// Chooses a direction at random.
struct DirectionPicker
{
    DirectionPicker();

    // object can be null. Sets AlongWatchedHeading.
    void SetWatchObject(IObjRW const* object);

    void SetWeights(float left, float right, float up, float down);

    // A DodgeDirection.
    int LastDirection;
    float WeightLeft;
    float WeightRight;
    float WeightUp;
    float WeightDown;
    BaseWatcher Watcher;        // the ship to dodge or to break away from
    // Use the forward direction of the watched ship, otherwise the opposite one.
    bool AlongWatchedHeading;
};
