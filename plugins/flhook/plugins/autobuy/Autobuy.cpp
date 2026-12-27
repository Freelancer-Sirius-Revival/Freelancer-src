/**
 * @date Unknown
 * @author unknown (Ported by Aingar 2023)
 * @defgroup Autobuy Autobuy
 * @brief
 * The "Autobuy" plugin allows players to set up automatic purchases of various munition/consumable type items.
 *
 * @paragraph cmds Player Commands
 * All commands are prefixed with '/' unless explicitly specified.
 * - autobuy info - Lists status of autobuy features for this character.
 * - autobuy <all/munition type> <on/off> - enables or disables autobuy feature for selected munition types on this character.
 *
 * @paragraph adminCmds Admin Commands
 * There are no admin commands in this plugin.
 *
 * @paragraph configuration Configuration
 * @code
 * {
 *     "nanobot_nickname": "ge_s_repair_01";
 *     "shield_battery_nickname": "ge_s_battery_01";
 * }
 * @endcode
 *
 * @paragraph ipc IPC Interfaces Exposed
 * This plugin does not expose any functionality.
 *
 * @paragraph optional Optional Plugin Dependencies
 * None
 */

// Includes
#include "Autobuy.h"

#include "Common/BaseData.h"
#include "Common/Constants.h"
#include "Common/EqObjArchetype.h"

namespace Plugins::Autobuy
{
	const std::unique_ptr<Global> global = std::make_unique<Global>();

	void LoadPlayerAutobuy(ClientId client)
	{
		AutobuyInfo playerAutobuyInfo {};
		playerAutobuyInfo.missiles = Hk::Ini::GetCharacterIniBool(client, L"autobuy.missiles");
		playerAutobuyInfo.mines = Hk::Ini::GetCharacterIniBool(client, L"autobuy.mines");
		playerAutobuyInfo.torps = Hk::Ini::GetCharacterIniBool(client, L"autobuy.torps");
		playerAutobuyInfo.cd = Hk::Ini::GetCharacterIniBool(client, L"autobuy.cd");
		playerAutobuyInfo.cm = Hk::Ini::GetCharacterIniBool(client, L"autobuy.cm");
		playerAutobuyInfo.bb = Hk::Ini::GetCharacterIniBool(client, L"autobuy.bb");
		playerAutobuyInfo.repairs = Hk::Ini::GetCharacterIniBool(client, L"autobuy.repairs");
		playerAutobuyInfo.shells = Hk::Ini::GetCharacterIniBool(client, L"autobuy.shells");
		global->autobuyInfo[client] = playerAutobuyInfo;
	}

	void ClearClientInfo(ClientId& client)
	{
		global->autobuyInfo.erase(client);
	}

	// Decomp port: the settings belong to the character, and a player can choose another one without a new connection.
	void LoadCharacterSettings(ClientId& client)
	{
		global->autobuyInfo.erase(client);
	}

	// Decomp port: of all stacks.
	int PlayerGetAmmoCount(const std::list<CARGO_INFO>& cargoList, ArchId itemArchId)
	{
		int count = 0;
		for (const auto& cargo : cargoList)
		{
			if (cargo.iArchId == itemArchId)
				count += cargo.iCount;
		}
		return count;
	}

	int CountOnBoard(ClientId client, ArchId itemArchId)
	{
		int remHoldSize;
		const auto cargo = Hk::Player::EnumCargo(client, remHoldSize);
		return cargo.has_error() ? 0 : PlayerGetAmmoCount(cargo.value(), itemArchId);
	}

