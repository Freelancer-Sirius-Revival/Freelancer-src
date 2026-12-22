// Declarations of luaprofile.dll's own source.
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
    int LuaRef;  // NO_LUA_REF for the globals, else a reference to the table
};
