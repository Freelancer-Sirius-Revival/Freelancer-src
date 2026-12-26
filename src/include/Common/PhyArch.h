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
        Part();
        // Copies the surface.
        Part(const Part& other);
        ~Part();
        Part& operator=(const Part& other);
        void Clear();  // retail: clear

        // 0 for a part with '!fxd'.
        unsigned char NotFixed;
        // Owned. From the 'surf' chunk.
        IVP_Compact_Surface* Surface;
        // From the 'exts' chunk, zero without one.
        Vector ExtentsMin{0.0f, 0.0f, 0.0f};
        Vector ExtentsMax{0.0f, 0.0f, 0.0f};
        std::vector<unsigned> HardpointIDs;
    };

    COMMON_API bool __cdecl LoadSurfaces(const char* surPath, std::map<unsigned int, Part>& parts);

    // A small pyramid.
    COMMON_API const Part* __cdecl GetDefaultPart();

}
