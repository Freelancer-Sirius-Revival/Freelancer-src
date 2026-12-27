/**
 * @date Jan, 2023
 * @author Raikkonen
 * @defgroup Betting Betting
 * @brief
 * A plugin that allows players to place bets and then duel, the winner getting the pot.
 *
 * @paragraph cmds Player Commands
 * All commands are prefixed with '/' unless explicitly specified.
 * - acceptduel - Accepts the current duel request.
 * - acceptffa - Accept the current ffa request.
 * - cancel - Cancel the current duel/ffa request.
 * - duel <amount> - Create a duel request to the targeted player. Winner gets the pot.
 * - ffa <amount> - Create an ffa and send an invite to everyone in the system. Winner gets the pot.
 *
 * @paragraph adminCmds Admin Commands
 * There are no admin commands in this plugin.
 *
 * @paragraph configuration Configuration
 * This plugin has no configuration file.
 *
 * @paragraph ipc IPC Interfaces Exposed
 * This plugin does not expose any functionality.
 *
 * @paragraph optional Optional Plugin Dependencies
 * This plugin has no dependencies.
 */

#include "Betting.h"

namespace Plugins::Betting
{
	const std::unique_ptr<Global> global = std::make_unique<Global>();

	/** @ingroup Betting
	 * @brief Pays credits to a character, who may be offline. Returns the credits he got. A failure goes to the console and the log.
	 */
	std::optional<uint> Pay(const std::wstring& character, uint amount)
	{
		const auto payment = Hk::Player::PayCash(character, amount);
		if (payment.has_error())
		{
			Console::ConWarn(std::format("betting: {} did not get {} credits: {}", wstos(character), amount, wstos(Hk::Err::ErrGetText(payment.error()))));
			return std::nullopt;
		}
		return payment.value();
	}

	/** @ingroup Betting
	 * @brief Moves credits from one character to another, at most what the payer has. Returns the credits the receiver got.
	 */
	uint TransferCash(const std::wstring& payer, const std::wstring& receiver, uint amount)
	{
		const auto cash = Hk::Player::GetCash(payer);
		if (cash.has_error())
		{
			Console::ConWarn(std::format("betting: {} did not pay {} credits: {}", wstos(payer), amount, wstos(Hk::Err::ErrGetText(cash.error()))));
			return 0;
		}

		amount = std::min(amount, cash.value());
		if (const auto removal = Hk::Player::RemoveCash(payer, amount); removal.has_error())
		{
			Console::ConWarn(std::format("betting: {} did not pay {} credits: {}", wstos(payer), amount, wstos(Hk::Err::ErrGetText(removal.error()))));
			return 0;
		}

		if (const auto paid = Pay(receiver, amount))
			return *paid;
		Pay(payer, amount);
		return 0;
	}

	/** @ingroup Betting
	 * @brief Ends a FreeForAll when at most one contestant is left. Returns true when it is over.
	 */
	bool finishFFA(SystemId system, const FreeForAll& freeForAll)
	{
		std::pair<GameClientID, std::wstring> loser;
		std::vector<std::pair<GameClientID, std::wstring>> remaining;
		for (const auto& [id, contestant] : freeForAll.contestants)
		{
			if (!contestant.accepted)
				continue;
			if (contestant.loser)
				loser = {id, contestant.name};
			else
				remaining.emplace_back(id, contestant.name);
		}

		if (remaining.size() > 1)
			return false;

		if (remaining.size() == 1)
		{
			// Announce and pay winner
			const auto& [winnerId, winner] = remaining.front();
			if (const auto paid = Pay(winner, freeForAll.pot))
				PrintLocalUserCmdText(winnerId, winner + L" has won the FFA and receives " + std::to_wstring(*paid) + L" credits.", 100000);
			return true;
		}

		PlayerData* playerData = nullptr;
		while ((playerData = Players.TraverseActive(playerData)))
		{
			const ClientId localClient = playerData->ClientID;
			if (const auto localSystem = Hk::Player::GetSystem(localClient); localSystem.has_value() && localSystem.value() == system)
				PrintUserCmdText(localClient, L"No one has won the FFA.");
		}

		// Decomp port: only the creator had entered. He gets his credits back.
		if (const auto paid = Pay(loser.second, freeForAll.pot))
			PrintUserCmdText(loser.first, std::to_wstring(*paid) + L" credits have been returned to your Neural Net account.");
		return true;
	}

