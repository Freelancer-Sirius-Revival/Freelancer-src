// fl_probe_ai_fixes_client.dll: a plugin of the game for the scenario ai_fixes.ini. It finds the ships
// of ai_fixes/msn.ini at the places where they appear and logs
// - the top speed that the AI expects, the real one and where the ship stops, for the ships Open and
//   Zoned,
// - the priority of the current order of the ships First and Second,
// - whether the maneuvers of the player are locked.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginClient.h"
#include "Server/SpaceObjInfo.h"
#include "../export_lookup.h"

#include <windows.h>
#include <math.h>
#include <stdio.h>

DECOMP_PLUGIN_DECLARE("fl_probe_ai_fixes", "");

class CObject;
class IBehaviorManager;

namespace
{
    float const FLIGHT_DISTANCE = 2000.0f;
    float const SEARCH_RADIUS = 60.0f;
    // The seconds after the first ship was found.
    float const ESTIMATE_TIME = 1.0f;
    float const PRIORITY_TIME = 12.0f;
    float const STOP_TIME = 38.0f;
    // THRUST_EQUIP_ENGINE of Common/Equip.h.
    int const THRUST_ENGINE = 1;
    int const MANEUVER_COUNT = 16;
    // EVAL_UNAVAILABLE of Common/IObjInspect.h.
    int const MANEUVER_UNAVAILABLE = 2;

    // The start of IDirectiveInfo (Common/IObjInspect.h).
    struct DirectiveInfo
    {
        int Kind;
        unsigned int Priority;
        unsigned int BehaviorID;
    };

    typedef unsigned int(__cdecl* CreateIDFn)(char const* nickname);
    typedef int(__cdecl* FindSphereCollisionsFn)(unsigned int systemID, Vector const& center, float radius,
                                                 CObject** outObjects, int maxObjects);
    typedef float(__thiscall* GetSpeedFn)(CObject const* ship, float throttle, int thrustType);
    typedef Vector*(__thiscall* GetVelocityFn)(CObject const* object, Vector* outVelocity);
    typedef IBehaviorManager*(__thiscall* GetBehaviorInterfaceFn)(CObject const* object);
    typedef DirectiveInfo const*(__thiscall* GetCurrentDirectiveFn)(IBehaviorManager const* manager);
    typedef int(__thiscall* EvaluateFn)(IBehaviorManager* manager, int behaviorIndex);

    struct Ship
    {
        char const* Name;
        Vector StartPosition;
        CObject* Object;
        float EstimatedSpeed;
        float TopSpeed;
        float Distance;
    };

    enum ShipIndex
    {
        SHIP_OPEN,
        SHIP_ZONED,
        SHIP_FIRST,
        SHIP_SECOND,
        SHIP_PLAYER,
        SHIP_COUNT
    };

    DecompPluginHost const* s_Host = nullptr;
    Ship s_Ships[SHIP_COUNT] = {
        {"Open", {-32900.0f, 150.0f, -26700.0f}},
        {"Zoned", {-32900.0f, 3150.0f, -26700.0f}},
        {"First", {-32900.0f, -1850.0f, -26700.0f}},
        {"Second", {-32900.0f, -1850.0f, -26200.0f}},
        {"Player", {-33000.0f, 150.0f, -26800.0f}},
    };
    float s_Time = 0.0f;
    bool s_InSession = false;
    bool s_ShipsFound = false;
    bool s_EstimateLogged = false;
    bool s_PriorityLogged = false;
    bool s_StopLogged = false;
    int s_FreeManeuvers = 0;
    bool s_WasLocked = false;
    bool s_WasUnlocked = false;

    template <class Function>
    Function Export(char const* module, char const* name)
    {
        return reinterpret_cast<Function>(FindExport(GetModuleHandleA(module), name));
    }

