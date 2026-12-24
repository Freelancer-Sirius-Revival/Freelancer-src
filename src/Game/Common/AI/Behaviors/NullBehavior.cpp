// The behavior of a ship that has none.
//
// Declared in NullBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class NullBehavior.

#include "NullBehavior.h"

// Retail: 0x062d76a0
bool CNullBehavior::SetContext(IObjRW* /*owner*/, IBehaviorManager* /*manager*/,
                               SystemManager* /*sys*/)
{
    return true;
}
