#include "Global.hpp"
#include "Features/Mail.hpp"
#include "Features/TempBan.hpp"

#include <random>

	void PlayerLaunch__Inner(uint shipId, ClientId client)
	{
		TRY_HOOK
		{
			ClientInfo[client].ship = shipId;
			ClientInfo[client].bCruiseActivated = false;
			ClientInfo[client].bThrusterActivated = false;
			ClientInfo[client].bEngineKilled = false;
			ClientInfo[client].bTradelane = false;

			// adjust cash, this is necessary when cash was added while use was in
			// charmenu/had other char selected
			std::wstring charName = ToLower(ToWChar(Players.GetActiveCharacterName(client)));
			for (const auto& i : ClientInfo[client].lstMoneyFix)
			{
				if (i.character == charName)
				{
					Hk::Player::AddCash(charName, i.uAmount);
					ClientInfo[client].lstMoneyFix.remove(i);
					break;
				}
			}
		}
		CATCH_HOOK({})
	}

	void PlayerLaunch__InnerAfter([[maybe_unused]] uint shipId, ClientId client)
	{
		TRY_HOOK
		{
			if (!ClientInfo[client].iLastExitedBaseId)
			{
				ClientInfo[client].iLastExitedBaseId = 1;

				// event
				ProcessEvent(std::format(L"spawn char={} id={} system={}",
				    ToWCharSafe(Players.GetActiveCharacterName(client)),
				    client,
				    Hk::Client::GetPlayerSystem(client).value()));
			}
		}
		CATCH_HOOK({})
	}

	void SPMunitionCollision__Inner(const SSPMunitionCollisionInfo& mci, uint)
	{
		TRY_HOOK
		{
			const auto isClient = Hk::Client::GetClientIdByShip(mci.dwTargetShip);
			if (isClient.has_value())
				CoreGlobals::i()->damageToClientId = isClient.value();
		}
		CATCH_HOOK({})
	}

	bool SPObjUpdate__Inner(const SSPObjUpdateInfo& ui, ClientId client)
	{
		// NAN check
		if (isnan(ui.vPos.x) || isnan(ui.vPos.y) || isnan(ui.vPos.z) || isnan(ui.vDir.w) || isnan(ui.vDir.x) || isnan(ui.vDir.y) || 
			isnan(ui.vDir.z) || isnan(ui.fThrottle))
		{
			AddLog(LogType::Normal, LogLevel::Err, std::format("NAN found in SPObjUpdate for id={}", client));
			Hk::Player::Kick(client);
			return false;
		}

		// Denormalized check
		if (float n = ui.vDir.w * ui.vDir.w + ui.vDir.x * ui.vDir.x + ui.vDir.y * ui.vDir.y + ui.vDir.z * ui.vDir.z; n > 1.21f || n < 0.81f)
		{
			AddLog(LogType::Normal, LogLevel::Err, std::format("Non-normalized quaternion found in SPObjUpdate for id={}", client));
			Hk::Player::Kick(client);
			return false;
		}

		// Far check
		if (abs(ui.vPos.x) > 1e7f || abs(ui.vPos.y) > 1e7f || abs(ui.vPos.z) > 1e7f)
		{
			AddLog(LogType::Normal, LogLevel::Err, std::format("Ship position out of bounds in SPObjUpdate for id={}", client));
			Hk::Player::Kick(client);
			return false;
		}

		return true;
	}

	void LaunchComplete__Inner(uint, uint shipId) {TRY_HOOK {ClientId client = Hk::Client::GetClientIdByShip(shipId).value();
	if (client)
	{
		ClientInfo[client].tmSpawnTime = Hk::Time::GetUnixMiliseconds(); // save for anti-dockkill
		                                             // is there spawnprotection?
		if (FLHookConfig::i()->general.antiDockKill > 0)
			ClientInfo[client].bSpawnProtected = true;
		else
			ClientInfo[client].bSpawnProtected = false;
	}

	// event
	ProcessEvent(std::format(L"launch char={} id={} base={} system={}", ToWCharSafe(Players.GetActiveCharacterName(client)), client,
	    Hk::Client::GetBaseNickByID(ClientInfo[client].iLastExitedBaseId).value(), Hk::Client::GetPlayerSystem(client).value()));
} // namespace IServerImplHook
CATCH_HOOK({})
}

