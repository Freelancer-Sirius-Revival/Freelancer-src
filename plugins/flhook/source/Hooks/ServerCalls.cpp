// Decomp port: FLHook's part of the calls of a client. Each call of the decomp's plugin interface
// (DECOMP_SERVER_LOGIN to DECOMP_SERVER_TERMINATE_TRADE) has a BEFORE and an AFTER step here, which
// together are the wrapper of that call in HkClientServerInterface.cpp: the plugins, FLHook's own inner
// function, the server's action (between the two steps), FLHook's inner function after it, the plugins.
// The table at the end names the steps; port/DecompHost.cpp registers it.

#include "Global.hpp"
#include "Features/TempBan.hpp"
#include "Features/Mail.hpp"

#include <random>

namespace IServerImplHook
{
	// Decomp port: names for the event lines; empty for a player, base or system that is not there.
	std::wstring EventCharName(ClientId client)
	{
		return ToWCharSafe(Players.GetActiveCharacterName(client));
	}

	std::wstring EventBaseName(UniverseBaseID baseId)
	{
		const auto name = Hk::Client::GetBaseNickByID(baseId);
		return name.has_error() ? L"" : name.value();
	}

	std::wstring EventSystemName(ClientId client)
	{
		const auto name = Hk::Client::GetPlayerSystem(client);
		return name.has_error() ? L"" : name.value();
	}

	// adjust cash, this is necessary when cash was added while use was in
	// charmenu/had other char selected
	void AdjustMoneyFix(ClientId client)
	{
		const std::wstring charName = ToLower(EventCharName(client));
		auto& moneyFixes = ClientInfo[client].lstMoneyFix;
		const auto fix = std::ranges::find_if(moneyFixes, [&charName](const MONEY_FIX& i) { return i.character == charName; });
		if (fix != moneyFixes.end())
		{
			Hk::Player::AddCash(charName, fix->uAmount);
			moneyFixes.erase(fix);
		}
	}

	void PlayerLaunch__Inner(ShipId shipId, ClientId client)
	{
		TRY_HOOK
		{
			ClientInfo[client].ship = shipId;
			ClientInfo[client].bCruiseActivated = false;
			ClientInfo[client].bThrusterActivated = false;
			ClientInfo[client].bEngineKilled = false;
			ClientInfo[client].bTradelane = false;

			AdjustMoneyFix(client);
		}
		CATCH_HOOK({})
	}

	void PlayerLaunch__InnerAfter([[maybe_unused]] ShipId shipId, ClientId client)
	{
		TRY_HOOK
		{
			if (ClientInfo[client].iLastExitedBaseId == NO_BASE_ID)
			{
				ClientInfo[client].iLastExitedBaseId = (BaseId)1;

				// event
				ProcessEvent(std::format(L"spawn char={} id={} system={}", EventCharName(client), client, EventSystemName(client)));
			}
		}
		CATCH_HOOK({})
	}

	void SPMunitionCollision__Inner(const SSPMunitionCollisionInfo& mci, ClientId)
	{
		TRY_HOOK
		{
			const auto isClient = Hk::Client::GetClientIdByShip(mci.ObjectID);
			if (isClient.has_value())
				CoreGlobals::i()->damageToClientId = isClient.value();
		}
		CATCH_HOOK({})
	}

	bool SPObjUpdate__Inner(const SSPObjUpdateInfo& ui, ClientId client)
	{
		const Vector& pos = ui.Position;
		const Quaternion& dir = ui.Orientation;

		// NAN check
		if (isnan(pos.x) || isnan(pos.y) || isnan(pos.z) || isnan(dir.w) || isnan(dir.x) || isnan(dir.y) || isnan(dir.z) || isnan(ui.Throttle))
		{
			AddLog(LogType::Normal, LogLevel::Err, std::format("NAN found in SPObjUpdate for id={}", client));
			Hk::Player::Kick(client);
			return false;
		}

		// Denormalized check
		if (float n = dir.w * dir.w + dir.x * dir.x + dir.y * dir.y + dir.z * dir.z; n > 1.21f || n < 0.81f)
		{
			AddLog(LogType::Normal, LogLevel::Err, std::format("Non-normalized quaternion found in SPObjUpdate for id={}", client));
			Hk::Player::Kick(client);
			return false;
		}

		// Far check
		if (abs(pos.x) > 1e7f || abs(pos.y) > 1e7f || abs(pos.z) > 1e7f)
		{
			AddLog(LogType::Normal, LogLevel::Err, std::format("Ship position out of bounds in SPObjUpdate for id={}", client));
			Hk::Player::Kick(client);
			return false;
		}

		return true;
	}

