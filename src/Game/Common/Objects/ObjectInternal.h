// Helpers shared by the CObject family translation units (Object.cpp,
// EngineObject.cpp, Simple.cpp, Projectile.cpp, Ship.cpp,
// Solar.cpp, Mine.cpp and Loot.cpp); internal to Common.dll, not exported.
//
// Defined in Object.cpp.

#pragma once

#include "Common/Object.h"

struct IObjDB;

namespace CmnCobject
{
    // IObjDB::GetZoneDB, then the system's GetID: the system id the InitPhysics family puts
    // in PhySys::CreateParms::SystemID.

    unsigned GetObjectDBSystemID(IObjDB* db);

    // Element-wise copy of the 3x3 rotation.
    void CopyMatrix9(Matrix& dst, Matrix const& src);

    // [Cargo] external_equipment_uses_hold of decomp_extended.ini: mounted external equipment
    // takes hold space in CShip's hold sums and in EquipDesc::GetCargoSpaceOccupied. Defined
    // in Ship.cpp.
    extern bool g_ExternalEquipmentUsesHold;
}
