// fl_probe_blast_fuse_client.dll: a plugin of the game for the scenario blast_planet_tumble.ini. It
// searches for objects like an explosion 100 m and 300 m above the surface of Planet Manhattan, and
// lights the stock fuse death_comm on five ships without an AI. It logs the objects that it finds
// and how the ships turn.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginClient.h"
#include "Server/SpaceObjInfo.h"
#include "../export_lookup.h"

#include <windows.h>
#include <math.h>
#include <stdio.h>

DECOMP_PLUGIN_DECLARE("fl_probe_blast_fuse", "");

class CObject;

namespace
{
    // The planet Li01_01 of li01.ini and its archetype.
    const Vector PLANET_POSITION = {-33270.0f, 0.0f, -33039.0f};
    const float PLANET_RADIUS = 4000.0f;
    const float BLAST_RADIUS = 200.0f;

    const int SHIP_COUNT = 5;
    const ContentControllerID CONTENT_CONTROLLER_ID = (ContentControllerID)2;
    // The fuse burns for 1 s.
    const float CREATE_TIME = 3.0f;
    const float FUSE_TIME = 4.0f;
    const float MEASURE_TIME = 4.8f;

    typedef unsigned int(__cdecl* CreateIDFn)(const char* nickname);
    typedef int(__cdecl* FindSphereCollisionsFn)(unsigned int systemID, const Vector& center, float radius,
                                                 CObject** outObjects, int maxObjects);
    typedef int(__cdecl* CreateShipFn)(unsigned int& outID, const pub::SpaceObj::ShipInfo& info);
    typedef int(__cdecl* GetRepFn)(unsigned int objID, int& vibeHandle);
    typedef int(__cdecl* LightFuseFn)(const unsigned int& objID, const char* fuseName, float delay);
    typedef int(__cdecl* GetMotionFn)(unsigned int objID, Vector& outLinear, Vector& outAngular);

    enum Phase
    {
        PHASE_CREATE,
        PHASE_FUSE,
        PHASE_MEASURE,
        PHASE_DONE
    };

    const DecompPluginHost* s_Host = nullptr;
    float s_SessionTime = 0.0f;
    bool s_InSession = false;
    Phase s_Phase = PHASE_CREATE;
    unsigned int s_ShipIDs[SHIP_COUNT] = {};

    template <class Function>
    Function Export(const char* module, const char* name)
    {
        return reinterpret_cast<Function>(FindExport(GetModuleHandleA(module), name));
    }

    void Log(const char* text)
    {
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, text);
    }

    unsigned int ID(const char* nickname)
    {
        return Export<CreateIDFn>("Common.dll", "?CreateID@@YAIPBD@Z")(nickname);
    }

    void SearchAbovePlanet(float height)
    {
        const FindSphereCollisionsFn find = Export<FindSphereCollisionsFn>(
            "Common.dll", "?FindSphereCollisions@PhySys@@YAHIABVVector@@MPAPAUCObject@@H@Z");
        CObject* objects[8] = {};
        Vector center = PLANET_POSITION;
        center.y += PLANET_RADIUS + height;
        char text[0x80];
        sprintf_s(text, "%.0f m above the planet: %d objects", height,
                  find(ID("Li01"), center, BLAST_RADIUS, objects, 8));
        Log(text);
    }

    void CreateShips()
    {
        const CreateShipFn create = Export<CreateShipFn>("Server.dll", "?Create@SpaceObj@pub@@YAHAAIABUShipInfo@12@@Z");
        const GetRepFn getRep = Export<GetRepFn>("Server.dll", "?GetRep@SpaceObj@pub@@YAHIAAH@Z");
        pub::SpaceObj::ShipInfo info = {};
        info.ControllerID = CONTENT_CONTROLLER_ID;
        info.SystemID = (StarSystemID)ID("Li01");
        info.ShipArchID = (GameArchetypeID)ID("li_fighter");
        info.LoadoutID = ID("MSN02_King");
        info.HitPts = 1000;
        info.Orientation = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        info.CostumeHead = ID("li_scrote_head");
        info.CostumeBody = ID("li_scrote_body");
        getRep(ID("Li01_01"), info.VibeHandle);
        for (int index = 0; index < SHIP_COUNT; ++index)
        {
            info.Position = {-33400.0f, 150.0f, -26000.0f + 300.0f * index};
            if (create(s_ShipIDs[index], info) != 0)
                Log("ship not created");
        }
    }

    void LightFuses()
    {
        const LightFuseFn lightFuse = Export<LightFuseFn>("Server.dll", "?LightFuse@SpaceObj@pub@@YAHABIPBDM@Z");
        for (const unsigned int& shipID : s_ShipIDs)
        {
            if (lightFuse(shipID, "death_comm", 0.0f) != 0)
                Log("fuse not lit");
        }
    }

    // turn_throttle of death_comm: 0.7 to 0.95 about the z axis, 0 to 0.1 about the others.
    void MeasureTumble()
    {
        const GetMotionFn getMotion = Export<GetMotionFn>("Server.dll", "?GetMotion@SpaceObj@pub@@YAHIAAVVector@@0@Z");
        int rolling = 0;
        for (const unsigned int shipID : s_ShipIDs)
        {
            Vector velocity = {};
            Vector turn = {};
            if (getMotion(shipID, velocity, turn) != 0)
                continue;
            char text[0x80];
            sprintf_s(text, "turn %.2f %.2f %.2f", turn.x, turn.y, turn.z);
            Log(text);
            if (fabsf(turn.z) > 3.0f * sqrtf(turn.x * turn.x + turn.y * turn.y))
                ++rolling;
        }
        char text[0x80];
        sprintf_s(text, "%d of %d ships roll", rolling, SHIP_COUNT);
        Log(text);
    }

    int __cdecl OnSessionStart(void* context, void* args)
    {
        s_InSession = true;
        return DECOMP_CONTINUE;
    }

    int __cdecl OnFrame(void* context, void* args)
    {
        if (!s_InSession)
            return DECOMP_CONTINUE;
        s_SessionTime += static_cast<const DecompFrameArgs*>(args)->DeltaSeconds;
        if (s_Phase == PHASE_CREATE && s_SessionTime >= CREATE_TIME)
        {
            SearchAbovePlanet(100.0f);
            SearchAbovePlanet(300.0f);
            CreateShips();
            s_Phase = PHASE_FUSE;
        }
        else if (s_Phase == PHASE_FUSE && s_SessionTime >= FUSE_TIME)
        {
            LightFuses();
            s_Phase = PHASE_MEASURE;
        }
        else if (s_Phase == PHASE_MEASURE && s_SessionTime >= MEASURE_TIME)
        {
            MeasureTumble();
            s_Phase = PHASE_DONE;
        }
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    if (host->Host != DECOMP_HOST_GAME)
        return 0;
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_SESSION_START, DECOMP_HOOK_AFTER, 0, OnSessionStart, nullptr);
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_FRAME, DECOMP_HOOK_AFTER, 0, OnFrame, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    s_Host = nullptr;
}
