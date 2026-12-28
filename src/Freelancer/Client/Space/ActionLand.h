// The actions of a ship that lands on a dock (CClientShipGameobj::RequestLand) or jumps out of
// the system (BeginJumpOut). Each is also a controller of the ship's physics.
//
// Retail: freelancer.exe, Client\space\ship.cpp.

#pragma once

#include "Common/Equip.h"
#include "Common/ActionDB.h"
#include "Common/Csys.h"
#include "Common/PhySys.h"
#include "X86Math/X86Math.h"

class CClientGameobj;
class CClientShipGameobj;
struct CEqObj;

struct CAction_Land : public IAction, public PhySys::CController
{
public:
    CAction_Land(CClientShipGameobj* shipGameobj, CEqObj const* dock);
    ~CAction_Land() override;

    char const* GetID() const override;
    // Always returns true, so the action stays in the list.
    bool Update(float dt) override;

protected:
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

private:
    CClientGameobj* m_Gameobj;
    UniverseBaseID m_BaseID = NO_BASE_ID; // the base to land on
    float m_Elapsed = 0.0f;
    float m_Speed = 0.0f;        // the speed of the ship at the start
    bool m_NoDockingCamera = true; // the dock's archetype has no docking camera
    Matrix m_Orient = {};        // into the dock
};

// Moves the ship to the jump-out hardpoint of the gate. The way grows with the square of the
// time.
struct CAction_JumpOut : public IAction, public PhySys::CController
{
public:
    // duration is the JumpOutTime of the jump effect. gateType is 0 without a gate.
    CAction_JumpOut(CClientShipGameobj* ship, float duration, unsigned gateType);
    ~CAction_JumpOut() override;

    char const* GetID() const override;
    bool Update(float dt) override;

protected:
    void do_simulation_controller(IVP_Event_Sim* eventSim,
                                  IVP_U_Vector<IVP_Core>* coreList) override;

private:
    unsigned m_GateType;              // with OBJ_JUMP_HOLE the ship keeps its orientation
    float m_Elapsed = 0.0f;
    float m_Duration;
    CClientShipGameobj* m_Ship;
    Quaternion m_StartRotation = {};
    Vector m_StartPosition = {};
    Quaternion m_EndRotation = {};   // the gate hardpoint, or the ship without a jump effect
    Vector m_EndPosition = {};
    bool m_Done = false;
};