	void LaunchComplete__Inner(WorldObjectID, ShipId shipId)
	{
		TRY_HOOK
		{
			// Decomp port: the ship of an NPC has no client.
			const auto shipClient = Hk::Client::GetClientIdByShip(shipId);
			if (shipClient.has_error())
				return;
			ClientId client = shipClient.value();

			ClientInfo[client].tmSpawnTime = Hk::Time::GetUnixMiliseconds(); // save for anti-dockkill
			// is there spawnprotection?
			ClientInfo[client].bSpawnProtected = FLHookConfig::i()->general.antiDockKill > 0;

			// event
			ProcessEvent(std::format(L"launch char={} id={} base={} system={}",
			    EventCharName(client),
			    client,
			    EventBaseName(ClientInfo[client].iLastExitedBaseId),
			    EventSystemName(client)));
		}
		CATCH_HOOK({})
	}

	std::wstring g_CharBefore;
	bool CharacterSelect__Inner(const CHARACTER_ID& cid, ClientId client)
	{
		try
		{
			const wchar_t* charName = Players.GetActiveCharacterName(client);
			g_CharBefore = charName ? charName : L"";
			ClientInfo[client].iLastExitedBaseId = NO_BASE_ID;
			ClientInfo[client].iTradePartner = NO_CLIENT_ID;
		}
		catch (...)
		{
			AddKickLog(client, "Corrupt character file?");
			Hk::Player::Kick(client);
			return false;
		}

		Hk::Ini::CharacterSelect(cid, client);
		return true;
	}

	void CharacterSelect__InnerAfter(const CHARACTER_ID&, ClientId client)
	{
		TRY_HOOK
		{
			// Decomp port: no name when the server refused the character.
			const wchar_t* activeName = Players.GetActiveCharacterName(client);
			const std::wstring charName = activeName ? activeName : L"";

			if (!charName.empty() && g_CharBefore.compare(charName) != 0)
			{
				LoadUserCharSettings(client);

				if (FLHookConfig::i()->userCommands.userCmdHelp)
					PrintUserCmdText(client,
					    L"To get a list of available commands, type "
					    L"\"/help\" in chat.");

				int iHold;
				auto lstCargo = Hk::Player::EnumCargo(client, iHold);
				if (lstCargo.has_error())
				{
					Hk::Player::Kick(client);
					return;
				}
				for (const auto& cargo : lstCargo.value())
				{
					if (cargo.iCount < 0)
					{
						AddCheaterLog(charName, "Negative good-count, likely to have cheated in the past");

						Hk::Message::MsgU(std::format(L"Possible cheating detected ({})", charName));
						Hk::Player::Ban(client, true);
						Hk::Player::Kick(client);
						return;
					}
				}

				// event
				CAccount* acc = Players.FindAccountFromClientID(client);
				std::wstring dir = Hk::Client::GetAccountDirName(acc);
				ProcessEvent(std::format(L"login char={} accountdirname={} id={} ip={}", charName, dir, client, Hk::Admin::GetPlayerIP(client)));

				MailManager::i()->SendMailNotification(client);

				// Assign their random formation id.
				// Numbers are between 0-20 (inclusive)
				// Formations are between 1-29 (inclusive)
				const auto* conf = FLHookConfig::c();
				// Decomp port: without an allowed formation the player keeps the call sign of the server.
				if (conf->callsign.allowedFormations.empty())
					return;
				std::random_device dev;
				std::mt19937 rng(dev());
				std::uniform_int_distribution<std::mt19937::result_type> distNum(1, 20);
				std::uniform_int_distribution<std::mt19937::result_type> distForm(0, conf->callsign.allowedFormations.size() - 1);

				auto& ci = ClientInfo[client];

				ci.formationNumber1 = distNum(rng);
				ci.formationNumber2 = distNum(rng);
				ci.formationTag = conf->callsign.allowedFormations[distForm(rng)];
			}
		}
		CATCH_HOOK({})
	}

	void BaseEnter__InnerAfter(UniverseBaseID baseId, ClientId client)
	{
		TRY_HOOK
		{
			AdjustMoneyFix(client);

			// anti base-idle
			ClientInfo[client].iBaseEnterTime = static_cast<uint>(time(0));

			// event
			ProcessEvent(std::format(
			    L"baseenter char={} id={} base={} system={}", EventCharName(client), client, EventBaseName(baseId), EventSystemName(client)));

			// print to log if the char has too much money
			if (const wchar_t* activeName = Players.GetActiveCharacterName(client); activeName)
			{
				// Pass the character name, not the client id, to preserve the
				// original code path: with a name, ExtractClientID resolves it
				// and skips SaveChar when the name can't be mapped to a client.
				const std::wstring charname = activeName;
				if (const auto value = Hk::Player::GetShipValue(charname); value.has_value() && value.value() > 2100000000)
				{
					AddLog(LogType::Normal,
					    LogLevel::Err,
					    std::format("Possible corrupt ship charname={} asset_value={}", wstos(charname), value.value()));
				}
			}
		}
		CATCH_HOOK({})
	}

	void BaseExit__Inner(UniverseBaseID baseId, ClientId client)
	{
		TRY_HOOK
		{
			ClientInfo[client].iBaseEnterTime = 0;
			ClientInfo[client].iLastExitedBaseId = baseId;
		}
		CATCH_HOOK({})
	}

