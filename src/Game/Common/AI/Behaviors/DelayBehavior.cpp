// Waits for some time, then reports that the directive is done.
//
// Declared in DelayBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DelayBehavior.

#include "DelayBehavior.h"
#include "Common/PathfindManager.h"

// Constants local to this file.
namespace
{
    // So low that the delay does not end a second time.
    constexpr float COMPLETED_DELAY_ELAPSED = -1e8f;
} // namespace

// Retail: 0x062d0a70
bool CDelayBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (ok)
    {
        m_Idle.SetContext(m_OwnerContext, m_SysMgr, manager);
        m_DelayDuration = 0.0f;
        m_DelayElapsed = 0.0f;
    }
    return ok;
}

// Retail: 0x062d0ac0
void CDelayBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_DelayElapsed = 0.0f;
}

// Retail: 0x062d0ae0
BehaviorUpdateResult CDelayBehavior::OnUpdate()
{
    if (m_OwnerContext == nullptr)
        return BEHAVIOR_UPDATE_ABORTED;

    m_Idle.Update(m_DeltaTime);

    double const sum = (double)m_DelayElapsed + m_DeltaTime;
    m_DelayElapsed = (float)sum;
    if (sum > m_DelayDuration)
    {
        m_DelayElapsed = COMPLETED_DELAY_ELAPSED;

        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DELAY, pub::AI::DIRECTIVE_RESULT_COMPLETED);
    }

    return BEHAVIOR_UPDATE_RUNNING;
}

// OnEngage sets m_DelayElapsed to 0 afterwards.
// Retail: 0x062d0b40
bool CDelayBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    auto const* const op = static_cast<pub::AI::CDirectiveDelayOp const*>(directiveOp);
    m_DelayDuration = op->DelaySeconds;
    m_DelayElapsed = op->DelaySeconds;
    return true;
}
