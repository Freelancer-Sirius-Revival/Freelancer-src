// The hardpoint lookups of an engine instance: FindHardpoint and its object and parent space
// variants, HardpointToWorld, and CHardpointSummary, the enumeration of all the hardpoints of an
// instance. The record they fill, HardpointInfo, is in EngBase/HardpointInfo.h.
//
// Implemented in Objects/Hierarchy.cpp.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "EngBase/HardpointInfo.h"
#include "EngBase/IEngineInstance.h"
#include "Csys.h"

#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Hardpoint lookup.
// The shared core walks the engine instance tree: the engine turns the handle into an
// instance, the hardpoint store answers a {name, CRC32} query against it, the instance is
// released, and its children are enumerated for the recursion. On a hit the handle of the
// node it was found on comes back through outHandle.
// ---------------------------------------------------------------------------

// The search with the info discarded.
COMMON_API bool __cdecl FindHardpoint(long handle, char const* name, long& outHandle);
// Object space: the info comes back exactly as the hardpoint store holds it.
// retail: FindHardpoint_OS
COMMON_API bool __cdecl FindHardpointOS(long handle, char const* name, long& outHandle,
                                         HardpointInfo& outInfo);
// Parent space: as FindHardpointOS, then walked back up to the handle the caller asked about.
// retail: FindHardpoint_PS
COMMON_API bool __cdecl FindHardpointPS(long handle, char const* name, long& outHandle,
                                         HardpointInfo& outInfo);
// Composes the hardpoint's frame with the instance's world transform, in place.
COMMON_API void __cdecl HardpointToWorld(long handle, HardpointInfo& info);

// ---------------------------------------------------------------------------
// CHardpointSummary — runtime hardpoint enumeration from compound instances
// ---------------------------------------------------------------------------
// What CHardpointSummary::FindName answers for a name the summary does not have.
constexpr int NO_HARDPOINT = -1;

class COMMON_API CHardpointSummary  // retail: HardpointSummary
{
public:
    CHardpointSummary();
    virtual ~CHardpointSummary();

    void Clear();  // retail: destroy
    int AnalyzeInstance(long instance);  // retail: analyze_instance
    // Invalidates instance handles but keeps the names and hardpoint frames.
    void ExpireInstance();  // retail: expire_instance

    int GetCount() const;  // retail: get_count
    char const* GetName(int index) const;  // retail: get_name
    HardpointInfo const& GetInfo(int index) const;  // retail: get_info
    long GetInstance(int index) const;  // retail: get_instance
    // All three name lookups take the last case-insensitive match.
    int FindName(char const* name) const;  // retail: find_name
    long FindNameInstance(char const* name) const;  // retail: find_name_instance
    HardpointInfo const* GetInfoByName(char const* name) const;  // retail: get_info_by_name

private:
    struct Entry
    {
        std::string Name;
        HardpointInfo Info;
        long Instance;      // the part that carries the hardpoint
    };

    struct FillContext;
    // retail: fill_hardpoints_callback
    static void __cdecl FillHardpointsCallback(long instance, void* context);
    // retail: hardpoint_callback2
    static void __cdecl FillHardpointNameCallback(char const* name, void* context);

    std::vector<Entry> m_Entries;
};
