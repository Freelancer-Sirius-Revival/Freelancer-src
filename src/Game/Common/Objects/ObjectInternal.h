// Helpers of the object files, not exported.
//
// Defined in Object.cpp.

#pragma once

#include "Common/Object.h"

struct IObjDB;

// Sets the object to null in the collisions of the last step.
void PhySys_ForgetCollisions(const CObject* object);

namespace CmnCobject
{
    // The database must be connected to a system.

    unsigned GetObjectDBSystemID(const IObjDB* db);

    void CopyMatrix9(Matrix& dst, const Matrix& src);

    // [Cargo] external_equipment_uses_hold of decomp_extended.ini: external equipment takes hold
    // space, too. Defined in Ship.cpp.
    extern bool g_ExternalEquipmentUsesHold;
}
