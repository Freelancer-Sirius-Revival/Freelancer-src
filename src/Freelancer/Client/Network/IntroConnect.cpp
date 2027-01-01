// Computes the state the client starts in: the main menu, or, when freelancer.ini [Login] names
// a login and a character, the base or space after an automatic connect and login. Also reads the
// request of the command line to join a server.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "IntroConnect.h"

#include "Core/Player.h"
#include "ConnectFlow.h"
#include "Core/Globals.h"
#include "LoginMgr.h"

#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/FLIDMaker.h"

#include <string>
#include <string.h>
#include <windows.h>

AutoConnectRequest g_AutoConnect;

namespace
{
    // The multiplayer session test: whether a server record has a valid address and session.
    // Retail: 0x005accb0
    bool MenuMPSessionIsReady(const ServerInfo* server)
    {
        if (!server->AddressValid)
            return false;
        if (!server->SessionValid)
            return false;
        return true;
    }

    std::wstring WidenSwitchValue(const char* value)
    {
        wchar_t text[0x200] = {}; // as long as the command line can be
        MultiByteToWideChar(CP_ACP, 0, value, -1, text, _countof(text));
        return text;
    }
} // namespace

void AutoConnectRequest::Parse(const char* value, bool internet)
{
    OpenServerList = true;
    InternetServerList = internet;
    JoinServer = true;

    Server = WidenSwitchValue(value);
    const size_t colon = Server.find(L':');
    if (colon != std::wstring::npos)
    {
        Password = Server.substr(colon + 1);
        Server.erase(colon);
    }
    const size_t at = Server.find(L'@');
    if (at != std::wstring::npos)
    {
        LoadCharacter = true;
        Character = Server.substr(0, at);
        Server.erase(0, at + 1);
    }
}

// Retail: 0x005b20a0
ClientState ComputeInitialEnvironment()
{
    // The default result is the menu (CIntroFocus).
    ClientState result = CLIENT_STATE_MENU;
    // The [Login] auto-login: CLoginMgr::LoadConfig fills both names from [Login].
    const bool autoLogin =
        !g_LoginMgr.GetLoginName().empty() && g_LoginMgr.GetSelectCharacterName()[0] != 0;
    if (!autoLogin)
        return result;

    if (SinglePlayer() || MenuMPSessionIsReady(&g_LoginMgr.GetCurrentServer()))
    {
        result = CLIENT_STATE_QUIT;
        if (ConnectAndLogin(g_Display.INIPath.Text) &&
            g_LoginMgr.RequestCharacterInfo() != SERVER_WAIT_FAILED &&
            g_LoginMgr.SelectAutoCharacter())
        {
            // With a player base the client starts docked there, otherwise in space.
            result = IsSetID(GetPlayerBaseID()) ? CLIENT_STATE_BASE
                                                                  : CLIENT_STATE_SPACE;
        }
        if (result == CLIENT_STATE_QUIT)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, "ComputeInitialEnvironment() failed - exiting Freelancer");
        }
    }
    return result;
}