std::wstring g_CharBefore;
bool CharacterSelect__Inner(const CHARACTER_ID& cid, ClientId client)
{
	try
	{
		const wchar_t* charName = ToWChar(Players.GetActiveCharacterName(client));
		g_CharBefore = charName ? ToWChar(Players.GetActiveCharacterName(client)) : L"";
		ClientInfo[client].iLastExitedBaseId = 0;
		ClientInfo[client].iTradePartner = 0;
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

void CharacterSelect__InnerAfter(const CHARACTER_ID& cId, unsigned int client)
{
	TRY_HOOK
	{
		std::wstring charName = ToWChar(Players.GetActiveCharacterName(client));

		if (g_CharBefore.compare(charName) != 0)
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

					Hk::Message::MsgU(std::format(L"Possible cheating detected ({})", charName.c_str()));
					Hk::Player::Ban(client, true);
					Hk::Player::Kick(client);
					return;
				}
			}

			// event
			CAccount* acc = Players.FindAccountFromClientID(client);
			std::wstring dir = Hk::Client::GetAccountDirName(acc);
			auto pi = Hk::Admin::GetPlayerInfo(client, false);
			ProcessEvent(std::format(L"login char={} accountdirname={} id={} ip={}", charName, dir, client, pi.value().wscIP));

			MailManager::i()->SendMailNotification(client);

			// Assign their random formation id.
			// Numbers are between 0-20 (inclusive)
			// Formations are between 1-29 (inclusive)
			std::random_device dev;
			std::mt19937 rng(dev());
			std::uniform_int_distribution<std::mt19937::result_type> distNum(1, 20);
			const auto* conf = FLHookConfig::c();
			std::uniform_int_distribution<std::mt19937::result_type> distForm(0, conf->callsign.allowedFormations.size() - 1);

			auto& ci = ClientInfo[client];

			ci.formationNumber1 = distNum(rng);
			ci.formationNumber2 = distNum(rng);
			ci.formationTag = conf->callsign.allowedFormations[distForm(rng)];
		}
	}
	CATCH_HOOK({})
}

void BaseEnter__Inner(uint baseId, ClientId client)
{
}

void BaseEnter__InnerAfter(uint baseId, ClientId client)
{
	TRY_HOOK
	{
		// adjust cash, this is necessary when cash was added while use was in
		// charmenu/had other char selected
		std::wstring charName = ToLower(ToWChar(Players.GetActiveCharacterName(client)));
		for (const auto& i : ClientInfo[client].lstMoneyFix)
		{
			if (i.character == charName)
			{
				Hk::Player::AddCash(charName, i.uAmount);
				ClientInfo[client].lstMoneyFix.remove(i);
				break;
			}
		}

		// anti base-idle
		ClientInfo[client].iBaseEnterTime = static_cast<uint>(time(0));

		// event
		ProcessEvent(std::format(L"baseenter char={} id={} base={} system={}",
		    ToWCharSafe(Players.GetActiveCharacterName(client)),
		    client,
		    Hk::Client::GetBaseNickByID(baseId).value(),
		    Hk::Client::GetPlayerSystem(client).value()));

		// print to log if the char has too much money
		if (const wchar_t* wszCharname = (const wchar_t*)Players.GetActiveCharacterName(client); wszCharname)
		{
			// Pass the character name, not the client id, to preserve the
			// original code path: with a name, ExtractClientID resolves it
			// and skips SaveChar when the name can't be mapped to a client.
			const std::wstring charname = wszCharname;
			if (const auto value = Hk::Player::GetShipValue(charname); value.has_value()
			 && value.value() > 2100000000)
			{
				AddLog(LogType::Normal, LogLevel::Err, std::format("Possible corrupt ship charname={} asset_value={}", wstos(charname), value.value()));
			}
		}
	}
	CATCH_HOOK({})
}

