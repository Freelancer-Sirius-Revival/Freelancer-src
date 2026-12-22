// The ILua component: a private Lua 3.2 VM exposed as a profile parser, so INI-like profile
// sections can come from Lua tables, plus a call of a Lua global by name.
//
// CFLuaObject implements ILua, IProfileParser and IAggregateComponent. Nothing creates
// "ILua" on the game path (INI loading goes through dacom's built-in parser). The ABI is
// src/include/LuaProfile/LuaProfile.h; the VM is in lua32/. See docs/re/luaprofile.md.
//
// Retail: luaprofile.dll, Src\LuaProfile\LuaProfile.cpp.

#include "LuaProfileInternal.h"
#include "DACOM/AggregatedComponent.h"
#include "DACOM/DacomComponentFactory.h"

#include <new>
#include <stddef.h>
#include <string.h>

extern "C"
{
#include "lua32/include/lua.h"
}

class CFLuaObject final : public CAggregatedComponent<CFLuaObject, ILua, IProfileParser, IAggregateComponent>
{
public:
    CFLuaObject();
    ~CFLuaObject();

    // ILua, IProfileParser and IAggregateComponent, under their names without a version.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API InvokeGlobal(const char* name, FLuaTaggedValue* outValue,
                                     int argc, FLuaTaggedValue* const* argv) override;

    Genresult DACOM_API LoadFile(const char* path, unsigned int flags) override;
    int DACOM_API EnumerateSections(SectionEnumCallback callback, void* context) override;
    void* DACOM_API OpenSection(const char* name, unsigned int flags) override;
    int DACOM_API CloseSection(void* handle) override;
    int DACOM_API ReadLine(void* handle, int index, char* buffer, unsigned int bufferSize) override;
    int DACOM_API GetString(void* handle, const char* key, char* buffer,
                            unsigned int bufferSize) override;

    Genresult DACOM_API Initialize() override;

    void OpenLuaVm();
    void CloseLuaVm();

private:
    lua_State* m_LuaState;
    SectionHandle* m_SectionList;
};

// Variables local to this file.
namespace
{
    // Return the i-th string or number of the globals and of a table.
    char s_GetProfileLine[] =
        "function __get_profile_line (i)\tlocal n, v = nextvar(nil)\twhile n do\t\tlocal t = type(v);\t\t"
        "if (t == \"string\" or t == \"number\") then\t\t\tif i == 0 then\t\t\t\treturn n, v;\t\t\telse\t\t\t\t"
        "i = i - 1;\t\t\tend\t\tend\t\tn, v = nextvar(n);\tend\treturn nil;end";

    char s_GetTableLine[] =
        "function __get_table_line (table, i)\tlocal n, v = next(table, nil)\twhile n do\t\tlocal t = type(v);\t\t"
        "if (t == \"string\" or t == \"number\") then\t\t\tif i == 0 then\t\t\t\treturn n, v;\t\t\telse\t\t\t\t"
        "i = i - 1;\t\t\tend\t\tend\t\tn, v = next(table, n);\tend\treturn nil;end";
} // namespace

static_assert(sizeof(s_GetTableLine) == 0xF8, "PE __get_table_line 0xF7 + NUL");
static_assert(sizeof(s_GetProfileLine) == 0xEB, "PE __get_profile_line 0xEA + NUL");

// Constants local to this file.
namespace
{
    const char FDUMP_FMT[] = "%s(%d) : ERROR:General:%s";
} // namespace

// Retail: 0x06801120
static void LuaErrorMessage(void)
{
    lua_Object param = lua_getparam(1);
    if (lua_isstring(param) == 0)
        return;
    char* message = lua_getstring(param);
    g_Fdump(FDUMP_ERROR, FDUMP_FMT, __FILE__, __LINE__, message);
}

// Helpers local to this file.
namespace
{
    // String length; text must not be null.
    int StringLength(const char* text)
    {
        return (int)(strlen(text));
    }
} // namespace

enum LuaValueTag : unsigned int
{
    LUA_FLOAT_VALUE = 5,
    LUA_DOUBLE_VALUE = 6,
    LUA_STRING_VALUE = 9,

