// The statistics of an item for the dealers.
//
// Retail: freelancer.exe.

#pragma once

#include "Common/IDTypes.h"
#include "Common/RenderDisplayList.h"

namespace Archetype
{
    struct CEquipmentArchetype;
}

// The class text of the item's hp_type in hardpoint_types.ini, without brackets; 0 for none and
// for munitions, whose hp_type only tells torpedoes. The original derives a number from the type.
int EquipmentClassIDs(const Archetype::CEquipmentArchetype& equip);

// Labels and values can be built separately for two columns.
void BuildDealerEquipmentStatText(RenderDisplayList& outRdl, GameArchetypeID archID, bool emitLabels,
                                  bool emitValues);
