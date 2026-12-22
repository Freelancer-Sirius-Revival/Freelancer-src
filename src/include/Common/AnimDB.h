// AnimDB, the animations that Common.dll advances in every frame.
//
// The scripts are registered by their playback id and run until they end or Rem is called. A
// channel is registered for one frame only.
//
// Retail: Common.dll, namespace AnimDB.

#pragma once

#include "Exports.h"

namespace AnimDB
{

// A joint that moves itself in Tick.
struct CVChannel  // retail: VChannel
{
    virtual void Tick(float dt) = 0;
    virtual int GetID() const = 0;     // -1 without an instance
};

COMMON_API void __cdecl Add(int playbackID);
COMMON_API void __cdecl Add(CVChannel* chan);
COMMON_API void __cdecl Rem(int playbackID);
COMMON_API void __cdecl Rem(CVChannel const* chan);
COMMON_API unsigned int __cdecl Count();
COMMON_API void __cdecl Update(float dt);

} // namespace AnimDB
