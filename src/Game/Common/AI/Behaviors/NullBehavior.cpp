// The Null behavior (type 0): the no-op placeholder used when a ship has no behavior to run.
//
// The class is declared in NullBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class NullBehavior.

#include "NullBehavior.h"

CNullBehavior::CNullBehavior(int typeID)
    : CBehavior(typeID)
{
    // The field values are CBehavior's own: m_Readiness = BEHAVIOR_READINESS_NOT_READY,
    // m_UpdateResult = BEHAVIOR_UPDATE_RUNNING, the rest zero.
}

// No own cleanup.
CNullBehavior::~CNullBehavior()
{
}

// Unconditionally succeeds and touches nothing, unlike every sibling.
// Retail: 0x062d76a0
bool CNullBehavior::SetContext(IObjRW* /*owner*/, IBehaviorManager* /*manager*/,
                               SystemManager* /*sys*/)
{
    return true;
}

// Nothing to do: always finished.
int CNullBehavior::Update()
{
    return BEHAVIOR_UPDATE_FINISHED;
}
