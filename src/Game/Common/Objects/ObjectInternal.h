// Helpers of the object files, not exported.
//
// Defined in Object.cpp.

#pragma once

#include "Common/Object.h"

struct IObjDB;

namespace CmnCobject
{
    // The database must be connected to a system.

    unsigned GetObjectDBSystemID(IObjDB* db);

    void CopyMatrix9(Matrix& dst, Matrix const& src);

    // [Cargo] external_equipment_uses_hold of decomp_extended.ini: external equipment takes hold
    // space, too. Defined in Ship.cpp.
    extern bool g_ExternalEquipmentUsesHold;
}