	/** @ingroup Betting
	 * @brief If the player who died is in an FreeForAll, mark them as a loser. Also handles payouts to winner.
	 */
	void processFFA(ClientId client)
	{
		std::erase_if(global->freeForAlls, [client](auto& entry) {
			auto& [system, freeForAll] = entry;
			const auto contestant = freeForAll.contestants.find(client);
			if (contestant == freeForAll.contestants.end() || !contestant->second.accepted || contestant->second.loser)
				return false;

			contestant->second.loser = true;
			PrintLocalUserCmdText(client, contestant->second.name + L" has been knocked out the FFA.", 100000);
			return finishFFA(system, freeForAll);
		});
	}

	/** @ingroup Betting
	 * @brief This method is called when a player types /ffa in an attempt to start a pvp event
	 */
	void UserCmdStartFreeForAll(ClientId& client, const std::wstring& param)
	{
		// Convert string to uint
		uint amount = MultiplyUIntBySuffix(param);

		// Check its a valid amount of cash
		if (amount == 0)
		{
			PrintUserCmdText(client, L"Must specify a cash amount. Usage: /ffa <amount> e.g. /ffa 5000");
			return;
		}

		// Check the player can afford it
		std::wstring characterName = ToWCharSafe(Players.GetActiveCharacterName(client));
		const auto cash = Hk::Player::GetCash(client);
		if (cash.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(cash.error()));
			return;
		}
		if (cash.value() < amount)
		{
			PrintUserCmdText(client, L"You don't have enough credits to create this FFA.");
			return;
		}

