// The game's side of the plugin interface (Decomp/PluginClient.h).
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Decomp/PluginClient.h"

// Loads the plugins of [Plugins] game.
void ClientPluginsAttach();

void ClientPluginsDetach();

// Runs the SESSION_START hooks. Before a multiplayer session, the settings that plugins changed in
// single player get their old values back.
void ClientPluginsSessionStart();

// Runs the SESSION_END hooks and frees the ship animations.
void ClientPluginsSessionEnd();

// Runs the FRAME hooks.
void ClientPluginsFrame(float deltaSeconds);

// ShipAnimation of the plugin interface; a null script stands for the bay. The update ends the runs
// that are over and frees the playbacks of a ship that is gone.
int ClientShipAnimation(char const* script, DecompAnimationDirection direction);
void ClientShipAnimationsUpdate(float deltaSeconds);
void ClientShipAnimationsRelease();

bool ClientPluginsHaveHook(DecompClientHook hookID, DecompHookStep step);

// True when a BEFORE hook refused.
bool ClientPluginsRun(DecompClientHook hookID, DecompHookStep step, void* args);
