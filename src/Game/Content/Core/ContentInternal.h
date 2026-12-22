// Helpers shared inside Content.dll: game time, vectors, ini files below the data path, the
// [Developer] switch of freelancer.ini and the factory functions of the controllers.
//
// Retail: Content.dll.

#pragma once

#include "Content/Content.h"
#include "Common/Archetype.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <windows.h>

// The attitude levels that mission scripts name with REP_*. At or below REP_HOSTILE_THRESHOLD the
// other side is hostile.
constexpr float REP_HOSTILE_MAXIMUM = -1.0f;
constexpr float REP_HOSTILE_THRESHOLD = -0.6f;
constexpr float REP_NEUTRAL_HOSTILE = -0.2f;
constexpr float REP_NEUTRAL = 0.0f;
constexpr float REP_NEUTRAL_FRIENDLY = 0.2f;
constexpr float REP_FRIEND_THRESHOLD = 0.6f;
constexpr float REP_FRIEND_MAXIMUM = 1.0f;

// No attitude: an unknown REP_* name, or an object without a reputation.
constexpr float NO_ATTITUDE = -2.0f;

extern HMODULE g_ContentModule;

// The next id for a timer or a message handler.
extern unsigned int g_ContentNextUniqueID;

// The sum of the GameSupport heartbeats, in seconds.
double __cdecl GetContentGameTime();

// -1.0 when one of the times is not set (-1.0).
double __cdecl GetContentTimeDistance(double const* a, double const* b);

class Vector;

Vector __cdecl SubtractVectors(Vector const& a, Vector const& b);

// 1 / sqrt(value), approximately: an estimate from the bits of value and one Newton step.
double __cdecl FastReciprocalSqrt(float value);

// The message router sets its timers on this controller.
extern unsigned int g_SpaceSupportControllerID;

class CContentMessageRouter;
extern CContentMessageRouter* g_MessageRouter;

void __cdecl ContentSetGcsClampEnabled(bool enabled);
bool __cdecl ContentIsGcsClampEnabled();
void __cdecl SpacePopSetGcsClampEnabled(bool enabled);

class INIReader;

// [Developer] missions_cannot_fail of freelancer.ini, read at the first call.
bool ContentMissionsCannotFail();

// relativePath is below the data path.
bool __cdecl OpenContentDataINI(char const* relativePath, INIReader* reader);

// Reads w, x, y, z from the value index first on, not normalized. 0, 0, 0, 0 is no orientation: it
// gives 1, 0, 0, 0 and an error in the log.
Quaternion ReadQuaternion(INIReader& reader, unsigned int first);

void GetRelativeSpawnPosition(Transform const& anchor, float heading, float range, Vector& position);
// Turns out so that its positive Z axis points away from the anchor.
void __cdecl PlaceFacingAnchor(Transform const* anchor, float const* heading, float const* range,
                               Transform* out);

IDLL* CreateGameSupport(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateSpaceSupport(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateBaseSupport(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateSpacePop(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateBasePop(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateStoryLauncher(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateStory(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateDestroyMission(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateGenericMission(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission01a(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission01b(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission02(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission03(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission04(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission05(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission06(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission07(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission08(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission09(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission10(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission11(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission12(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission13(char const* name, unsigned int controllerID, void const* parms);
