#pragma once

#include <FLHook.hpp>
#include <plugin.h>

namespace Plugins::CrashCatcher
{

	//! Config data for this plugin
	struct Config final : Reflectable
	{
		std::string File() override { return "config/crashcatcher.json"; }

		// Decomp port: 0 by default, so the values of decomp_extended.ini (6500 by default) count.
		//! Sets the maximum distance at which NPCs become visible as per scanner settings, a value of 0 will disable this override.
		float npcVisibilityDistance = 0.f;
		//! Sets the distnace at which NPCs will despawn, a value of 0 will disable this override.
		float npcPersistDistance = 0.f;
		//! Has no effect, as in the fork: content.dll had read the distance before the plugin changed it.
		float npcSpawnDistance = 6500.f;
	};

	//! A character that is saved some time after a tractor or jettison request
	struct PendingSave
	{
		mstime time = 0;
		std::wstring character;
	};

	//! Global data for this plugin
	struct Global final
	{
		ReturnCode returncode = ReturnCode::Default;

		Config config;
		// The distances have to be set. Content.dll, which owns one of them, is loaded after the plugins.
		bool distancesPending = false;

		std::map<ClientId, PendingSave> mapSaveTimes;
	};
} // namespace Plugins::CrashCatcher
