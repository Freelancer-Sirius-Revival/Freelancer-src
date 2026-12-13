// LuaProfile exposes ILua and shares IProfileParser with DACOM's INI parser.
// FLuaTaggedValue carries arguments and results for ILua only.
//
// Retail: luaprofile.dll.

#pragma once

#include "DACOM/DACOM.h"


// Tags 5, 6 and 9 select FloatValue, Number and String. Only the active payload is defined.
struct FLuaTaggedValue
{
    unsigned int Tag;
    unsigned int Unused;
    union
    {
        char* String;
        unsigned int UInt;
        int IntValue;
        float FloatValue;
        double Number;
        __int64 LongLong;
    } Payload;
};

// InvokeGlobal calls a Lua global by name. The caller owns the returned string copy.
struct ILua : IDAComponent
{
    virtual Genresult DACOM_API InvokeGlobal(const char* name, FLuaTaggedValue* outValue,
                                             int argc, FLuaTaggedValue* const* argv) = 0;
};

typedef int(DACOM_API* SectionEnumCallback)(void* parser, const char* name, void* context);

// LoadFile and EnumerateSections apply to both INI sections and Lua global tables.
struct IProfileParser : IDAComponent
{
    // The only flags value OpenSection answers; any other gives null.
    enum : unsigned int
    {
        OPEN_SECTION_FLAGS = 3
    };

    virtual Genresult DACOM_API LoadFile(const char* path, unsigned int flags) = 0;
    virtual int DACOM_API EnumerateSections(SectionEnumCallback callback, void* context) = 0;
    virtual void* DACOM_API OpenSection(const char* name, unsigned int flags) = 0;
    virtual int DACOM_API CloseSection(void* handle) = 0;
    virtual int DACOM_API ReadLine(void* handle, int index, char* buffer,
                                   unsigned int bufferSize) = 0;
    virtual int DACOM_API GetString(void* handle, const char* key, char* buffer,
                                    unsigned int bufferSize) = 0;
};
