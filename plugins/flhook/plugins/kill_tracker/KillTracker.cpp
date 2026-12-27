/**
 * @date Unknown
 * @author ||KOS||Acid (Ported by Raikkonen)
 * @defgroup KillTracker Kill Tracker
 * @brief
 * This plugin is used to count pvp kills and save them in the player file. Vanilla doesn't do this by default.
 * Also keeps track of damage taken between players, prints greatest damage contributor.
 *
 * @paragraph cmds Player Commands
 * All commands are prefixed with '/' unless explicitly specified.
 * - kills {name} - Shows the pvp kills for a player if a name is specified, or if not, the player who typed it.
 *
 * @paragraph adminCmds Admin Commands
 * There are no admin commands in this plugin.
 *
 * @paragraph configuration Configuration
 * No configuration file is needed.
 *
 * @paragraph ipc IPC Interfaces Exposed
 * This plugin does not expose any functionality.
 *
 * @paragraph optional Optional Plugin Dependencies
 * This plugin has no dependencies.
 */

#include "KillTracker.h"
#include "Common/EqObjArchetype.h"

extern DLL GameClientID g_DmgTo;
extern DLL WorldObjectID g_DmgToSpaceId;

namespace Plugins::KillTracker
{
	const std::unique_ptr<Global> global = std::make_unique<Global>();

	/** @ingroup KillTracker
	 * @brief Prints number of NPC kills for each arch
	 */
	void PrintNPCKills(GameClientID client, std::wstring& charFile, int& numKills)
	{
		const auto lines = Hk::Player::ReadCharFile(charFile);
		if (lines.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(lines.error()));
			return;
		}

