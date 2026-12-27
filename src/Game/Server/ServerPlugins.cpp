// The plugins of the server: the functions a plugin can call, and the hooks. See ServerPlugins.h.
//
// Decomp-only.

#include "ServerPlugins.h"
#include "ServerPluginApi.h"

#include "Server/Pub.h"
#include "Server/IServerImpl.h"
#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "RPC/IClient.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "Common/Loadout.h"
#include "Common/PluginHost.h"
#include "Common/RenderDisplayList.h"
#include "ServerInternal.h"
#include "ServerPluginApi.h"
#include "GF/BaseDB.h"
#include "SaveGame.h"

#include <cstring>
#include <cwchar>

// Constants, types and helpers local to this file.
namespace
{
    constexpr DecompHost NO_PLUGIN_HOST = (DecompHost)0;
    DecompHost s_Host = NO_PLUGIN_HOST;

    // Behind the CChatDeliverFilter.
    IChatClient* s_ChatClient = nullptr;

    // Runs the CHAT_DELIVER hooks before each message.
    class CChatDeliverFilter : public IChatClient
    {
    public:
        void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size,
                               void const* data) override
        {
            if (PluginHost::HasHooks(s_Host, DECOMP_SERVER_CHAT_DELIVER, DECOMP_HOOK_BEFORE))
            {
                int const isRdl = senderID.ID != ChatAddress::GROUP_CONTROL ? 1 : 0;
                DecompServerChatDeliverArgs args = {sizeof(args), targetID.ID, senderID.ID, isRdl,
                                                    data, (unsigned int)size};
                if (PluginHost::RunHooks(s_Host, DECOMP_SERVER_CHAT_DELIVER, DECOMP_HOOK_BEFORE,
                                         &args, true) == DECOMP_SKIP)
                {
                    return;
                }
            }
            s_ChatClient->SendCommonChatMsg(targetID, senderID, size, data);
        }
    };

    CChatDeliverFilter s_ChatDeliverFilter;

    bool HasHook(DecompServerHook hookID, DecompHookStep step)
    {
        return PluginHost::HasHooks(s_Host, (unsigned int)hookID, step);
    }

    bool Run(DecompServerHook hookID, DecompHookStep step, void* args)
    {
        bool const refusable = hookID == DECOMP_SERVER_SUBMIT_CHAT ||
                               (hookID >= DECOMP_SERVER_LOGIN && hookID <= DECOMP_SERVER_TERMINATE_TRADE) ||
                               hookID == DECOMP_SERVER_DAMAGE_ENTRY || hookID == DECOMP_SERVER_EXPLOSION_HIT;
        return PluginHost::RunHooks(s_Host, (unsigned int)hookID, step, args, refusable) ==
               DECOMP_SKIP;
    }

    // The functions of DecompServerApi.

    void __cdecl SendChat(unsigned int clientID, unsigned int sender, void const* rdl,
                          unsigned int size)
    {
        if (s_ChatClient == nullptr || rdl == nullptr || size == 0)
            return;
        s_ChatClient->SendCommonChatMsg(ChatID(clientID), ChatID(sender), size, rdl);
    }

    void __cdecl SubmitChat(unsigned int sender, unsigned int target, void const* rdl,
                            unsigned int size, int systemID)
    {
        if (rdl == nullptr || size == 0)
            return;
        g_Server.SubmitChat(ChatID(sender), size, rdl, ChatID(target), (StarSystemID)systemID);
    }

    unsigned int __cdecl NextPlayer(unsigned int clientID)
    {
        // By client id, so that a walk goes on when a player leaves during it.
        unsigned int next = 0;
        for (PlayerData* slot = g_Players.TraverseActive(nullptr); slot != nullptr;
             slot = g_Players.TraverseActive(slot))
        {
            unsigned int const slotID = (unsigned int)slot->ClientID;
            if (slotID > clientID && (next == 0 || slotID < next))
                next = slotID;
        }
        return next;
    }

    int __cdecl GetPlayer(unsigned int clientID, DecompPlayerInfo* info)
    {
        GameClientID const id = (GameClientID)clientID;
        if (info == nullptr || info->Size < sizeof(DecompPlayerInfo) || !g_Players.IsValid(id))
            return 0;
        PlayerData const& player = g_Players[id];
        DecompPlayerInfo result = {sizeof(DecompPlayerInfo)};
        result.ClientID = clientID;
        result.SystemID = (unsigned int)player.SystemID;
        result.BaseID = IsSetID(player.CurrentBase) ? (unsigned int)player.CurrentBase : 0;
        result.ShipID = result.BaseID == 0 ? (unsigned int)player.ShipObjectID : 0;
        result.GroupID = (unsigned int)g_Players.GetGroupID(id);
        result.Admin = SinglePlayer() || (player.Account != nullptr && player.Account->Admin) ? 1 : 0;
        if (player.HasSelectedCharacter())
            wcsncpy_s(result.Name, DECOMP_PLAYER_NAME_CHARS, player.GetCharacterName(), _TRUNCATE);
        *info = result;
        return 1;
    }

    int __cdecl SaveGame(unsigned int clientID, char const* fileName, wchar_t const* description)
    {
        GameClientID const id = (GameClientID)clientID;
        // Only a name, so that the file stays in the folder of the account.
        if (fileName == nullptr || fileName[0] == '\0' || strchr(fileName, '\\') != nullptr ||
            strchr(fileName, '/') != nullptr || strchr(fileName, ':') != nullptr ||
            !g_Players.IsValid(id))
        {
            return 0;
        }
        return g_Players[id].SaveGame(fileName, description, 0) ? 1 : 0;
    }

    int __cdecl MovePlayer(unsigned int clientID, unsigned int systemID, float const position[3],
                           float const orientation[9])
    {
        GameClientID const id = (GameClientID)clientID;
        if (position == nullptr || orientation == nullptr || systemID == 0 ||
            !g_Players.IsValid(id))
        {
            return 0;
        }
        Vector const target = {position[0], position[1], position[2]};
        Matrix const rotation(orientation[0], orientation[1], orientation[2], orientation[3],
                              orientation[4], orientation[5], orientation[6], orientation[7],
                              orientation[8]);
        return Server_MovePlayerShip(id, target, &rotation, (StarSystemID)systemID) ? 1 : 0;
    }

    unsigned int __cdecl GetLoadoutArchetype(unsigned int loadoutID)
    {
        Loadout::Map const* const loadout = Loadout::Get(loadoutID);
        return loadout != nullptr ? (unsigned int)loadout->ShipArchetypeID : 0;
    }

    int __cdecl IsChatCommand(const wchar_t* text)
    {
        return text != nullptr && Server_IsChatCommand(text) ? 1 : 0;
    }

    int __cdecl GetCharacterFileName(const wchar_t* characterName, char* fileName, unsigned int size)
    {
        if (characterName == nullptr || characterName[0] == L'\0' || fileName == nullptr)
            return 0;
        char name[MAX_PATH];
        Server_AccountDirName(name, characterName);
        return strcpy_s(fileName, size, name) == 0 ? 1 : 0;
    }

    unsigned int __cdecl GetGoodsForSale(unsigned int baseID, unsigned int* goods, unsigned int capacity)
    {
        BaseEntry const* const entry = IsSetID(baseID) ? GetBaseDB()->FindBase((UniverseBaseID)baseID) : nullptr;
        if (entry == nullptr || goods == nullptr)
            return 0;
        unsigned int count = 0;
        for (auto const& [goodID, marketGood] : entry->Data->Market)
        {
            bool const sold = marketGood.Type == TRANSACTION_BUY_AND_SELL ||
                              marketGood.Type == TRANSACTION_SALE_ONLY;
            if (sold && count < capacity)
                goods[count++] = (unsigned int)marketGood.GoodID;
        }
        return count;
    }

    DecompServerApi const SERVER_API_TABLE = {
        sizeof(DecompServerApi),
        SendChat,
        SubmitChat,
        NextPlayer,
        GetPlayer,
        SaveGame,
        MovePlayer,
        GetLoadoutArchetype,
        IsChatCommand,
        GetCharacterFileName,
        GetGoodsForSale,
        ServerPluginGetConnection,
        ServerPluginGetFrameTime,
        ServerPluginAddEquipment,
        ServerPluginSetEquipment,
        ServerPluginSaveCharacter,
        ServerPluginReadCharacterFile,
        ServerPluginWriteCharacterFile,
        ServerPluginMoveCharacter,
        ServerPluginCreateCharacter,
    };
} // namespace

