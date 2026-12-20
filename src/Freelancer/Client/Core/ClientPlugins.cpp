// The game's host of the plugin interface (ClientPlugins.h): the table of client functions and
// the calls of the shared loader (Common/PluginHost.h).
//
// Decomp-only: no retail counterpart.

#include "ClientPlugins.h"

#include "ClientState.h"
#include "ClientValues.h"
#include "Core/Player.h"
#include "GameFlow/LocationController.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Network/LoginMgr.h"
#include "Space/Letterbox.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Common/Archetype.h"
#include "Common/BaseData.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Audio/Voice.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "Common/PluginHost.h"
#include "Common/RenderDisplayList.h"
#include "Server/IServer.h"

#include <windows.h>

#include <map>
#include <string>
#include <string.h>

// Constants local to this file.
namespace
{
    // The bits of a client id that make its chat id.
    constexpr unsigned int CHAT_ID_PLAYER_MASK = 0xffff;

    // IChatServer::SubmitChat's system id when the sender names none.
    constexpr int NO_CHAT_SYSTEM = -1;

    // CTextNode's length that takes the whole text.
    constexpr int WHOLE_TEXT = -1;
} // namespace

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
        CTextNode node(text, WHOLE_TEXT);
        RdlAppendNode(rdl, node.Clone());
        CBinaryRDLWriter writer;
        char buffer[0x400];
        unsigned int size = 0;
        if (!writer.WriteBuffer(rdl, buffer, sizeof(buffer), size))
            return 0;
        chatServer->SubmitChat(ChatID(GetPlayerConnectionID() & CHAT_ID_PLAYER_MASK), size, buffer,
                               ChatID(target), NO_CHAT_SYSTEM);
        return 1;
    }

    void __cdecl GetPlayerState(DecompClientPlayerState* state)
    {
        if (state == nullptr || state->Size < sizeof(DecompClientPlayerState))
            return;
        DecompClientPlayerState result = {sizeof(DecompClientPlayerState)};
        result.SinglePlayer = SinglePlayer() ? 1 : 0;
        result.InSpace = GetPlayerShipID() != 0 && GetPlayerBaseID() == 0 ? 1 : 0;
        CShip* const ship = result.InSpace != 0 ? GetPlayerShipObject() : nullptr;
        IObjRW* const target = ship != nullptr ? ship->GetTarget() : nullptr;
        unsigned int type = 0;
        if (target != nullptr && target->GetType(type) == 0 && (type & OBJ_WAYPOINT) != 0)
        {
            Vector const& position = target->GetPosition();
            result.TargetIsWaypoint = 1;
            result.Waypoint[0] = position.x;
            result.Waypoint[1] = position.y;
            result.Waypoint[2] = position.z;
        }
        *state = result;
    }

    int __cdecl EnterBase(unsigned int baseID)
    {
        if (!SinglePlayer() || GetPlayerBaseID() == 0 || IsLetterboxVisible())
            return 0;
        BaseData const* const base = BaseDataListGet()->GetBaseData(baseID);
        if (base == nullptr || base->StartRoomID == 0)
            return 0;
        QueueClientLocationChange(base->StartRoomID, 0.0f, true);
        return 1;
    }

    // The first value of every runtime value a plugin changed in single player, by name.
    std::map<std::string, std::string> s_ValueJournal;

    int __cdecl GetValue(char const* name, char* buffer, unsigned int capacity)
    {
        return ClientValueGet(name, buffer, capacity);
    }

    int __cdecl SetValue(char const* name, char const* value)
    {
        if (!ClientValueExists(name))
            return 0;
        char original[64];
        ClientValueGet(name, original, sizeof(original));
        if (!ClientValueSet(name, value))
            return 0;
        if (SinglePlayer() && s_ValueJournal.find(name) == s_ValueJournal.end())
            s_ValueJournal[name] = original;
        return 1;
    }

    // The values of the journal back, before a multiplayer session.
    void RestoreValues()
    {
        for (std::map<std::string, std::string>::const_iterator it = s_ValueJournal.begin();
             it != s_ValueJournal.end(); ++it)
        {
            ClientValueSet(it->first.c_str(), it->second.c_str());
            g_Fdump(FDUMP_NOTICE, "Plugin value restored: %s = %s\n", it->first.c_str(),
                    it->second.c_str());
        }
        s_ValueJournal.clear();
    }

    // The single player autosave of the character list, or an empty id.
    CharacterID FindAutosave()
    {
        CharacterID found;
        if (g_LoginMgr.RequestCharacterInfo() != SERVER_WAIT_ANSWERED)
            return found;
        MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
        int count = 0;
        while (g_LoginMgr.Characters.Traverse(node, true))
            ++count;
        for (int index = 0; index < count; ++index)
        {
            CharacterSet::CharacterInfo* const info = g_LoginMgr.CharacterAt(index);
            if (info->IsAutoSave != 0)
            {
                found = info->ID;
                break;
            }
        }
        return found;
    }

    int __cdecl LoadGame(char const* fileName)
    {
        if (!SinglePlayer() || g_Server == nullptr)
            return 0;
        CharacterID charID;
        if (fileName == nullptr)
        {
            charID = FindAutosave();
        }
        else
        {
            // A file of the single player save folder.
            char path[MAX_PATH];
            if (strchr(fileName, '\\') != nullptr || strchr(fileName, '/') != nullptr ||
                strlen(fileName) >= sizeof(charID.Buffer) || !GetUserDataPath(path))
            {
                return 0;
            }
            strcat_s(path, sizeof(path), "\\Accts\\SinglePlayer\\");
            strcat_s(path, sizeof(path), fileName);
            if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
                return 0;
            strcpy_s(charID.Buffer, sizeof(charID.Buffer), fileName);
        }
        if (charID.Buffer[0] == 0)
            return 0;
        QueueLoadGameCharacter(&charID, true);
        return 1;
    }

    int __cdecl Launch()
    {
        if (GetPlayerBaseID() == 0 || IsLetterboxVisible())
            return 0;
        return CNavBar::LaunchFromBar() ? 1 : 0;
    }

    int __cdecl PlayGameSound(char const* sound, char const* voice)
    {
        if (sound == nullptr)
            return 0;
        Archetype::ISound* arch = nullptr;
        if (voice == nullptr)
        {
            IDString id;
            id.ID = CreateID(sound);
            arch = LookupClientSoundArch(&id);
        }
        else
        {
            CVoiceProfile* const profile = LookupClientVoice(CreateID(voice));
            if (profile == nullptr)
                return 0;
            arch = profile->FindMessage(CreateID(sound));
        }
        if (arch == nullptr)
            return 0;
        PlayClientSoundArchIfIdle(arch, nullptr, nullptr);
        return 1;
    }

    int __cdecl ShipAnimation(char const* script, DecompAnimationDirection direction)
    {
        return ClientShipAnimation(script, direction);
    }

    unsigned int __cdecl NicknameID(char const* nickname)
    {
        return nickname != nullptr ? CreateID(nickname) : 0;
    }

    DecompClientApi const CLIENT_API = {
        sizeof(DecompClientApi),
        SetChatInSinglePlayer,
        PostChat,
        SubmitChat,
        GetPlayerState,
        GetValue,
        SetValue,
        LoadGame,
        Launch,
        PlayGameSound,
        ShipAnimation,
        NicknameID,
        EnterBase,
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
    {
        PluginHost::RestoreSettings(DECOMP_HOST_GAME);
        RestoreValues();
    }
    DecompSessionArgs args = {sizeof(args), singlePlayer ? 1 : 0};
    ClientPluginsRun(DECOMP_CLIENT_SESSION_START, DECOMP_HOOK_AFTER, &args);
}

void ClientPluginsSessionEnd()
{
    DecompSessionArgs args = {sizeof(args), SinglePlayer() ? 1 : 0};
    ClientPluginsRun(DECOMP_CLIENT_SESSION_END, DECOMP_HOOK_BEFORE, &args);
    ClientShipAnimationsRelease();
}

void ClientPluginsFrame(float deltaSeconds)
{
    ClientShipAnimationsUpdate(deltaSeconds);
    if (!ClientPluginsHaveHook(DECOMP_CLIENT_FRAME, DECOMP_HOOK_AFTER))
        return;
    DecompFrameArgs args = {sizeof(args), deltaSeconds};
    ClientPluginsRun(DECOMP_CLIENT_FRAME, DECOMP_HOOK_AFTER, &args);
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
