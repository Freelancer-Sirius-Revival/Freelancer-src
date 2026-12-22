// luaprofile.dll: ILua, which runs Lua scripts, and IProfileParser, the INI interface that DACOM's
// parser also implements.
//
// Retail: luaprofile.dll.

#pragma once

#include "DACOM/DACOM.h"


// An argument or a result of ILua. Tag 5 selects FloatValue, 6 Number and 9 String.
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

// Calls a global function. The caller frees a returned string.
struct ILua : IDAComponent
{
    virtual Genresult DACOM_API InvokeGlobal(const char* name, FLuaTaggedValue* outValue,
                                             int argc, FLuaTaggedValue* const* argv) = 0;
};

typedef int(DACOM_API* SectionEnumCallback)(void* parser, const char* name, void* context);

// A section of an INI file, or a global table of a Lua script.
struct IProfileParser : IDAComponent
{
    // The only flags that OpenSection accepts.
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
