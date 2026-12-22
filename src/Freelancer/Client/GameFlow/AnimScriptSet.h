// The named-script table a CRoomObject keeps for its DALib::g_Anim script: the script names of a
// mesh and their durations.
//
// CRoomRuntime and CObjectProp each hold one; the mesh loader fills it from the .cmp's own
// file system.
//
// Retail: freelancer.exe, no source path string of its own.

#pragma once

#include "EngBase/IEngineInstance.h"

#include <string>
#include <vector>

// No script handle.
constexpr unsigned long ANIM_SCRIPT_NONE = 0xffffffff;
// No playback handle.
constexpr unsigned long ANIM_PLAYBACK_NONE = 0xffffffff;

// The names and durations of one animation script, which it owns.
struct AnimScriptSet
{
    struct NamedScript
    {
        std::string Name;
        float Duration;
    };

    AnimScriptSet();
    // Destroy.
    ~AnimScriptSet();
    AnimScriptSet(AnimScriptSet const&) = delete;
    AnimScriptSet& operator=(AnimScriptSet const&) = delete;

    std::vector<NamedScript> Scripts;
    unsigned long Script;      // the script handle, ANIM_SCRIPT_NONE = none

    // Drops the names and closes the script.
    void Destroy();
    // The index of the name equal to name (strcmp), or -1.
    int Find(char const* name) const;
    // Takes newScript and lists its names and their durations. Returns the number of names.
    int Load(unsigned long newScript);
    // Plays the script's name at index on root (PlayScript).
    unsigned long Play(InstanceIndex root, int index);
};

// Stops the playback *playback, destroys it and sets it to ANIM_PLAYBACK_NONE. Nothing when it
// is already ANIM_PLAYBACK_NONE.
void AnimScriptSetStopPlayback(unsigned long* playback);
