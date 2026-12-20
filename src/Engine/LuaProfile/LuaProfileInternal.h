// Private component names, registration constants and open section handles.
//
// The ABI that other modules see is src/include/LuaProfile/LuaProfile.h; the implementation is in
// LuaProfile.cpp.
//
// Retail: luaprofile.dll.

#pragma once

#include "LuaProfile/LuaProfile.h"

static const unsigned long AGG_DESC_SIZE = sizeof(AggregatedComponentDesc);
static const unsigned int REGISTER_PRIORITY = 0x40000000;

static const char COMPONENT_NAME[] = "ILua";
static const unsigned int IID_COMPONENT_FACTORY_BYTES = 23;

static const char INNER_ILUA[] = "ILua";
static const char INNER_PROFILE_PARSER[] = "IProfileParser";
static const char INNER_AGGREGATE[] = "IAggregateComponent";

static_assert(sizeof(IID_IComponentFactory) == IID_COMPONENT_FACTORY_BYTES, "cmpsb ECX=0x17");
static_assert(sizeof(COMPONENT_NAME) == 5, "ILua + NUL");

// No Lua reference; lua_ref gives this value for nil.
static const int NO_LUA_REF = -1;

struct SectionHandle
{
    SectionHandle* Next;
    int LuaRef;  // NO_LUA_REF for globals, otherwise an unlocked reference to a table.
};