    // An integer tag has LUA_TAG_INTEGER set and 0x4000 clear. LUA_TAG_KIND_INT64 in its low bits
    // means 64 bits, else LUA_TAG_SIGNED tells signed from unsigned 32 bits.
    LUA_TAG_INTEGER = 0x1000,
    LUA_TAG_SIGNED = 0x8000,
    LUA_TAG_KIND_MASK = 0xfff,
    LUA_TAG_KIND_INT64 = 4
};

// Helpers local to this file.
namespace
{
    // An unknown tag gives 0.
    void PushInvokeArg(FLuaTaggedValue* argument)
    {
        unsigned int tag = argument->Tag;
        if (tag == LUA_STRING_VALUE)
        {
            lua_pushstring(argument->Payload.String);
            return;
        }

        double number = 0.0;
        if (((tag & 0x4000) == 0) && ((tag & LUA_TAG_INTEGER) != 0))
        {
            if ((tag & LUA_TAG_KIND_MASK) == LUA_TAG_KIND_INT64)
                number = (double)argument->Payload.LongLong;
            else if ((tag & LUA_TAG_SIGNED) != 0)
                number = (double)argument->Payload.IntValue;
            else
                number = (double)argument->Payload.UInt;
        }
        else if (tag == LUA_FLOAT_VALUE)
            number = (double)argument->Payload.FloatValue;
        else if (tag == LUA_DOUBLE_VALUE)
            number = argument->Payload.Number;
        lua_pushnumber(number);
    }

    // "key = value", or the length of that when there is no buffer.
    int FormatKeyValue(char* buffer, unsigned int bufferSize, const char* key, lua_Object valueObj)
    {
        if (buffer == nullptr || bufferSize == 0)
        {
            int length = StringLength(key);
            char* value = lua_getstring(valueObj);
            if (value != nullptr)
                length += StringLength(value);
            return length + 1;
        }

        unsigned int keyLen = (unsigned int)(strlen(key));
        if (keyLen >= bufferSize)
        {
            strncpy(buffer, key, bufferSize);
        }
        else
        {
            strncpy(buffer, key, keyLen);
            unsigned int used = keyLen;
            if (keyLen + 1 < bufferSize)
            {
                buffer[keyLen] = '=';
                used = keyLen + 1;
            }
            char* value = lua_getstring(valueObj);
            if (value != nullptr)
                strncpy(buffer + used, value, bufferSize - used);
        }
        buffer[bufferSize - 1] = '\0';
        return StringLength(buffer);
    }
} // namespace

IDAComponent* CFLuaObject::FindInterface(const char* iid)
{
    if (strcmp(iid, INNER_ILUA) == 0)
        return static_cast<ILua*>(this);
    if (strcmp(iid, INNER_PROFILE_PARSER) == 0)
        return static_cast<IProfileParser*>(this);
    if (strcmp(iid, INNER_AGGREGATE) == 0)
        return static_cast<IAggregateComponent*>(this);
    return nullptr;
}

CFLuaObject::CFLuaObject()
    : m_LuaState(nullptr)
    , m_SectionList(nullptr)
{
    OpenLuaVm();
}

CFLuaObject::~CFLuaObject()
{
    CloseLuaVm();
}

// lua_open creates a new virtual machine only when none is current.
void CFLuaObject::OpenLuaVm()
{
    lua_State* previous = lua_setstate(nullptr);
    lua_open();
    lua_dostring(s_GetProfileLine);
    lua_dostring(s_GetTableLine);
    lua_pushcfunction(&LuaErrorMessage);
    lua_seterrormethod();
    m_LuaState = lua_setstate(previous);
}

// Retail: 0x06801080
void CFLuaObject::CloseLuaVm()
{
    lua_State* ours = m_LuaState;
    lua_State* previous = lua_setstate(ours);

    SectionHandle* node = m_SectionList;
    while (node != nullptr)
    {
        SectionHandle* next = node->Next;
        if (node->LuaRef != NO_LUA_REF)
            lua_unref(node->LuaRef);
        delete node;
        node = next;
    }

    lua_close();
    if (previous != ours)
        lua_setstate(previous);
}

