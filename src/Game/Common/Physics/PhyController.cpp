// PhySys::CController, the base of the game's physics controllers.
//
// Retail: Common.dll, class PhySys::Controller.

#include "PhySysInternal.h"
#include "Decomp/TextOrEmpty.h"

using namespace CmnPhySys;

// Retail: 0x06285b50
PhySys::CController::CController()
{
}

// Retail: 0x06285b90
PhySys::CController::~CController()
{
    UnRegister(this);
}

// After the loss of one core the controller leaves all others, too.
// Retail: 0x06285c30
void PhySys::CController::core_is_going_to_be_deleted_event(IVP_Core* core)
{
    (void)core;
    UnRegister(this);
}

// Retail: 0x06285c80
IVP_CONTROLLER_PRIORITY PhySys::CController::get_controller_priority()
{
    return IVP_CP_MOTION;
}

// Retail: 0x0632e7a0
IVP_U_Vector<IVP_Core>* PhySys::CController::get_associated_controlled_cores()
{
    return &m_Cores;
}

// Retail: 0x06285c90
void PhySys::CController::Wakeup()
{
    if (m_Cores.n_elems != 0)
        IVP_Controller_Wake_Or_Refresh_Associated_Sim_Unit(this);
}

// An object without a body gets no controller.
// Retail: 0x06285cb0
void __cdecl PhySys::CController::Register(CController* ctrl, CObject* object)
{
    if (object->BodyPtr == nullptr)
    {
        const Archetype::CRootArchetype* const arch = object->GetArchetype();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: An object of archetype 0x%08x (%s) has no physics body; its "
              "controller is not attached\n",
              __FILE__, __LINE__, (unsigned int)arch->GetID(), TextOrEmpty(arch->DAArchetype.Value));
        return;
    }

    IVP_Core* const core = object->BodyPtr->core;
    ctrl->m_Cores.Add(core);

    IVP_Environment* const* const holder = &core->Environment->controller_manager->environment;
    IVP_Controller_Reconcile_Associated_Cores(holder, ctrl);

    IVP_Controller_Wake_Or_Refresh_Associated_Sim_Unit(ctrl);
}

// The core can go before the owner of the controller. The list is then empty, so that the second
// call does nothing.
// Retail: 0x06285d10
void __cdecl PhySys::CController::UnRegister(CController* ctrl)
{
    if (ctrl->m_Cores.n_elems != 0)
    {
        IVP_Controller_Detach_From_All_Cores(ctrl, 1);
        ctrl->m_Cores.Clear();
    }
}

// Only for the first core.
// Retail: 0x06285d60
void PhySys::CController::Push(const Vector& force, float dt)
{
    IVP_Core* const core = m_Cores.elems[0];
    const Vector copy = force;
    core->push_core_linear(&copy, dt);
}

// Only for the first core.
// Retail: 0x06285da0
void PhySys::CController::Rotate(const Vector& torque, float dt)
{
    IVP_Core* const core = m_Cores.elems[0];
    const Vector copy = torque;
    core->push_core_angular_ws(&copy, dt);
}
