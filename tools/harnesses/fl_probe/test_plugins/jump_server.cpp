// fl_probe_jump_server.dll: a plugin of the server for the scenario mp_two_players_space.ini. The chat
// line "fl_probe jump" of a player sends the ship of another player to California and, some time after
// its arrival there, back to its old place. The plugin drops the line.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

// As in the Release build of the game's libraries, whose headers this plugin includes.
#define _ITERATOR_DEBUG_LEVEL 1

#include "Decomp/PluginServer.h"
#include "Server/Pub.h"
#include "Common/FLIDMaker.h"

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

#pragma comment(lib, "../../../../../bin/Common.lib")
#pragma comment(lib, "../../../../../bin/server.lib")

DECOMP_PLUGIN_DECLARE("fl_probe_jump", "");

namespace
{
    const char* const OTHER_SYSTEM = "Li02";
    // Above the plane of the system, far from every solar.
    const Vector OTHER_POSITION = {0.0f, 40000.0f, 0.0f};

    const DecompPluginHost* s_Host = nullptr;

    constexpr unsigned long long STAY_MS = 2000;

    // The player who is away, or 0, the time of the arrival, or 0, and the place to come back to.
    unsigned int s_AwayPlayer = 0;
    unsigned long long s_ArrivalTicks = 0;
    unsigned int s_HomeSystem = 0;
    Vector s_HomePosition = {};
    Matrix s_HomeOrientation;

    void Move(unsigned int systemID, const Vector& position)
    {
        const float place[3] = {position.x, position.y, position.z};
        float orientation[9];
        memcpy(orientation, &s_HomeOrientation, sizeof(orientation));
        const bool moved = s_Host->Server->MovePlayer(s_AwayPlayer, systemID, place, orientation) != 0;
        char text[0x80];
        sprintf_s(text, "player %u to system 0x%x: %s", s_AwayPlayer, systemID, moved ? "sent" : "refused");
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, text);
    }

    int __cdecl OnSubmitChat(void* context, void* args)
    {
        const DecompServerSubmitChatArgs* const chat = static_cast<DecompServerSubmitChatArgs*>(args);
        if (chat->Text == nullptr || wcscmp(chat->Text, L"fl_probe jump") != 0)
            return DECOMP_CONTINUE;

        for (unsigned int id = s_Host->Server->NextPlayer(0); id != 0; id = s_Host->Server->NextPlayer(id))
        {
            DecompPlayerInfo player = {sizeof(player)};
            if (id == chat->Sender || s_Host->Server->GetPlayer(id, &player) == 0 || player.ShipID == 0)
                continue;
            s_AwayPlayer = id;
            s_ArrivalTicks = 0;
            s_HomeSystem = player.SystemID;
            pub::SpaceObj::GetLocation((WorldObjectID)player.ShipID, s_HomePosition, s_HomeOrientation);
            Move((unsigned int)CreateID(OTHER_SYSTEM), OTHER_POSITION);
            break;
        }
        return DECOMP_SKIP;
    }

    int __cdecl OnUpdate(void* context, void* args)
    {
        DecompPlayerInfo player = {sizeof(player)};
        if (s_AwayPlayer == 0 || s_Host->Server->GetPlayer(s_AwayPlayer, &player) == 0 ||
            player.SystemID == s_HomeSystem || player.ShipID == 0)
        {
            return DECOMP_CONTINUE;
        }
        if (s_ArrivalTicks == 0)
            s_ArrivalTicks = GetTickCount64();
        if (GetTickCount64() - s_ArrivalTicks < STAY_MS)
            return DECOMP_CONTINUE;
        Move(s_HomeSystem, s_HomePosition);
        s_AwayPlayer = 0;
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    if (host->Host != DECOMP_HOST_DEDICATED_SERVER || host->Server == nullptr)
        return 0;
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_BEFORE, 0, OnSubmitChat, nullptr);
    host->RegisterHook(host->Plugin, DECOMP_SERVER_UPDATE, DECOMP_HOOK_AFTER, 0, OnUpdate, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    s_Host = nullptr;
}
