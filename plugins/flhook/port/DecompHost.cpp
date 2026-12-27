// FLHook as a server plugin of the decomp: the plugin exports, the start and stop of FLHook and the
// hooks that carry the server's calls to FLHook's handlers (source/Hooks/ServerHooks.cpp,
// source/HkIChatServer.cpp).

#include "Global.hpp"
#include "DecompApi.hpp"
#include "GameLog.hpp"
#include "DecompBuildStamp.h"

DECOMP_PLUGIN_DECLARE("flhook", DECOMP_BUILD_STAMP);

namespace
{
	int __cdecl OnShutdown(void*, void*)
	{
		IServerImplHook::Shutdown_Before();
		return DECOMP_CONTINUE;
	}

	int __cdecl OnStartupComplete(void*, void* args)
	{
		IServerImplHook::Startup_After(static_cast<DecompServerStartupArgs*>(args)->Result != 0);
		return DECOMP_CONTINUE;
	}

	int __cdecl OnUpdate(void* context, void*)
	{
		if (context == nullptr)
		{
			IServerImplHook::Update_Before();
		}
		else
		{
			IServerImplHook::Update_After();
		}
		return DECOMP_CONTINUE;
	}

	int __cdecl OnSubmitChatBefore(void*, void* args)
	{
		return IServerImplHook::SubmitChat_Before(*static_cast<DecompServerSubmitChatArgs*>(args)) ? DECOMP_SKIP : DECOMP_CONTINUE;
	}

	int __cdecl OnSubmitChatAfter(void*, void* args)
	{
		IServerImplHook::SubmitChat_After(*static_cast<DecompServerSubmitChatArgs*>(args));
		return DECOMP_CONTINUE;
	}

	int __cdecl OnChatDeliver(void*, void* args)
	{
		return IChatHook::Deliver(*static_cast<DecompServerChatDeliverArgs*>(args)) ? DECOMP_SKIP : DECOMP_CONTINUE;
	}

	int __cdecl OnConnect(void* context, void* args)
	{
		const auto client = (GameClientID)static_cast<DecompServerConnectArgs*>(args)->ClientID;
		if (context == nullptr)
		{
			IServerImplHook::OnConnect_Before(client);
		}
		else
		{
			IServerImplHook::OnConnect_After(client);
		}
		return DECOMP_CONTINUE;
	}

	int __cdecl OnCharacterSave(void*, void* args)
	{
		// The server writes the file now: no exception may leave.
		try
		{
			Hk::Ini::CharacterSave(*static_cast<DecompServerCharacterSaveArgs*>(args));
		}
		catch (const std::exception& error)
		{
			DecompApi::Log(std::format("the settings of a character were not saved: {}", error.what()));
		}
		return DECOMP_CONTINUE;
	}

	// The context is the call's row in IServerImplHook::ClientCalls.
	int __cdecl OnClientCallBefore(void* context, void* args)
	{
		const auto& call = *static_cast<const IServerImplHook::ClientCallSteps*>(context);
		return IServerImplHook::ClientCall_Before(call, *static_cast<DecompServerCallArgs*>(args)) ? DECOMP_SKIP : DECOMP_CONTINUE;
	}

	int __cdecl OnClientCallAfter(void* context, void* args)
	{
		const auto& call = *static_cast<const IServerImplHook::ClientCallSteps*>(context);
		IServerImplHook::ClientCall_After(call, *static_cast<DecompServerCallArgs*>(args));
		return DECOMP_CONTINUE;
	}

	int __cdecl OnDamageEntryBefore(void*, void* args)
	{
		return IEngineHook::AddDamageEntry_Before(*static_cast<DecompServerDamageArgs*>(args)) ? DECOMP_SKIP : DECOMP_CONTINUE;
	}

	int __cdecl OnDamageEntryAfter(void*, void* args)
	{
		IEngineHook::AddDamageEntry_After(*static_cast<DecompServerDamageArgs*>(args));
		return DECOMP_CONTINUE;
	}

	int __cdecl OnExplosionHit(void*, void* args)
	{
		return IEngineHook::ExplosionHit(*static_cast<DecompServerDamageArgs*>(args)) ? DECOMP_SKIP : DECOMP_CONTINUE;
	}

	int __cdecl OnShipDestroyed(void*, void* args)
	{
		IEngineHook::ShipDestroyed(*static_cast<DecompServerShipDestroyedArgs*>(args));
		return DECOMP_CONTINUE;
	}

	int __cdecl OnDock(void* context, void* args)
	{
		const auto& dock = *static_cast<DecompServerDockArgs*>(args);
		if (context == nullptr)
		{
			IEngineHook::DockCall_Before(dock);
		}
		else
		{
			IEngineHook::DockCall_After(dock);
		}
		return DECOMP_CONTINUE;
	}

