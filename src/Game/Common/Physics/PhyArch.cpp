// PhyArch::LoadSurfaces reads the collision surfaces of an archetype from its .sur file.
//
// Retail: Common.dll, Common\PhyArch.cpp.

#include "Common/PhyArch.h"

#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "DACOM/CallDacomStricmp.h"

#include <map>
#include <new>
#include <stdio.h>
#include <string.h>
#include <utility>
#include <vector>

#include "ivp_utility/ivp_malloc.h"
#include "ivp_collision/ivp_compact_surface.h"

// Types and helpers local to this file.
namespace
{
    const float SUR_VERSION = 2.0f;
    constexpr unsigned long SUR_TAG_LENGTH = 4;
    // IVP needs this alignment.
    constexpr unsigned SURFACE_ALIGNMENT = 0x10;

    typedef std::map<unsigned, PhyArch::Part> PartMap;

    // The upper 24 bits are the size in bytes.
    unsigned PhyArch_SurfaceByteSize(IVP_Compact_Surface const* surface)
    {
        int const sizeAndFlags = (int)surface->max_deviation_and_size;
        return (unsigned)(sizeAndFlags >> 8);
    }

    int PhyArch_Read(IFileSystem* filesys, void* buffer, unsigned long size, unsigned long* got)
    {
        return filesys->Read(0, buffer, size, got, 0);
    }

    void PhyArch_Release(IFileSystem* filesys)
    {
        if (filesys != nullptr)
            filesys->Release();
    }
} // namespace

// Retail: 0x0627f9b0
PhyArch::Part::Part()
    : NotFixed(1)
    , Surface(nullptr)
{
}

// Copies the surface.
// Retail: 0x0626c600
PhyArch::Part::Part(Part const& other)
    : NotFixed(other.NotFixed)
    , Surface(nullptr)
    , ExtentsMin(other.ExtentsMin)
    , ExtentsMax(other.ExtentsMax)
    , HardpointIDs(other.HardpointIDs)
{
    if (other.Surface != nullptr)
    {
        unsigned const size = PhyArch_SurfaceByteSize(other.Surface);
        Surface = static_cast<IVP_Compact_Surface*>(ivp_malloc_aligned(size, SURFACE_ALIGNMENT));
        memcpy(Surface, other.Surface, size);
    }
}

// Retail: 0x0627f9d0
PhyArch::Part::~Part()
{
    if (Surface != nullptr)
        ivp_free_aligned(Surface);
}

// Copies the surface.
// Retail: 0x0627fa90
PhyArch::Part& PhyArch::Part::operator=(Part const& other)
{
    if (this == &other)
        return *this;

    if (Surface != nullptr)
    {
        ivp_free_aligned(Surface);
        Surface = nullptr;
    }

    NotFixed = other.NotFixed;
    ExtentsMin = other.ExtentsMin;
    ExtentsMax = other.ExtentsMax;

    HardpointIDs = other.HardpointIDs;

    if (other.Surface != nullptr)
    {
        unsigned const size = PhyArch_SurfaceByteSize(other.Surface);
        IVP_Compact_Surface* const copy = static_cast<IVP_Compact_Surface*>(ivp_malloc_aligned(size, SURFACE_ALIGNMENT));
        memcpy(copy, other.Surface, size);
        Surface = copy;
    }
    return *this;
}

// Retail: 0x0627fa30
void PhyArch::Part::Clear()
{
    NotFixed = 1;
    if (Surface != nullptr)
    {
        ivp_free_aligned(Surface);
        Surface = nullptr;
    }
    ExtentsMin = {0.0f, 0.0f, 0.0f};
    ExtentsMax = {0.0f, 0.0f, 0.0f};
    HardpointIDs.clear();
}

// Helpers local to this file.
namespace
{
    void ReadHardpointIDs(IFileSystem* filesys, std::vector<unsigned>& outIDs, int& hardpointCount, unsigned long& got)
    {
        // Each id once.
        PhyArch_Read(filesys, &hardpointCount, sizeof(hardpointCount), &got);
        for (int index = 0; index < hardpointCount; ++index)
        {
            unsigned hardpointID = 0;  // for a read that fails
            PhyArch_Read(filesys, &hardpointID, sizeof(hardpointID), &got);
            std::vector<unsigned>::iterator found = outIDs.begin();
            for (; found != outIDs.end(); ++found)
            {
                if (*found == hardpointID)
                    break;
            }
            if (found == outIDs.end())
                outIDs.insert(outIDs.end(), hardpointID);
        }
    }

