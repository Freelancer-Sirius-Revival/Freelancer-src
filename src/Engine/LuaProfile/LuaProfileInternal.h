// Declarations private to luaprofile.dll: object and descriptor sizes, component and inner
// interface names, and the aggregation descriptor layout.
//
// The ABI that other modules see is src/include/LuaProfile/LuaProfile.h; the implementation is in
// LuaProfile.cpp.
//
// Retail: luaprofile.dll.

#pragma once

#include "LuaProfile/LuaProfile.h"

static const unsigned long AGG_DESC_SIZE = 0x14;
static const unsigned int REGISTER_PRIORITY = 0x40000000;

static const char COMPONENT_NAME[] = "ILua";
static const unsigned int IID_COMPONENT_FACTORY_BYTES = 23;

static const char INNER_ILUA[] = "ILua";
static const char INNER_PROFILE_PARSER[] = "IProfileParser";
static const char INNER_AGGREGATE[] = "IAggregateComponent";

static_assert(sizeof(IID_IComponentFactory) == IID_COMPONENT_FACTORY_BYTES, "cmpsb ECX=0x17");
static_assert(sizeof(COMPONENT_NAME) == 5, "ILua + NUL");

struct SectionHandle
{
    SectionHandle* Next;
    int LuaRef;
};
