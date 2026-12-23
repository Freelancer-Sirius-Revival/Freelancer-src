/**
 * @date Feb, 2010
 * @author Cannon (Ported by Laz 2022)
 * @defgroup CrashCatcher Crash Catcher
 * @brief
 * This plugin saves characters after they tractor or jettison cargo and sets two distances of NPCs. The crashes of
 * FLServer that it caught are fixed in the decomp (docs/crash_offsets.md).
 *
 * @paragraph cmds Player Commands
 * There are no player commands in this plugin.
 *
 * @paragraph adminCmds Admin Commands
 * There are no admin commands in this plugin.
 *
 * @paragraph configuration Configuration
 * @code
 * {
 *     "npcVisibilityDistance": 6500.0,
 *     "npcPersistDistance": 6500.0,
 *     "npcSpawnDistance": 6500.0
 * }
 * @endcode
 *
 * @paragraph ipc IPC Interfaces Exposed
 * This plugin does not expose any functionality.
 *
 * @paragraph optional Optional Plugin Dependencies
 * This plugin has no dependencies.
 */

#include "CrashCatcher.h"
#include "DecompApi.hpp"

namespace Plugins::CrashCatcher
{
	const std::unique_ptr<Global> global = std::make_unique<Global>();

	// Decomp port: the client id can belong to somebody else when the time is over, so the name is kept with it.
	void ScheduleSave(ClientId client)
	{
		const wchar_t* character = Hk::Client::IsValidClientID(client) ? Players.GetActiveCharacterName(client) : nullptr;
		if (!character)
			return;

		auto& pending = global->mapSaveTimes[client];
		if (pending.character != character)
			pending = {Hk::Time::GetUnixMiliseconds() + 60000, character};
	}

	/** @ingroup CrashCatcher
	 * @brief Save after a tractor to prevent cargo duplication loss on crash
	 */
	void TractorObjects(ClientId& client, [[maybe_unused]] XTractorObjects const& objs)
	{
		ScheduleSave(client);
	}

	/** @ingroup CrashCatcher
	 * @brief Save after jettison to reduce chance of duplication on crash
	 */
	void JettisonCargo(ClientId& client, [[maybe_unused]] XJettisonCargo const& objs)
	{
		ScheduleSave(client);
	}

	/** @ingroup CrashCatcher
	 * @brief Action the save times recorded in the above two functions
	 */
	void SaveCrashingCharacter()
	{
		const uint currTime = Hk::Time::GetUnixMiliseconds();
		for (auto it = global->mapSaveTimes.begin(); it != global->mapSaveTimes.end();)
		{
			const auto& [client, pending] = *it;
			// Decomp port: the difference is right when the 32 bits of the time start again at 0.
			if (static_cast<int>(currTime - pending.time) <= 0)
			{
				++it;
				continue;
			}

			const wchar_t* character = Hk::Client::IsValidClientID(client) ? Players.GetActiveCharacterName(client) : nullptr;
			if (character && pending.character == character)
			{
				const auto saved = Hk::Player::SaveChar(std::variant<uint, std::wstring>(client));
				AddLog(LogType::Normal, LogLevel::Debug,
				    std::format("Crash Catcher: character {} {}", wstos(pending.character), saved.has_error() ? "not saved" : "saved"));
			}
			it = global->mapSaveTimes.erase(it);
		}
	}

	/** @ingroup CrashCatcher
	 * @brief Sets the distances of NPCs
	 */
	void SetNpcDistances()
	{
		if (!global->distancesPending)
			return;
		global->distancesPending = false;

		// Decomp port: settings of the server in place of patches of server.dll and content.dll.
		if (global->config.npcVisibilityDistance > 0.f)
			DecompApi::SetSetting("Visibility", "npc_view_distance", std::to_string(global->config.npcVisibilityDistance));
		if (global->config.npcPersistDistance > 0.f)
			DecompApi::SetSetting("NpcLife", "persist_distance_mp", std::to_string(global->config.npcPersistDistance));
	}

	const std::vector<Timer> timers = {{SaveCrashingCharacter, 1}, {SetNpcDistances, 1}};

	void LoadSettings()
	{
		global->config = Serializer::JsonToObject<Config>();
		global->distancesPending = true;
	}
} // namespace Plugins::CrashCatcher

///////////////////////////////////////////////////////////////////////////////////////////////////////////////
// FLHOOK STUFF
///////////////////////////////////////////////////////////////////////////////////////////////////////////////

using namespace Plugins::CrashCatcher;

REFL_AUTO(type(Config), field(npcVisibilityDistance), field(npcPersistDistance), field(npcSpawnDistance))

DefaultDllMainSettings(LoadSettings);

// Functions to hook
extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Crash Catcher");
	pi->shortName("CrashCatcher");
	pi->mayUnload(true);
	pi->timers(&timers);
	pi->returnCode(&global->returncode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
	pi->emplaceHook(HookedCall::FLHook__LoadSettings, &LoadSettings, HookStep::After);
	pi->emplaceHook(HookedCall::IServerImpl__TractorObjects, &TractorObjects);
	pi->emplaceHook(HookedCall::IServerImpl__JettisonCargo, &JettisonCargo);
}