	void BaseExit__InnerAfter(UniverseBaseID baseId, ClientId client)
	{
		TRY_HOOK
		{
			ProcessEvent(std::format(
			    L"baseexit char={} id={} base={} system={}", EventCharName(client), client, EventBaseName(baseId), EventSystemName(client)));
		}
		CATCH_HOOK({})
	}

	void TerminateTrade__InnerAfter(ClientId client, int accepted)
	{
		TRY_HOOK
		{
			ClientId partner = ClientInfo[client].iTradePartner;
			if (accepted)
			{ // save both chars to prevent cheating in case of server crash
				Hk::Player::SaveChar(client);
				if (partner != NO_CLIENT_ID)
					Hk::Player::SaveChar(partner);
			}

			if (partner != NO_CLIENT_ID)
				ClientInfo[partner].iTradePartner = NO_CLIENT_ID;
			ClientInfo[client].iTradePartner = NO_CLIENT_ID;
		}
		CATCH_HOOK({})
	}

	void InitiateTrade__Inner(ClientId client1, ClientId client2)
	{
		if (client1 <= MaxClientId && client2 <= MaxClientId)
		{
			ClientInfo[client1].iTradePartner = client2;
			ClientInfo[client2].iTradePartner = client1;
		}
	}

	void ActivateEquip__Inner(ClientId client, const XActivateEquip& aq)
	{
		TRY_HOOK
		{
			int _;
			const auto lstCargo = Hk::Player::EnumCargo(client, _);
			if (lstCargo.has_error())
				return;

			for (auto& cargo : lstCargo.value())
			{
				if (cargo.iId == aq.EquipID)
				{
					Archetype::Equipment* eq = Archetype::GetEquipment(cargo.iArchId);
					EquipmentType eqType = Hk::Client::GetEqType(eq);

					if (eqType == ET_ENGINE)
					{
						ClientInfo[client].bEngineKilled = !aq.Activate;
						if (!aq.Activate)
							ClientInfo[client].bCruiseActivated = false; // enginekill enabled
					}
				}
			}
		}
		CATCH_HOOK({})
	}

	void ActivateCruise__Inner(ClientId client, const XActivateCruise& ac)
	{
		ClientInfo[client].bCruiseActivated = ac.Activate;
	}

	void ActivateThrusters__Inner(ClientId client, const XActivateThrusters& at)
	{
		ClientInfo[client].bThrusterActivated = at.Activate;
	}

	bool GFGoodSell__Inner(const SGFGoodSellInfo& gsi, ClientId client)
	{
		TRY_HOOK
		{
			// anti-cheat check

			int _;
			const auto lstCargo = Hk::Player::EnumCargo(client, _);
			// Decomp port: without the cargo there is nothing to check; the server checks the sale too.
			if (lstCargo.has_error())
				return true;

			const std::wstring charName = EventCharName(client);
			// Decomp port: the cargo has archetypes, the sale names a good. They differ when a good has
			// another nickname than its equipment.
			const ArchId soldArchId = Good2Arch((GoodId)gsi.GoodID);
			bool legalSell = false;
			for (const auto& cargo : lstCargo.value())
			{
				if (cargo.iArchId == soldArchId)
				{
					legalSell = true;
					// Decomp port: the count has no sign; a negative one is a very large number.
					if (gsi.Count > static_cast<uint>(std::max(cargo.iCount, 0)))
					{
						AddCheaterLog(charName, std::format("Sold more good than possible item={} count={}", (uint)gsi.GoodID, gsi.Count));

						Hk::Message::MsgU(std::format(L"Possible cheating detected ({})", charName));
						Hk::Player::Ban(client, true);
						Hk::Player::Kick(client);
						return false;
					}
					break;
				}
			}
			if (!legalSell)
			{
				AddCheaterLog(charName, std::format("Sold good player does not have (buggy test), item={}", (uint)gsi.GoodID));

				return false;
			}
		}
		CATCH_HOOK({
			AddLog(LogType::Normal,
			    LogLevel::Err,
			    std::format("Exception in {} (client={} ({}))", __FUNCTION__, client, wstos(EventCharName(client))));
		})

		return true;
	}

	bool CharacterInfoReq__Inner(ClientId client, bool)
	{
		TRY_HOOK
		{
			if (!ClientInfo[client].bCharSelected)
				ClientInfo[client].bCharSelected = true;
			else
			{ // pushed f1
				WorldObjectID shipId = NO_OBJECT_ID;
				pub::Player::GetShip(client, shipId);
				if (shipId != NO_OBJECT_ID)
				{ // in space
					ClientInfo[client].tmF1Time = Hk::Time::GetUnixMiliseconds() + FLHookConfig::i()->general.antiF1;
					return false;
				}
			}
		}
		CATCH_HOOK({})

		return true;
	}

