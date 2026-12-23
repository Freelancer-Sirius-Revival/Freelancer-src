#pragma once

#include <FLHook.hpp>

bool FLHookInit();
void FLHookInit_Pre();
void FLHookInit_Plugins();
void FLHookShutdown();
void LoadSettings();
void ProcessPendingCommands();

bool InitHookExports();
void UnloadHookExports();
void HookRehashed();
void LoadUserCharSettings(ClientId client);

void ClearClientInfo(ClientId client);
void LoadUserSettings(ClientId client);

bool UserCmd_Process(ClientId client, const std::wstring& wscCmd);

// Decomp port: FLHook's handlers of the decomp's server hooks (port/DecompHost.cpp).
namespace IServerImplHook
{
	void Startup_Before();
	void Startup_After(bool result);
	void Shutdown_Before();
	void Shutdown_After();
	void Update_Before();
	void Update_After();
	void OnConnect_Before(ClientId client);
	void OnConnect_After(ClientId client);
	// True: the server drops the line.
	bool SubmitChat_Before(DecompServerSubmitChatArgs& args);
	void SubmitChat_After(const DecompServerSubmitChatArgs& args);

	// What the BEFORE step of a client's call decides: the server acts, the server's action is left out,
	// or the call ends there and FLHook runs no AFTER step.
	enum class CallStep
	{
		Run,
		Skip,
		End
	};

	struct ClientCallSteps
	{
		uint hook;
		const char* name;
		CallStep (*before)(const char* name, const DecompServerCallArgs& args);
		void (*after)(const DecompServerCallArgs& args);
	};
	extern const std::array<ClientCallSteps, 26> ClientCalls;
	// True: the server leaves out its action.
	bool ClientCall_Before(const ClientCallSteps& call, const DecompServerCallArgs& args);
	void ClientCall_After(const ClientCallSteps& call, const DecompServerCallArgs& args);
} // namespace IServerImplHook

namespace IChatHook
{
	// True: the server does not send the message.
	bool Deliver(const DecompServerChatDeliverArgs& args);
} // namespace IChatHook

// Decomp port: FLHook's handlers of damage, death, docking and call signs.
namespace IEngineHook
{
	// True: the server leaves out the damage.
	bool ExplosionHit(const DecompServerDamageArgs& args);
	bool AddDamageEntry_Before(DecompServerDamageArgs& args);
	void AddDamageEntry_After(const DecompServerDamageArgs& args);
	void ShipDestroyed(DecompServerShipDestroyedArgs& args);
	void DockCall_Before(const DecompServerDockArgs& args);
	void DockCall_After(const DecompServerDockArgs& args);
	void CallSign(DecompServerCallSignArgs& args);
} // namespace IEngineHook

bool AllowPlayerDamage(ClientId client, ClientId clientTarget);

// Logs
template<typename T>
std::wstring ToLogString(const T& val)
{
	// Get type without reference
	typedef std::remove_reference_t<decltype(val)> DeclType;
	if constexpr (std::is_same_v<DeclType, int> || std::is_same_v<DeclType, uint> || std::is_same_v<DeclType, float> || std::is_same_v<DeclType, double>)
	{
		return std::to_wstring(val);
	}

	return L"<undefined>";
}

namespace Hk
{
	namespace Ini
	{
		// Ini processing functions
		void CharacterInit();
		void CharacterShutdown();
		void CharacterClearClientInfo(ClientId client);
		void CharacterSave(const DecompServerCharacterSaveArgs& args);
		void CharacterSelect(CHARACTER_ID const charId, ClientId client);
	} // namespace Ini

	namespace Client
	{
		uint ExtractClientID(const std::variant<uint, std::wstring>& player);
		cpp::result<CAccount*, Error> ExtractAccount(const std::variant<uint, std::wstring>& player);
	} // namespace Client
} // namespace Hk

uint DisconnectPacketSent(ClientId client);

// Timers
void TimerTempBanCheck();
void TimerCheckKick();
void TimerNPCAndF1Check();
void StartResolver();
void StopResolver();
void TimerCheckResolveResults();

void BaseDestroyed(uint objectId, ClientId clientBy);

extern CRITICAL_SECTION csIPResolve;
extern std::list<RESOLVE_IP> g_lstResolveIPs;
extern std::list<RESOLVE_IP> g_lstResolveIPsResult;

inline auto* ToWChar(const ushort* val)
{
	return reinterpret_cast<const wchar_t*>(val);
}
inline auto* ToWChar(ushort* val)
{
	return reinterpret_cast<wchar_t*>(val);
}

// std::format on a null const wchar_t* is undefined, where the _vsnwprintf_s this
// replaced merely printed "(null)". Players.GetActiveCharacterName returns null for
// a client with no character selected, which happens around connect and disconnect.
inline const wchar_t* ToWCharSafe(const ushort* val)
{
	const auto* str = ToWChar(val);
	return str ? str : L"unknown";
}

inline auto* ToUShort(const wchar_t* val)
{
	return reinterpret_cast<const ushort*>(val);
}
inline auto* ToUShort(wchar_t* val)
{
	return reinterpret_cast<ushort*>(val);
}

class CTimer
{
  public:
	EXPORT CTimer(const std::string& sFunction, uint iWarning);
	EXPORT void start();
	EXPORT uint stop();