	// Decomp port: the repairs go through the server, which tells the client. The payment is the request the client sends
	// for a repair, so the server's cheat log has no line about a repair without a payment.
	void handleRepairs(ClientId& client)
	{
		const PlayerData& player = Players[client];
		const auto* ship = Archetype::GetShip(player.ShipArchetype);
		if (!ship)
			return;

		auto base = Hk::Player::GetCurrentBase(client);

		// If there is no error with finding the base the correct repair cost can be calculated
		auto baseCost = 0.33;
		if (base.has_value())
		{
			if (const auto* baseData = BaseDataListGet()->GetBaseData(base.value()))
				baseCost = baseData->GetShipRepairCost();
		}
		auto repairCost = static_cast<uint>(std::max(0.0, (1 - player.RelativeHealth) * ship->HitPts * baseCost));

		bool equipmentDamaged = false;
		std::list<EquipDesc> equipment = player.Equipment.GetItems();
		for (auto& item : equipment)
		{
			if (!item.Equipped || item.Health >= 1.0f)
				continue;

			const auto* info = GoodListGet()->FindByArchetype(item.ArchID);
			if (!info)
				continue;

			repairCost += static_cast<uint>(info->Price * (1.0f - item.Health) / 3);
			item.Health = 1.0f;
			equipmentDamaged = true;
		}

		const auto playerCash = Hk::Player::GetCash(client);
		if (playerCash.has_error())
			return;

		if (playerCash.value() < repairCost)
		{
			PrintUserCmdText(client, L"Insufficient Cash");
			return;
		}

		if (equipmentDamaged && Hk::Player::SetEquip(client, equipment).has_error())
			return;

		if (repairCost)
		{
			PrintUserCmdText(client, std::format(L"Auto-Buy: Ship repair costed {}$", repairCost));
			g_Server.ReqChangeCash(-static_cast<int>(repairCost), client);
		}

		std::list<CollisionGroupDesc> collisionGroups = player.CollisionGroups;
		bool groupDamaged = false;
		for (auto& group : collisionGroups)
		{
			groupDamaged = groupDamaged || group.Health < 1.0f;
			group.Health = 1.0f;
		}
		if (groupDamaged)
			g_Server.ReqCollisionGroups(collisionGroups, client);

		if (player.RelativeHealth < 1.0f)
			g_Server.ReqHullStatus(1.0f, client);
	}

	// Decomp port: nothing when the player has the limit or more, and one entry when two launchers use the same ammunition.
	void AddToCart(std::list<AutobuyCartItem>& cart, const std::list<CARGO_INFO>& cargo, ArchId archId, int limit, const std::wstring_view& desc)
	{
		const int owned = PlayerGetAmmoCount(cargo, archId);
		if (archId == NO_ARCHETYPE_ID || owned >= limit || std::ranges::find(cart, archId, &AutobuyCartItem::archId) != cart.end())
			return;

		AutobuyCartItem item;
		item.archId = archId;
		item.count = static_cast<uint>(limit - owned);
		item.description = desc;
		cart.emplace_back(item);
	}

	void AddEquipToCart(const Archetype::CLauncherArchetype* launcher, const std::list<CARGO_INFO>& cargo, std::list<AutobuyCartItem>& cart, const std::wstring_view& desc)
	{
		const ArchId archId = (ArchId)launcher->ProjectileArchetype.ID;
		const auto limit = global->ammoLimits.find(archId);
		AddToCart(cart, cargo, archId, limit != global->ammoLimits.end() ? limit->second : g_GameConsts.MaxPlayerAmmo, desc);
	}

	AutobuyInfo& LoadAutobuyInfo(ClientId& client)
	{
		if (!global->autobuyInfo.contains(client))
		{
			LoadPlayerAutobuy(client);
		}

		return global->autobuyInfo[client];
	}

	// Decomp port: the client can report a base that it is on already. Only the landing buys.
	void OnBaseEnterBefore([[maybe_unused]] BaseId& baseId, ClientId& client)
	{
		global->landingClient = Hk::Client::IsValidClientID(client) && Players[client].EnteredBaseID == NO_BASE_ID ? client : NO_CLIENT_ID;
	}

