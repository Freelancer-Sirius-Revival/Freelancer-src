// The levels of detail (LOD) of the archetypes: the ranges of the [LOD] sections and the
// level_of_detail option.
//
// Retail: freelancer.exe, Client\cmn\ArchLod.cpp.

#pragma once

class INIReader;

namespace Archetype
{
    static const int MAX_LOD_RANGES = 8;

    // Marks the end of the ranges.
    static const float LOD_RANGES_END = -1.0f;

    // No range is known.
    static const float NO_LOD_PICK = -1.0f;

    // The ranges of one part of a model. ObjCRC is the CRC of the part's name, 0 for all parts.
    struct LODNode
    {
        float Ranges[MAX_LOD_RANGES + 1];  // ends with LOD_RANGES_END
        unsigned ObjCRC;
        int MinSpecLOD;
        LODNode* Next;
    };

    void FreeLODList(LODNode* head);

    // Reads LODranges and MinSpecLOD; false for another key. LODranges creates the node. MinSpecLOD
    // before it is ignored.
    bool ReadLODValue(INIReader* reader, LODNode** nodeSlot);

    // Read one [LOD] section into the list.
    void ApplyLODSection(LODNode** head, INIReader* reader);

    // The level_of_detail option: with mute, the first levels (MinSpecLOD) are not used; scale
    // multiplies the ranges.
    void SetArchLODGlobals(bool mute, float scale);
    // Returns mute. outScale can be null.
    bool GetArchLODGlobals(float* outScale);

    // Give the ranges to the renderer. blendSource replaces the ranges of every node when it is not
    // null. Returns the farthest range, or NO_LOD_PICK without a model.
    float ComputeLODPick(long engineIndex, LODNode* lodHead, const float* blendSource, bool solarOrShip);

    // Empties the list of a copy. The copy does not get the ranges of source. A list that is also
    // the one of source is not freed.
    void ResetLODChain(LODNode** slot, const LODNode* source);
}
