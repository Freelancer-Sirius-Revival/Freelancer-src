// Private component names, registration constants and open section handles.
//
// The ABI that other modules see is src/include/LuaProfile/LuaProfile.h; the implementation is in
// LuaProfile.cpp.
//
// Retail: luaprofile.dll.

#pragma once

#include "LuaProfile/LuaProfile.h"

static const char COMPONENT_NAME[] = "ILua";

static const char INNER_ILUA[] = "ILua";
static const char INNER_PROFILE_PARSER[] = "IProfileParser";
static const char INNER_AGGREGATE[] = "IAggregateComponent";

// No Lua reference; lua_ref gives this value for nil.
static const int NO_LUA_REF = -1;

struct SectionHandle
{
    SectionHandle* Next;
    int LuaRef;  // NO_LUA_REF for globals, otherwise an unlocked reference to a table.
};
