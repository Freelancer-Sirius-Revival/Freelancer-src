// CLaunchAction and CJumpInAction, the launch from a dock and the arrival through a jump hole.
//
// Retail: Common.dll, classes CLaunchAction and CJumpInAction.

#pragma once

#include "Common/ActionDB.h"

// CShip registers the action with ActionDB before Start, since manual launch can finish
// immediately. ActionDB deletes it when Update returns false. The AI callback borrows it.
class CLaunchAction : public IAction, public PhySys::CController, public pub::AI::CDirectiveCallback
{
public:
    CLaunchAction(IObjRW* ship, CEqObj* baseObj, int dockPortIndex);
    virtual ~CLaunchAction();

    virtual char const* GetID() const override { return "Launch"; }

    void Start();

    virtual bool Update(float dt) override;

    // Release pilot control restrictions and report the base ID to the launching ship.
    // Manual launches call this directly from Start.
    virtual void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

private:
    BaseWatcher m_ShipWatcher;
    CEqObj* m_BaseObj;
    unsigned int m_BaseType;
    int m_DockPortIndex;
    float m_LaunchElapsed;       // physics time across deceleration and coasting
    Vector m_ExitPos;            // ship origin at the end of the ring launch
    Vector m_LaunchBackAxis;     // positive Z points back into the ring
    bool m_NoDockingCamera;
    bool m_UpdateComplete;
    Matrix m_LaunchOrient;
    float m_CoastDistance;
};

// The controller moves the ship toward the arrival point with collisions disabled.
// Destruction restores collisions if the ship still exists.
class CJumpInAction : public IAction, public PhySys::CController
{
public:
    CJumpInAction(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration);
    virtual ~CJumpInAction();

    virtual char const* GetID() const override { return "JumpIn"; }
    virtual bool Update(float dt) override;

    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

private:
    BaseWatcher m_ShipWatcher;
    float m_JumpElapsed;
    float m_JumpDuration;
    float m_JumpApproachDistance;  // initial distance behind m_JumpPos
    Matrix m_JumpOrient;
    Vector m_JumpPos;
    bool m_JumpComplete;
};
