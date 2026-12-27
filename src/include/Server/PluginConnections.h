// What FLServer.exe and RemoteClient.dll tell the server for its plugins.
//
// Decomp-only.

#pragma once

#include "Common/IDTypes.h"
#include "Server/Exports.h"

// The time of the last frame of FLServer, in milliseconds.
SERVER_API void ServerPluginsSetFrameTime(unsigned int milliseconds);

// Runs the CONNECTION_LOST hooks. Returns the milliseconds to wait before the logout.
SERVER_API unsigned int ServerPluginsLogoutDelay(GameClientID clientID);
