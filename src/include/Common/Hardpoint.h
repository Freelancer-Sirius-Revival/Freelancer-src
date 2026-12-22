// Finds the hardpoints of an engine instance and its parts by name, and lists them all.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "EngBase/HardpointInfo.h"
#include "EngBase/IEngineInstance.h"
#include "Csys.h"

#include <string>
#include <vector>

// outHandle receives the part that has the hardpoint.

COMMON_API bool __cdecl FindHardpoint(long handle, char const* name, long& outHandle);
// In the space of the part that has the hardpoint.
// retail: FindHardpoint_OS
COMMON_API bool __cdecl FindHardpointOS(long handle, char const* name, long& outHandle,
                                         HardpointInfo& outInfo);
// In the space of handle.
// retail: FindHardpoint_PS
COMMON_API bool __cdecl FindHardpointPS(long handle, char const* name, long& outHandle,
                                         HardpointInfo& outInfo);
// From the space of handle to world space.
COMMON_API void __cdecl HardpointToWorld(long handle, HardpointInfo& info);

// FindName found nothing.
constexpr int NO_HARDPOINT = -1;

class COMMON_API CHardpointSummary  // retail: HardpointSummary
{
public:
    CHardpointSummary();
    virtual ~CHardpointSummary();

    void Clear();  // retail: destroy
    int AnalyzeInstance(long instance);  // retail: analyze_instance
    // Keeps the names and frames.
    void ExpireInstance();  // retail: expire_instance

    int GetCount() const;  // retail: get_count
    char const* GetName(int index) const;  // retail: get_name
    HardpointInfo const& GetInfo(int index) const;  // retail: get_info
    long GetInstance(int index) const;  // retail: get_instance
    // Without case. Of several hardpoints with one name the last counts.
    int FindName(char const* name) const;  // retail: find_name
    long FindNameInstance(char const* name) const;  // retail: find_name_instance
    HardpointInfo const* GetInfoByName(char const* name) const;  // retail: get_info_by_name

private:
    struct Entry
    {
        std::string Name;
        HardpointInfo Info;
        long Instance;      // the part that has the hardpoint
    };

    struct FillContext;
    // retail: fill_hardpoints_callback
    static void __cdecl FillHardpointsCallback(long instance, void* context);
    // retail: hardpoint_callback2
    static void __cdecl FillHardpointNameCallback(char const* name, void* context);

    std::vector<Entry> m_Entries;
};
