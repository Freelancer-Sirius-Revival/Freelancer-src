// fl_probe_cargo_health_client.dll: a test DLL (test_plugin.h) for the scenario no_hit_points.ini. It logs
// the count and the health of the commodity fl_probe_no_hit_points in the hold of the player's ship.

#include "test_plugin.h"
#include "Server/SpaceObjInfo.h"
#include "../export_lookup.h"

#include <windows.h>
#include <stdio.h>

struct CObject;
struct EquipDesc;

namespace
{
    const char* const PLUGIN_NAME = "fl_probe_cargo_health";

    // The place of the ship in bases/no_hit_points_save.fl.
    const Vector SHIP_POSITION = {-33000.0f, 150.0f, -26800.0f};
    const float SEARCH_RADIUS = 60.0f;

    // Room for the object of Common/EquipDesc.h. It is made once and never freed.
    struct EquipDescVector
    {
        void* Members[8];
    };

    typedef unsigned int(__cdecl* CreateIDFn)(const char* nickname);
    typedef int(__cdecl* FindSphereCollisionsFn)(unsigned int systemID, const Vector& center, float radius,
                                                 CObject** outObjects, int maxObjects);
    typedef void(__thiscall* ConstructFn)(EquipDescVector* list);
    typedef void(__thiscall* GetEquipDescListFn)(const CObject* ship, EquipDescVector& outList);
    typedef EquipDesc*(__thiscall* TraverseEquipmentTypeFn)(EquipDescVector* list, unsigned int archID,
                                                             const EquipDesc* prev);
    typedef float(__thiscall* GetStatusFn)(const EquipDesc* desc);
    typedef int(__thiscall* GetCountFn)(const EquipDesc* desc);

    bool s_Logged = false;

    template <class Function>
    Function Common(const char* name)
    {
        return reinterpret_cast<Function>(FindExport(GetModuleHandleA("Common.dll"), name));
    }

    bool LogCargo()
    {
        const CreateIDFn createID = Common<CreateIDFn>("?CreateID@@YAIPBD@Z");
        CObject* objects[4] = {};
        const int count = Common<FindSphereCollisionsFn>("?FindSphereCollisions@PhySys@@YAHIABVVector@@MPAPAUCObject@@H@Z")(
            createID("Li01"), SHIP_POSITION, SEARCH_RADIUS, objects, 4);
        if (count <= 0)
            return false;

        EquipDescVector cargo = {};
        Common<ConstructFn>("??0EquipDescVector@@QAE@XZ")(&cargo);
        Common<GetEquipDescListFn>("?GetEquipDescList@CEqObj@@UBEXAAUEquipDescVector@@@Z")(objects[0], cargo);
        const EquipDesc* const desc = Common<TraverseEquipmentTypeFn>(
            "?TraverseEquipmentType@EquipDescVector@@QAEPAUEquipDesc@@W4GameArchetypeID@@PBU2@@Z")(
            &cargo, createID("fl_probe_no_hit_points"), nullptr);
        char text[0x80] = "no such cargo";
        if (desc != nullptr)
        {
            sprintf_s(text, "%d units, health %.2f", Common<GetCountFn>("?GetCount@EquipDesc@@QBEHXZ")(desc),
                      Common<GetStatusFn>("?GetStatus@EquipDesc@@QBEMXZ")(desc));
        }
        TestPlugin::Log(PLUGIN_NAME, text);
        return true;
    }
} // namespace

int __cdecl TestPluginStart()
{
    return 1;
}

void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
    if (!s_Logged)
        s_Logged = LogCargo();
}
