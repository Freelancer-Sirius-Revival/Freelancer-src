// The functions of DecompServerApi (Decomp/PluginServer.h) that have a file of their own. The table
// is in ServerPlugins.cpp.
//
// Decomp-only.

#pragma once

#include "Decomp/PluginServer.h"

// ServerPluginConnections.cpp
int __cdecl ServerPluginGetConnection(unsigned int clientID, DecompConnectionInfo* info);
unsigned int __cdecl ServerPluginGetFrameTime();

// ServerPluginPlayers.cpp
unsigned int __cdecl ServerPluginAddEquipment(unsigned int clientID, unsigned int archID, int count,
                                              float health, char const* hardpoint, int mission);
int __cdecl ServerPluginSetEquipment(unsigned int clientID, void const* equipment);