// A failed lookup leaves this VM current. Once the call starts, its status is ignored.
// Lua accepts numbers as strings, so numeric results also take the string path.
// Retail: 0x06801690
Genresult DACOM_API CFLuaObject::InvokeGlobal(const char* name, FLuaTaggedValue* outValue,
                                           int argc, FLuaTaggedValue* const* argv)
{
    // Lua 3.2 takes char* for strings it only reads.
    lua_State* previous = lua_setstate(m_LuaState);
    lua_Object func = lua_getglobal(const_cast<char*>(name));
    if (func == LUA_NOOBJECT || lua_isfunction(func) == 0)
        return GR_INVALID_PARMS;

    int argIndex = 0;
    while (argIndex < argc)
    {
        FLuaTaggedValue* argument = argv[argIndex];
        PushInvokeArg(argument);
        ++argIndex;
    }

    lua_callfunction(func);

    FLuaTaggedValue* out = outValue;
    if (out != nullptr)
    {
        lua_Object result = lua_getparam(1);
        if (lua_isnil(result) == 0)
        {
            if (lua_isstring(result) != 0)
            {
                char* text = lua_getstring(result);
                out->Tag = LUA_STRING_VALUE;
                out->Unused = 0;
                out->Payload.String = _strdup(text);
                lua_setstate(previous);
                return GR_OK;
            }
            out->Tag = LUA_DOUBLE_VALUE;
            out->Unused = 0;
            out->Payload.Number = lua_getnumber(result);
        }
    }

    lua_setstate(previous);
    return GR_OK;
}

// Runs the file; an error in it is not reported.
Genresult DACOM_API CFLuaObject::LoadFile(const char* path, unsigned int flags)
{
    if (flags != 0)
        return GR_GENERIC;

    lua_State* previous = lua_setstate(m_LuaState);
    lua_dofile(const_cast<char*>(path));
    lua_setstate(previous);
    return GR_OK;
}

// Each global table is a section. A callback that returns 0 ends the walk.
// Retail: 0x068011b0
int DACOM_API CFLuaObject::EnumerateSections(SectionEnumCallback callback, void* context)
{
    if (callback == nullptr)
        return 0;

    SectionEnumCallback enumCb = callback;
    lua_State* previous = lua_setstate(m_LuaState);

    char* name = lua_nextvar(nullptr);
    while (name != nullptr)
    {
        lua_getparam(1);
        lua_Object global = lua_getglobal(name);
        if (lua_istable(global) != 0)
        {
            IProfileParser* parser = this;
            if (enumCb(parser, name, context) == 0)
            {
                // This object's virtual machine stays current here.
                return 0;
            }
        }
        name = lua_nextvar(name);
    }

    lua_setstate(previous);
    return 1;
}

// "$" opens the globals, any other name a table. name must not be null.
// Retail: 0x06801250
void* DACOM_API CFLuaObject::OpenSection(const char* name, unsigned int flags)
{
    if (flags != OPEN_SECTION_FLAGS)
        return nullptr;

    lua_State* previous = lua_setstate(m_LuaState);
    SectionHandle* handle = nullptr;

    if (name[0] == '$' && name[1] == '\0')
    {
        handle = new (std::nothrow) SectionHandle{};
        if (handle != nullptr)
            handle->LuaRef = NO_LUA_REF;
    }
    else
    {
        lua_Object table = lua_getglobal(const_cast<char*>(name));
        if (table != LUA_NOOBJECT && lua_istable(table) != 0)
        {
            lua_pushobject(table);
            int ref = lua_ref(0);
            handle = new (std::nothrow) SectionHandle{};
            if (handle != nullptr)
                handle->LuaRef = ref;
        }
    }

    if (handle != nullptr)
    {
        handle->Next = m_SectionList;
        m_SectionList = handle;
    }

    lua_setstate(previous);
    return handle;
}

