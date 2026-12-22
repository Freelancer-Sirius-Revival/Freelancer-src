// Functions that read a Thorn script.
//
// Retail: Common.dll, Common\ThornScript.cpp.

#include "Common/ThornScript.h"
#include "Decomp/MsvcrtCompat.h"
#include "Core/MsvcrtAtof.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>

// Constants local to this file.
namespace
{
    // The bits of UsrFlg that select how a room draws the entity.
    constexpr unsigned char USER_FLAG_STARSPHERE = 0x1;
    constexpr unsigned char USER_FLAG_BACKDROP = 0x2;

    // The same values as the client's ROOM_RENDER_MESH, ROOM_RENDER_STARSPHERE and
    // ROOM_RENDER_BACKDROP (RoomControl.h).
    constexpr unsigned long RENDER_TYPE_MESH = 0;
    constexpr unsigned long RENDER_TYPE_STARSPHERE = 1;
    constexpr unsigned long RENDER_TYPE_BACKDROP = 2;
} // namespace

// Retail: 0x0627bc60
char const* __cdecl ThornGetUserString(IScriptEngine* engine, int index, char const* key)
{
    const int entityIndex = engine->GetEntityHandle(index);
    char* out = nullptr;
    Genresult cr = engine->GetUserProp(entityIndex, key, &out);
    if (cr != GR_OK)
        return nullptr;
    return out;
}

// Retail: 0x0627bd00
bool __cdecl ThornGetUserInt(IScriptEngine* engine, int index, char const* key, int* out)
{
    char const* text = ThornGetUserString(engine, index, key);
    if (text == nullptr)
        return false;
    *out = (int)MsvcrtAtoi(text);
    return true;
}

// Retail: 0x0627bca0
bool __cdecl ThornGetUserFloat(IScriptEngine* engine, int index, char const* key, float* out)
{
    char const* text = ThornGetUserString(engine, index, key);
    if (text == nullptr)
        return false;
    *out = (float)MsvcrtAtof(text);
    return true;
}

// Retail: 0x0627bd60
unsigned long __cdecl ThornGetRenderType(ThornEntity const* entity)
{
    unsigned char const flags = entity->UsrFlg;
    unsigned long result =
        (flags & USER_FLAG_STARSPHERE) != 0 ? RENDER_TYPE_STARSPHERE : RENDER_TYPE_MESH;
    if ((flags & USER_FLAG_BACKDROP) != 0)
        result = RENDER_TYPE_BACKDROP;
    return result;
}

// The engine is returned even if Load fails.
// Retail: 0x0627b8f0
IScriptEngine* __cdecl ThornScriptLoad(char const* path)
{
    if (path == nullptr || path[0] == '\0')
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "Skipping null script filename...\n");
        return nullptr;
    }

    ICOManager* const manager = DALib::g_Dacom;

    static_assert(sizeof(AggregatedComponentDesc) == 0x14, "retail descriptor is 0x14 bytes");
    AggregatedComponentDesc desc;
    desc.Size = sizeof(desc);
    desc.InterfaceName = "IScriptEngine";
    desc.Outer = nullptr;
    desc.InnerOut = nullptr;
    desc.Value = 0;

    void* instance = nullptr;
    manager->CreateInstance(&desc, &instance);

    void* queried = nullptr;
    IDAComponent* const component = static_cast<IDAComponent*>(instance);
    component->QueryInterface(IID_IScriptEngine, &queried);
    component->Release();
    IScriptEngine* engine = static_cast<IScriptEngine*>(queried);

    IFileSystem* filesys = nullptr;
    DAEngineCreateFilesystem(path, &filesys, "DOS");
    if (filesys != nullptr)
    {
        engine->Load(filesys);
        DAEngineReleaseFilesystem(&filesys);
        return engine;
    }

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot load script file %s\n", __FILE__, __LINE__,
          path);
    engine->Release();
    return nullptr;
}

// Retail: 0x0627ba10
void __cdecl ThornScriptDestroy(IScriptEngine** engine)
{
    if (*engine != nullptr)
    {
        (*engine)->Release();
        *engine = nullptr;
    }
}

// Retail: 0x0627ba30
Csys __cdecl ThornScriptGetCsys(IScriptEngine* engine, char const* actorName)
{
    Csys out;
    out.SetIdentity();
    if (engine == nullptr)
        return out;

    int const count = (int)engine->GetEntityCount();
    for (int index = 0; index < count; ++index)
    {
        ThornEntity const* const entity = static_cast<ThornEntity const*>(engine->GetEntityDesc(index));
        if (entity == nullptr || entity->Type != THORN_ENTITY_DEFORMABLE)
            continue;

        float const floorHeight = entity->FloorHeight;
        int const entityIndex = engine->GetEntityHandle(index);
        char* value = nullptr;
        char const* actor = nullptr;
        if (engine->GetUserProp(entityIndex, "actor", &value) == GR_OK)
            actor = value;

        bool match = false;
        if (actorName == nullptr)
            match = actor == nullptr || CallDacomStricmp(actor, "player") != 0;
        else
            match = actor != nullptr && CallDacomStricmp(actor, actorName) == 0;
        if (!match)
            continue;

        Vector const position = {entity->Pos.x, floorHeight, entity->Pos.z};
        CsysFromPosOrient(out, position, entity->Orient);
        return out;
    }

    return out;
}
