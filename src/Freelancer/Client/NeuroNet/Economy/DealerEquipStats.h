// The statistics of an item for the dealers.
//
// The branch table per equipment kind is in docs/re/dealer_equip_stats.md.
//
// Retail: freelancer.exe.

#pragma once

#include "Common/RenderDisplayList.h"

// Labels and values can be built separately for two columns.
void BuildDealerEquipmentStatText(RenderDisplayList& outRdl, unsigned archID, bool emitLabels,
                                  bool emitValues);
