// IObjDB, the objects of a star system.
//
// Retail: Common.dll, interface IObjDB.

#pragma once

#include "Exports.h"
#include "FLIDMaker.h"

struct IObjRW;
struct ISpatialPartition;
namespace Universe { struct ISystem; }

// The state of a walk with GetNext. Node and List belong to the implementation.
struct ObjDBCursor
{
    explicit ObjDBCursor(unsigned typeMask)
        : Node(nullptr)
        , List(nullptr)
        , Mask(typeMask)
    {
    }

    void* Node;
    void* List;
    unsigned Mask; // the ObjectTypes to visit
};

// The client and the server have their own implementations.
struct IObjDB
{
    // Null at the end.
    virtual IObjRW* __thiscall GetNext(ObjDBCursor* cursor) = 0;

    // Null if there is no such object.
    virtual IObjRW* __thiscall FindByID(WorldObjectID const* objectID) = 0;

    virtual Universe::ISystem* __thiscall GetZoneDB() const = 0;

    // The spatial partition of the solars. Null for other types.
    virtual ISpatialPartition* __thiscall GetBucket(unsigned typeMask) const
    {
        (void)typeMask;
        return nullptr;
    }
};

class INIReader;

// The vibe of a solar by its nickname, or NO_VIBE_ID.
namespace SolarReps
{
    COMMON_API int __cdecl FindSolarRep(IDString const& id);
}

namespace Reputation
{
    namespace SolarReps
    {
        // Creates the vibes of the [Object] sections of a system file. It must run before the
        // objects are read. Resets the reader.
        void __cdecl LoadObjectVibesFromSystemINI(INIReader& reader);
    }
}