	void DisConnect__Inner(ClientId client, EFLConnection)
	{
		if (client <= MaxClientId && client != NO_CLIENT_ID && !ClientInfo[client].bDisconnected)
		{
			ClientInfo[client].bDisconnected = true;
			ClientInfo[client].lstMoneyFix.clear();
			ClientInfo[client].iTradePartner = NO_CLIENT_ID;

			ProcessEvent(std::format(L"disconnect char={} id={}", EventCharName(client), client));
		}
	}

	void JumpInComplete__InnerAfter(SystemId systemId, ShipId shipId)
	{
		TRY_HOOK
		{
			const auto client = Hk::Client::GetClientIdByShip(shipId);
			if (client.has_error())
				return;

			// event
			const auto system = Hk::Client::GetSystemNickByID(systemId);
			ProcessEvent(std::format(
			    L"jumpin char={} id={} system={}", EventCharName(client.value()), client.value(), system.has_error() ? L"" : system.value()));
		}
		CATCH_HOOK({})
	}

	void SystemSwitchOutComplete__InnerAfter(ShipId, ClientId client)
	{
		TRY_HOOK
		{
			ProcessEvent(std::format(L"switchout char={} id={} system={}", EventCharName(client), client, EventSystemName(client)));
		}
		CATCH_HOOK({})
	}

	bool Login__InnerBefore(const SLoginInfo&, ClientId client)
	{
		// The startup cache disables reading of the banned file. Check this manually on
		// login and boot the player if they are banned.

		CAccount* acc = Players.FindAccountFromClientID(client);
		if (acc)
		{
			std::wstring dir = Hk::Client::GetAccountDirName(acc);
			// Decomp port: without a folder the path would name a file for all accounts.
			if (dir.empty())
				return true;

			if (FileExists((CoreGlobals::c()->accPath + wstos(dir) + "\\banned").c_str()))
			{
				// Ban the player
				CaseInsensitiveWString flStr(acc->Name);
				Players.BanAccount(flStr, true);

				// Kick them
				acc->ForceLogout();

				return false;
			}
		}

		return true;
	}

	bool Login__InnerAfter(const SLoginInfo&, ClientId client)
	{
		TRY_HOOK
		{
			if (client > MaxClientId)
				return false; // DisconnectDelay bug

			if (!Hk::Client::IsValidClientID(client))
				return false; // player was kicked

			// Kick the player if the account Id doesn't exist. This is caused
			// by a duplicate log on.
			CAccount* acc = Players.FindAccountFromClientID(client);
			if (acc && acc->Name.empty())
			{
				acc->ForceLogout();
				return false;
			}

			// check for ip ban
			auto ip = Hk::Admin::GetPlayerIP(client);

			for (const auto& ban : FLHookConfig::i()->bans.banWildcardsAndIPs)
			{
				if (Wildcard::Fit(wstos(ban).c_str(), wstos(ip).c_str()))
				{
					AddKickLog(client, wstos(std::format(L"IP/Hostname ban({} matches {})", ip, ban)));
					if (FLHookConfig::i()->bans.banAccountOnMatch)
						Hk::Player::Ban(client, true);
					Hk::Player::Kick(client);
					// Decomp port: the player is gone.
					return false;
				}
			}

			// resolve
			RESOLVE_IP rip = {client, ClientInfo[client].iConnects, ip};

			EnterCriticalSection(&csIPResolve);
			g_lstResolveIPs.push_back(rip);
			LeaveCriticalSection(&csIPResolve);

			// count players
			PlayerData* playerData = nullptr;
			uint playerCount = 0;
			while ((playerData = Players.TraverseActive(playerData)))
				playerCount++;

			// Decomp port: added instead of subtracted, since reservedSlots may be larger than the player limit.
			if (playerCount + FLHookConfig::i()->general.reservedSlots > Players.GetMaxPlayerCount())
			{ // check if player has a reserved slot
				std::wstring dir = Hk::Client::GetAccountDirName(acc);
				std::string userFile = CoreGlobals::c()->accPath + wstos(dir) + "\\flhookuser.ini";

				bool reserved = IniGetB(userFile, "Settings", "ReservedSlot", false);
				if (!reserved)
				{
					Hk::Player::Kick(client);
					return false;
				}
			}

			LoadUserSettings(client);

			AddConnectLog(client, wstos(ip));
		}
		CATCH_HOOK({
			CAccount* acc = Players.FindAccountFromClientID(client);
			if (acc)
				acc->ForceLogout();
			return false;
		})

		return true;
	}

	void GoTradelane__Inner(ClientId client, const XGoTradelane&)
	{
		if (client <= MaxClientId && client != NO_CLIENT_ID)
			ClientInfo[client].bTradelane = true;
	}

	void StopTradelane__Inner(ClientId client, ShipId, WorldObjectID, WorldObjectID)
	{
		if (client <= MaxClientId && client != NO_CLIENT_ID)
			ClientInfo[client].bTradelane = false;
	}
} // namespace IServerImplHook