void BaseExit__Inner(uint baseId, ClientId client)
{
	TRY_HOOK
	{
		ClientInfo[client].iBaseEnterTime = 0;
		ClientInfo[client].iLastExitedBaseId = baseId;
	}
	CATCH_HOOK({})
}

void BaseExit__InnerAfter(uint baseId, ClientId client)
{
	TRY_HOOK
	{
		ProcessEvent(std::format(L"baseexit char={} id={} base={} system={}",
		    ToWCharSafe(Players.GetActiveCharacterName(client)),
		    client,
		    Hk::Client::GetBaseNickByID(baseId).value(),
		    Hk::Client::GetPlayerSystem(client).value()));
	}
	CATCH_HOOK({})
}

void TerminateTrade__InnerAfter(ClientId client, int accepted)
{
	TRY_HOOK
	{
		if (accepted)
		{ // save both chars to prevent cheating in case of server crash
			Hk::Player::SaveChar(client);
			if (ClientInfo[client].iTradePartner)
				Hk::Player::SaveChar(ClientInfo[client].iTradePartner);
		}

		if (ClientInfo[client].iTradePartner)
			ClientInfo[ClientInfo[client].iTradePartner].iTradePartner = 0;
		ClientInfo[client].iTradePartner = 0;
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

		for (auto& cargo : lstCargo.value())
		{
			if (cargo.iId == aq.sId)
			{
				Archetype::Equipment* eq = Archetype::GetEquipment(cargo.iArchId);
				EquipmentType eqType = Hk::Client::GetEqType(eq);

				if (eqType == ET_ENGINE)
				{
					ClientInfo[client].bEngineKilled = !aq.bActivate;
					if (!aq.bActivate)
						ClientInfo[client].bCruiseActivated = false; // enginekill enabled
				}
			}
		}
	}
	CATCH_HOOK({})
}

void ActivateCruise__Inner(ClientId client, const XActivateCruise& ac)
{
	TRY_HOOK
	{
		ClientInfo[client].bCruiseActivated = ac.bActivate;
	}
	CATCH_HOOK({})
}

void ActivateThrusters__Inner(ClientId client, const XActivateThrusters& at)
{
	TRY_HOOK
	{
		ClientInfo[client].bThrusterActivated = at.bActivate;
	}
	CATCH_HOOK({})
}

