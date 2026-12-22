// The behavior of a ship that has none.
//
// Declared in NullBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class NullBehavior.

#include "NullBehavior.h"

CNullBehavior::CNullBehavior()
    : CBehavior()
{
}

CNullBehavior::~CNullBehavior()
{
}

// Retail: 0x062d76a0
bool CNullBehavior::SetContext(IObjRW* /*owner*/, IBehaviorManager* /*manager*/,
                               SystemManager* /*sys*/)
{
    return true;
}

int CNullBehavior::Update()
{
    return BEHAVIOR_UPDATE_FINISHED;
}
