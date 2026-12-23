// The plugins of the server (Decomp/PluginServer.h): attaching, detaching and the hooks.
//
// Decomp-only.

#pragma once

#include "Decomp/PluginServer.h"
#include "ServerInternal.h"
#include "Server/IServerTypes.h"

class IChatClient;
class IServer;

// The configuration must be read. The host is LOCAL_SERVER in single player, otherwise
// DEDICATED_SERVER.
void ServerPluginsAttach();

void ServerPluginsDetach();

// Puts the CHAT_DELIVER hooks in front of chatClient. null gives null.
IChatClient* ServerPluginsWrapChatClient(IChatClient* chatClient);

// The STARTUP_COMPLETE hooks.
void ServerPluginsStartupComplete(bool result);

// The UPDATE hooks.
void ServerPluginsUpdate(DecompHookStep step);

// The CONNECT hooks.
void ServerPluginsConnect(unsigned int clientID, DecompHookStep step);

// The CONNECTION_LOST hooks.
void ServerPluginsConnectionLost(DecompServerConnectionLostArgs& args);

// The hooks of a call of a client. true when a BEFORE hook refused it.
bool ServerPluginsClientCall(DecompServerHook hookID, DecompHookStep step, DecompServerCallArgs& args);

// Runs the hooks of an id that cannot refuse.
void ServerPluginsRunHooks(DecompServerHook hookID, DecompHookStep step, void* args);

// The server with the hooks of the client calls in front of it (ServerPluginCalls.cpp).
IServer* ServerPluginsClientInterface();

// A line of chat and its text for the SUBMIT_CHAT hooks.
struct ServerPluginsChatLine
{
    DecompServerSubmitChatArgs Args;
    wchar_t Text[CHAT_TEXT_CAPACITY];
};

// Runs the SUBMIT_CHAT hooks. true when one of them dropped the line. A hook can change
// line.Args.Target. The text is only decoded when there is a hook and isText is true.
bool ServerPluginsSubmitChatBefore(ServerPluginsChatLine& line, ChatID sender, unsigned long size,
                                   void const* data, ChatID target, int systemID, bool isText);

// Also call it for a dropped line.
void ServerPluginsSubmitChatAfter(ServerPluginsChatLine& line);
