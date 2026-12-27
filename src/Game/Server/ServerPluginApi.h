// Functions of DecompServerApi and hooks with a source file of their own. Decomp/PluginServer.h
// describes the functions.
//
// Decomp-only.

#pragma once

#include "Common/IDTypes.h"
#include "Decomp/PluginServer.h"

#include <cstdio>

// ServerPluginConnections.cpp
int __cdecl ServerPluginGetConnection(unsigned int clientID, DecompConnectionInfo* info);
unsigned int __cdecl ServerPluginGetFrameTime();

// ServerPluginPlayers.cpp
unsigned int __cdecl ServerPluginAddEquipment(unsigned int clientID, unsigned int archID, int count,
                                              float health, char const* hardpoint, int mission);
int __cdecl ServerPluginSetEquipment(unsigned int clientID, void const* equipment);

// ServerPluginCharacters.cpp
int __cdecl ServerPluginSaveCharacter(unsigned int clientID);
unsigned int __cdecl ServerPluginReadCharacterFile(const char* fileName, char* text, unsigned int size);
int __cdecl ServerPluginWriteCharacterFile(const char* fileName, const char* text);
int __cdecl ServerPluginMoveCharacter(const wchar_t* name, const wchar_t* newName, const wchar_t* accountName);
int __cdecl ServerPluginCreateCharacter(const wchar_t* accountName, const void* info);

// The CHARACTER_SAVE hooks.
void ServerPluginsCharacterSave(GameClientID clientID, FILE* file);