	int __cdecl OnConnectionLost(void*, void* args)
	{
		auto* lost = static_cast<DecompServerConnectionLostArgs*>(args);
		lost->DelayMs = DisconnectPacketSent((GameClientID)lost->ClientID);
		return DECOMP_CONTINUE;
	}

	int __cdecl OnCallSign(void*, void* args)
	{
		IEngineHook::CallSign(*static_cast<DecompServerCallSignArgs*>(args));
		return DECOMP_CONTINUE;
	}

	// The context that marks a hook function's AFTER registration.
	void* const AFTER = reinterpret_cast<void*>(1);

	bool Register(unsigned int hook, DecompHookStep step, DecompHookFn fn, void* context = nullptr)
	{
		return DecompApi::g_Host->RegisterHook(DecompApi::g_Host->Plugin, hook, step, 0, fn, context) != 0;
	}

	bool RegisterEngineEvents()
	{
		return Register(DECOMP_SERVER_DAMAGE_ENTRY, DECOMP_HOOK_BEFORE, OnDamageEntryBefore) &&
		    Register(DECOMP_SERVER_DAMAGE_ENTRY, DECOMP_HOOK_AFTER, OnDamageEntryAfter) &&
		    Register(DECOMP_SERVER_EXPLOSION_HIT, DECOMP_HOOK_BEFORE, OnExplosionHit) &&
		    Register(DECOMP_SERVER_SHIP_DESTROYED, DECOMP_HOOK_BEFORE, OnShipDestroyed) &&
		    Register(DECOMP_SERVER_DOCK, DECOMP_HOOK_BEFORE, OnDock) && Register(DECOMP_SERVER_DOCK, DECOMP_HOOK_AFTER, OnDock, AFTER) &&
		    Register(DECOMP_SERVER_CALL_SIGN, DECOMP_HOOK_BEFORE, OnCallSign);
	}

	bool RegisterClientCalls()
	{
		return std::ranges::all_of(IServerImplHook::ClientCalls, [](const IServerImplHook::ClientCallSteps& call) {
			void* context = const_cast<IServerImplHook::ClientCallSteps*>(&call);
			return Register(call.hook, DECOMP_HOOK_BEFORE, OnClientCallBefore, context) &&
			    Register(call.hook, DECOMP_HOOK_AFTER, OnClientCallAfter, context);
		});
	}
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
	// FLHook is a server of many players: the dedicated server only.
	if (host->Host != DECOMP_HOST_DEDICATED_SERVER || host->Server == nullptr)
	{
		return 0;
	}
	DecompApi::g_Host = host;

	const bool registered = Register(DECOMP_SERVER_STARTUP_COMPLETE, DECOMP_HOOK_AFTER, OnStartupComplete) &&
	    Register(DECOMP_SERVER_UPDATE, DECOMP_HOOK_BEFORE, OnUpdate) && Register(DECOMP_SERVER_UPDATE, DECOMP_HOOK_AFTER, OnUpdate, AFTER) &&
	    Register(DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_BEFORE, OnSubmitChatBefore) &&
	    Register(DECOMP_SERVER_SUBMIT_CHAT, DECOMP_HOOK_AFTER, OnSubmitChatAfter) &&
	    Register(DECOMP_SERVER_CHAT_DELIVER, DECOMP_HOOK_BEFORE, OnChatDeliver) &&
	    Register(DECOMP_SERVER_CONNECT, DECOMP_HOOK_BEFORE, OnConnect) && Register(DECOMP_SERVER_CONNECT, DECOMP_HOOK_AFTER, OnConnect, AFTER) &&
	    Register(DECOMP_SERVER_CHARACTER_SAVE, DECOMP_HOOK_BEFORE, OnCharacterSave) &&
	    Register(DECOMP_SERVER_CONNECTION_LOST, DECOMP_HOOK_BEFORE, OnConnectionLost) &&
	    Register(DECOMP_SERVER_SHUTDOWN, DECOMP_HOOK_BEFORE, OnShutdown) &&
	    RegisterClientCalls() && RegisterEngineEvents();
	if (!registered)
	{
		DecompApi::Log("a server hook could not be registered; FLHook does not start");
		DecompApi::g_Host = nullptr;
		return 0;
	}

	// The server's start-up runs now: FLHook's start before the server's.
	try
	{
		IServerImplHook::Startup_Before();
	}
	catch (const std::exception& error)
	{
		DecompApi::Log(std::format("FLHook did not start: {}", error.what()));
		DecompApi::g_Host = nullptr;
		return 0;
	}
	if (FLHookConfig::c()->general.consoleWindow)
	{
		GameLog::ShowInConsole();
	}
	return 1;
}

void __cdecl DecompPluginDetach(void)
{
	GameLog::Stop();
	IServerImplHook::Shutdown_After();
	DecompApi::Log("FLHook stopped");
	DecompApi::g_Host = nullptr;
}
