// A ship flies with its cruise engine.
//
// Declared in CruiseBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class CruiseBehavior.

#include "CruiseBehavior.h"
#include "Common/SystemManager.h"

// Retail: 0x062cf3e0
bool CCruiseBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    return BindContext(owner, manager, sys);
}

// Retail: 0x062ce380
void CCruiseBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_SysMgr->Thrust.EngageCruise(true);
}

// Retail: 0x062ce3a0
void CCruiseBehavior::OnDisengage()
{
    m_SysMgr->Thrust.EngageCruise(false);
    CBehavior::OnDisengage();
}

// Retail: 0x062ce3e0
BehaviorUpdateResult CCruiseBehavior::OnUpdate()
{
    return (m_OwnerContext != nullptr) ? BEHAVIOR_UPDATE_RUNNING : BEHAVIOR_UPDATE_ABORTED;
}
