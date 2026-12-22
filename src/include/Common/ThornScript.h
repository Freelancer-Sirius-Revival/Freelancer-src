// Functions that read a Thorn script: its entities, their user properties and the script engine.
// Thorn.h has the layouts.
//
// Retail: Common.dll, Common\ThornScript.cpp.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "Thorn/Thorn.h"

// Common's names for the entity record of thorn.dll and its property tails.
struct ThornEntity : ThornEntitySnap
{
};

struct ThornLightProperties : ThornLightProps
{
};

// fovh, near, far, aspect.
struct ThornCameraProperties : ThornCameraProps
{
};
static_assert(sizeof(ThornCameraProperties) == 0x10, "camera tail is four floats");

// The user property key of the entity at index. Null or false without one.
COMMON_API char const* __cdecl ThornGetUserString(IScriptEngine* engine, int index, char const* key);
COMMON_API bool __cdecl ThornGetUserInt(IScriptEngine* engine, int index, char const* key,
                                        int* out);
COMMON_API bool __cdecl ThornGetUserFloat(IScriptEngine* engine, int index, char const* key,
                                          float* out);
// 0 for a mesh, 1 for a star sphere, 2 for a backdrop.
COMMON_API unsigned long __cdecl ThornGetRenderType(ThornEntity const* entity);
// Null without a path or a file. ThornScriptDestroy releases the engine.
COMMON_API IScriptEngine* __cdecl ThornScriptLoad(char const* path);
// Also sets the pointer to null.
COMMON_API void __cdecl ThornScriptDestroy(IScriptEngine** engine);
// The frame of the first character whose "actor" property is actorName, on the floor. The identity
// if there is none. Without a name any actor except "player" matches.
COMMON_API Csys __cdecl ThornScriptGetCsys(IScriptEngine* engine, char const* actorName);
