// The server's host of the plugin interface (hosts LOCAL_SERVER and DEDICATED_SERVER,
// Decomp/PluginServer.h): attaching and detaching the plugins, the hook sites and the server
// functions a plugin calls.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Decomp/PluginServer.h"
#include "ServerInternal.h"
#include "Server/IServerTypes.h"

class IChatClient;

// Attaches the plugins of the server (IServerImpl::Startup, once the data configuration is read):
// host LOCAL_SERVER in single player, DEDICATED_SERVER otherwise.
void ServerPluginsAttach();

// Detaches them (IServerImpl::Shutdown).
void ServerPluginsDetach();

// The chat interface the server sends through: chatClient behind the CHAT_DELIVER hooks. Null
// for null.
IChatClient* ServerPluginsWrapChatClient(IChatClient* chatClient);

// The end of IServerImpl::Startup: STARTUP_COMPLETE runs.
void ServerPluginsStartupComplete(bool result);

// IServerImpl::Update: UPDATE runs at step.
void ServerPluginsUpdate(DecompHookStep step);

// IServerImpl::OnConnect: CONNECT runs at step.
void ServerPluginsConnect(unsigned int clientID, DecompHookStep step);

// One chat line passing IServerImpl::SubmitChat: the SUBMIT_CHAT payload and the decoded text
// it points to.
struct ServerPluginsChatLine
{
    DecompServerSubmitChatArgs Args;
    wchar_t Text[CHAT_TEXT_CAPACITY];
};

// Fills line and runs the BEFORE hooks of SUBMIT_CHAT; the text is decoded only when a plugin
// has a SUBMIT_CHAT hook and the payload is display list records (isText). Returns true when a
// hook dropped the line; line.Args.Skipped is set then. line.Args.Target is the target the line
// goes to.
bool ServerPluginsSubmitChatBefore(ServerPluginsChatLine& line, ChatID sender, unsigned long size,
                                   void const* data, ChatID target, int systemID, bool isText);

// The AFTER hooks of SUBMIT_CHAT for a line ServerPluginsSubmitChatBefore filled, dropped or not.
void ServerPluginsSubmitChatAfter(ServerPluginsChatLine& line);
