// The levels of detail (LOD) of the archetypes: the ranges of the [LOD] sections and the
// level_of_detail option.
//
// Retail: freelancer.exe, Client\cmn\ArchLod.cpp.

#pragma once

#include <vector>

class INIReader;

namespace Archetype
{
    static int const MAX_LOD_RANGES = 8;

    // Marks the end of the ranges.
    static float const LOD_RANGES_END = -1.0f;

    // No range is known.
    static float const NO_LOD_PICK = -1.0f;

    // The ranges of one part of a model. ObjCRC is the CRC of the part's name, 0 for all parts.
    struct LODRangeSet
    {
        float Ranges[MAX_LOD_RANGES + 1] = {LOD_RANGES_END};  // ends with LOD_RANGES_END
        unsigned ObjCRC = 0;
        int MinSpecLOD = 1;
    };

    // The ranges of a model. The first set that fits a part counts.
    using LODRangeList = std::vector<LODRangeSet>;

    // Reads LODranges and MinSpecLOD into the first set; false for another key. LODranges creates
    // the set. MinSpecLOD before it is ignored.
    bool ReadLODValue(INIReader* reader, LODRangeList& list);

    // Puts the set of one [LOD] section at the front of the list.
    void ApplyLODSection(LODRangeList& list, INIReader* reader);

    // The level_of_detail option: with mute, the first levels (MinSpecLOD) are not used; scale
    // multiplies the ranges.
    void SetArchLODGlobals(bool mute, float scale);
    // Returns mute. outScale can be null.
    bool GetArchLODGlobals(float* outScale);

    // Give the ranges to the renderer. The list has at least one set. blendSource replaces the
    // ranges of every set when it is not
    // null. Returns the farthest range, or NO_LOD_PICK without a model.
    float ComputeLODPick(long engineIndex, LODRangeList& list, float const* blendSource,
                         bool solarOrShip);
}
