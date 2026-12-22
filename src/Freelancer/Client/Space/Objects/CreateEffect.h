// Private to ClientShipGameobj.cpp and ClientSolarGameobj.cpp: the createeffect.h sequence
// the notify handlers share. Defined in ClientShipGameobj.cpp.
//
// Retail: freelancer.exe, Client\space\createeffect.h.

#pragma once

#include "Common/Graphics/VisEffectArch.h"  // EffectArch (a member by value)

class CClientGameobj;
class Transform;

// The createeffect.h sequence the notify handlers share (the ship's Notify once, the solar's
// three times). Only with EFFECTS on. The archetype is not AddRef'd; on success the companion
// is copied into go's effect list -- its arch entry keeps the address of the stack archetype
// passed in. The local companion is cleared either way.
void CreateEffectOnGameobj(CClientGameobj* go, EffectArch* arch, long engineIndex,
                           Transform const* pose);
