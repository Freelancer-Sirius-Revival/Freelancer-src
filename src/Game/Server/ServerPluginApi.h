// Functions of DecompServerApi and hooks with a source file of their own. Decomp/PluginServer.h
// describes the functions.
//
// Decomp-only.

#pragma once

#include <cstdio>

// ServerPluginCharacters.cpp
int __cdecl ServerPluginSaveCharacter(unsigned int clientID);
unsigned int __cdecl ServerPluginReadCharacterFile(const char* fileName, char* text, unsigned int size);
int __cdecl ServerPluginWriteCharacterFile(const char* fileName, const char* text);
int __cdecl ServerPluginMoveCharacter(const wchar_t* name, const wchar_t* newName, const wchar_t* accountName);
int __cdecl ServerPluginCreateCharacter(const wchar_t* accountName, const void* info);

// The CHARACTER_SAVE hooks.
void ServerPluginsCharacterSave(unsigned int clientID, FILE* file);
