// The game's host of the plugin interface (host GAME, Decomp/PluginClient.h): attaching and
// detaching the plugins, the hook sites and the client functions a plugin calls.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Decomp/PluginClient.h"

// Attaches the plugins of [Plugins] game (WinMain, once the engine is up).
void ClientPluginsAttach();

// Detaches them (WinMain, after the frame loop).
void ClientPluginsDetach();

// A session started on the local or a remote server (StartServer): the settings plugins changed
// in single player return to their values for a multiplayer session, then SESSION_START runs.
void ClientPluginsSessionStart();

// The session ends (ShutdownServerConnection): SESSION_END runs.
void ClientPluginsSessionEnd();

// The end of a client frame: FRAME runs.
void ClientPluginsFrame(float deltaSeconds);

// ShipAnimation (ClientShipAnimation.cpp): the bay (script null) or a script of the player's
// ship; every frame the finished runs leave the animation list, and the playbacks of a ship that
// is gone are freed; Release frees them all.
int ClientShipAnimation(char const* script, DecompAnimationDirection direction);
void ClientShipAnimationsUpdate(float deltaSeconds);
void ClientShipAnimationsRelease();

// A plugin of the game has a hook for hookID at step.
bool ClientPluginsHaveHook(DecompClientHook hookID, DecompHookStep step);

// Calls the plugins' hooks for hookID at step. Returns true when a BEFORE hook refused.
bool ClientPluginsRun(DecompClientHook hookID, DecompHookStep step, void* args);
