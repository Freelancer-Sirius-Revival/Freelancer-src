// The functions of DecompServerApi that are not in ServerPlugins.cpp.
//
// Decomp-only.

#pragma once

#include "Decomp/PluginServer.h"

// ServerPluginConnections.cpp
int __cdecl ServerPluginGetConnection(unsigned int clientID, DecompConnectionInfo* info);
unsigned int __cdecl ServerPluginGetFrameTime();
