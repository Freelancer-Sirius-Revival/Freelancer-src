// The functions of DecompServerApi (Decomp/PluginServer.h) that have a file of their own. The table
// is in ServerPlugins.cpp.
//
// Decomp-only.

#pragma once

// ServerPluginPlayers.cpp
unsigned int __cdecl ServerPluginAddEquipment(unsigned int clientID, unsigned int archID, int count,
                                              float health, char const* hardpoint, int mission);
int __cdecl ServerPluginSetEquipment(unsigned int clientID, void const* equipment);
