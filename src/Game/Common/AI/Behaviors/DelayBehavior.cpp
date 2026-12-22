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

// Retail: 0x062d0a10
CDelayBehavior::CDelayBehavior()
    : CBehavior()
    , m_Idle()
    , m_DelayDuration(0.0f)
    , m_DelayElapsed(0.0f)
{
}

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
    CBehavior::OnDisengage();
}

// Retail: 0x062ce3c0
int CDelayBehavior::SetModeFromFlags()
{
    BehaviorReadiness const mode = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
    return mode;
}

// Retail: 0x062d0ae0
int CDelayBehavior::Update()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return m_UpdateResult;
    }

    m_Idle.Update(m_DeltaTime);

    double const sum = (double)m_DelayElapsed + m_DeltaTime;
    m_DelayElapsed = (float)sum;
    if (sum > m_DelayDuration)
    {
        m_DelayElapsed = COMPLETED_DELAY_ELAPSED;

        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DELAY, pub::AI::DIRECTIVE_RESULT_COMPLETED);
    }

    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return m_UpdateResult;
}

// OnEngage sets m_DelayElapsed to 0 afterwards.
// Retail: 0x062d0b40
bool CDelayBehavior::ApplyDirective(pub::AI::CDirectiveDelayOp const* op)
{
    float value = op->DelaySeconds;

    m_DelayDuration = value;
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_DelayElapsed = value;

    return true;
}
