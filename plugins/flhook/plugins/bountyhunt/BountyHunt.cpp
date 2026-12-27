/**
 * @date Unknown
 * @author ||KOS||Acid (Ported by Raikkonen 2022)
 * @defgroup BountyHunt Bounty Hunt
 * @brief
 * The "Bounty Hunt" plugin allows players to put bounties on each other that can be collected by destroying that player.
 *
 * @paragraph cmds Player Commands
 * All commands are prefixed with '/' unless explicitly specified.
 * - bountyhunt <player> <amount> [timelimit] - Places a bounty on the specified player. When another player kills them, they gain <credits>.
 * - bountyhuntid <id> <amount> [timelimit] - Same as above but with an id instead of a player name. Use /ids
 *
 * @paragraph adminCmds Admin Commands
 * There are no admin commands in this plugin.
 *
 * @paragraph configuration Configuration
 * @code
 * {
 *     "enableBountyHunt": true,
 *     "levelProtect": 0,
 *     "minimalHuntTime": 1,
 *     "maximumHuntTime": 240,
 *     "defaultHuntTime": 30
 * }
 * @endcode
 *
 * @paragraph ipc IPC Interfaces Exposed
 * This plugin does not expose any functionality.
 *
 * @paragraph optional Optional Plugin Dependencies
 * None
 */

#include "BountyHunt.h"

namespace Plugins::BountyHunt
{
	const std::unique_ptr<Global> global = std::make_unique<Global>();

	/** @ingroup BountyHunt
	 * @brief Pays credits to a character, who may be offline. Returns the credits he got. A failure goes to the console and the log.
	 */
	std::optional<uint> Pay(const std::wstring& character, uint cash)
	{
		const auto payment = Hk::Player::PayCash(character, cash);
		if (payment.has_error())
		{
			Console::ConWarn(std::format("bountyhunt: {} did not get {} credits: {}", wstos(character), cash, wstos(Hk::Err::ErrGetText(payment.error()))));
			return std::nullopt;
		}
		return payment.value();
	}

	/** @ingroup BountyHunt
	 * @brief Takes the bounties a condition fits out of the list, so that each one is paid once.
	 */
	template<typename Condition>
	std::vector<BountyHunt> TakeBounties(Condition condition)
	{
		std::vector<BountyHunt> taken;
		std::erase_if(global->bountyHunt, [&taken, &condition](const BountyHunt& bounty) {
			if (!condition(bounty))
				return false;
			taken.push_back(bounty);
			return true;
		});
		return taken;
	}

	/** @ingroup BountyHunt
	 * @brief Print all the active bounty hunts to the player
	 */
	void PrintBountyHunts(ClientId& client)
	{
		if (global->bountyHunt.begin() != global->bountyHunt.end())
		{
			PrintUserCmdText(client, L"Offered Bounty Hunts:");
			const mstime now = Hk::Time::GetUnixMiliseconds();
			for (auto const& [targetId, target, initiator, cash, end] : global->bountyHunt)
			{
				PrintUserCmdText(client, std::format(L"Kill {} and earn {} credits ({} minutes left)", target, cash, end > now ? (end - now) / 60000 : 0));
			}
		}
	}

	/** @ingroup BountyHunt
	 * @brief Charges the player and creates the bounty.
	 */
	void CreateBounty(ClientId client, ClientId targetId, const std::wstring& target, uint prize, const std::wstring& timeString)
	{
		uint time = wcstol(timeString.c_str(), nullptr, 10);

		const auto rankTarget = Hk::Player::GetRank(targetId);
		if (rankTarget.has_error())
		{
			PrintUserCmdText(client, std::format(L"{} is not online.", target));
			return;
		}

		if (rankTarget.value() < global->config->levelProtect)
		{
			PrintUserCmdText(client, L"Low level players may not be hunted.");
			return;
		}

		// clamp the hunting time to configured range, or set default if not specified
		if (time)
		{
			time = std::min(global->config->maximumHuntTime, std::max(global->config->minimalHuntTime, time));
		}
		else
		{
			time = global->config->defaultHuntTime;
		}

		const auto initiator = Hk::Client::GetCharacterNameByID(client);
		if (initiator.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(initiator.error()));
			return;
		}