		for (const auto& str : lines.value())
		{
			if (std::wstring lineName = Trim(GetParam(str, '=', 0)); lineName == L"ship_type_killed")
			{
				ArchId shipArchId = (ArchId)ToUInt(GetParam(str, '=', 1));
				int count = ToInt(GetParam(str, ',', 1).c_str());
				numKills += count;
				const Archetype::CShipArchetype* ship = Archetype::GetShip(shipArchId);
				if (!ship)
					continue;
				PrintUserCmdText(client, std::format(L"NPC kills:  {} {}", Hk::Message::GetWStringFromIdS(ship->IDsName), count));
			}
		}
		PrintUserCmdText(client, std::format(L"Total kills: {}", numKills));
	}

	/** @ingroup KillTracker
	 * @brief Called when a player types "/kills".
	 */
	void UserCmd_Kills(ClientId& client, const std::wstring& wscParam)
	{
		std::wstring targetCharName = GetParam(wscParam, ' ', 0);
		GameClientID clientId;

		if (!targetCharName.empty())
		{
			const auto clientPlayer = Hk::Client::GetClientIdFromCharName(targetCharName);
			if (clientPlayer.has_error())
			{
				PrintUserCmdText(client, Hk::Err::ErrGetText(clientPlayer.error()));
				return;
			}
			clientId = clientPlayer.value();
		}
		else
		{
			clientId = client;
		}

		// Decomp port: the values of the named player (the original showed the caller's own).
		const auto pvpKills = Hk::Player::GetPvpKills(clientId);
		const auto rank = Hk::Player::GetRank(clientId);
		if (pvpKills.has_error() || rank.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(pvpKills.has_error() ? pvpKills.error() : rank.error()));
			return;
		}

		int numKills = pvpKills.value();
		PrintUserCmdText(client, std::format(L"PvP kills: {}", numKills));
		if (global->config->enableNPCKillOutput)
		{
			if (const auto charName = Hk::Client::GetCharacterNameByID(clientId); charName.has_value())
			{
				std::wstring printCharname = charName.value();
				PrintNPCKills(client, printCharname, numKills);
			}
		}
		PrintUserCmdText(client, std::format(L"Level: {}", rank.value()));
	}

	/** @ingroup KillTracker
	 * @brief Keeps track of the kills of the player during their current session
	 */
	void TrackKillStreaks(ClientId clientVictim, ClientId clientKiller = NO_CLIENT_ID)
	{
		if (clientKiller != NO_CLIENT_ID)
		{
			if (auto killerKillStreak = global->killStreaks.find(clientKiller); killerKillStreak != global->killStreaks.end())
			{
				global->killStreaks[clientKiller]++;
			}
			else if (killerKillStreak == global->killStreaks.end())
			{
				global->killStreaks[clientKiller] = 1;
			};
		}

		if (auto victimKillStreak = global->killStreaks.find(clientVictim); victimKillStreak != global->killStreaks.end())
		{
			global->killStreaks[clientVictim] = 0;
		}
	}

	/** @ingroup KillTracker
	 * @brief Hook on ShipDestroyed. Increments the number of kills of a player if there is one.
	 */
	// Decomp port: the hook gives the ship's id and an empty damage list when no damage destroys the ship.
	void ShipDestroyed(const DamageList*& dmg, const ShipId& ship, const uint& kill)
	{
		if (kill != 1)
			return;

		const auto victimId = Hk::Client::GetClientIdByShip(ship);
		if (victimId.has_error())
			return;

		const ClientId client = victimId.value();
		const auto killerId =
		    Hk::Client::GetClientIdByShip(dmg->GetCause() == DamageCause::UNKNOWN ? ClientInfo[client].dmgLast.GetInflictorID() : dmg->GetInflictorID());

		if (killerId.has_error())
		{
			TrackKillStreaks(client);
		}
		else if (killerId.value() != client)
		{
			Hk::Player::IncrementPvpKills(killerId.value());
			TrackKillStreaks(client, killerId.value());
		}
	}

	/** @ingroup KillTracker
	 * @brief Hook before a damage entry. Keeps the hull the ship has now, so that a repair counts too.
	 */
	void AddDamageEntryBefore([[maybe_unused]] DamageList*& damageList, const ushort& subObjId, [[maybe_unused]] const float& newHitPoints,
	    [[maybe_unused]] const DamageEntry::SubObjFate& fate)
	{
		if (!global->config->enableDamageTracking || g_DmgTo == NO_CLIENT_ID || g_DmgTo > MaxClientId || subObjId != 1)
			return;

		float maxHitPoints = 0.0f;
		pub::SpaceObj::GetHealth(g_DmgToSpaceId, global->lastPlayerHealth[g_DmgTo], maxHitPoints);
	}

	/** @ingroup KillTracker
	 * @brief Hook on damage entry
	 */
	void AddDamageEntry(
	    DamageList*& damageList, const ushort& subObjId, const float& newHitPoints, [[maybe_unused]] const DamageEntry::SubObjFate& fate)
	{
		if (!global->config->enableDamageTracking || g_DmgTo == NO_CLIENT_ID || g_DmgTo > MaxClientId || subObjId != 1)
			return;

		if (const GameClientID inflictor = damageList->GetInflictorOwnerPlayer(); inflictor != NO_CLIENT_ID && inflictor <= MaxClientId && inflictor != g_DmgTo)
			global->damageArray[inflictor][g_DmgTo] += std::max(global->lastPlayerHealth[g_DmgTo] - newHitPoints, 0.0f);
	}

	/** @ingroup KillTracker
	 * @brief Clears the damage taken for a given ClientId
	 */
	// Decomp port: the rows of damageArray are the players who did the damage (the original cleared the other direction).
	void clearDamageTaken(ClientId victim)
	{
		for (auto& damageDone : global->damageArray)
			damageDone[victim] = 0.0f;
	}

	/** @ingroup KillTracker
	 * @brief Clears the damage done for a given ClientId
	 */
	void clearDamageDone(ClientId inflictor)
	{
		global->damageArray[inflictor].fill(0.0f);
	}

	/** @ingroup KillTracker
	 * @brief Broadcasts who did most of the hull damage that the victim took from other players
	 */
	void SendDamageMessage(SystemId system, ClientId clientVictim, const std::wstring& victimName)
	{
		GameClientID greatestInflictorId = NO_CLIENT_ID;
		float greatestDamageDealt = 0.0f;
		float totalDamageTaken = 0.0f;
		for (uint inflictorIndex = 1; inflictorIndex < global->damageArray.size(); inflictorIndex++)
		{
			const auto inflictor = (GameClientID)inflictorIndex;
			float damageDealt = global->damageArray[inflictor][clientVictim];
			totalDamageTaken += damageDealt;
			if (damageDealt > greatestDamageDealt)
			{
				greatestDamageDealt = damageDealt;
				greatestInflictorId = inflictor;
			}
		}
		clearDamageTaken(clientVictim);
		if (totalDamageTaken == 0.0f || greatestInflictorId == NO_CLIENT_ID)
			return;

		const auto inflictorName = Hk::Client::GetCharacterNameByID(greatestInflictorId);
		if (inflictorName.has_error())
			return;

		std::wstring greatestInflictorName = inflictorName.value();
		auto damage = static_cast<uint>(ceil((greatestDamageDealt / totalDamageTaken) * 100));
		std::wstring greatestDamageMessage =
		    std::vformat(global->config->deathDamageTemplate, std::make_wformat_args(victimName, greatestInflictorName, damage));

		greatestDamageMessage = Hk::Message::FormatMsg(MessageColor::Orange, MessageFormat::Normal, greatestDamageMessage);
		Hk::Message::FMsgS(system, greatestDamageMessage);
	}

	/** @ingroup KillTracker
	 * @brief Hook on SendDeathMessage, prints out the various messages this plugin is responsible for sending
	 */
	void SendDeathMessage([[maybe_unused]] const std::wstring& message, const SystemId& system, ClientId& clientVictim, ClientId& clientKiller)
	{
		if (clientVictim == NO_CLIENT_ID || clientKiller == NO_CLIENT_ID)
			return;

		const auto killer = Hk::Client::GetCharacterNameByID(clientKiller);
		const auto victim = Hk::Client::GetCharacterNameByID(clientVictim);
		if (killer.has_error() || victim.has_error())
			return;
		std::wstring killerName = killer.value();
		std::wstring victimName = victim.value();

		if (global->config->enableDamageTracking)
			SendDamageMessage(system, clientVictim, victimName);

		// Decomp port: a player who destroys his own ship has no new kill.
		if (clientVictim == clientKiller)
			return;

		// Messages relating to kill streaks
		if (const auto killStreak = global->killStreaks.find(clientKiller); killStreak != global->killStreaks.end())
		{
			uint numKills = killStreak->second;
			const auto templateMessage = global->killStreakTemplates.find(numKills);
			if (templateMessage != global->killStreakTemplates.end())
			{
				std::wstring killStreakMessage = std::vformat(templateMessage->second, std::make_wformat_args(killerName, victimName, numKills));
				killStreakMessage = Hk::Message::FormatMsg(MessageColor::Orange, MessageFormat::Normal, killStreakMessage);
				Hk::Message::FMsgS(system, killStreakMessage);
			}
		}

		// Messages relating to milestones
		if (const auto serverKills = Hk::Player::GetPvpKills(clientKiller); serverKills.has_value())
		{
			int numServerKills = serverKills.value();
			auto templateMessage = global->milestoneTemplates.find(numServerKills);
			if (templateMessage != global->milestoneTemplates.end())
			{
				std::wstring milestoneMessage = std::vformat(templateMessage->second, std::make_wformat_args(killerName, numServerKills));
				milestoneMessage = Hk::Message::FormatMsg(MessageColor::Orange, MessageFormat::Normal, milestoneMessage);
				Hk::Message::FMsgS(system, milestoneMessage);
			}
		}
	}

	/** @ingroup KillTracker
	 * @brief Disconnect hook. Clears all the info we are tracking
	 */
	void Disconnect(ClientId& client, [[maybe_unused]] const EFLConnection& conn)
	{
		if (global->config->enableDamageTracking)
		{
			clearDamageTaken(client);
			clearDamageDone(client);
		}
		global->killStreaks.erase(client);
	}

	/** @ingroup KillTracker
	 * @brief PlayerLaunch hook. Clears damage tracking
	 */
	void PlayerLaunch([[maybe_unused]] const ShipId& shipId, ClientId& client)
	{
		if (global->config->enableDamageTracking)
		{
			clearDamageTaken(client);
			clearDamageDone(client);
		}
	}

	/** @ingroup KillTracker
	 * @brief CharacterSelect hook. Clears damage tracking
	 */
	void CharacterSelect([[maybe_unused]] const std::string& charFilename, ClientId& client)
	{
		if (global->config->enableDamageTracking)
		{
			clearDamageTaken(client);
			clearDamageDone(client);
		}
	}

	const std::vector commands = {{
	    CreateUserCommand(L"/kills", L"[playerName]", UserCmd_Kills, L"Displays how many pvp kills you (or player you named) have."),
	}};

	/** @ingroup KillTracker
	 * @brief LoadSettings hook. Loads/generates config file and sets up global variables
	 */
	void LoadSettings()
	{
		auto config = Serializer::JsonToObject<Config>();
		global->config = std::make_unique<Config>(config);
		for (auto& subArray : global->damageArray)
			subArray.fill(0.0f);
		// Decomp port: rehash loads the settings again; a removed message must not stay.
		global->killStreakTemplates.clear();
		global->milestoneTemplates.clear();
		for (auto const& killStreakTemplate : global->config->killStreakTemplates)
		{
			global->killStreakTemplates[killStreakTemplate.number] = killStreakTemplate.message;
		}
		for (auto const& milestoneTemplate : global->config->milestoneTemplates)
		{
			global->milestoneTemplates[milestoneTemplate.number] = milestoneTemplate.message;
		}
	}
} // namespace Plugins::KillTracker

