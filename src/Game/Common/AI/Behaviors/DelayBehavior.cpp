// The Delay behavior: waits a set time, then reports that the directive is finished.
//
// The class is declared in DelayBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DelayBehavior.

#include "DelayBehavior.h"
#include "Common/PathfindManager.h"

// Constants local to this file.
namespace
{
    // The elapsed time once the delay has completed: far below zero, so that it does not
    // complete again.
    constexpr float COMPLETED_DELAY_ELAPSED = -1e8f;
} // namespace

// Retail: 0x062d0a10
CDelayBehavior::CDelayBehavior(int typeID)
    : CBehavior(typeID)
    , m_Idle()
    , m_DelayDuration(0.0f)
    , m_DelayElapsed(0.0f)
{
}

// No cleanup of its own.
// Retail: 0x062c7090
CDelayBehavior::~CDelayBehavior()
{
}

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
void CDelayBehavior::ResetTickState()
{
    CBehavior::OnEngage();
    m_DelayElapsed = 0.0f;
}

// Retail: 0x062cd5e0
void CDelayBehavior::Disengage()
{
    m_Idle.Commit();     // does nothing
    CBehavior::OnDisengage();
}

// Retail: 0x062ce3c0
int CDelayBehavior::SetModeFromFlags()
{
    BehaviorReadiness const mode = (m_Disabled != 0) ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
    m_Readiness = mode;
    return mode;
}

// After reporting completion, push the timer far below zero and continue idling.
// Retail: 0x062d0ae0
int CDelayBehavior::Update()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return m_UpdateResult;
    }

    m_Idle.Update(m_DeltaTime);   // result discarded

    // The unrounded x87 sum is compared; strictly greater.
    double const sum = (double)m_DelayElapsed + m_DeltaTime;
    m_DelayElapsed = (float)sum;
    if (sum > m_DelayDuration)
    {
        m_DelayElapsed = COMPLETED_DELAY_ELAPSED;

        // BEHAVIOR_DELAY is this behavior's own index in the m_BehaviorDispatchTable.
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DELAY, pub::AI::DIRECTIVE_RESULT_COMPLETED);
    }

    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return m_UpdateResult;
}

// Applying the order also sets the elapsed time. Engaging it starts the clock at zero.
// Retail: 0x062d0b40
bool CDelayBehavior::ApplyDirective(pub::AI::CDirectiveDelayOp const* op)
{
    float value = op->DelaySeconds;

    m_DelayDuration = value;
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_DelayElapsed = value; // the same value goes to both fields

    return true;
}


