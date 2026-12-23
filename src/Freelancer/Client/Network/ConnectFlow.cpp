// The three connect paths of the client (start the server and connect, log in, or both, with an
// error dialog on failure) and the player list reset run before a connect and when it is torn
// down.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "ConnectFlow.h"

#include "NeuroNet/Chat/ChatInit.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/CmnMisc.h"
#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "LoginMgr.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "Space/PlayerSpawn.h"
#include "ServerConnect.h"
#include "Resources/StringIDs.h"
#include "Decomp/DecompStrings.h"

#include <list>

// Clear the previous player state before starting the server. Failure closes the connection.
// Retail: 0x005a8770
bool ConnectToServer(const char* iniPath)
{
    RefreshLoadingProgress();
    PreConnectReset();

    if (StartServer(iniPath))
    {
        const ServerWaitResult result = g_LoginMgr.Connect(true);
        if (result == SERVER_WAIT_ANSWERED)
        {
            return true;
        }
        // A generic failure is not reported when the server already dropped us.
        if (result == SERVER_WAIT_SESSION_FULL)
        {
            CNNError::RunModal(IDS_ERR_SERVER_FULL, true, nullptr);
        }
        else if (result == SERVER_WAIT_WRONG_PASSWORD)
        {
            CNNError::RunModal(IDS_ERR_WRONG_PASSWORD, true, nullptr);
        }
        else if (!g_ServerDisconnected)
        {
            CNNError::RunModal(IDS_ERR_CONNECT_FAILED, true, nullptr);
        }
    }

    ShutdownServerConnection();
    return false;
}

// Single player retries once to create a missing account. A failed login closes the connection.
// Retail: 0x005a8840
bool LoginToServer()
{
    if (g_Server == nullptr)
    {
        return false;
    }

    ServerWaitResult result;
    if (SinglePlayer())
    {
        g_LoginMgr.SetCreateAccount(false);
        result = g_LoginMgr.Login();
        if (result != SERVER_WAIT_ANSWERED && g_LoginMgr.GetLoginStatus() == LOGIN_NO_ACCOUNT)
        {
            g_LoginMgr.SetCreateAccount(true);
            result = g_LoginMgr.Login();
        }
    }
    else
    {
        result = g_LoginMgr.Login();
    }

    if (result == SERVER_WAIT_ANSWERED)
    {
        ChatResetForConnect(); // returns at once in single player
        return true;
    }

    if (result != SERVER_WAIT_CANCELLED)
    {
        // Keyed on the login status; a generic failure is not reported when the server already
        // dropped us.
        if (g_LoginMgr.GetLoginStatus() == LOGIN_BANNED)
        {
            CNNError::RunModal(IDS_ERR_ACCOUNT_BANNED, true, nullptr);
        }
        else if (g_LoginMgr.GetLoginStatus() == LOGIN_ALREADY_LOGGED_IN)
        {
            CNNError::RunModal(IDS_ERR_ACCOUNT_IN_USE, true, nullptr);
        }
        else if (g_LoginMgr.GetLoginStatus() == LOGIN_ACCOUNT_LOCKED)
        {
            CNNError::RunModal(IDS_ERR_ACCOUNT_LOCKED_BY_ADMIN, true, nullptr);
        }
        else if (!g_ServerDisconnected)
        {
            // A single player login fails when the saves folder cannot be set up; that case
            // gets a message of its own in place of the multiplayer account text.
            if (SinglePlayer())
                CNNError::RunModalText(DecompStrings::Get(DecompStrings::SAVES_FOLDER_FAILED), true,
                                       nullptr);
            else if (g_LoginMgr.GetLoginStatus() == LOGIN_STATUS_UNANSWERED)
                CNNError::RunModal(IDS_ERR_CONNECT_FAILED, true, nullptr);
            else
                CNNError::RunModal(IDS_ERR_ACCOUNT_NOT_VALID, true, nullptr);
        }
    }

    ShutdownServerConnection();
    return false;
}

// Retail: 0x005a8960
bool ConnectAndLogin(const char* iniPath)
{
    if (!ConnectToServer(iniPath))
    {
        return false;
    }
    return LoginToServer();
}

namespace
{
    // The steps PreConnectReset and TeardownConnectLists share.
    void ClearPlayerConnectLists()
    {
        GetPlayerCollisionGroupList().clear();
        // Neither revision counter is touched.
        GetPlayerEquipDescList().Clear();
        BestPathClear();
        ClearPlayerVisitMap();
        ClearDestroyedSolars();
        StoryStarReset();
        StoryStarSetRankUp(0);
    }
} // namespace

// Retail: 0x004c4a80
void PreConnectReset()
{
    ClearPlayerShipArchAndHealth();
    ResetPlayerWaypoints();
    ClearPlayerConnectLists();
}

// PreConnectReset without the ship archetype and health reset and the waypoint reset.
// Retail: 0x004c4bc0
void TeardownConnectLists()
{
    ClearPlayerConnectLists();
}
