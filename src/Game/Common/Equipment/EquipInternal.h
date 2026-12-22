// Shared by the equipment files, not exported.

#pragma once

#include "Common/Equip.h"
#include "Common/Object.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/CallDacomStricmp.h"

namespace CmnCequip
{
    const unsigned ATTACHED_EQUIP_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER |
                                         EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD | EQUIP_TYPE_SHIELD_GEN |
                                         EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK;

    // The joint to the parent. Null without a parent. The engine owns it.
    inline EngineJointBlock const* InstanceRelative(long instance)
    {
        return DALib::g_Engine->GetInstanceRelative(instance);
    }
}
