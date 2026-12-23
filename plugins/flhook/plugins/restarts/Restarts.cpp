/**
 * @date Feb 2010
 * @author Cannon, ported by Raikkonen and Nen
 * @defgroup Restarts Restarts
 * @brief
 * The plugin allows the players to apply a predefined template onto their character (ship, location, reps).
 * Available restarts are stored as .fl files and should be located in EXE/config/restarts
 *
 * @paragraph cmds Player Commands
 * -showrestarts - lists available templates
 * -restart <restartName> - applies the chosen template onto this character
 *
 * @paragraph adminCmds Admin Commands
 * None
 *
 * @paragraph configuration Configuration
 * @code
 * {
 *     "availableRestarts": {"zoner": 0},
 *     "enableRestartCost": false,
 *     "maxCash": 1000000,
 *     "maxRank": 5
 * }
 * @endcode
 *
 * @paragraph ipc IPC Interfaces Exposed
 * This plugin does not expose any functionality.
 */

#include "Restarts.h"

#include <CharacterText.hpp>

namespace Plugins::Restart
{
	const std::unique_ptr<Global> global = std::make_unique<Global>();

	void LoadSettings()
	{
		auto config = Serializer::JsonToObject<Config>();

		global->config = std::make_unique<Config>(config);
	}

	/* User Commands */

	void UserCmd_ShowRestarts(ClientId& client, [[maybe_unused]] const std::wstring& param)
	{
		if (global->config->availableRestarts.empty())
		{
			PrintUserCmdText(client, L"There are no restarts available.");
			return;
		}

		PrintUserCmdText(client, L"You can use these restarts:");
		for (const auto& [key, value] : global->config->availableRestarts)
		{
			if (global->config->enableRestartCost)
			{
				PrintUserCmdText(client, std::format(L"{} - ${}", key, value));
			}
			else
			{
				PrintUserCmdText(client, key);
			}
		}
	}

	// Decomp port: the limits of the settings, tested at the command and again when the template is applied:
	// between the two the player can still trade. Returns the text of a refusal, or nothing.
	std::optional<std::wstring> CheckLimits(const Restart& restart)
	{
		if (global->config->maxRank != 0)
		{
			const auto rank = Hk::Player::GetRank(restart.characterName);
			if (rank.has_error() || rank.value() > global->config->maxRank)
				return L"ERR You must create a new char to restart. Your rank is too high";
		}

		const auto cash = Hk::Player::GetCash(restart.characterName);
		if (cash.has_error())
			return L"ERR " + Hk::Err::ErrGetText(cash.error());

		if (global->config->maxCash != 0 && cash.value() > global->config->maxCash)
			return L"ERR You must create a new char to restart. Your cash is too high";

		if (cash.value() < restart.cost)
			return L"You need $" + std::to_wstring(restart.cost - cash.value()) + L" more credits to use this template";

		return std::nullopt;
	}

	void UserCmd_Restart(ClientId& client, const std::wstring& param)
	{
		std::wstring restartTemplate = GetParam(param, ' ', 0);
		if (!restartTemplate.length())
		{
			PrintUserCmdText(client, L"ERR Invalid parameters");
			PrintUserCmdText(client, L"/restart <template>");
			return;
		}

		// Get the character name for this connection.
		Restart restart;
		restart.characterName = reinterpret_cast<const wchar_t*>(Players.GetActiveCharacterName(client));

		// Bug fix: a second command before the player had left the game charged the cost twice.
		if (std::ranges::any_of(global->pendingRestarts, [&](const Restart& pending) { return pending.characterName == restart.characterName; }))
		{
			PrintUserCmdText(client, L"ERR A restart is already waiting for this character");
			return;
		}

		// Searching restart
		std::filesystem::path directory = "config\\restarts";
		if (!std::filesystem::exists(directory))
		{
			PrintUserCmdText(client, L"There has been an error with the restarts plugin. Please contact an Administrator.");
			AddLog(LogType::Normal, LogLevel::Err, "Missing restarts folder in config folder.");
			return;
		}

		for (const auto& entity : std::filesystem::directory_iterator(directory))
		{
			if (entity.is_directory() || entity.path().extension() != L".fl")
			{
				continue;
			}
			if (entity.path().filename() == restartTemplate + L".fl")
			{
				restart.restartFile = entity.path();
			}
		}
		if (restart.restartFile.empty())
		{
			PrintUserCmdText(client, L"ERR Template does not exist");
			return;
		}

		// Saving the characters forces an anti-cheat checks and fixes
		// up a multitude of other problems.
		const auto saved = Hk::Player::SaveChar(restart.characterName);
		if (!Hk::Client::IsValidClientID(client))
			return;
		if (saved.has_error())
		{
			PrintUserCmdText(client, L"ERR " + Hk::Err::ErrGetText(saved.error()));
			return;
		}

		if (auto base = Hk::Player::GetCurrentBase(client); base.has_error())
		{
			PrintUserCmdText(client, L"ERR Not in base");
			return;
		}

		if (global->config->enableRestartCost)
		{
			const auto available = global->config->availableRestarts.find(restartTemplate);
			if (available != global->config->availableRestarts.end())
				restart.cost = available->second;
		}

		if (const auto refusal = CheckLimits(restart))
		{
			PrintUserCmdText(client, *refusal);
			return;
		}

		if (const auto kicked = Hk::Player::KickReason(restart.characterName, L"Updating character, please wait 10 seconds before reconnecting");
		    kicked.has_error())
		{
			PrintUserCmdText(client, L"ERR " + Hk::Err::ErrGetText(kicked.error()));
			return;
		}
		global->pendingRestarts.push_back(restart);
	}

