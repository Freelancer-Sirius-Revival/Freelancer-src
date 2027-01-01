// fl_probe_affiliation_server.dll: a test DLL (test_plugin.h) for the scenario mp_affiliation.ini. The
// chat line "fl_probe affiliation" of a player sets the reputation of the other players in space with
// the Liberty Navy to 0. The line is not delivered.

// As in the Release build of the game's libraries, whose headers this DLL includes.
#define _ITERATOR_DEBUG_LEVEL 1

#include "test_plugin.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Server/PlayerDB.h"
#include "Server/Pub.h"

#pragma comment(lib, "../../../../../bin/Common.lib")
#pragma comment(lib, "../../../../../bin/server.lib")

namespace
{
    const char* const LOST_FACTION = "li_n_grp";

    typedef void(__fastcall* SubmitChatFn)(void* server, void* unusedEdx, unsigned int sender, unsigned long size,
                                           const void* data, unsigned int target, unsigned int systemID);

    SubmitChatFn s_SubmitChat = nullptr;

    void LoseReputation(GameClientID sender)
    {
        ReputationGroupID group = NO_AFFILIATION;
        pub::Reputation::GetReputationGroup(group, LOST_FACTION);
        for (const PlayerData& player : g_Players.ActivePlayers())
        {
            if (player.ClientID == sender || IsSetID(player.CurrentBase) || !IsSetID(player.ShipObjectID))
                continue;
            int reputation = NO_VIBE_ID;
            pub::Player::GetRep(player.ClientID, reputation);
            pub::Reputation::SetReputation(reputation, group, 0.0f);
        }
    }

    // IChatServer::SubmitChat(sender, size, data, target, systemID).
    void __fastcall OnSubmitChat(void* server, void* unusedEdx, unsigned int sender, unsigned long size,
                                 const void* data, unsigned int target, unsigned int systemID)
    {
        if (TestPlugin::ChatDataHasText(data, size, L"fl_probe affiliation"))
            LoseReputation((GameClientID)sender);
        else
            s_SubmitChat(server, unusedEdx, sender, size, data, target, systemID);
    }
} // namespace

int __cdecl TestPluginStart()
{
    s_SubmitChat = reinterpret_cast<SubmitChatFn>(TestPlugin::ReplaceServerFunction(
        "GetChatServerInterface", TestPlugin::SLOT_SUBMIT_CHAT, reinterpret_cast<void*>(&OnSubmitChat)));
    return s_SubmitChat != nullptr ? 1 : 0;
}

void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
}
