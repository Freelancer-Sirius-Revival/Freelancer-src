// The scripts of a mesh's animation file.
//
// Retail: freelancer.exe, no source path string of its own.

#include "AnimScriptSet.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

namespace
{
    // Retail: 0x00555ba0
    void __cdecl AddScriptName(char const* name, void* context)
    {
        AnimScriptSet* const set = static_cast<AnimScriptSet*>(context);
        float const duration =
            DALib::g_Anim->GetNamedDuration(reinterpret_cast<void*>(set->Script), name);
        set->Scripts.push_back({name, duration});
    }
} // namespace

// Retail: 0x00555a40
AnimScriptSet::AnimScriptSet()
    : Script(ANIM_SCRIPT_NONE)
{
}

AnimScriptSet::~AnimScriptSet()
{
    Destroy();
}

// Retail: 0x00555a90
void AnimScriptSet::Destroy()
{
    Scripts.clear();
    if (Script != ANIM_SCRIPT_NONE)
        DALib::g_Anim->CloseScript(reinterpret_cast<void*>(Script));
    Script = ANIM_SCRIPT_NONE;
}

// Retail: 0x00555b20
int AnimScriptSet::Find(char const* name) const
{
    for (size_t index = 0; index < Scripts.size(); ++index)
    {
        if (Scripts[index].Name == name)
            return (int)index;
    }
    return -1;
}

// Retail: 0x00555bf0
int AnimScriptSet::Load(unsigned long newScript)
{
    Script = newScript;
    Scripts.clear();
    if (newScript != ANIM_SCRIPT_NONE)
        DALib::g_Anim->EnumScriptNames(&AddScriptName, reinterpret_cast<void*>(newScript), this);
    return (int)Scripts.size();
}

// Retail: 0x00555c70
unsigned long AnimScriptSet::Play(InstanceIndex root, int index)
{
    return DALib::g_Anim->CreatePlayback(reinterpret_cast<void*>(Script), root, Scripts[index].Name.c_str(), nullptr,
                                         nullptr);
}

// Retail: 0x00555ca0
void AnimScriptSetStopPlayback(unsigned long* playback)
{
    if (*playback == ANIM_PLAYBACK_NONE)
        return;
    DALib::g_Anim->StopPlayback(*playback);
    DALib::g_Anim->DestroyPlayback(*playback);
    *playback = ANIM_PLAYBACK_NONE;
}
