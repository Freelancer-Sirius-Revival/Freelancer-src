// Helpers shared by the Equipment translation units (namespace CmnCequip); internal to
// Common.dll, not part of the exported interface.
//
// The original calls the IEngine methods directly at every site, with no validity or null
// wrappers.
//
// This header exists only in the decomp.

#pragma once

#include "Common/Equip.h"
#include "Common/Object.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/CallDacomStricmp.h"

namespace CmnCequip
{
    const char CATTACHED_EQUIP_SOURCE[] = "E:\\FL\\Scratch\\Source\\Common\\CAttachedEquip.cpp";
    const unsigned ATTACHED_EQUIP_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER |
                                         EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD | EQUIP_TYPE_SHIELD_GEN |
                                         EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK;
    const long INVALID_ENGINE_INSTANCE = -1;

    // The engine owns the joint data. An invalid instance or one without a parent returns null.
    inline EngineJointBlock const* InstanceRelative(long instance)
    {
        return DALib::g_Engine->GetInstanceRelative(instance);
    }
}
