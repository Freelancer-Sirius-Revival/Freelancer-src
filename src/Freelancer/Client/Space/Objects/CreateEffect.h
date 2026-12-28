// Effects of the notify handlers of ships and solars.
//
// Retail: freelancer.exe, Client\space\createeffect.h.

#pragma once

#include "Common/Graphics/EffectArch.h"

class CClientGameobj;
class Transform;

// Starts arch at pose on the part engineIndex, only with the game option EFFECTS. The effect
// stays in the effect list of go.
void CreateEffectOnGameobj(CClientGameobj* go, EffectArch* arch, long engineIndex,
                           Transform const* pose);