		// Get the player's current system and location in the system.
		const auto system = Hk::Player::GetSystem(client);
		if (system.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(system.error()));
			return;
		}
		const SystemId systemId = system.value();

		// Look in FreeForAll map, is an ffa happening in this system already?
		if (global->freeForAlls.contains(systemId))
		{
			PrintUserCmdText(client, L"There is an FFA already happening in this system.");
			return;
		}

		// Get a list of other players in the system
		std::vector<GameClientID> others;
		PlayerData* playerData = nullptr;
		while ((playerData = Players.TraverseActive(playerData)))
		{
			const ClientId client2 = playerData->ClientID;
			if (const auto system2 = Hk::Player::GetSystem(client2); client2 != client && system2.has_value() && system2.value() == systemId)
				others.push_back(client2);
		}

		// Are there any other players in this system?
		if (others.empty())
		{
			PrintUserCmdText(client, L"There are no other players in this system.");
			return;
		}

		if (const auto removal = Hk::Player::RemoveCash(client, amount); removal.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(removal.error()));
			return;
		}

		// Add them and the player into the ffa map
		FreeForAll& freeForAll = global->freeForAlls[systemId];
		freeForAll.entryAmount = amount;
		freeForAll.pot = amount;
		freeForAll.contestants[client] = {characterName, true, false};
		for (const ClientId client2 : others)
		{
			PrintUserCmdText(client2,
			    std::format(L"{} has started a Free-For-All tournament. Cost to enter is {} credits. Type \"/acceptffa\" to enter.", characterName, amount));
		}
		PrintUserCmdText(client, L"Challenge issued. Waiting for others to accept.");
	}

	/** @ingroup Betting
	 * @brief This method is called when a player types /acceptffa
	 */
	void UserCmd_AcceptFFA(ClientId& client, [[maybe_unused]] const std::wstring& param)
	{
		// Is player in space?
		if (Hk::Player::GetShip(client).has_error())
		{
			PrintUserCmdText(client, L"You must be in space to accept this.");
			return;
		}

		// Get the player's current system and location in the system.
		const auto system = Hk::Player::GetSystem(client);
		const auto entry = system.has_value() ? global->freeForAlls.find(system.value()) : global->freeForAlls.end();
		if (entry == global->freeForAlls.end())
		{
			PrintUserCmdText(client, L"There isn't an FFA in this system. Use /ffa to create one.");
			return;
		}
		FreeForAll& freeForAll = entry->second;

		if (const auto contestant = freeForAll.contestants.find(client); contestant != freeForAll.contestants.end() && contestant->second.accepted)
		{
			PrintUserCmdText(client, L"You have already accepted the FFA.");
			return;
		}

		// Check the player can afford it
		const auto cash = Hk::Player::GetCash(client);
		if (cash.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(cash.error()));
			return;
		}
		if (cash.value() < freeForAll.entryAmount)
		{
			PrintUserCmdText(client, L"You don't have enough credits to join this FFA.");
			return;
		}
		if (freeForAll.pot + freeForAll.entryAmount > MaxPot)
		{
			PrintUserCmdText(client, L"The pot of this FFA is full.");
			return;
		}

		// Deduct cash
		if (const auto removal = Hk::Player::RemoveCash(client, freeForAll.entryAmount); removal.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(removal.error()));
			return;
		}

		// Accept
		const std::wstring characterName = ToWCharSafe(Players.GetActiveCharacterName(client));
		freeForAll.contestants[client] = {characterName, true, false};
		freeForAll.pot += freeForAll.entryAmount;
		PrintUserCmdText(client,
		    std::to_wstring(freeForAll.entryAmount) +
		        L" credits have been deducted from "
		        L"your Neural Net account.");
		PrintLocalUserCmdText(client, characterName + L" has joined the FFA. Pot is now at " + std::to_wstring(freeForAll.pot) + L" credits.", 100000);
	}

	/** @ingroup Betting
	 * @brief Removes any duels with this client and handles payouts.
	 */
	void ProcessDuel(ClientId client)
	{
		const auto entry = std::ranges::find_if(global->duels, [client](const Duel& duel) { return duel.client == client || duel.client2 == client; });
		if (entry == global->duels.end())
			return;

		const Duel duel = *entry;
		global->duels.erase(entry);

		if (!duel.accepted)
		{
			PrintUserCmdText(duel.client, L"Duel cancelled.");
			PrintUserCmdText(duel.client2, L"Duel cancelled.");
			return;
		}

		const bool challengerLost = duel.client == client;
		const std::wstring& victim = challengerLost ? duel.name : duel.name2;
		const std::wstring& killer = challengerLost ? duel.name2 : duel.name;

		// Decomp port: the winner gets what the loser pays (the original gave him the amount even when the loser had less).
		const uint paid = TransferCash(victim, killer, duel.amount);

		// Prepare and send message
		const std::wstring msg = killer + L" has won a duel against " + victim + L" for " + std::to_wstring(paid) + L" credits.";
		PrintLocalUserCmdText(challengerLost ? duel.client2 : duel.client, msg, 10000);
	}

	/** @ingroup Betting
	 * @brief The player leaves the game or changes the character: he loses, and nothing of him stays behind for the next player with his client id.
	 */
	void LeaveGame(ClientId client)
	{
		processFFA(client);
		ProcessDuel(client);
		for (auto& [system, freeForAll] : global->freeForAlls)
			freeForAll.contestants.erase(client);
	}

	/** @ingroup Betting
	 * @brief This method is called when a player types /duel in an attempt to start a duel
	 */
	void UserCmdDuel(ClientId& client, const std::wstring& param)
	{
		// Get the object the player is targetting
		const auto targetShip = Hk::Player::GetTarget(client);
		if (targetShip.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(targetShip.error()));
			return;
		}

		// Check ship is a player
		const auto clientTarget = Hk::Client::GetClientIdByShip(targetShip.value());
		if (clientTarget.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(clientTarget.error()));
			return;
		}

		// Convert string to uint
		const uint amount = MultiplyUIntBySuffix(param);

		// Check its a valid amount of cash
		if (amount == 0)
		{
			PrintUserCmdText(client,
			    L"Must specify a cash amount. Usage: /duel "
			    L"<amount> e.g. /duel 5000");
			return;
		}

		std::wstring characterName = ToWCharSafe(Players.GetActiveCharacterName(client));

		// Check the player can afford it
		auto const cash = Hk::Player::GetCash(client);
		if (cash.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(cash.error()));
			return;
		}
		if (cash.value() < amount)
		{
			PrintUserCmdText(client, L"You don't have enough credits to issue this challenge.");
			return;
		}

		// Do either players already have a duel?
		for (const auto& duel : global->duels)
		{
			// Target already has a bet
			if (duel.client == clientTarget.value() || duel.client2 == clientTarget.value())
			{
				PrintUserCmdText(client, L"This player already has an ongoing duel.");
				return;
			}
			// Player already has a bet
			if (duel.client == client || duel.client2 == client)
			{
				PrintUserCmdText(client, L"You already have an ongoing duel. Type /cancel");
				return;
			}
		}

		const std::wstring characterName2 = ToWCharSafe(Players.GetActiveCharacterName(clientTarget.value()));

		// Create duel
		Duel duel;
		duel.client = client;
		duel.client2 = clientTarget.value();
		duel.name = characterName;
		duel.name2 = characterName2;
		duel.amount = amount;
		duel.accepted = false;
		global->duels.push_back(duel);

		// Message players
		const std::wstring message = characterName + L" has challenged " + characterName2 + L" to a duel for " + std::to_wstring(amount) + L" credits.";
		PrintLocalUserCmdText(client, message, 10000);
		PrintUserCmdText(clientTarget.value(), L"Type \"/acceptduel\" to accept.");
	}

	/** @ingroup Betting
	 * @brief This method is called when a player types /acceptduel to accept a duel request.
	 */
	void UserCmdAcceptDuel(ClientId& client, [[maybe_unused]] const std::wstring& param)
	{
		// Is player in space?
		if (Hk::Player::GetShip(client).has_error())
		{
			PrintUserCmdText(client, L"You must be in space to accept this.");
			return;
		}

		for (auto& duel : global->duels)
		{
			if (duel.client2 == client)
			{
				// Has player already accepted the bet?
				if (duel.accepted == true)
				{
					PrintUserCmdText(client, L"You have already accepted the challenge.");
					return;
				}

				// Check the player can afford it
				const auto cash = Hk::Player::GetCash(client);
				if (cash.has_error())
				{
					PrintUserCmdText(client, Hk::Err::ErrGetText(cash.error()));
					return;
				}

				if (cash.value() < duel.amount)
				{
					PrintUserCmdText(client, L"You don't have enough credits to accept this challenge");
					return;
				}

				duel.accepted = true;
				const std::wstring message = duel.name2 + L" has accepted the duel with " + duel.name + L" for " + std::to_wstring(duel.amount) + L" credits.";
				PrintLocalUserCmdText(client, message, 10000);
				return;
			}
		}
		PrintUserCmdText(client,
		    L"You have no duel requests. To challenge "
		    L"someone, target them and type /duel <amount>");
	}

	/** @ingroup Betting
	 * @brief This method is called when a player types /cancel to cancel a duel/ffa request.
	 */
	void UserCmd_Cancel(ClientId& client, [[maybe_unused]] const std::wstring& param)
	{
		processFFA(client);
		ProcessDuel(client);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////
	// Client command processing
	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	const std::vector commands = {CreateUserCommand(L"/acceptduel", L"", UserCmdAcceptDuel, L"Accepts the current duel request."),
	    CreateUserCommand(L"/acceptffa", L"", UserCmd_AcceptFFA, L"Accept the current ffa request."),
	    CreateUserCommand(L"/cancel", L"", UserCmd_Cancel, L"Cancel the current duel/ffa request."),
	    CreateUserCommand(L"/duel", L"<amount>", UserCmdDuel, L"Create a duel request to the targeted player. Winner gets the pot."),
	    CreateUserCommand(L"/ffa", L"<amount>", UserCmdStartFreeForAll, L"Create an ffa and send an invite to everyone in the system. Winner gets the pot.")};

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////
	// Hooks
	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	/** @ingroup Betting
	 * @brief Hook for dock call. Treats a player as if they died if they were part of a duel
	 */
	int __cdecl DockCall(WorldObjectID const& ship, [[maybe_unused]] WorldObjectID const& d, [[maybe_unused]] const int& cancel,
	    [[maybe_unused]] const enum DOCK_HOST_RESPONSE& response)
	{
		if (const auto client = Hk::Client::GetClientIdByShip(ship); client.has_value() && Hk::Client::IsValidClientID(client.value()))
		{
			processFFA(client.value());
			ProcessDuel(client.value());
		}
		return 0;
	}

	/** @ingroup Betting
	 * @brief Hook for disconnect. Treats a player as if they died if they were part of a duel
	 */
	void DisConnect(ClientId& client, [[maybe_unused]] const enum EFLConnection& state)
	{
		LeaveGame(client);
	}

	/** @ingroup Betting
	 * @brief Hook for the choice of a character. The bets of the character before it end.
	 */
	void CharacterSelect([[maybe_unused]] const std::string& charFilename, ClientId& client)
	{
		LeaveGame(client);
	}

	/** @ingroup Betting
	 * @brief Hook for the end of the server. The pots are only in memory, so the contestants who are left share them.
	 */
	void Shutdown()
	{
		for (const auto& [system, freeForAll] : global->freeForAlls)
		{
			std::vector<std::wstring> remaining;
			for (const auto& [id, contestant] : freeForAll.contestants)
			{
				if (contestant.accepted && !contestant.loser)
					remaining.push_back(contestant.name);
			}

			uint pot = freeForAll.pot;
			for (size_t left = remaining.size(); left > 0; left--)
			{
				const uint share = pot / static_cast<uint>(left);
				Pay(remaining[left - 1], share);
				pot -= share;
			}
		}
		global->freeForAlls.clear();
	}

	/** @ingroup Betting
	 * @brief Hook for char info request (F1). Treats a player as if they died if they were part of a duel
	 */
	void CharacterInfoReq(ClientId& client, [[maybe_unused]] const bool& p2)
	{
		processFFA(client);
		ProcessDuel(client);
	}

	/** @ingroup Betting
	 * @brief Hook for death to kick player out of duel
	 */
	void SendDeathMessage([[maybe_unused]] const std::wstring& message, [[maybe_unused]] const SystemId& system, ClientId& clientVictim,
	    [[maybe_unused]] const ClientId& clientKiller)
	{
		ProcessDuel(clientVictim);
		processFFA(clientVictim);
	}
} // namespace Plugins::Betting

using namespace Plugins::Betting;

DefaultDllMain();

///////////////////////////////////////////////////////////////////////////////////////////////////////////////
// Functions to hook
///////////////////////////////////////////////////////////////////////////////////////////////////////////////

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Betting");
	pi->shortName("betting");
	// Decomp port: the pots are only in memory, so the plugin stays until the server ends.
	pi->mayUnload(false);
	pi->returnCode(&global->returnCode);
	pi->commands(&commands);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
	pi->emplaceHook(HookedCall::IEngine__SendDeathMessage, &SendDeathMessage);
	pi->emplaceHook(HookedCall::IServerImpl__CharacterInfoReq, &CharacterInfoReq);
	pi->emplaceHook(HookedCall::IEngine__DockCall, &DockCall);
	pi->emplaceHook(HookedCall::IServerImpl__DisConnect, &DisConnect);
	pi->emplaceHook(HookedCall::IServerImpl__CharacterSelect, &CharacterSelect);
	pi->emplaceHook(HookedCall::IServerImpl__Shutdown, &Shutdown);
}