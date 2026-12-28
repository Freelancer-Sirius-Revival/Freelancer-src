// fl_probe_affiliation_server.dll: a plugin of the server for the scenario mp_affiliation.ini. The chat line
// "fl_probe affiliation" of a player sets the reputation of the other players in space with the
// Liberty Navy to 0. The plugin drops the line.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

// As in the Release build of the game's libraries, whose headers this plugin includes.
#define _ITERATOR_DEBUG_LEVEL 1

#include "Decomp/PluginServer.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"

#include <wchar.h>

#pragma comment(lib, "../../../../../bin/server.lib")

DECOMP_PLUGIN_DECLARE("fl_probe_affiliation", "");

namespace
{
    char const* const LOST_FACTION = "li_n_grp";

    DecompPluginHost const* s_Host = nullptr;

    int __cdecl OnSubmitChat(void* context, void* args)
    {
        DecompServerSubmitChatArgs const* const chat = static_cast<DecompServerSubmitChatArgs*>(args);
        if (chat->Text == nullptr || wcscmp(chat->Text, L"fl_probe affiliation") != 0)
            return DECOMP_CONTINUE;

        ReputationGroupID group = NO_AFFILIATION;
        pub::Reputation::GetReputationGroup(group, LOST_FACTION);
        for (unsigned int id = s_Host->Server->NextPlayer(0); id != 0; id = s_Host->Server->NextPlayer(id))
        {
            DecompPlayerInfo player = {sizeof(player)};
            if (id == chat->Sender || s_Host->Server->GetPlayer(id, &player) == 0 || player.ShipID == 0)
                continue;
            int reputation = NO_VIBE_ID;
            pub::Player::GetRep((GameClientID)id, reputation);
            pub::Reputation::SetReputation(reputation, group, 0.0f);
        }
        return DECOMP_SKIP;
    }
} // namespace

int __cdecl DecompPluginAttach(DecompPluginHost const* host)
{
    if (host->Host != DECOMP_HOST_DEDICATED_SERVER || host->Server == nullptr)
        return 0;
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_BEFORE, 0, OnSubmitChat, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    s_Host = nullptr;
}
