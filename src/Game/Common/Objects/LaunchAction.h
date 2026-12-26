// CLaunchAction and CJumpInAction, the launch from a dock and the arrival through a jump hole.
//
// Retail: Common.dll, classes CLaunchAction and CJumpInAction.

#pragma once

#include "Common/ActionDB.h"

// ActionDB owns the action and deletes it when Update returns false; the AI only borrows the
// callback. ActionDB must have it before Start, because a manual launch can end there.
class CLaunchAction : public IAction, public PhySys::CController, public pub::AI::CDirectiveCallback
{
public:
    CLaunchAction(const IObjRW* ship, const CEqObj* baseObj, int dockPortIndex);
    virtual ~CLaunchAction();

    virtual const char* GetID() const override { return "Launch"; }

    // baseObj is the object of the constructor.
    void Start(const CEqObj& baseObj);

    virtual bool Update(float dt) override;

    // Gives control back to the pilot. A manual launch calls it from Start.
    virtual void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

private:
    BaseWatcher m_ShipWatcher;
    unsigned int m_BaseObjID;    // the launch can last longer than the object
    unsigned int m_BaseType;
    int m_DockPortIndex;
    float m_LaunchElapsed;       // seconds of physics time
    Vector m_ExitPos;            // of the ship's origin
    Vector m_LaunchBackAxis;     // points back into the ring
    bool m_NoDockingCamera;
    bool m_UpdateComplete;
    Matrix m_LaunchOrient;
    float m_CoastDistance;
};

// Collisions are off until the action is deleted.
class CJumpInAction : public IAction, public PhySys::CController
{
public:
    CJumpInAction(const IObjRW* jumpObj, const Vector& pos, const Matrix& orient, float duration);
    virtual ~CJumpInAction();

    virtual const char* GetID() const override { return "JumpIn"; }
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