using namespace Plugins::KillTracker;

REFL_AUTO(type(KillMessage), field(number), field(message));
REFL_AUTO(
    type(Config), field(enableNPCKillOutput), field(deathDamageTemplate), field(enableDamageTracking), field(killStreakTemplates), field(milestoneTemplates));

DefaultDllMainSettings(LoadSettings);

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Kill Tracker");
	pi->shortName("killtracker");
	pi->mayUnload(true);
	pi->commands(&commands);
	pi->returnCode(&global->returncode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
	pi->emplaceHook(HookedCall::FLHook__LoadSettings, &LoadSettings, HookStep::After);
	pi->emplaceHook(HookedCall::IEngine__ShipDestroyed, &ShipDestroyed);
	pi->emplaceHook(HookedCall::IEngine__AddDamageEntry, &AddDamageEntryBefore);
	pi->emplaceHook(HookedCall::IEngine__AddDamageEntry, &AddDamageEntry, HookStep::After);
	pi->emplaceHook(HookedCall::IEngine__SendDeathMessage, &SendDeathMessage);
	pi->emplaceHook(HookedCall::IServerImpl__DisConnect, &Disconnect);
	pi->emplaceHook(HookedCall::IServerImpl__PlayerLaunch, &PlayerLaunch);
	pi->emplaceHook(HookedCall::IServerImpl__CharacterSelect, &CharacterSelect);
}