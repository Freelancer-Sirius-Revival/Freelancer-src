// PhyArch: the physical parts of an archetype and the loader of .sur files.
//
// Retail: Common.dll, namespace PhyArch.

#pragma once

#include "Exports.h"

#include "INIReader.h"

#include <map>
#include <vector>

class IVP_Compact_Surface;

namespace PhyArch
{
    // A physical part of an archetype.
    struct COMMON_API Part
    {
        // The extents have no value.
        Part();
        // Copies the pointer Surface, so other must not have a surface.
        Part(const Part& other);
        ~Part();
        // Copies the surface.
        Part& operator=(const Part& other);
        void Clear();  // retail: clear

        // 0 for a part with '!fxd'.
        unsigned char NotFixed;
        // Owned. From the 'surf' chunk.
        IVP_Compact_Surface* Surface;
        Vector ExtentsMin;
        Vector ExtentsMax;
        std::vector<unsigned> HardpointIDs;
    };

    COMMON_API bool __cdecl LoadSurfaces(const char* surPath, std::map<unsigned int, Part>& parts);

    // A box with sides of length 1.
    COMMON_API const Part* __cdecl GetDefaultPart();

}