int DACOM_API CFLuaObject::CloseSection(void* handle)
{
    SectionHandle* target = static_cast<SectionHandle*>(handle);
    if (target == nullptr)
        return 0;

    SectionHandle* previousNode = nullptr;
    SectionHandle* node = m_SectionList;
    while (node != nullptr)
    {
        if (node == target)
        {
            if (previousNode != nullptr)
                previousNode->Next = node->Next;
            else
                m_SectionList = node->Next;

            lua_State* previous = lua_setstate(m_LuaState);
            if (node->LuaRef != NO_LUA_REF)
                lua_unref(node->LuaRef);
            delete node;
            lua_setstate(previous);
            return 1;
        }
        previousNode = node;
        node = node->Next;
    }
    return 0;
}

// Helpers local to this file.
namespace
{
    // Returns the number of characters, or 0 when there is no such table or line.
    int ReadTableLine(int luaRef, int index, char* buffer, unsigned int bufferSize)
    {
        lua_Object table = lua_getref(luaRef);
        if (table == LUA_NOOBJECT)
            return 0;
        lua_Object func = lua_getglobal(const_cast<char*>("__get_table_line"));
        if (func == LUA_NOOBJECT)
            return 0;

        lua_pushobject(table);
        lua_pushnumber((double)((unsigned int)index));
        if (lua_callfunction(func) != 0)
            return 0;
        lua_Object keyObj = lua_getparam(1);
        lua_Object valueObj = lua_getparam(2);
        if (keyObj == LUA_NOOBJECT || valueObj == LUA_NOOBJECT || lua_isnil(keyObj) != 0)
            return 0;
        char* key = lua_getstring(keyObj);
        if (key == nullptr)
            return 0;
        return FormatKeyValue(buffer, bufferSize, key, valueObj);
    }
} // namespace

// Always returns 0 for the globals.
int DACOM_API CFLuaObject::ReadLine(void* handle, int index, char* buffer, unsigned int bufferSize)
{
    SectionHandle* target = static_cast<SectionHandle*>(handle);
    if (target == nullptr)
        return 0;

    lua_State* previous = lua_setstate(m_LuaState);
    int copied = 0;

    if (target->LuaRef == NO_LUA_REF)
    {
        lua_Object func = lua_getglobal(const_cast<char*>("__get_profile_line"));
        if (func != LUA_NOOBJECT)
            lua_pushnumber((double)((unsigned int)index));
    }
    else
    {
        copied = ReadTableLine(target->LuaRef, index, buffer, bufferSize);
    }

    lua_setstate(previous);
    return copied;
}

// Returns the number of characters copied; without a buffer, the length of the value.
int DACOM_API CFLuaObject::GetString(void* handle, const char* key, char* buffer, unsigned int bufferSize)
{
    SectionHandle* target = static_cast<SectionHandle*>(handle);
    if (target == nullptr)
        return 0;

    lua_State* previous = lua_setstate(m_LuaState);
    lua_Object value = LUA_NOOBJECT;

    if (target->LuaRef == NO_LUA_REF)
    {
        value = lua_getglobal(const_cast<char*>(key));
    }
    else
    {
        lua_Object table = lua_getref(target->LuaRef);
        if (table == LUA_NOOBJECT)
        {
            lua_setstate(previous);
            return 0;
        }
        lua_pushobject(table);
        lua_pushstring(const_cast<char*>(key));
        value = lua_gettable();
    }

    char* source = lua_getstring(value);
    if (source == nullptr)
    {
        lua_setstate(previous);
        return 0;
    }

    if (buffer != nullptr && bufferSize != 0)
    {
        strncpy(buffer, source, bufferSize);
        buffer[bufferSize - 1] = '\0';
        source = buffer;
    }

    int length = StringLength(source);
    lua_setstate(previous);
    return length;
}

Genresult DACOM_API CFLuaObject::Initialize()
{
    return GR_OK;
}

// Retail: 0x06801870
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(module);

    RegisterComponentFactory<CComponentFactoryOf<CFLuaObject, ILua>>(COMPONENT_NAME, DACOM_REGISTER_PRIORITY_LOWER);
    return TRUE;
}