	/* Hooks */

	// Decomp port: applies the template to the character, who is not in the game, with one write of the file. The
	// cost comes off the money in the file. After a failure the file is unchanged and nothing was charged.
	void ApplyRestart(const Restart& restart)
	{
		if (const auto refusal = CheckLimits(restart))
			throw std::runtime_error(wstos(*refusal));

		const auto cash = Hk::Player::GetCash(restart.characterName);
		if (cash.has_error())
			throw std::runtime_error(wstos(Hk::Err::ErrGetText(cash.error())));

		const auto oldText = CharacterText::Read(restart.characterName);
		if (oldText.has_error())
			throw std::runtime_error(wstos(Hk::Err::ErrGetText(oldText.error())));

		std::string newText = CharacterText::ReadFile(restart.restartFile);
		if (CharacterText::GetSection(newText, "Player").empty())
			throw std::runtime_error("the template has no section [Player]");

		for (const auto* key : {"name", "description", "tstamp"})
			CharacterText::SetValue(newText, "Player", key, CharacterText::GetValue(oldText.value(), "Player", key));
		CharacterText::SetValue(newText, "Player", "money", std::to_string(cash.value() - restart.cost));

		if (const auto written = CharacterText::Write(restart.characterName, newText); written.has_error())
			throw std::runtime_error(wstos(Hk::Err::ErrGetText(written.error())));
	}

	void ProcessPendingRestarts()
	{
		// Bug fix: a player who was still in the game held up the restarts of the others.
		for (auto pending = global->pendingRestarts.begin(); pending != global->pendingRestarts.end();)
		{
			if (Hk::Client::GetClientIdFromCharName(pending->characterName).has_value())
			{
				++pending;
				continue;
			}

			const Restart restart = *pending;
			pending = global->pendingRestarts.erase(pending);

			try
			{
				ApplyRestart(restart);
				AddLog(LogType::Normal, LogLevel::Info, std::format("User restart {} for {}", restart.restartFile.string(), wstos(restart.characterName)));
			}
			catch (const std::exception& err)
			{
				AddLog(LogType::Normal, LogLevel::Err, std::format("User restart failed ({}) for {}", err.what(), wstos(restart.characterName)));
			}
		}
	}

	const std::vector<Timer> timers = {{ProcessPendingRestarts, 1}};

	// Client command processing
	const std::vector commands = {{
	    CreateUserCommand(L"/restart", L"<name>", UserCmd_Restart, L"Restart with a template. This wipes your character!"),
	    CreateUserCommand(L"/showrestarts", L"", UserCmd_ShowRestarts, L"Shows the available restarts on the server."),
	}};
} // namespace Plugins::Restart
///////////////////////////////////////////////////////////////////////////////////////////////////////////////

using namespace Plugins::Restart;

REFL_AUTO(type(Config), field(maxCash), field(maxRank), field(enableRestartCost), field(availableRestarts))

DefaultDllMainSettings(LoadSettings);

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Restarts");
	pi->shortName("restarts");
	pi->mayUnload(true);
	pi->commands(&commands);
	pi->timers(&timers);
	pi->returnCode(&global->returnCode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
	pi->emplaceHook(HookedCall::FLHook__LoadSettings, &LoadSettings, HookStep::After);
}