	// Decomp port: buys one item of the cart. The player pays for the units that are on board afterwards.
	void BuyItem(ClientId client, BaseId baseId, const AutobuyCartItem& buy)
	{
		const GoodId goodId = Arch2Good(buy.archId);
		const auto goodPrice = Hk::Solar::GetCommodityPrice(baseId, goodId);
		if (goodPrice.has_error())
			return; // good not available

		const auto cash = Hk::Player::GetCash(client);
		if (cash.has_error())
			return;

		uint count = buy.count;
		float volume = 0.0f;
		float mass = 0.0f;
		float remHoldSize = 0.0f;
		pub::GetGoodProperties(goodId, volume, mass);
		pub::Player::GetRemainingHoldSize(client, remHoldSize);
		if (volume > 0.0f && remHoldSize < volume * static_cast<float>(count))
		{
			// round to the nearest possible
			count = static_cast<uint>(std::max(remHoldSize, 0.0f) / volume);
			if (!count)
			{
				PrintUserCmdText(client, std::format(L"Auto-Buy({}): FAILED! Insufficient Cargo Space", buy.description));
				return;
			}
		}

		const auto unitPrice = static_cast<uint>(goodPrice.value());
		if (static_cast<uint64>(unitPrice) * count > cash.value())
		{
			PrintUserCmdText(client, std::format(L"Auto-Buy({}): FAILED! Insufficient Credits", buy.description));
			return;
		}

		const int before = CountOnBoard(client, buy.archId);
		const auto added = Hk::Player::AddCargo(client, goodId, static_cast<int>(count), false);
		const int bought = CountOnBoard(client, buy.archId) - before;
		if (added.has_error())
			PrintUserCmdText(client, std::format(L"Auto-Buy({}): FAILED! {}", buy.description, Hk::Err::ErrGetText(added.error())));
		if (bought <= 0)
			return;

		const uint uCost = unitPrice * static_cast<uint>(bought);
		if (const auto paid = Hk::Player::RemoveCash(client, uCost); paid.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(paid.error()));
			return;
		}
		PrintUserCmdText(client, std::format(L"Auto-Buy({}): Bought {} unit(s), cost: {}$", buy.description, bought, ToMoneyStr(uCost)));
	}

	void OnBaseEnter(BaseId& baseId, ClientId& client)
	{
		// Decomp port: only when the server has let the player in.
		if (global->landingClient != client || !Hk::Client::IsValidClientID(client) || Players[client].EnteredBaseID != baseId)
			return;
		global->landingClient = NO_CLIENT_ID;

		const AutobuyInfo& clientInfo = LoadAutobuyInfo(client);

		const auto* ship = Archetype::GetShip(Players[client].ShipArchetype);
		if (!ship)
			return;

		// player cargo
		int remHoldSize;
		const auto cargo = Hk::Player::EnumCargo(client, remHoldSize);
		if (cargo.has_error())
		{
			return;
		}

		// shopping cart
		std::list<AutobuyCartItem> cartList;

		if (clientInfo.bb)
		{
			// shield bats & nanobots

			TradeGoodID nanobotsId = NO_GOOD_ID;
			pub::GetGoodID(nanobotsId, global->config->nanobot_nickname.c_str());
			TradeGoodID shieldBatsId = NO_GOOD_ID;
			pub::GetGoodID(shieldBatsId, global->config->shield_battery_nickname.c_str());
			AddToCart(cartList, cargo.value(), Good2Arch(nanobotsId), ship->NanobotLimit, L"Nanobots");
			AddToCart(cartList, cargo.value(), Good2Arch(shieldBatsId), ship->ShieldBatteryLimit, L"Shield Batteries");
		}

		if (clientInfo.cd || clientInfo.cm || clientInfo.mines || clientInfo.missiles || clientInfo.torps || clientInfo.shells)
		{
			// add mounted equip to a new list and eliminate double equipment(such
			// as 2x lancer etc)
			std::list<CARGO_INFO> mountedList;
			for (auto& item : cargo.value())
			{
				if (!item.bMounted)
					continue;

				bool found = false;
				for (const auto& mounted : mountedList)
				{
					if (mounted.iArchId == item.iArchId)
					{
						found = true;
						break;
					}
				}

				if (!found)
					mountedList.push_back(item);
			}

			// check mounted equip
			for (const auto& mounted : mountedList)
			{
				Archetype::Equipment* eq = Archetype::GetEquipment(mounted.iArchId);
				auto eqType = Hk::Client::GetEqType(eq);

				switch (eqType)
				{
					case ET_MINE: {
						if (clientInfo.mines)
							AddEquipToCart(static_cast<Archetype::CLauncherArchetype*>(eq), cargo.value(), cartList, L"Mines");

						break;
					}
					case ET_CM: {
						if (clientInfo.cm)
							AddEquipToCart(static_cast<Archetype::CLauncherArchetype*>(eq), cargo.value(), cartList, L"Countermeasures");

						break;
					}
					case ET_TORPEDO: {
						if (clientInfo.torps)
							AddEquipToCart(static_cast<Archetype::CLauncherArchetype*>(eq), cargo.value(), cartList, L"Torpedoes");

						break;
					}
					case ET_CD: {
						if (clientInfo.cd)
							AddEquipToCart(static_cast<Archetype::CLauncherArchetype*>(eq), cargo.value(), cartList, L"Cruise Disrupters");

						break;
					}
					case ET_MISSILE: {
						if (clientInfo.missiles)
							AddEquipToCart(static_cast<Archetype::CLauncherArchetype*>(eq), cargo.value(), cartList, L"Missiles");

						break;
					}
					case ET_GUN: {
						if (clientInfo.shells)
							AddEquipToCart(static_cast<Archetype::CLauncherArchetype*>(eq), cargo.value(), cartList, L"Shells");

						break;
					}

					default:
						break;
				}
			}
		}

		if (clientInfo.repairs)
		{
			handleRepairs(client);
		}

		// Decomp port: the goods and the reputation they ask for come from the server's market of this base.
		const auto* baseData = BaseDataListGet()->GetBaseData(baseId);
		if (!baseData)
			return; // base not found

		if (!cartList.empty())
		{
			std::list<TradeGoodID> goodsForSale;
			Hk::Client::GetItemsForSale(baseId, goodsForSale);

			const auto baseRep = Hk::Solar::GetAffiliation((uint)baseId);
			const auto playerRep = baseRep.has_error() ? cpp::result<float, Error>(cpp::fail(baseRep.error())) : Hk::Player::GetRep(client, baseRep.value());
			if (playerRep.has_error())
			{
				PrintUserCmdText(client, Hk::Err::ErrGetText(playerRep.error()));
				cartList.clear();
			}

			for (const auto& buy : cartList)
			{
				// check if good is available and if player has the neccessary rep
				const GoodId goodId = Arch2Good(buy.archId);
				const auto available = baseData->GetMarket()->find(goodId);
				if (goodId == NO_GOOD_ID || std::ranges::find(goodsForSale, goodId) == goodsForSale.end() || available == baseData->GetMarket()->end()
				    || playerRep.value() < available->second.MinRep)
					continue; // base does not sell this item or bad rep

				BuyItem(client, baseId, buy);
			}
		}
		Hk::Player::SaveChar(client);
	}

	void UserCmdAutobuy(ClientId& client, const std::wstring& param)
	{
		AutobuyInfo& autobuyInfo = LoadAutobuyInfo(client);

		const std::wstring autobuyType = GetParam(param, ' ', 0);
		const std::wstring newState = GetParam(param, ' ', 1);

		if (autobuyType.empty())
		{
			PrintUserCmdText(client, L"Error: Invalid parameters");
			PrintUserCmdText(client, L"Usage: /autobuy <param> [<on/off>]");
			PrintUserCmdText(client, L"<Param>:");
			PrintUserCmdText(client, L"|  info - display current autobuy-settings");
			PrintUserCmdText(client, L"|  missiles - enable/disable autobuy for missiles");
			PrintUserCmdText(client, L"|  torps - enable/disable autobuy for torpedos");
			PrintUserCmdText(client, L"|  mines - enable/disable autobuy for mines");
			PrintUserCmdText(client, L"|  shells - enable/disable autobuy for shells and miscellaneous ammo");
			PrintUserCmdText(client, L"|  cd - enable/disable autobuy for cruise disruptors");
			PrintUserCmdText(client, L"|  cm - enable/disable autobuy for countermeasures");
			PrintUserCmdText(client, L"|  bb - enable/disable autobuy for nanobots/shield batteries");
			PrintUserCmdText(client, L"|  repairs - enable/disable automatic repair of ship and equipment");
			PrintUserCmdText(client, L"|  all: enable/disable autobuy for all of the above");
			PrintUserCmdText(client, L"Examples:");
			PrintUserCmdText(client, L"|  \"/autobuy missiles on\" enable autobuy for missiles");
			PrintUserCmdText(client, L"|  \"/autobuy all off\" completely disable autobuy");
			PrintUserCmdText(client, L"|  \"/autobuy info\" show autobuy info");
		}

		if (autobuyType == L"info")
		{
			PrintUserCmdText(client, std::format(L"Missiles: {}", autobuyInfo.missiles ? L"On" : L"Off"));
			PrintUserCmdText(client, std::format(L"Mines: {}", autobuyInfo.mines ? L"On" : L"Off"));
			PrintUserCmdText(client, std::format(L"Shells: {}", autobuyInfo.shells ? L"On" : L"Off"));
			PrintUserCmdText(client, std::format(L"Torpedos: {}", autobuyInfo.torps ? L"On" : L"Off"));
			PrintUserCmdText(client, std::format(L"Cruise Disruptors: {}", autobuyInfo.cd ? L"On" : L"Off"));
			PrintUserCmdText(client, std::format(L"Countermeasures: {}", autobuyInfo.cm ? L"On" : L"Off"));
			PrintUserCmdText(client, std::format(L"Nanobots/Shield Batteries: {}", autobuyInfo.bb ? L"On" : L"Off"));
			PrintUserCmdText(client, std::format(L"Repairs: {}", autobuyInfo.repairs ? L"On" : L"Off"));
			return;
		}

		if (newState.empty() || (newState != L"on" && newState != L"off"))
		{
			PrintUserCmdText(client, L"ERR invalid parameters");
			return;
		}

		bool enable = newState == L"on";
		if (autobuyType == L"all")
		{
			autobuyInfo.missiles = enable;
			autobuyInfo.mines = enable;
			autobuyInfo.shells = enable;
			autobuyInfo.torps = enable;
			autobuyInfo.cd = enable;
			autobuyInfo.cm = enable;
			autobuyInfo.bb = enable;
			autobuyInfo.repairs = enable;
			Hk::Ini::SetCharacterIni(client, L"autobuy.missiles", stows(enable ? "true" : "false"));
			Hk::Ini::SetCharacterIni(client, L"autobuy.mines", stows(enable ? "true" : "false"));
			Hk::Ini::SetCharacterIni(client, L"autobuy.shells", stows(enable ? "true" : "false"));
			Hk::Ini::SetCharacterIni(client, L"autobuy.torps", stows(enable ? "true" : "false"));
			Hk::Ini::SetCharacterIni(client, L"autobuy.cd", stows(enable ? "true" : "false"));
			Hk::Ini::SetCharacterIni(client, L"autobuy.cm", stows(enable ? "true" : "false"));
			Hk::Ini::SetCharacterIni(client, L"autobuy.bb", stows(enable ? "true" : "false"));
			Hk::Ini::SetCharacterIni(client, L"autobuy.repairs", stows(enable ? "true" : "false"));
		}
		else if (autobuyType == L"missiles")
		{
			autobuyInfo.missiles = enable;
			Hk::Ini::SetCharacterIni(client, L"autobuy.missiles", stows(enable ? "true" : "false"));
		}
		else if (autobuyType == L"mines")
		{
			autobuyInfo.mines = enable;
			Hk::Ini::SetCharacterIni(client, L"autobuy.mines", stows(enable ? "true" : "false"));
		}
		else if (autobuyType == L"shells")
		{
			autobuyInfo.shells = enable;
			Hk::Ini::SetCharacterIni(client, L"autobuy.shells", stows(enable ? "true" : "false"));
		}
		else if (autobuyType == L"torps")
		{
			autobuyInfo.torps = enable;
			Hk::Ini::SetCharacterIni(client, L"autobuy.torps", stows(enable ? "true" : "false"));
		}
		else if (autobuyType == L"cd")
		{
			autobuyInfo.cd = enable;
			Hk::Ini::SetCharacterIni(client, L"autobuy.cd", stows(enable ? "true" : "false"));
		}
		else if (autobuyType == L"cm")
		{
			autobuyInfo.cm = enable;
			Hk::Ini::SetCharacterIni(client, L"autobuy.cm", stows(enable ? "true" : "false"));
		}
		else if (autobuyType == L"bb")
		{
			autobuyInfo.bb = enable;
			Hk::Ini::SetCharacterIni(client, L"autobuy.bb", stows(enable ? "true" : "false"));
		}
		else if (autobuyType == L"repairs")
		{
			autobuyInfo.repairs = enable;
			Hk::Ini::SetCharacterIni(client, L"autobuy.repairs", stows(enable ? "true" : "false"));
		}
		else
		{
			PrintUserCmdText(client, L"ERR invalid parameters");
			return;
		}

		Hk::Player::SaveChar(client);
		PrintUserCmdText(client, L"OK");
	}

	// Define usable chat commands here
	const std::vector commands = {{
		CreateUserCommand(L"/autobuy", L"<consumable type/info> <on/off>", UserCmdAutobuy, L"Sets up automatic purchases for consumables."),
	}};

	// Load Settings
	void LoadSettings()
	{
		auto config = Serializer::JsonToObject<Config>();
		global->config = std::make_unique<Config>(config);

		// Get ammo limits
		global->ammoLimits.clear();
		for (const auto& iniPath : global->config->ammoIniPaths)
		{
			INI_Reader ini;
			if (!ini.Open(iniPath.c_str(), false))
			{
				Console::ConErr(std::format("Was unable to read ammo limits from the following file: {}", iniPath));
				continue;
			}

			while (ini.ReadHeader())
			{
				if (ini.IsHeader("Munition"))
				{
					uint itemname = 0;
					int itemlimit = 0;
					bool valid = false;

					while (ini.ReadValue())
					{
						if (ini.IsValue("nickname"))
						{
							itemname = CreateID(ini.GetValueString(0));
						}
						else if (ini.IsValue("ammo_limit"))
						{
							valid = true;
							itemlimit = ini.GetValueInt(0);
						}
					}

					if (valid)
					{
						global->ammoLimits.insert(std::pair<GameArchetypeID, int>((GameArchetypeID)itemname, itemlimit));
					}
				}
			}
		}
	}
} // namespace Plugins::Autobuy

using namespace Plugins::Autobuy;

REFL_AUTO(type(Config), field(nanobot_nickname), field(shield_battery_nickname), field(ammoIniPaths))

DefaultDllMainSettings(LoadSettings);

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Autobuy");
	pi->shortName("autobuy");
	pi->mayUnload(true);
	pi->commands(&commands);
	pi->returnCode(&global->returnCode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
	pi->emplaceHook(HookedCall::FLHook__LoadSettings, &LoadSettings, HookStep::After);
	pi->emplaceHook(HookedCall::FLHook__ClearClientInfo, &ClearClientInfo, HookStep::After);
	pi->emplaceHook(HookedCall::FLHook__LoadCharacterSettings, &LoadCharacterSettings, HookStep::After);
	pi->emplaceHook(HookedCall::IServerImpl__BaseEnter, &OnBaseEnterBefore);
	pi->emplaceHook(HookedCall::IServerImpl__BaseEnter, &OnBaseEnter, HookStep::After);
}