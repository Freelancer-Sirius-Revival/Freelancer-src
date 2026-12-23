#pragma once

#include <FLHook.hpp>
#include <plugin.h>

namespace Plugins::Restart
{
	//! A struct containing a pending restart
	struct Restart final
	{
		//! Name of the character
		std::wstring characterName;
		//! The name of the restart .fl file they wish to be applied to them
		std::filesystem::path restartFile;
		//! The price of the restart
		uint cost = 0;
	};

	//! Config data for this plugin
	struct Config final : Reflectable
	{
		//! Players with a cash above this value cannot use the restart command.
		uint maxCash = 1000000;

		//! Players with a rank above this value cannot use the restart command.
		int maxRank = 5;

		//! Where to enable the restarts costing money or being free
		bool enableRestartCost = false;

		//! File path of the json config file
		std::string File() override { return "config/restarts.json"; }

		//! A map of restart names and their cost
		std::map<std::wstring, uint> availableRestarts;
	};

	//! Global data for this plugin
	struct Global final
	{
		std::unique_ptr<Config> config = nullptr;
		ReturnCode returnCode = ReturnCode::Default;

		//! A vector of currently pending restarts
		std::vector<Restart> pendingRestarts;
	};
} // namespace Plugins::Restart