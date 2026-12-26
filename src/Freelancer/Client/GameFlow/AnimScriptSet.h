// The scripts of a mesh's animation file, with their names and durations.
//
// Retail: freelancer.exe, no source path string of its own.

#pragma once

#include "EngBase/IEngineInstance.h"

#include <string>
#include <vector>

constexpr unsigned long ANIM_SCRIPT_NONE = 0xffffffff;
constexpr unsigned long ANIM_PLAYBACK_NONE = 0xffffffff;

// Owns the animation file it is given.
struct AnimScriptSet
{
    struct NamedScript
    {
        std::string Name;
        float Duration;
    };

    AnimScriptSet();
    ~AnimScriptSet();
    AnimScriptSet(const AnimScriptSet&) = delete;
    AnimScriptSet& operator=(const AnimScriptSet&) = delete;

    std::vector<NamedScript> Scripts;
    unsigned long Script;      // ANIM_SCRIPT_NONE = none

    void Destroy();
    // The index of name (with regard to case), or -1.
    int Find(const char* name) const;
    // Takes over newScript. Returns the number of names.
    int Load(unsigned long newScript);
    // Returns the playback handle.
    unsigned long Play(InstanceIndex root, int index);
};

void AnimScriptSetStopPlayback(unsigned long* playback);
