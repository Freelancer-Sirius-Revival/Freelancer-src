// The ship does nothing.
//
// Declared in IdleBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class IdleBehavior.

#include "IdleBehavior.h"

// Retail: 0x062cd590
bool CIdleBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    const bool ok = BindContext(owner, manager, sys);
    if (ok)
        m_Idle.SetContext(m_OwnerContext, m_SysMgr, manager);
    return ok;
}

// Retail: 0x062cd600
BehaviorUpdateResult CIdleBehavior::OnUpdate()
{
    if (m_OwnerContext == nullptr)
        return BEHAVIOR_UPDATE_ABORTED;

    m_Idle.Update(m_DeltaTime);

    return BEHAVIOR_UPDATE_RUNNING;
}
