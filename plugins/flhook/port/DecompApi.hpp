#pragma once

// FLHook's access to the decomp's plugin interface: the host table the server gave at attach and
// wrappers of its functions.

#include "Decomp/Plugin.h"
#include "Decomp/PluginServer.h"

#include <string>

// As in Tools/Macros.hpp, which needs FLHook's precompiled header.
#ifndef DLL
	#ifndef FLHOOK
		#define DLL __declspec(dllimport)
	#else
		#define DLL __declspec(dllexport)
	#endif
#endif

namespace DecompApi
{
	// The host table; null outside attach and detach.
	extern const DecompPluginHost* g_Host;

	// The server's functions (g_Host->Server).
	const DecompServerApi& Server();

	// For FLHook's plugins too: the state of a client's connection, and a setting of
	// decomp_extended.ini. Both return false when the server refuses.
	DLL bool GetConnection(unsigned int client, DecompConnectionInfo& info);
	DLL bool SetSetting(const char* section, const char* key, const std::string& value);

	// Writes a line to the game's log.
	void Log(const std::string& text);

	// Encodes a UTF-16 RDL XML document into a binary display list. Returns the size in bytes,
	// 0 on an XML error or when the result does not fit.
	unsigned int RdlFromXml(const std::wstring& xml, void* out, unsigned int capacity);

	// The plain text of a binary display list.
	std::wstring RdlToText(const void* rdl, unsigned int size);

	// Submits a chat line as from sender, with the server's routing and the SUBMIT_CHAT hooks,
	// FLHook's own hook included.
	void SubmitChat(unsigned int sender, unsigned int target, const void* rdl, unsigned int size, int systemID);

	// Submits a chat line as the original server function did: FLHook's own SUBMIT_CHAT hook lets
	// it pass. Used where FLHook called the game's SubmitChat behind its own hook.
	void SubmitChatPastFlhook(unsigned int sender, unsigned int target, const void* rdl, unsigned int size, int systemID);

	// True while SubmitChatPastFlhook runs.
	bool IsSubmittingPastFlhook();

	// Whether the server handles text, a chat line after its '/', as one of its own commands.
	bool IsServerChatCommand(const wchar_t* text);

	// Whether the DLL at path imports FLHook.dll: a plugin built for FLHook on the original
	// game, which cannot work with the decomp.
	bool ImportsFlhookDll(const std::wstring& path);
} // namespace DecompApi