		const auto clientCash = Hk::Player::GetCash(client);
		if (clientCash.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(clientCash.error()));
			return;
		}

		if (clientCash.value() < prize)
		{
			PrintUserCmdText(client, L"You do not possess enough credits.");
			return;
		}

		// Decomp port: by name, since the initiator may have left and somebody else may use his client id.
		for (const auto& bh : global->bountyHunt)
		{
			if (bh.initiator == initiator.value() && bh.targetId == targetId)
			{
				PrintUserCmdText(client, L"You already have a bounty on this player.");
				return;
			}
		}

		if (const auto removal = Hk::Player::RemoveCash(client, prize); removal.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(removal.error()));
			return;
		}

		BountyHunt bh;
		bh.end = Hk::Time::GetUnixMiliseconds() + (static_cast<mstime>(time) * 60000);
		bh.initiator = initiator.value();
		bh.cash = static_cast<int>(prize);
		bh.target = target;
		bh.targetId = targetId;

		global->bountyHunt.push_back(bh);

		Hk::Message::MsgU(
		    bh.initiator + L" offers " + std::to_wstring(bh.cash) + L" credits for killing " + bh.target + L" in " + std::to_wstring(time) + L" minutes.");
	}

	/** @ingroup BountyHunt
	 * @brief User Command for /bountyhunt. Creates a bounty against a specified player.
	 */
	void UserCmdBountyHunt(ClientId& client, const std::wstring& param)
	{
		if (!global->config->enableBountyHunt)
			return;

		const std::wstring target = GetParam(param, ' ', 0);
		const uint prize = MultiplyUIntBySuffix(GetParam(param, ' ', 1));
		if (!target.length() || prize == 0)
		{
			PrintUserCmdText(client, L"Usage: /bountyhunt <playername> <credits> <time>");
			PrintBountyHunts(client);
			return;
		}

		const auto targetId = Hk::Client::GetClientIdFromCharName(target);
		if (targetId.has_error())
		{
			PrintUserCmdText(client, std::format(L"{} is not online.", target));
			return;
		}

		CreateBounty(client, targetId.value(), ToWCharSafe(Players.GetActiveCharacterName(targetId.value())), prize, GetParam(param, ' ', 2));
	}

	/** @ingroup BountyHunt
	 * @brief User Command for /bountyhuntid. Creates a bounty against a specified player.
	 */
	void UserCmdBountyHuntID(ClientId& client, const std::wstring& param)
	{
		if (!global->config->enableBountyHunt)
			return;

		const std::wstring target = GetParam(param, ' ', 0);
		const uint prize = MultiplyUIntBySuffix(GetParam(param, ' ', 1));
		if (!target.length() || prize == 0)
		{
			PrintUserCmdText(client, L"Usage: /bountyhuntid <id> <credits> <time>");
			PrintBountyHunts(client);
			return;
		}

		ClientId clientTarget = (GameClientID)ToInt(target);
		if (!Hk::Client::IsValidClientID(clientTarget) || Hk::Client::IsInCharSelectMenu(clientTarget))
		{
			PrintUserCmdText(client, L"Error: Invalid client id.");
			return;
		}

		CreateBounty(client, clientTarget, ToWCharSafe(Players.GetActiveCharacterName(clientTarget)), prize, GetParam(param, ' ', 2));
	}

	/** @ingroup BountyHunt
	 * @brief Checks for expired bounties.
	 */
	void BhTimeOutCheck()
	{
		const mstime now = Hk::Time::GetUnixMiliseconds();
		for (const auto& bounty : TakeBounties([now](const BountyHunt& bh) { return bh.end < now; }))
		{
			if (const auto paid = Pay(bounty.target, bounty.cash))
				Hk::Message::MsgU(bounty.target + L" was not hunted down and earned " + std::to_wstring(*paid) + L" credits.");
			else
				Pay(bounty.initiator, bounty.cash);
		}
	}

	/** @ingroup BountyHunt
	 * @brief Processes a ship death to see if it was part of a bounty.
	 */
	void BillCheck(ClientId& client, ClientId& killer)
	{
		if (killer == NO_CLIENT_ID || client == killer)
		{
			for (const auto& bounty : global->bountyHunt)
			{
				if (bounty.targetId == client)
					Hk::Message::MsgU(L"The hunt for " + bounty.target + L" still goes on.");
			}
			return;
		}

		// Decomp port: the killer gets every bounty on the victim.
		const auto winner = Hk::Client::GetCharacterNameByID(killer);
		for (const auto& bounty : TakeBounties([client](const BountyHunt& bh) { return bh.targetId == client; }))
		{
			const auto paid = winner.has_value() ? Pay(winner.value(), bounty.cash) : std::nullopt;
			if (paid)
				Hk::Message::MsgU(winner.value() + L" has killed " + bounty.target + L" and earned " + std::to_wstring(*paid) + L" credits.");
			else
				Pay(bounty.initiator, bounty.cash);
		}
	}

	// Timer Hook
	const std::vector<Timer> timers = {{BhTimeOutCheck, 60}};

	/** @ingroup BountyHunt
	 * @brief Hook for SendDeathMsg to call BillCheck
	 */
	void SendDeathMsg([[maybe_unused]] const std::wstring& msg, [[maybe_unused]] const SystemId& system, ClientId& clientVictim, ClientId& clientKiller)
	{
		if (global->config->enableBountyHunt)
		{
			BillCheck(clientVictim, clientKiller);
		}
	}

	void checkIfPlayerFled(ClientId& client)
	{
		for (const auto& bounty : TakeBounties([client](const BountyHunt& bh) { return bh.targetId == client; }))
		{
			if (Pay(bounty.initiator, bounty.cash))
				Hk::Message::MsgU(L"The coward " + bounty.target + L" has fled. " + bounty.initiator + L" has been refunded.");
		}
	}

	/** @ingroup BountyHunt
	 * @brief Hook for the end of the server. The bounties are only in memory, so the initiators get their credits back.
	 */
	void Shutdown()
	{
		for (const auto& bounty : TakeBounties([](const BountyHunt&) { return true; }))
			Pay(bounty.initiator, bounty.cash);
	}

	/** @ingroup BountyHunt
	 * @brief Hook for Disconnect to see if the player had a bounty on them
	 */
	void DisConnect(ClientId& client, [[maybe_unused]] const enum EFLConnection& state)
	{
		checkIfPlayerFled(client);
	}

	/** @ingroup BountyHunt
	 * @brief Hook for CharacterSelect to see if the player had a bounty on them
	 */
	void CharacterSelect([[maybe_unused]] const std::string& charFilename, ClientId& client)
	{
		checkIfPlayerFled(client);
	}

	// Client command processing
	const std::vector commands = {{
	    CreateUserCommand(L"/bountyhunt", L"<charname> <credits> [minutes]", UserCmdBountyHunt,
	        L"Places a bounty on the specified player. When another player kills them, they gain <credits>."),
	    CreateUserCommand(
	        L"/bountyhuntid", L"<id> <credits> [minutes]", UserCmdBountyHuntID, L"Same as above but with an id instead of a player name. Use /ids"),
	}};

	// Load Settings
	void LoadSettings()
	{
		auto config = Serializer::JsonToObject<Config>();
		global->config = std::make_unique<Config>(config);
	}
} // namespace Plugins::BountyHunt

///////////////////////////////////////////////////////////////////////////////////////////////////////////////
// FLHOOK STUFF
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
using namespace Plugins::BountyHunt;

REFL_AUTO(type(Config), field(enableBountyHunt), field(levelProtect), field(minimalHuntTime), field(maximumHuntTime), field(defaultHuntTime))

DefaultDllMainSettings(LoadSettings);

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Bounty Hunt");
	pi->shortName("bountyhunt");
	pi->mayUnload(false);
	pi->commands(&commands);
	pi->timers(&timers);
	pi->returnCode(&global->returnCode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
	pi->emplaceHook(HookedCall::IEngine__SendDeathMessage, &SendDeathMsg);
	pi->emplaceHook(HookedCall::FLHook__LoadSettings, &LoadSettings, HookStep::After);
	pi->emplaceHook(HookedCall::IServerImpl__DisConnect, &DisConnect);
	pi->emplaceHook(HookedCall::IServerImpl__CharacterSelect, &CharacterSelect, HookStep::After);
	pi->emplaceHook(HookedCall::IServerImpl__Shutdown, &Shutdown);
}