  private:
	mstime tmStart = 0;
	uint iMax = 0;
	std::string sFunction;
	uint iWarning;
};

struct PluginData
{
	std::string name;
	std::string shortName;
	HMODULE dll = nullptr;
	std::wstring dllName;
	bool mayUnload = false;
	ReturnCode* returnCode = nullptr;
	bool resetCode = true;
	bool paused = false;
	std::vector<UserCommand>* commands;
	std::vector<Timer>* timers;
	std::shared_ptr<PluginInfo> pInfo = nullptr;
};

struct PluginHookData
{
	HookedCall targetFunction;
	PluginHook::FunctionType* hookFunction;
	HookStep step;
	int priority;
	std::shared_ptr<PluginData> plugin;
};

inline bool operator<(const PluginHookData& lhs, const PluginHookData& rhs)
{
	return lhs.priority > rhs.priority;
}

class PluginManager : public Singleton<PluginManager>
{
  public:
	struct FunctionHookProps
	{
		bool callBefore = false;
		bool callAfter = false;

		bool matches(HookStep s) const
		{
			switch (s)
			{
				case HookStep::Before:
					return callBefore;
				case HookStep::After:
					return callAfter;
				default:
					return false;
			}
		}
	};

  private:
	std::array<std::vector<PluginHookData>, uint(HookedCall::Count) * magic_enum::enum_count<HookStep>()> pluginHooks_;
	std::vector<std::shared_ptr<PluginData>> plugins_;
	std::unordered_map<HookedCall, FunctionHookProps> hookProps_;

	void clearData(bool free);
	void setupProps();
	void setProps(HookedCall c, bool before, bool after);

  public:
	PluginManager();
	~PluginManager();

	void loadAll(bool, CCmds*);
	void unloadAll();

	void load(const std::wstring& fileName, CCmds*, bool);
	cpp::result<std::wstring, Error> unload(const std::string& shortName);

	auto begin() { return plugins_.begin(); }
	auto end() { return plugins_.end(); }
	auto begin() const { return plugins_.begin(); }
	auto end() const { return plugins_.end(); }

	template<typename ReturnType, typename... Args>
	ReturnType callPlugins(HookedCall target, HookStep step, bool& skipFunctionCall, Args&&... args) const
	{
		using PluginCallType = ReturnType(Args...);
		constexpr bool ReturnTypeIsVoid = std::is_same_v<ReturnType, void>;
		using NoVoidReturnType = std::conditional_t<ReturnTypeIsVoid, int, ReturnType>;

		NoVoidReturnType ret {};
		TRY_HOOK
		{
			for (const auto& hook : pluginHooks_[uint(target) * magic_enum::enum_count<HookStep>() + uint(step)])
			{
				const auto& plugin = hook.plugin;
				if (plugin->paused)
					continue;

				if (plugin->resetCode)
					*plugin->returnCode = ReturnCode::Default;

				TRY_HOOK
				{
					if constexpr (ReturnTypeIsVoid)
						reinterpret_cast<PluginCallType*>(hook.hookFunction)(std::forward<Args>(args)...);
					else
						ret = reinterpret_cast<PluginCallType*>(hook.hookFunction)(std::forward<Args>(args)...);
				}
				CATCH_HOOK({ AddLog(LogType::Normal, LogLevel::Err, std::format("Exception in plugin '{}' in {}", plugin->name, __FUNCTION__)); });

				auto code = *plugin->returnCode;

				if ((code & ReturnCode::SkipFunctionCall) != ReturnCode::Default)
					skipFunctionCall = true;

				if ((code & ReturnCode::SkipPlugins) != ReturnCode::Default)
					break;
			}
		}
		CATCH_HOOK({ AddLog(LogType::Normal, LogLevel::Err, std::format("Exception {}", __FUNCTION__)); });

		if constexpr (!ReturnTypeIsVoid)
			return ret;
	}
};

template<typename ReturnType = void, typename... Args>
auto CallPluginsBefore(HookedCall target, Args&&... args)
{
	bool skip = false;
	if constexpr (std::is_same_v<ReturnType, void>)
	{
		PluginManager::i()->callPlugins<void>(target, HookStep::Before, skip, std::forward<Args>(args)...);
		return skip;
	}
	else
	{
		ReturnType ret = PluginManager::i()->callPlugins<ReturnType>(target, HookStep::Before, skip, std::forward<Args>(args)...);
		return std::make_tuple(ret, skip);
	}
}

template<typename... Args>
void CallPluginsAfter(HookedCall target, Args&&... args)
{
	bool dontCare = false;
	PluginManager::i()->callPlugins<void>(target, HookStep::After, dontCare, std::forward<Args>(args)...);
}

template<typename... Args>
bool CallPluginsOther(HookedCall target, HookStep step, Args&&... args)
{
	bool skip = false;
	PluginManager::i()->callPlugins<void>(target, step, skip, std::forward<Args>(args)...);
	return skip;
}

using ExportPluginInfoT = void (*)(PluginInfo*);

class DebugTools : public Singleton<DebugTools>
{
	static std::map<std::string, uint> hashMap;

	std::allocator<BYTE> allocator;

	static uint CreateIdDetour(const char* str);

  public:
	DebugTools() = default;
	void Init();
};