void ServerPluginsAttach()
{
    s_Host = SinglePlayer() ? DECOMP_HOST_LOCAL_SERVER : DECOMP_HOST_DEDICATED_SERVER;
    PluginHost::HostTables const tables = {nullptr, &SERVER_API_TABLE, DECOMP_SERVER_HOOK_COUNT};
    PluginHost::Attach(s_Host, tables);
}

void ServerPluginsDetach()
{
    if (s_Host == NO_PLUGIN_HOST)
        return;
    PluginHost::Detach(s_Host);
    s_Host = NO_PLUGIN_HOST;
}

IChatClient* ServerPluginsWrapChatClient(IChatClient* chatClient)
{
    s_ChatClient = chatClient;
    return chatClient != nullptr ? &s_ChatDeliverFilter : nullptr;
}

void ServerPluginsStartupComplete(bool result)
{
    if (!HasHook(DECOMP_SERVER_STARTUP_COMPLETE, DECOMP_HOOK_AFTER))
        return;
    DecompServerStartupArgs args = {sizeof(args), result ? 1 : 0};
    Run(DECOMP_SERVER_STARTUP_COMPLETE, DECOMP_HOOK_AFTER, &args);
}

void ServerPluginsShutdown()
{
    DecompServerShutdownArgs args = {sizeof(args)};
    ServerPluginsRunHooks(DECOMP_SERVER_SHUTDOWN, DECOMP_HOOK_BEFORE, &args);
}

