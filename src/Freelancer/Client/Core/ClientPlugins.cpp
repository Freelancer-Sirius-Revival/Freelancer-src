// The game's host of the plugin interface (ClientPlugins.h): the table of client functions and
// the calls of the shared loader (Common/PluginHost.h).
//
// Decomp-only: no retail counterpart.

#include "ClientPlugins.h"

#include "NeuroNet/Chat/ChatInit.h"
#include "Network/LoginMgr.h"
#include "Space/PlayerSpawn.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/CmnMisc.h"
#include "Common/PluginHost.h"
#include "Common/RenderDisplayList.h"
#include "Server/IServer.h"

// Helpers local to this file.
namespace
{
    void __cdecl SetChatInSinglePlayer(int enabled)
    {
        ChatSetInSinglePlayer(enabled != 0);
    }

    void __cdecl PostChat(void const* rdl, unsigned int size)
    {
        if (rdl == nullptr || size == 0)
            return;
        ChatDispatchIncoming(CHAT_ID_NONE, rdl, size);
    }

    int __cdecl SubmitChat(unsigned int target, wchar_t const* text)
    {
        IChatServer* const chatServer = g_ChatServer;
        if (chatServer == nullptr || text == nullptr)
            return 0;
        RenderDisplayList rdl;
        CTextNode node(text, -1);
        RdlAppendNode(rdl, node.Clone());
        CBinaryRDLWriter writer;
        char buffer[0x400];
        unsigned int size = 0;
        if (!writer.WriteBuffer(rdl, buffer, sizeof(buffer), size))
            return 0;
        chatServer->SubmitChat(ChatID(GetPlayerConnectionID() & 0xffff), size, buffer,
                               ChatID(target), -1);
        return 1;
    }

    DecompClientApi const CLIENT_API = {
        sizeof(DecompClientApi),
        SetChatInSinglePlayer,
        PostChat,
        SubmitChat,
    };
} // namespace

void ClientPluginsAttach()
{
    PluginHost::HostTables const tables = {&CLIENT_API, nullptr, DECOMP_CLIENT_HOOK_COUNT};
    PluginHost::Attach(DECOMP_HOST_GAME, tables);
}

void ClientPluginsDetach()
{
    PluginHost::Detach(DECOMP_HOST_GAME);
}

void ClientPluginsSessionStart()
{
    bool const singlePlayer = SinglePlayer();
    if (!singlePlayer)
        PluginHost::RestoreSettings(DECOMP_HOST_GAME);
    DecompSessionArgs args = {sizeof(args), singlePlayer ? 1 : 0};
    ClientPluginsRun(DECOMP_CLIENT_SESSION_START, DECOMP_HOOK_AFTER, &args);
}

void ClientPluginsSessionEnd()
{
    DecompSessionArgs args = {sizeof(args), SinglePlayer() ? 1 : 0};
    ClientPluginsRun(DECOMP_CLIENT_SESSION_END, DECOMP_HOOK_BEFORE, &args);
}

bool ClientPluginsHaveHook(DecompClientHook hookID, DecompHookStep step)
{
    return PluginHost::HasHooks(DECOMP_HOST_GAME, (unsigned int)hookID, step);
}

bool ClientPluginsRun(DecompClientHook hookID, DecompHookStep step, void* args)
{
    bool const refusable = hookID == DECOMP_CLIENT_CHAT_SUBMIT;
    return PluginHost::RunHooks(DECOMP_HOST_GAME, (unsigned int)hookID, step, args, refusable) ==
           DECOMP_SKIP;
}