    void Log(char const* text)
    {
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, text);
    }

    bool FindShips()
    {
        FindSphereCollisionsFn const find = Export<FindSphereCollisionsFn>(
            "Common.dll", "?FindSphereCollisions@PhySys@@YAHIABVVector@@MPAPAUCObject@@H@Z");
        unsigned int const systemID = Export<CreateIDFn>("Common.dll", "?CreateID@@YAIPBD@Z")("Li01");
        bool foundAll = true;
        for (Ship& ship : s_Ships)
        {
            CObject* objects[4] = {};
            if (ship.Object == nullptr && find(systemID, ship.StartPosition, SEARCH_RADIUS, objects, 4) > 0)
                ship.Object = objects[0];
            foundAll = foundAll && ship.Object != nullptr;
        }
        return foundAll;
    }

    IBehaviorManager* Manager(Ship const& ship)
    {
        return Export<GetBehaviorInterfaceFn>(
            "Common.dll", "?GetBehaviorInterface@CEqObj@@QBEPAVIBehaviorManager@@XZ")(ship.Object);
    }

    unsigned int OrderPriority(Ship const& ship)
    {
        DirectiveInfo const* const info = Export<GetCurrentDirectiveFn>(
            "Common.dll", "?GetCurrentDirective@IBehaviorManager@@QBEPBUIDirectiveInfo@@XZ")(Manager(ship));
        return info->Priority;
    }

    int CountFreeManeuvers()
    {
        EvaluateFn const evaluate = Export<EvaluateFn>(
            "Common.dll", "?ExternalPlayerEvaluate@IBehaviorManager@@QAE?AW4EvaluateResult@@H@Z");
        int count = 0;
        for (int index = 0; index < MANEUVER_COUNT; ++index)
        {
            if (evaluate(Manager(s_Ships[SHIP_PLAYER]), index) != MANEUVER_UNAVAILABLE)
                ++count;
        }
        return count;
    }

    void UpdateFlight(float deltaSeconds)
    {
        GetVelocityFn const getVelocity = Export<GetVelocityFn>("Common.dll", "?GetVelocity@CObject@@UBE?AVVector@@XZ");
        for (int index = SHIP_OPEN; index <= SHIP_ZONED; ++index)
        {
            Ship& ship = s_Ships[index];
            Vector velocity = {};
            getVelocity(ship.Object, &velocity);
            float const speed =
                sqrtf(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
            ship.TopSpeed = fmaxf(ship.TopSpeed, speed);
            ship.Distance += velocity.z * deltaSeconds;
        }
    }

    void LogEstimate()
    {
        GetSpeedFn const getSpeed =
            Export<GetSpeedFn>("Common.dll", "?GetSpeed@CShip@@QBEMMW4ThrustEquipType@IObject@@@Z");
        for (int index = SHIP_OPEN; index <= SHIP_ZONED; ++index)
            s_Ships[index].EstimatedSpeed = getSpeed(s_Ships[index].Object, 1.0f, THRUST_ENGINE);
        if (fabsf(s_Ships[SHIP_OPEN].EstimatedSpeed - s_Ships[SHIP_ZONED].EstimatedSpeed) < 1.0f)
            Log("same speed estimate");
    }

    void LogStop()
    {
        for (int index = SHIP_OPEN; index <= SHIP_ZONED; ++index)
        {
            Ship const& ship = s_Ships[index];
            char text[0x100];
            sprintf_s(text, "%s: expected %.1f m/s, real %.1f m/s, stops %.1f m before the target", ship.Name,
                      ship.EstimatedSpeed, ship.TopSpeed, FLIGHT_DISTANCE - ship.Distance);
            Log(text);
        }
        if (fabsf(s_Ships[SHIP_OPEN].Distance - s_Ships[SHIP_ZONED].Distance) < 5.0f)
            Log("same stop");
    }

    void LogPriority()
    {
        char text[0x80];
        sprintf_s(text, "priority of the first ship %u, of the second %u", OrderPriority(s_Ships[SHIP_FIRST]),
                  OrderPriority(s_Ships[SHIP_SECOND]));
        Log(text);
    }

    void UpdateManeuvers()
    {
        int const count = CountFreeManeuvers();
        if (!s_WasLocked && count < s_FreeManeuvers)
        {
            s_WasLocked = true;
            Log("maneuvers locked");
        }
        else if (s_WasLocked && !s_WasUnlocked && count >= s_FreeManeuvers)
        {
            s_WasUnlocked = true;
            Log("maneuvers unlocked");
        }
        else if (!s_WasLocked)
        {
            s_FreeManeuvers = count;
        }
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
        if (!s_ShipsFound)
        {
            s_ShipsFound = FindShips();
            return DECOMP_CONTINUE;
        }
        float const deltaSeconds = static_cast<DecompFrameArgs const*>(args)->DeltaSeconds;
        s_Time += deltaSeconds;
        UpdateFlight(deltaSeconds);
        if (!s_EstimateLogged && s_Time >= ESTIMATE_TIME)
        {
            s_EstimateLogged = true;
            LogEstimate();
        }
        if (!s_PriorityLogged && s_Time >= PRIORITY_TIME)
        {
            s_PriorityLogged = true;
            LogPriority();
        }
        if (!s_StopLogged && s_Time >= STOP_TIME)
        {
            s_StopLogged = true;
            LogStop();
        }
        if (s_StopLogged)
            UpdateManeuvers();
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(DecompPluginHost const* host)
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
