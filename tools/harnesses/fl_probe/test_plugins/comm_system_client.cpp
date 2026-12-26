// fl_probe_comm_system_client.dll: a plugin of the game for the scenario comm_other_system.ini. It
// sends the message that the AI sends when a pilot loses his target (COMBAT_DRIFT) for the ship of
// the mission: first with another system, then twice with the ship's own system, 1 s apart.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginClient.h"
#include "Common/Archetype.h"
#include "Server/Controller.h"
#include "Server/ControllerMessages.h"
#include "../export_lookup.h"

#include <windows.h>
#include <stdio.h>

DECOMP_PLUGIN_DECLARE("fl_probe_comm_system", "");

namespace
{
    const char* const SYSTEMS[] = {"Li02", "Li01", "Li01"};
    // Seconds after the ship of the mission exists.
    const float FIRST_MESSAGE_TIME = 2.0f;
    const float MESSAGE_INTERVAL = 1.0f;
    // The only player of a single player session
    const unsigned int PLAYER_ID = 1;
    // The ship of the mission gets one of the next object ids.
    const unsigned int SEARCHED_IDS = 32;

    typedef int(__cdecl* GetPlayerShipFn)(const unsigned int& playerID, unsigned int& outShipID);
    typedef int(__cdecl* GetTypeFn)(unsigned int objID, unsigned int& outType);
    typedef int(__cdecl* SendMessageFn)(const unsigned int& controllerID, pub::Controller::Message message,
                                        const void* data);
    typedef unsigned int(__cdecl* CreateIDFn)(const char* nickname);

    const DecompPluginHost* s_Host = nullptr;
    float s_SessionTime = 0.0f;
    float s_ShipTime = 0.0f;
    unsigned int s_ShipID = 0;
    bool s_InSession = false;
    int s_SentCount = 0;

    template <class Function>
    Function Export(const char* module, const char* name)
    {
        return reinterpret_cast<Function>(FindExport(GetModuleHandleA(module), name));
    }

    void FindMissionShip()
    {
        unsigned int playerShip = 0;
        if (Export<GetPlayerShipFn>("Server.dll", "?GetShip@Player@pub@@YAHABIAAI@Z")(PLAYER_ID, playerShip) != 0 ||
            playerShip == 0)
            return;
        const GetTypeFn getType = Export<GetTypeFn>("Server.dll", "?GetType@SpaceObj@pub@@YAHIAAI@Z");
        for (unsigned int id = playerShip + 1; id <= playerShip + SEARCHED_IDS; ++id)
        {
            unsigned int type = 0;
            if (getType(id, type) == 0 && (type & OBJ_FIGHTER) != 0)
            {
                s_ShipID = id;
                s_ShipTime = s_SessionTime;
                return;
            }
        }
    }

    // pub::Controller::SendToAll without the import library of Server.dll.
    template <pub::Controller::Message MESSAGE>
    void Broadcast(typename pub::Controller::MessageRecord<MESSAGE>::Type& record)
    {
        const unsigned int allControllers = 0;
        Export<SendMessageFn>("Server.dll", "?_SendMessage@Controller@pub@@YAHABIW4Message@12@PBX@Z")(
            allControllers, MESSAGE, &record);
    }

    void SendDrift(const char* system)
    {
        pub::Controller::NpcShipSystemMessage message = {};
        message.ShipID = (WorldObjectID)s_ShipID;
        message.SystemID = (StarSystemID)Export<CreateIDFn>("Common.dll", "?CreateID@@YAIPBD@Z")(system);
        Broadcast<pub::Controller::Message::COMBAT_DRIFT>(message);
        char text[0x40];
        sprintf_s(text, "message %d with system %s", s_SentCount + 1, system);
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, text);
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
        if (s_ShipID == 0)
        {
            FindMissionShip();
            return DECOMP_CONTINUE;
        }
        if (s_SentCount < (int)_countof(SYSTEMS) &&
            s_SessionTime - s_ShipTime >= FIRST_MESSAGE_TIME + MESSAGE_INTERVAL * (float)s_SentCount)
        {
            SendDrift(SYSTEMS[s_SentCount]);
            ++s_SentCount;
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
