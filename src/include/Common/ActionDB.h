// IAction and ActionDB, the actions of a ship. The actions are in Objects/LaneAction.h and
// LaunchAction.h. Also the times and the start of a launch.
//
// Retail: Common.dll, classes IAction and ActionDB.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "PhySys.h"
#include "PubAI.h"
#include "Watchable.h"

#include <cstddef>
#include <vector>

struct CObject;
struct CEqObj;
struct CShip;
struct CSimple;
struct IObjRW;
struct IObjInspect;
class CEquip;

// An action of a ship, for example a launch.
struct COMMON_API IAction
{
    IAction();

    static void* operator new(size_t size);
    static void operator delete(void* ptr);

    virtual const char* GetID() const;  // retail: get_id

    // Called every frame. False ends and deletes the action.
    virtual bool Update(float dt) = 0;

    virtual ~IAction();

    IAction* Next;
};

// The list of the actions. It owns them.
struct COMMON_API ActionDB
{
public:
    ActionDB();
    ~ActionDB();
    ActionDB(const ActionDB&) = delete;
    ActionDB& operator=(const ActionDB&) = delete;

    // Takes over the action.
    void Add(IAction* action);  // retail: add
    void Update(float dt);  // retail: update
    // Deletes the action also if it is not in the list.
    bool Remove(IAction* action);  // retail: remove
    IAction* Find(const char* name) const;  // retail: find
    int GetActionCount() const;  // retail: get_action_count
    void Free();  // retail: free

private:
    IAction* m_Head;
    IAction* m_Tail;
};

// In seconds.
namespace LaunchActionVars
{
    extern COMMON_API const float LAUNCH_COAST_TIME;  // retail: launch_coast_time
    extern COMMON_API const float LAUNCH_DECEL_TIME;  // retail: launch_decel_time
}

// The position of a ship at the start of a launch from launchObj. shipPos and shipOrient put the
// ship on the launch point. From a docking ring the path starts 240 m behind this point; a ring
// without a docking camera puts the ship at the end of the path, 150 m ahead.
COMMON_API Vector LaunchPathStart(const CEqObj& launchObj, const Vector& shipPos,
                                  const Matrix& shipOrient);