// Decomp port: the two steps of each call.
namespace IServerImplHook
{
	// The record of a call.
	template<typename T>
	const T& Record(const DecompServerCallArgs& args)
	{
		return *static_cast<const T*>(args.Info);
	}

	// The server's action runs unless a plugin of FLHook skips it.
	CallStep ServerUnless(bool skip)
	{
		return skip ? CallStep::Skip : CallStep::Run;
	}

	bool IsDisconnected(const char* name, ClientId client)
	{
		if (client > MaxClientId || !ClientInfo[client].bDisconnected)
			return false;
		AddLog(LogType::Normal, LogLevel::Err, std::format("Ignoring disconnected client in {} id={}", name, client));
		return true;
	}

	CallStep Login_Before(const char*, const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		const auto& li = Record<SLoginInfo>(args);
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__Login, li, client);
		return ServerUnless(skip || !Login__InnerBefore(li, client));
	}

	void Login_After(const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		const auto& li = Record<SLoginInfo>(args);
		Login__InnerAfter(li, client);
		if (TempBanManager::i()->CheckIfTempBanned(client))
		{
			AddKickLog(client, "Temporary ban");
			Hk::Player::Kick(client);
			return;
		}
		CallPluginsAfter(HookedCall::IServerImpl__Login, li, client);
	}

	CallStep DisConnect_Before(const char*, const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		auto conn = static_cast<EFLConnection>(args.Value);
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__DisConnect, client, conn);
		DisConnect__Inner(client, conn);
		return ServerUnless(skip);
	}

	void DisConnect_After(const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		auto conn = static_cast<EFLConnection>(args.Value);
		CallPluginsAfter(HookedCall::IServerImpl__DisConnect, client, conn);
	}

	CallStep CharacterInfoReq_Before(const char* name, const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		bool emptyList = args.Value != 0;
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__CharacterInfoReq, client, emptyList);
		if (IsDisconnected(name, client) || !CharacterInfoReq__Inner(client, emptyList))
			return CallStep::End;
		return ServerUnless(skip);
	}

	void CharacterInfoReq_After(const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		bool emptyList = args.Value != 0;
		CallPluginsAfter(HookedCall::IServerImpl__CharacterInfoReq, client, emptyList);
	}

	CallStep CharacterSelect_Before(const char* name, const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		const auto& cid = Record<CHARACTER_ID>(args);
		std::string charName = cid.Buffer;
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__CharacterSelect, charName, client);
		if (IsDisconnected(name, client) || !CharacterSelect__Inner(cid, client))
			return CallStep::End;
		return ServerUnless(skip);
	}

	void CharacterSelect_After(const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		const auto& cid = Record<CHARACTER_ID>(args);
		std::string charName = cid.Buffer;
		CharacterSelect__InnerAfter(cid, client);
		CallPluginsAfter(HookedCall::IServerImpl__CharacterSelect, charName, client);
	}

	CallStep BaseEnter_Before(const char* name, const DecompServerCallArgs& args)
	{
		UniverseBaseID baseId = (BaseId)args.ObjectID;
		ClientId client = (GameClientID)args.ClientID;
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__BaseEnter, baseId, client);
		if (IsDisconnected(name, client))
			return CallStep::End;
		return ServerUnless(skip);
	}

	void BaseEnter_After(const DecompServerCallArgs& args)
	{
		UniverseBaseID baseId = (BaseId)args.ObjectID;
		ClientId client = (GameClientID)args.ClientID;
		BaseEnter__InnerAfter(baseId, client);
		CallPluginsAfter(HookedCall::IServerImpl__BaseEnter, baseId, client);
	}

	CallStep BaseExit_Before(const char* name, const DecompServerCallArgs& args)
	{
		UniverseBaseID baseId = (BaseId)args.ObjectID;
		ClientId client = (GameClientID)args.ClientID;
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__BaseExit, baseId, client);
		if (IsDisconnected(name, client))
			return CallStep::End;
		BaseExit__Inner(baseId, client);
		return ServerUnless(skip);
	}

	void BaseExit_After(const DecompServerCallArgs& args)
	{
		UniverseBaseID baseId = (BaseId)args.ObjectID;
		ClientId client = (GameClientID)args.ClientID;
		BaseExit__InnerAfter(baseId, client);
		CallPluginsAfter(HookedCall::IServerImpl__BaseExit, baseId, client);
	}

	CallStep PlayerLaunch_Before(const char* name, const DecompServerCallArgs& args)
	{
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		ClientId client = (GameClientID)args.ClientID;
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__PlayerLaunch, shipId, client);
		if (IsDisconnected(name, client))
			return CallStep::End;
		PlayerLaunch__Inner(shipId, client);
		return ServerUnless(skip);
	}

	void PlayerLaunch_After(const DecompServerCallArgs& args)
	{
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		ClientId client = (GameClientID)args.ClientID;
		PlayerLaunch__InnerAfter(shipId, client);
		CallPluginsAfter(HookedCall::IServerImpl__PlayerLaunch, shipId, client);
	}

	CallStep LaunchComplete_Before(const char*, const DecompServerCallArgs& args)
	{
		WorldObjectID dockObjId = (WorldObjectID)args.Value;
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__LaunchComplete, dockObjId, shipId);
		LaunchComplete__Inner(dockObjId, shipId);
		return ServerUnless(skip);
	}

	void LaunchComplete_After(const DecompServerCallArgs& args)
	{
		WorldObjectID dockObjId = (WorldObjectID)args.Value;
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		CallPluginsAfter(HookedCall::IServerImpl__LaunchComplete, dockObjId, shipId);
	}

	CallStep JumpInComplete_Before(const char*, const DecompServerCallArgs& args)
	{
		StarSystemID systemId = (StarSystemID)args.Value;
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		return ServerUnless(CallPluginsBefore(HookedCall::IServerImpl__JumpInComplete, systemId, shipId));
	}

	void JumpInComplete_After(const DecompServerCallArgs& args)
	{
		StarSystemID systemId = (StarSystemID)args.Value;
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		JumpInComplete__InnerAfter(systemId, shipId);
		CallPluginsAfter(HookedCall::IServerImpl__JumpInComplete, systemId, shipId);
	}

	CallStep SystemSwitchOutComplete_Before(const char*, const DecompServerCallArgs& args)
	{
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		ClientId client = (GameClientID)args.ClientID;
		return ServerUnless(CallPluginsBefore(HookedCall::IServerImpl__SystemSwitchOutComplete, shipId, client));
	}

	void SystemSwitchOutComplete_After(const DecompServerCallArgs& args)
	{
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		ClientId client = (GameClientID)args.ClientID;
		SystemSwitchOutComplete__InnerAfter(shipId, client);
		CallPluginsAfter(HookedCall::IServerImpl__SystemSwitchOutComplete, shipId, client);
	}

	CallStep StopTradelane_Before(const char*, const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		WorldObjectID tradelaneRing1 = (WorldObjectID)args.Value;
		WorldObjectID tradelaneRing2 = (WorldObjectID)args.SecondValue;
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__StopTradelane, client, shipId, tradelaneRing1, tradelaneRing2);
		StopTradelane__Inner(client, shipId, tradelaneRing1, tradelaneRing2);
		return ServerUnless(skip);
	}

	void StopTradelane_After(const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		WorldObjectID shipId = (WorldObjectID)args.ObjectID;
		WorldObjectID tradelaneRing1 = (WorldObjectID)args.Value;
		WorldObjectID tradelaneRing2 = (WorldObjectID)args.SecondValue;
		CallPluginsAfter(HookedCall::IServerImpl__StopTradelane, client, shipId, tradelaneRing1, tradelaneRing2);
	}

	CallStep RequestBestPath_Before(const char*, const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		auto* bpi = static_cast<const BestPathInfo*>(args.Info);
		int size = static_cast<int>(args.Value);
		return ServerUnless(CallPluginsBefore(HookedCall::IServerImpl__RequestBestPath, client, bpi, size));
	}

	void RequestBestPath_After(const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		auto* bpi = static_cast<const BestPathInfo*>(args.Info);
		int size = static_cast<int>(args.Value);
		CallPluginsAfter(HookedCall::IServerImpl__RequestBestPath, client, bpi, size);
	}

	CallStep InitiateTrade_Before(const char*, const DecompServerCallArgs& args)
	{
		ClientId client1 = (GameClientID)args.ClientID;
		ClientId client2 = (GameClientID)args.ObjectID;
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__InitiateTrade, client1, client2);
		InitiateTrade__Inner(client1, client2);
		return ServerUnless(skip);
	}

	void InitiateTrade_After(const DecompServerCallArgs& args)
	{
		ClientId client1 = (GameClientID)args.ClientID;
		ClientId client2 = (GameClientID)args.ObjectID;
		CallPluginsAfter(HookedCall::IServerImpl__InitiateTrade, client1, client2);
	}

	// Decomp port: the value is the reason why the trade ends; only a completed trade was accepted.
	CallStep TerminateTrade_Before(const char* name, const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		int accepted = args.Value == TRADE_END_COMPLETED ? 1 : 0;
		const bool skip = CallPluginsBefore(HookedCall::IServerImpl__TerminateTrade, client, accepted);
		if (IsDisconnected(name, client))
			return CallStep::End;
		return ServerUnless(skip);
	}

	void TerminateTrade_After(const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		int accepted = args.Value == TRADE_END_COMPLETED ? 1 : 0;
		TerminateTrade__InnerAfter(client, accepted);
		CallPluginsAfter(HookedCall::IServerImpl__TerminateTrade, client, accepted);
	}

	// The calls whose plugins get a record and the client. InfoFirst: the record comes first.
	template<HookedCall Call, typename T, bool InfoFirst>
	bool RecordPluginsBefore(const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		const auto& info = Record<T>(args);
		if constexpr (InfoFirst)
			return CallPluginsBefore(Call, info, client);
		else
			return CallPluginsBefore(Call, client, info);
	}

	template<HookedCall Call, typename T, bool InfoFirst>
	void RecordAfter(const DecompServerCallArgs& args)
	{
		ClientId client = (GameClientID)args.ClientID;
		const auto& info = Record<T>(args);
		if constexpr (InfoFirst)
			CallPluginsAfter(Call, info, client);
		else
			CallPluginsAfter(Call, client, info);
	}

	// Without an inner function of FLHook.
	template<HookedCall Call, typename T, bool InfoFirst>
	CallStep RecordBefore(const char*, const DecompServerCallArgs& args)
	{
		return ServerUnless(RecordPluginsBefore<Call, T, InfoFirst>(args));
	}

	// With an inner function, which a disconnected client does not reach.
	template<HookedCall Call, typename T, void (*Inner)(ClientId, const T&)>
	CallStep ActivateBefore(const char* name, const DecompServerCallArgs& args)
	{
		const bool skip = RecordPluginsBefore<Call, T, false>(args);
		if (IsDisconnected(name, (GameClientID)args.ClientID))
			return CallStep::End;
		Inner((GameClientID)args.ClientID, Record<T>(args));
		return ServerUnless(skip);
	}

	CallStep GoTradelane_Before(const char*, const DecompServerCallArgs& args)
	{
		const bool skip = RecordPluginsBefore<HookedCall::IServerImpl__GoTradelane, XGoTradelane, false>(args);
		GoTradelane__Inner((GameClientID)args.ClientID, Record<XGoTradelane>(args));
		return ServerUnless(skip);
	}

	CallStep GFGoodSell_Before(const char* name, const DecompServerCallArgs& args)
	{
		const bool skip = RecordPluginsBefore<HookedCall::IServerImpl__GFGoodSell, SGFGoodSellInfo, true>(args);
		if (IsDisconnected(name, (GameClientID)args.ClientID) || !GFGoodSell__Inner(Record<SGFGoodSellInfo>(args), (GameClientID)args.ClientID))
			return CallStep::End;
		return ServerUnless(skip);
	}

	CallStep SPObjUpdate_Before(const char* name, const DecompServerCallArgs& args)
	{
		const bool skip = RecordPluginsBefore<HookedCall::IServerImpl__SPObjUpdate, SSPObjUpdateInfo, true>(args);
		if (IsDisconnected(name, (GameClientID)args.ClientID) || !SPObjUpdate__Inner(Record<SSPObjUpdateInfo>(args), (GameClientID)args.ClientID))
			return CallStep::End;
		return ServerUnless(skip);
	}

	CallStep SPMunitionCollision_Before(const char* name, const DecompServerCallArgs& args)
	{
		const bool skip = RecordPluginsBefore<HookedCall::IServerImpl__SPMunitionCollision, SSPMunitionCollisionInfo, true>(args);
		if (IsDisconnected(name, (GameClientID)args.ClientID))
			return CallStep::End;
		SPMunitionCollision__Inner(Record<SSPMunitionCollisionInfo>(args), (GameClientID)args.ClientID);
		return ServerUnless(skip);
	}

	const std::array<ClientCallSteps, 26> ClientCalls = {{
	    {DECOMP_SERVER_LOGIN, "Login", Login_Before, Login_After},
	    {DECOMP_SERVER_DISCONNECT, "DisConnect", DisConnect_Before, DisConnect_After},
	    {DECOMP_SERVER_CHARACTER_INFO_REQUEST, "CharacterInfoReq", CharacterInfoReq_Before, CharacterInfoReq_After},
	    {DECOMP_SERVER_CHARACTER_SELECT, "CharacterSelect", CharacterSelect_Before, CharacterSelect_After},
	    {DECOMP_SERVER_CREATE_CHARACTER, "CreateNewCharacter",
	        RecordBefore<HookedCall::IServerImpl__CreateNewCharacter, SCreateCharacterInfo, true>,
	        RecordAfter<HookedCall::IServerImpl__CreateNewCharacter, SCreateCharacterInfo, true>},
	    {DECOMP_SERVER_DESTROY_CHARACTER, "DestroyCharacter",
	        RecordBefore<HookedCall::IServerImpl__DestroyCharacter, CHARACTER_ID, true>,
	        RecordAfter<HookedCall::IServerImpl__DestroyCharacter, CHARACTER_ID, true>},
	    {DECOMP_SERVER_BASE_ENTER, "BaseEnter", BaseEnter_Before, BaseEnter_After},
	    {DECOMP_SERVER_BASE_EXIT, "BaseExit", BaseExit_Before, BaseExit_After},
	    {DECOMP_SERVER_GOOD_SELL, "GFGoodSell", GFGoodSell_Before, RecordAfter<HookedCall::IServerImpl__GFGoodSell, SGFGoodSellInfo, true>},
	    {DECOMP_SERVER_PLAYER_LAUNCH, "PlayerLaunch", PlayerLaunch_Before, PlayerLaunch_After},
	    {DECOMP_SERVER_LAUNCH_COMPLETE, "LaunchComplete", LaunchComplete_Before, LaunchComplete_After},
	    {DECOMP_SERVER_JUMP_IN_COMPLETE, "JumpInComplete", JumpInComplete_Before, JumpInComplete_After},
	    {DECOMP_SERVER_SYSTEM_SWITCH_OUT_COMPLETE, "SystemSwitchOutComplete", SystemSwitchOutComplete_Before, SystemSwitchOutComplete_After},
	    {DECOMP_SERVER_SHIP_UPDATE, "SPObjUpdate", SPObjUpdate_Before, RecordAfter<HookedCall::IServerImpl__SPObjUpdate, SSPObjUpdateInfo, true>},
	    {DECOMP_SERVER_MUNITION_COLLISION, "SPMunitionCollision",
	        SPMunitionCollision_Before,
	        RecordAfter<HookedCall::IServerImpl__SPMunitionCollision, SSPMunitionCollisionInfo, true>},
	    {DECOMP_SERVER_SET_TARGET, "SetTarget",
	        RecordBefore<HookedCall::IServerImpl__SetTarget, XSetTarget, false>,
	        RecordAfter<HookedCall::IServerImpl__SetTarget, XSetTarget, false>},
	    {DECOMP_SERVER_ACTIVATE_EQUIP, "ActivateEquip",
	        ActivateBefore<HookedCall::IServerImpl__ActivateEquip, XActivateEquip, ActivateEquip__Inner>,
	        RecordAfter<HookedCall::IServerImpl__ActivateEquip, XActivateEquip, false>},
	    {DECOMP_SERVER_ACTIVATE_CRUISE, "ActivateCruise",
	        ActivateBefore<HookedCall::IServerImpl__ActivateCruise, XActivateCruise, ActivateCruise__Inner>,
	        RecordAfter<HookedCall::IServerImpl__ActivateCruise, XActivateCruise, false>},
	    {DECOMP_SERVER_ACTIVATE_THRUSTERS, "ActivateThrusters",
	        ActivateBefore<HookedCall::IServerImpl__ActivateThrusters, XActivateThrusters, ActivateThrusters__Inner>,
	        RecordAfter<HookedCall::IServerImpl__ActivateThrusters, XActivateThrusters, false>},
	    {DECOMP_SERVER_GO_TRADELANE, "GoTradelane", GoTradelane_Before, RecordAfter<HookedCall::IServerImpl__GoTradelane, XGoTradelane, false>},
	    {DECOMP_SERVER_STOP_TRADELANE, "StopTradelane", StopTradelane_Before, StopTradelane_After},
	    {DECOMP_SERVER_TRACTOR_OBJECTS, "TractorObjects",
	        RecordBefore<HookedCall::IServerImpl__TractorObjects, XTractorObjects, false>,
	        RecordAfter<HookedCall::IServerImpl__TractorObjects, XTractorObjects, false>},
	    {DECOMP_SERVER_JETTISON_CARGO, "JettisonCargo",
	        RecordBefore<HookedCall::IServerImpl__JettisonCargo, XJettisonCargo, false>,
	        RecordAfter<HookedCall::IServerImpl__JettisonCargo, XJettisonCargo, false>},
	    {DECOMP_SERVER_REQUEST_BEST_PATH, "RequestBestPath", RequestBestPath_Before, RequestBestPath_After},
	    {DECOMP_SERVER_INITIATE_TRADE, "InitiateTrade", InitiateTrade_Before, InitiateTrade_After},
	    {DECOMP_SERVER_TERMINATE_TRADE, "TerminateTrade", TerminateTrade_Before, TerminateTrade_After},
	}};

	// The calls in progress, innermost last (a call can make another, such as a kick in Login), and
	// whether FLHook ended the call in the BEFORE step.
	struct CallInProgress
	{
		const DecompServerCallArgs* args;
		bool ended;
	};
	std::vector<CallInProgress> g_CallsInProgress;

	bool ClientCall_Before(const ClientCallSteps& call, const DecompServerCallArgs& args)
	{
		// Not for the position updates, which come many times a second.
		if (call.hook != DECOMP_SERVER_SHIP_UPDATE)
			AddLog(LogType::Normal,
			    LogLevel::Debug,
			    std::format("{}(client={} object={} value={})", call.name, args.ClientID, args.ObjectID, args.Value));

		const CallStep step = call.before(call.name, args);
		g_CallsInProgress.push_back({&args, step == CallStep::End});
		return step != CallStep::Run;
	}

	void ClientCall_After(const ClientCallSteps& call, const DecompServerCallArgs& args)
	{
		if (g_CallsInProgress.empty() || g_CallsInProgress.back().args != &args)
			return;
		const bool ended = g_CallsInProgress.back().ended;
		g_CallsInProgress.pop_back();
		if (!ended)
			call.after(args);
	}
} // namespace IServerImplHook