bool GFGoodSell__Inner(const SGFGoodSellInfo& gsi, ClientId client)
{
	TRY_HOOK
	{
		// anti-cheat check

		int _;
		const auto lstCargo = Hk::Player::EnumCargo(client, _);
		bool legalSell = false;
		for (const auto& cargo : lstCargo.value())
		{
			if (cargo.iArchId == gsi.iArchId)
			{
				legalSell = true;
				if (abs(gsi.iCount) > cargo.iCount)
				{
					const auto* charName = ToWChar(Players.GetActiveCharacterName(client));
					AddCheaterLog(charName, std::format("Sold more good than possible item={} count={}", gsi.iArchId, gsi.iCount));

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
			const auto* charName = ToWChar(Players.GetActiveCharacterName(client));
			AddCheaterLog(charName, std::format("Sold good player does not have (buggy test), item={}", gsi.iArchId));

			return false;
		}
	}
	CATCH_HOOK({
		AddLog(LogType::Normal,
		    LogLevel::Err,
		    std::format("Exception in {} (client={} ({}))", __FUNCTION__, client, wstos(Hk::Client::GetCharacterNameByID(client).value())));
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
			uint shipId = 0;
			pub::Player::GetShip(client, shipId);
			if (shipId)
			{ // in space
				ClientInfo[client].tmF1Time = Hk::Time::GetUnixMiliseconds() + FLHookConfig::i()->general.antiF1;
				return false;
			}
		}
	}
	CATCH_HOOK({})

	return true;
}

bool CharacterInfoReq__Catch(ClientId client, bool)
{
	AddKickLog(client, "Corrupt charfile?");
	Hk::Player::Kick(client);
	return false;
}

}

void DisConnect__Inner(ClientId client, EFLConnection)
{
	if (client <= MaxClientId && client > 0 && !ClientInfo[client].bDisconnected)
	{
		ClientInfo[client].bDisconnected = true;
		ClientInfo[client].lstMoneyFix.clear();
		ClientInfo[client].iTradePartner = 0;

		const auto* charName = ToWCharSafe(Players.GetActiveCharacterName(client));
		ProcessEvent(std::format(L"disconnect char={} id={}", charName, client));
	}
}

void JumpInComplete__InnerAfter(uint systemId, uint shipId)
{
	TRY_HOOK
	{
		const auto client = Hk::Client::GetClientIdByShip(shipId);
		if (client.has_error())
			return;

		// event
		ProcessEvent(std::format(L"jumpin char={} id={} system={}",
		    ToWCharSafe(Players.GetActiveCharacterName(client.value())),
		    client.value(),
		    Hk::Client::GetSystemNickByID(systemId).value()));
	}
	CATCH_HOOK({})
}

void SystemSwitchOutComplete__InnerAfter(uint, ClientId client)
{
	TRY_HOOK
	{
		const auto system = Hk::Client::GetPlayerSystem(client);
		ProcessEvent(std::format(L"switchout char={} id={} system={}", ToWCharSafe(Players.GetActiveCharacterName(client)), client, system.value()));
	}
	CATCH_HOOK({})
}

bool Login__InnerBefore(const SLoginInfo& li, ClientId client)
{
	// The startup cache disables reading of the banned file. Check this manually on
	// login and boot the player if they are banned.

	CAccount* acc = Players.FindAccountFromClientID(client);
	if (acc)
	{
		std::wstring dir = Hk::Client::GetAccountDirName(acc);

		char szDataPath[MAX_PATH];
		GetUserDataPath(szDataPath);

		std::string path = std::string(szDataPath) + "\\Accts\\MultiPlayer\\" + wstos(dir) + "\\banned";

		FILE* file = fopen(path.c_str(), "r");
		if (file)
		{
			fclose(file);

			// Ban the player
			st6::wstring flStr((ushort*)acc->wszAccId);
			Players.BanAccount(flStr, true);

			// Kick them
			acc->ForceLogout();

			return false;
		}
	}

	return true;
}

bool Login__InnerAfter(const SLoginInfo& li, ClientId client)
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
		if (acc && !acc->wszAccId)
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
				AddKickLog(client, wstos(std::format(L"IP/Hostname ban({} matches {})", ip.c_str(), ban.c_str())));
				if (FLHookConfig::i()->bans.banAccountOnMatch)
					Hk::Player::Ban(client, true);
				Hk::Player::Kick(client);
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
		while ((playerData = Players.traverse_active(playerData)))
			playerCount++;

		if (playerCount > (Players.GetMaxPlayerCount() - FLHookConfig::i()->general.reservedSlots))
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

void GoTradelane__Inner(ClientId client, const XGoTradelane& gtl)
{
	if (client <= MaxClientId && client > 0)
		ClientInfo[client].bTradelane = true;
}

bool GoTradelane__Catch(ClientId client, const XGoTradelane& gtl)
{
	uint system;
	pub::Player::GetSystem(client, system);
	AddLog(LogType::Normal,
	    LogLevel::Err,
	    wstos(std::format(L"Exception in IServerImpl::GoTradelane charname={} sys=0x{:08X} arch=0x{:08X} arch2=0x{:08X}",
	        Hk::Client::GetCharacterNameByID(client).value(),
	        system,
	        gtl.iTradelaneSpaceObj1,
	        gtl.iTradelaneSpaceObj2)));
	return true;
}

void StopTradelane__Inner(ClientId client, uint, uint, uint)
{
	if (client <= MaxClientId && client > 0)
		ClientInfo[client].bTradelane = false;
}
