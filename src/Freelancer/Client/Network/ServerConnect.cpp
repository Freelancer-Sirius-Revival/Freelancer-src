// Loading of the server module (Server.dll, or the DLL that [Freelancer] local_server names),
// getting its IServer and IChatServer interfaces, starting and shutting down the connection, and
// the local server tick.
//
// The functions are described in ServerConnect.h.
//
// Retail: freelancer.exe, network\ServerConnect.cpp.

#include "ServerConnect.h"

#include "NeuroNet/Chat/ChatInit.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "Common/CmnMisc.h"
#include "ConnectFlow.h"
#include "DACOM/DACOM.h"
#include "Decomp/TextBuffer.h"
#include "Core/FrameTimer.h"
#include "Core/MainCommandHandler.h"
#include "LoginMgr.h"
#include "Interface/Pages/MenuNavState.h"
#include "Space/PlayerSpawn.h"
#include "Core/ClientPlugins.h"

#include <string.h>
#include <windows.h>

IServer* g_Server = nullptr;
IChatServer* g_ChatServer = nullptr;

// Types and helpers local to this file.
namespace
{
    HMODULE s_ServerModule = nullptr;
    IServer* s_LoadedServer = nullptr;
    IChatServer* s_LoadedChatServer = nullptr;

    typedef IServer*(__cdecl* GetServerInterfaceFn)();
    typedef IChatServer*(__cdecl* GetChatServerInterfaceFn)();

    // Whether the menu has an intro mode request pending.
    // Retail: 0x00564b00
    bool IsIntroModeRequested()
    {
        return MenuNavGetIntroModeRequest() != INTRO_MODE_NONE;
    }
} // namespace

// Neither GetProcAddress result is tested.
// Retail: 0x005b6f40
IServer* LoadServerModule(char const* dllName)
{
    s_ServerModule = LoadLibraryA(dllName);
    if (s_ServerModule == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Connect - failed to LoadLibrary(%s)\n",
              __FILE__, __LINE__, dllName);
        return s_LoadedServer;
    }
    s_LoadedServer = reinterpret_cast<GetServerInterfaceFn>(
        GetProcAddress(s_ServerModule, "GetServerInterface"))();
    s_LoadedChatServer = reinterpret_cast<GetChatServerInterfaceFn>(
        GetProcAddress(s_ServerModule, "GetChatServerInterface"))();
    return s_LoadedServer;
}

// Retail: 0x005b6fb0
IServer* GetLoadedServer()
{
    return s_LoadedServer;
}

// Retail: 0x005b6fc0
IChatServer* GetLoadedChatServer()
{
    return s_LoadedChatServer;
}

// Retail: 0x005b6fd0
void FreeServerModule()
{
    if (s_ServerModule == nullptr)
        return;

    FreeLibrary(s_ServerModule);
    s_ServerModule = nullptr;
    s_LoadedChatServer = nullptr;
    s_LoadedServer = nullptr;
}

// A pending intro mode keeps the connection alive. The lists and databases are cleared either way.
// Retail: 0x005a8260
void ShutdownServerConnection()
{
    if (!IsIntroModeRequested())
    {
        ChatResetForDisconnect(); // returns at once in single player
        if (g_Server != nullptr)
        {
            // Decomp-only: the plugins learn the session ends (ClientPlugins.h).
            ClientPluginsSessionEnd();
            g_LoginMgr.Logout();
            g_Server->Shutdown();
            FreeServerModule();
            g_Server = nullptr;
            g_ChatServer = nullptr;
        }
        SetPlayerConnectionID(NO_CLIENT_ID);
    }
    TeardownConnectLists();
    CleanUpDatabases();
}

// Start the configured local server in single player or the remote server interface in multiplayer.
// Retail: 0x005a8080
bool StartServer(char const* iniPath)
{
    RefreshLoadingProgress();
    ShutdownServerConnection();
    RefreshLoadingProgress();

    if (SinglePlayer())
    {
        LoadServerModule(g_LoginMgr.GetLocalServerModule());
        SetMultiPlayer(false);
    }
    else
    {
        LoadServerModule("RemoteServer.dll");
        SetMultiPlayer(true);
    }
    RefreshLoadingProgress();

    g_Server = GetLoadedServer();
    g_ChatServer = GetLoadedChatServer();
    if (g_Server == nullptr)
    {
        return false;
    }

    // The fields not set below are zero.
    StartupInfo info;
    memset(&info, 0, sizeof(info));
    // nullptr names the exe's own module.
    GetModuleFileNameA(nullptr, info.ModulePath, MAX_PATH);
    CopyToBuffer(info.INIPath, iniPath);
    info.MaxPlayers = 1;
    info.Port = DEFAULT_GAME_SERVER_PORT;
    info.AllowPvp = true;
    info.AllowNewPlayers = true;
    if (!g_Server->Startup(info))
        return false;
    // Decomp-only: the plugins learn of the new session (ClientPlugins.h).
    ClientPluginsSessionStart();
    return true;
}

void QuitOrDisconnect()
{
    if (SinglePlayer())
        SetClientQuitRequested(true);
    else
        g_ServerDisconnected = true;
}

IServer* GetLocalServerInterface()
{
    return g_Server;
}

void TickLocalServer(float deltaSeconds)
{
    if (g_Server == nullptr || ShouldSkipLocalServerTick())
    {
        return;
    }
    g_Server->Update();
    g_Server->ElapseTime(deltaSeconds);
}