void ServerPluginsUpdate(DecompHookStep step)
{
    if (!HasHook(DECOMP_SERVER_UPDATE, step))
        return;
    DecompServerUpdateArgs args = {sizeof(args)};
    Run(DECOMP_SERVER_UPDATE, step, &args);
}

void ServerPluginsConnect(GameClientID clientID, DecompHookStep step)
{
    if (!HasHook(DECOMP_SERVER_CONNECT, step))
        return;
    DecompServerConnectArgs args = {sizeof(args), (unsigned int)clientID};
    Run(DECOMP_SERVER_CONNECT, step, &args);
}

bool ServerPluginsRunHooks(DecompServerHook hookID, DecompHookStep step, void* args)
{
    return HasHook(hookID, step) && Run(hookID, step, args);
}

bool ServerPluginsClientCall(DecompServerHook hookID, DecompHookStep step, DecompServerCallArgs& args)
{
    return ServerPluginsRunHooks(hookID, step, &args);
}

bool ServerPluginsSubmitChatBefore(ServerPluginsChatLine& line, ChatID sender, unsigned long size,
                                   void const* data, ChatID target, StarSystemID systemID, bool isText)
{
    isText = isText && data != nullptr && target.ID != ChatAddress::GROUP_CONTROL;
    line.Args = {sizeof(DecompServerSubmitChatArgs), sender.ID, target.ID, (int)systemID, data,
                 (unsigned int)size, isText ? line.Text : nullptr, 0};
    line.Text[0] = L'\0';
    bool const before = HasHook(DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_BEFORE);
    if (!before && !HasHook(DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_AFTER))
        return false;
    if (isText)
    {
        // The result is false for text with a style, but the text is complete.
        CBinaryRDLReader reader;
        unsigned int ignored = 0;
        reader.ExtractTextFromBuffer(line.Text, sizeof(line.Text) / sizeof(line.Text[0]) - 1,
                                     ignored, static_cast<char const*>(data), (unsigned int)size);
        line.Text[sizeof(line.Text) / sizeof(line.Text[0]) - 1] = L'\0';
    }
    line.Args.Skipped = before && Run(DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_BEFORE, &line.Args) ? 1 : 0;
    return line.Args.Skipped != 0;
}

void ServerPluginsSubmitChatAfter(ServerPluginsChatLine& line)
{
    if (HasHook(DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_AFTER))
        Run(DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_AFTER, &line.Args);
}
