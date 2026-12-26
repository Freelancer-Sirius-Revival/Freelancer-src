// fl_probe_sample_server.dll: a server plugin of the probe's tests (scenario mp_plugin_load.ini).
// It uses only the C interface (no build stamp), declines the game's single player server, and
// logs each server hook and step the first time it runs, the calls of a client with their number. The chat line "sample" from a player is
// dropped; the plugin answers it with one chat line to that player (SendChat) and logs the
// player's name and system (GetPlayer) and the number of connected players (NextPlayer).
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginServer.h"

#include <stdio.h>
#include <wchar.h>

DECOMP_PLUGIN_DECLARE("fl_probe_sample", "");

namespace
{
    const DecompPluginHost* s_Host = nullptr;
    // One flag per hook id and step: set once the hook has been logged.
    bool s_Logged[DECOMP_SERVER_HOOK_COUNT][2] = {};

    void Log(const char* text)
    {
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, text);
    }

    bool FirstCall(DecompServerHook hookID, DecompHookStep step)
    {
        if (s_Logged[hookID][step])
            return false;
        s_Logged[hookID][step] = true;
        return true;
    }

    const char* StepName(DecompHookStep step)
    {
        return step == DECOMP_HOOK_BEFORE ? "before" : "after";
    }

    int __cdecl OnStartup(void* context, void* args)
    {
        const DecompServerStartupArgs* const startup = static_cast<DecompServerStartupArgs*>(args);
        if (FirstCall(DECOMP_SERVER_STARTUP_COMPLETE, DECOMP_HOOK_AFTER))
        {
            char text[0x80];
            sprintf_s(text, "hook STARTUP_COMPLETE after: result %d", startup->Result);
            Log(text);
        }
        return DECOMP_CONTINUE;
    }

    int __cdecl OnUpdate(void* context, void* args)
    {
        const DecompHookStep step = (DecompHookStep)(int)(intptr_t)context;
        if (FirstCall(DECOMP_SERVER_UPDATE, step))
        {
            char text[0x80];
            sprintf_s(text, "hook UPDATE %s", StepName(step));
            Log(text);
        }
        return DECOMP_CONTINUE;
    }

    int __cdecl OnConnect(void* context, void* args)
    {
        const DecompHookStep step = (DecompHookStep)(int)(intptr_t)context;
        const DecompServerConnectArgs* const connect = static_cast<DecompServerConnectArgs*>(args);
        if (FirstCall(DECOMP_SERVER_CONNECT, step))
        {
            char text[0x80];
            sprintf_s(text, "hook CONNECT %s: client %u", StepName(step), connect->ClientID);
            Log(text);
        }
        return DECOMP_CONTINUE;
    }

    // Answers the line "sample" and drops it.
    int __cdecl OnSubmitChat(void* context, void* args)
    {
        const DecompHookStep step = (DecompHookStep)(int)(intptr_t)context;
        DecompServerSubmitChatArgs* const chat = static_cast<DecompServerSubmitChatArgs*>(args);
        const bool sample = chat->Text != nullptr && wcscmp(chat->Text, L"sample") == 0;
        if (FirstCall(DECOMP_SERVER_SUBMIT_CHAT, step) || sample)
        {
            char text[0x100];
            sprintf_s(text, "hook SUBMIT_CHAT %s: sender %u, target 0x%x, text \"%ls\", skipped %d",
                      StepName(step), chat->Sender, chat->Target,
                      chat->Text != nullptr ? chat->Text : L"(none)", chat->Skipped);
            Log(text);
        }
        if (step != DECOMP_HOOK_BEFORE || !sample || chat->Sender == 0)
            return DECOMP_CONTINUE;

        DecompPlayerInfo player = {sizeof(player)};
        unsigned int players = 0;
        for (unsigned int id = s_Host->Server->NextPlayer(0); id != 0; id = s_Host->Server->NextPlayer(id))
            ++players;
        if (s_Host->Server->GetPlayer(chat->Sender, &player) != 0)
        {
            char text[0x100];
            sprintf_s(text, "player %u: name \"%ls\", system 0x%x, base 0x%x, players %u",
                      player.ClientID, player.Name, player.SystemID, player.BaseID, players);
            Log(text);
        }
        unsigned char rdl[0x200];
        unsigned int size = 0;
        if (s_Host->RdlFromXml(L"<?xml version=\"1.0\" encoding=\"UTF-16\"?><RDL><PUSH/>"
                               L"<TEXT>fl_probe sample answer</TEXT><PARA/><POP/></RDL>",
                               rdl, sizeof(rdl), &size) != 0)
        {
            s_Host->Server->SendChat(chat->Sender, 0, rdl, size);
            Log("answer sent");
        }
        else
        {
            Log("RdlFromXml failed");
        }
        return DECOMP_SKIP;
    }

    int __cdecl OnChatDeliver(void* context, void* args)
    {
        const DecompServerChatDeliverArgs* const deliver = static_cast<DecompServerChatDeliverArgs*>(args);
        if (FirstCall(DECOMP_SERVER_CHAT_DELIVER, DECOMP_HOOK_BEFORE))
        {
            char text[0x80];
            sprintf_s(text, "hook CHAT_DELIVER before: target %u, partner 0x%x, rdl %d",
                      deliver->Target, deliver->Partner, deliver->IsRdl);
            Log(text);
        }
        return DECOMP_CONTINUE;
    }

    // A call of a client (LOGIN to TERMINATE_TRADE). context: the hook id * 2 + the step.
    int __cdecl OnClientCall(void* context, void* args)
    {
        const int value = (int)(intptr_t)context;
        const DecompServerHook hookID = (DecompServerHook)(value / 2);
        const DecompHookStep step = (DecompHookStep)(value % 2);
        const DecompServerCallArgs* const call = static_cast<DecompServerCallArgs*>(args);
        if (FirstCall(hookID, step))
        {
            char text[0x80];
            sprintf_s(text, "client call %d %s: client %u, info %d, skipped %d", (int)hookID, StepName(step),
                      call->ClientID, call->Info != nullptr ? 1 : 0, call->Skipped);
            Log(text);
        }
        return DECOMP_CONTINUE;
    }

    void* StepContext(DecompHookStep step)
    {
        return (void*)(intptr_t)step;
    }
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    if (host->Host != DECOMP_HOST_DEDICATED_SERVER || host->Server == nullptr)
        return 0;
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_SERVER_STARTUP_COMPLETE, DECOMP_HOOK_AFTER, 0, OnStartup,
                       StepContext(DECOMP_HOOK_AFTER));
    for (int step = DECOMP_HOOK_BEFORE; step <= DECOMP_HOOK_AFTER; ++step)
    {
        const DecompHookStep hookStep = (DecompHookStep)step;
        host->RegisterHook(host->Plugin, DECOMP_SERVER_UPDATE, hookStep, 0, OnUpdate, StepContext(hookStep));
        host->RegisterHook(host->Plugin, DECOMP_SERVER_CONNECT, hookStep, 0, OnConnect, StepContext(hookStep));
        host->RegisterHook(host->Plugin, DECOMP_SERVER_SUBMIT_CHAT, hookStep, 0, OnSubmitChat,
                           StepContext(hookStep));
        for (int hookID = DECOMP_SERVER_LOGIN; hookID <= DECOMP_SERVER_TERMINATE_TRADE; ++hookID)
            host->RegisterHook(host->Plugin, (unsigned int)hookID, hookStep, 0, OnClientCall,
                               (void*)(intptr_t)(hookID * 2 + step));
    }
    host->RegisterHook(host->Plugin, DECOMP_SERVER_CHAT_DELIVER, DECOMP_HOOK_BEFORE, 0, OnChatDeliver,
                       StepContext(DECOMP_HOOK_BEFORE));
    Log("attached to the dedicated server");
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    if (s_Host != nullptr)
        Log("detached");
    s_Host = nullptr;
}
