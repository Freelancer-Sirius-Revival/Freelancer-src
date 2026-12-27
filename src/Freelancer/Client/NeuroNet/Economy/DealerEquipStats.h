// The statistics of an item for the dealers.
//
// Retail: freelancer.exe.

#pragma once

#include "Common/IDTypes.h"
#include "Common/RenderDisplayList.h"

// Labels and values can be built separately for two columns.
void BuildDealerEquipmentStatText(RenderDisplayList& outRdl, GameArchetypeID archID, bool emitLabels,
                                  bool emitValues);
