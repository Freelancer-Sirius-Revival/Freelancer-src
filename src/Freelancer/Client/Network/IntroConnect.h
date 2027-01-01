// Declaration of ComputeInitialEnvironment, the first state of the client, and of the request of the
// command line to join a server.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

#include "Core/ClientState.h"

#include <string>

// WinMain hands the result to EnterClientState. Returns the first client state:
// CLIENT_STATE_MENU (the normal case), CLIENT_STATE_BASE or CLIENT_STATE_SPACE when the [Login]
// auto-login succeeded, CLIENT_STATE_QUIT when it failed.
ClientState ComputeInitialEnvironment();

// The switches -I and -L of the command line. The client goes to the server list on its own, joins
// the first server that matches and loads the first character that matches. Each flag is cleared
// when its step begins, so that the player can use the menus normally afterwards.
struct AutoConnectRequest
{
    bool OpenServerList = false;
    bool InternetServerList = false;
    bool JoinServer = false;
    bool LoadCharacter = false;
    std::wstring Server;       // start of the name or address, empty for any server
    std::wstring Password;     // empty: the player is asked
    std::wstring Character;    // start of the name, empty for any character

    // value is [[character]@][server[:password]].
    void Parse(const char* value, bool internet);
};

extern AutoConnectRequest g_AutoConnect;
