#pragma once
#include <FLHook.hpp>
#include <plugin.h>

namespace Plugins::Betting
{
	//! A struct to hold a duel between two players. This holds the amount of cash they're betting on, and whether it's been accepted or not
	struct Duel
	{
		GameClientID client;
		GameClientID client2;
		//! The names, since a player who leaves has no selected character any more
		std::wstring name;
		std::wstring name2;
		uint amount;
		bool accepted;
	};

	//! A struct to hold a contestant for a Free-For-All
	struct Contestant
	{
		std::wstring name;
		bool accepted = false;
		bool loser = false;
	};

	//! A struct to hold a Free-For-All competition. This holds the contestants, how much it costs to enter, and the total pot to be won by the eventual winner
	struct FreeForAll
	{
		std::map<GameClientID, Contestant> contestants;
		uint entryAmount = 0;
		uint pot = 0;
	};

	//! The largest pot. A pot and the money of the winner together fit into the server's 32 bits.
	constexpr uint MaxPot = INT_MAX / 2;

	//! Global data for this plugin
	struct Global final
	{
		ReturnCode returnCode = ReturnCode::Default;
		std::list<Duel> duels;
		std::map<StarSystemID, FreeForAll> freeForAlls;
	};
} // namespace Plugins::Betting