    bool ReadParts(IFileSystem* filesys, char const* surPath, PartMap& parts)
    {
        unsigned long got = 0;
        char tag[SUR_TAG_LENGTH + 1];
        float version = 1.0f;
        int readResult = PhyArch_Read(filesys, tag, SUR_TAG_LENGTH, &got);
        if (readResult == 0 || got != SUR_TAG_LENGTH)
            return false;
        tag[SUR_TAG_LENGTH] = '\0';
        if (CallDacomStricmp(tag, "vers") == 0)
        {
            readResult = PhyArch_Read(filesys, &version, sizeof(version), &got);
            if (readResult == 0 || got != sizeof(version))
                return false;
        }

        if (version != SUR_VERSION)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s uses old format, must be rebuilt to version %f.  Non-ignorable.",
                  __FILE__, __LINE__, surPath, (double)SUR_VERSION);
            return false;
        }

        // The reads below are not tested. After one that fails, the variable keeps its last value.
        unsigned partID = 0;
        int chunkCount = 0;
        unsigned surfaceSize = 0;
        int hardpointCount = 0;
        char chunkTag[SUR_TAG_LENGTH + 1] = {};

        for (;;)
        {
            // The end of the file.
            readResult = PhyArch_Read(filesys, &partID, sizeof(partID), &got);
            if (readResult == 0 || got != sizeof(partID))
                return true;

            std::pair<PartMap::iterator, bool> const inserted = parts.insert(PartMap::value_type(partID, PhyArch::Part()));
            PhyArch::Part& current = inserted.first->second;
            if (!inserted.second)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error reading %s. Duplicate part ids: %u. Second used.",
                      __FILE__, __LINE__, surPath, partID);
                current.Clear();
            }

            PhyArch_Read(filesys, &chunkCount, sizeof(chunkCount), &got);
            for (int chunk = 0; chunk < chunkCount; ++chunk)
            {
                PhyArch_Read(filesys, chunkTag, SUR_TAG_LENGTH, &got);
                chunkTag[SUR_TAG_LENGTH] = '\0';

                if (CallDacomStricmp(chunkTag, "surf") == 0)
                {
                    unsigned long surfGot = 0;
                    PhyArch_Read(filesys, &surfaceSize, sizeof(surfaceSize), &surfGot);
                    IVP_Compact_Surface* const surfaceBlock =
                        static_cast<IVP_Compact_Surface*>(ivp_malloc_aligned(surfaceSize, SURFACE_ALIGNMENT));
                    PhyArch_Read(filesys, surfaceBlock, surfaceSize, &surfGot);
                    // The last surface of a part counts.
                    if (current.Surface != nullptr)
                        ivp_free_aligned(current.Surface);
                    current.Surface = surfaceBlock;
                }
                else if (CallDacomStricmp(chunkTag, "exts") == 0)
                {
                    PhyArch_Read(filesys, &current.ExtentsMin, sizeof(current.ExtentsMin), &got);
                    PhyArch_Read(filesys, &current.ExtentsMax, sizeof(current.ExtentsMax), &got);
                }
                else if (CallDacomStricmp(chunkTag, "!fxd") == 0)
                {
                    current.NotFixed = 0;
                }
                else if (CallDacomStricmp(chunkTag, "hpid") == 0)
                {
                    ReadHardpointIDs(filesys, current.HardpointIDs, hardpointCount, got);
                }
                else
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: File(%s) Part(%u) contains unrecognized info type. Aborting.",
                          __FILE__, __LINE__, surPath, partID);
                    return false;
                }
            }
        }
    }
} // namespace

// The second part with an id replaces the first. After an error the parts read before it stay.
// Retail: 0x0627fc80
bool __cdecl PhyArch::LoadSurfaces(char const* surPath, std::map<unsigned int, Part>& parts)
{
    FileSystemDesc desc;
    desc.Init(surPath, "FileSystem");
    desc.Implementation = "DOS";
    IFileSystem* filesys = nullptr;
    if (DALib::g_DataFileSystem->CreateInstance(&desc, reinterpret_cast<void**>(&filesys)) != 0)
    {
        PhyArch_Release(filesys);
        return false;
    }

    bool const complete = ReadParts(filesys, surPath, parts);
    PhyArch_Release(filesys);
    return complete;
}
