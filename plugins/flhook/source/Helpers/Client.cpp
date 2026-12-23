#include "Global.hpp"
#include "DecompApi.hpp"

namespace Hk::Client
{
	cpp::result<const uint, Error> GetClientID(const std::wstring& character)
	{
		if (character.find(L"id ") == std::string::npos) 
		{
			return cpp::fail(Error::InvalidIdString);
		}

		auto resolvedId = ResolveID(character);
		if (resolvedId.has_error() || resolvedId.error() == Error::InvalidIdString)
		{
			resolvedId = ResolveShortCut(character);
			if (resolvedId.has_error())
			{
				if ((resolvedId.error() == Error::AmbiguousShortcut) || (resolvedId.error() == Error::NoMatchingPlayer))
				{
					return cpp::fail(resolvedId.error());
				}

				if (resolvedId.error() == Error::InvalidShortcutString)
				{
					resolvedId = GetClientIdFromCharName(character);
					if (resolvedId.has_value())
						return resolvedId.value();

					else
						return cpp::fail(Error::PlayerNotLoggedIn);
				}

				return cpp::fail(resolvedId.error());
			}
		}

		return resolvedId.value();
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const uint, Error> GetClientIdFromAccount(const CAccount* acc)
	{
		PlayerData* playerDb = nullptr;
		while ((playerDb = Players.TraverseActive(playerDb)))
		{
			if (playerDb->Account == acc)
			{
				return playerDb->ClientID;
			}
		}

		return cpp::fail(Error::PlayerNotLoggedIn);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<CAccount*, Error> GetAccountByCharName(const std::wstring& character)
	{
		CaseInsensitiveWString flStr(character.c_str());
		CAccount* acc = Players.FindAccountFromCharacterName(flStr);

		if (!acc)
			return cpp::fail(Error::CharacterDoesNotExist);

		return acc;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const uint, Error> GetClientIdFromCharName(const std::wstring& character)
	{
		const auto acc = GetAccountByCharName(character);
		if (acc.has_error())
			return cpp::fail(acc.error());

		const auto client = GetClientIdFromAccount(acc.value());
		if (client.has_error())
			return cpp::fail(client.error());

		const auto newCharacter = GetCharacterNameByID(client.value());
		if (newCharacter.has_error())
			return cpp::fail(newCharacter.error());


		if (ToLower(newCharacter.value()).compare(ToLower(character)) != 0)
			return cpp::fail(Error::CharacterDoesNotExist);

		return client;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetAccountID(CAccount* acc)
	{
		if (acc && !acc->Name.empty())
			return std::wstring(acc->Name.c_str());

		return cpp::fail(Error::CannotGetAccount);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	bool IsEncoded(const std::string& scFilename)
	{
		bool bRet = false;
		FILE* f;
		fopen_s(&f, scFilename.c_str(), "r");
		if (!f)
			return false;

		char szMagic[] = "FLS1";
		char szFile[sizeof(szMagic)] = "";
		fread(szFile, 1, sizeof(szMagic), f);
		if (!strncmp(szMagic, szFile, sizeof(szMagic) - 1))
			bRet = true;
		fclose(f);

		return bRet;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	bool IsInCharSelectMenu(const uint& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
			return false;

		uint iBase = 0;
		uint iSystem = 0;
		pub::Player::GetBase(client, iBase);
		pub::Player::GetSystem(client, iSystem);
		if (!iBase && !iSystem)
			return true;
		else
			return false;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	bool IsValidClientID(ClientId client)
	{
		PlayerData* playerDb = nullptr;
		while ((playerDb = Players.TraverseActive(playerDb)))
		{
			if (playerDb->ClientID == client)
				return true;
		}

		return false;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetCharacterNameByID(ClientId& client)
	{
		if (!IsValidClientID(client))
			return cpp::fail(Error::InvalidClientId);

		const auto* name = reinterpret_cast<const wchar_t*>(Players.GetActiveCharacterName(client));
		if (!name)
			return cpp::fail(Error::CharacterNotSelected);
		return name;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const uint, Error> ResolveID(const std::wstring& character)
	{
		if (const std::wstring characterLower = ToLower(character); characterLower.find(L"id ") == 0)
		{
			uint iId = 0;
			swscanf_s(characterLower.c_str(), L"id %u", &iId);
			if (!IsValidClientID(iId))
				return cpp::fail(Error::InvalidClientId);

			return iId;
		}

		return cpp::fail(Error::InvalidIdString);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<ClientId, Error> ResolveShortCut(const std::wstring& wscShortcut)
	{
		std::wstring wscShortcutLower = ToLower(wscShortcut);
		if (wscShortcutLower.find(L"sc ") != 0)
			return cpp::fail(Error::InvalidShortcutString);

		wscShortcutLower = wscShortcutLower.substr(3);

		uint clientFound = UINT_MAX;
		PlayerData* playerDb = nullptr;
		while ((playerDb = Players.TraverseActive(playerDb)))
		{
			const auto characterName = GetCharacterNameByID(playerDb->ClientID);
			if (characterName.has_error())
				continue;

			if (ToLower(characterName.value()).find(wscShortcutLower) != -1)
			{
				if (clientFound == UINT_MAX)
					clientFound = playerDb->ClientID;
				else
					return cpp::fail(Error::AmbiguousShortcut);
			}
		}

		if (clientFound == UINT_MAX)
			return cpp::fail(Error::NoMatchingPlayer);

		return clientFound;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<ClientId, Error> GetClientIdByShip(const ShipId ship)
	{
		if (auto foundClient = std::ranges::find_if(ClientInfo, [ship](const CLIENT_INFO& ci) { return ci.ship == ship; }); 
			foundClient != ClientInfo.end())
			return std::ranges::distance(ClientInfo.begin(), foundClient);

		return cpp::fail(Error::InvalidShip);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	// Decomp port: the account's folder name, the last part of the folder the server keeps for it.
	std::wstring GetAccountDirName(const CAccount* acc)
	{
		if (!acc)
			return L"";
		// The server keeps the folder only after a login; its name is the hash of the account's name.
		if (acc->DirectoryPath.empty())
		{
			std::array<char, MAX_PATH> dirName {};
			DecompApi::Server().GetCharacterFileName(acc->Name.c_str(), dirName.data(), dirName.size());
			return stows(dirName.data());
		}

		std::string dir = acc->DirectoryPath;
		while (!dir.empty() && (dir.back() == '\\' || dir.back() == '/'))
			dir.pop_back();
		return stows(dir.substr(dir.find_last_of("\\/") + 1));
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetCharFileName(const std::variant<uint, std::wstring>& player, bool returnValueIfNoFile)
	{
		std::array<char, MAX_PATH> buffer {};

		if (ClientId client = Hk::Client::ExtractClientID(player); client != UINT_MAX)
		{
			const auto character = GetCharacterNameByID(client);
			if (character.has_error())
				return cpp::fail(character.error());

			DecompApi::Server().GetCharacterFileName(character.value().c_str(), buffer.data(), buffer.size());
		}
		else if ((player.index() && GetAccountByCharName(std::get<std::wstring>(player))) || returnValueIfNoFile)
		{
			DecompApi::Server().GetCharacterFileName(std::get<std::wstring>(player).c_str(), buffer.data(), buffer.size());
		}
		else
		{
			return cpp::fail(Error::InvalidClientId);
		}

		return stows(buffer.data());
	}

	cpp::result<const std::wstring, Error> GetCharFileName(const std::variant<uint, std::wstring>& player)
	{
		return GetCharFileName(player, false);
	}
	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetBaseNickByID(uint baseId)
	{
		std::string base;
		base.resize(1024);
		pub::GetBaseNickname(base.data(), base.capacity(), baseId);
		base.resize(1024); // Without calling another core function will result in length not being updated

		if (base.empty())
			return cpp::fail(Error::InvalidBase);

		return stows(base);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetSystemNickByID(uint systemId)
	{
		std::string system;
		system.resize(1024);
		pub::GetSystemNickname(system.data(), system.capacity(), systemId);
		system.resize(1024); // Without calling another core function will result in length not being updated

		if (system.empty())
			return cpp::fail(Error::InvalidSystem);
		
		return stows(system);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetPlayerSystem(ClientId client)
	{
		if (!IsValidClientID(client))
			return cpp::fail(Error::InvalidClientId);

		uint systemId;
		pub::Player::GetSystem(client, systemId);
		return GetSystemNickByID(systemId);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

#if FLHOOK_PORT_FULL
	cpp::result<void, Error> LockAccountAccess(CAccount* acc, bool bKick)
	{
		const std::array<char, 1> jmp = {'\xEB'};
		const std::array<char, 1> jbe = {'\x76'};

		const auto accountId = GetAccountID(acc);
		if (accountId.has_error())
			return cpp::fail(accountId.error());

		CaseInsensitiveWString flStr(accountId.value().c_str());

		if (!bKick)
			WriteProcMem((void*)0x06D52A6A, jmp.data(), 1);

		Players.LockAccountAccess(flStr); // also kicks player on this account
		if (!bKick)
			WriteProcMem((void*)0x06D52A6A, jbe.data(), 1);

		return {};
	}
#endif

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> UnlockAccountAccess(CAccount* acc)
	{
		const auto accountId = GetAccountID(acc);
		if (accountId.has_error())
			return cpp::fail(accountId.error());

		CaseInsensitiveWString flStr(accountId.value().c_str());
		Players.UnlockAccountAccess(flStr);
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	void GetItemsForSale(uint baseId, std::list<uint>& lstItems)
	{
		std::array<uint, 1024> goods;
		const uint count = DecompApi::Server().GetGoodsForSale(baseId, goods.data(), goods.size());
		lstItems.assign(goods.begin(), goods.begin() + count);
	}
	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

#if FLHOOK_PORT_FULL
	cpp::result<IObjInspectImpl*, Error> GetInspect(ClientId client)
	{
		uint ship;
		pub::Player::GetShip(client, ship);
		uint iDunno;
		IObjInspectImpl* inspect;
		if (!GetShipInspect(ship, inspect, iDunno))
			return cpp::fail(Error::InvalidShip);
		else
			return inspect;
	}
#endif

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	EngineState GetEngineState(ClientId client)
	{
		if (ClientInfo[client].bTradelane)
			return ES_TRADELANE;
		else if (ClientInfo[client].bCruiseActivated)
			return ES_CRUISE;
		else if (ClientInfo[client].bThrusterActivated)
			return ES_THRUSTER;
		else if (!ClientInfo[client].bEngineKilled)
			return ES_ENGINE;
		else
			return ES_KILLED;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

#if FLHOOK_PORT_FULL
	EquipmentType GetEqType(Archetype::Equipment* eq)
	{
		uint iVFTableMine = (uint)hModCommon + ADDR_COMMON_VFTABLE_MINE;
		uint iVFTableCM = (uint)hModCommon + ADDR_COMMON_VFTABLE_CM;
		uint iVFTableGun = (uint)hModCommon + ADDR_COMMON_VFTABLE_GUN;
		uint iVFTableShieldGen = (uint)hModCommon + ADDR_COMMON_VFTABLE_SHIELDGEN;
		uint iVFTableThruster = (uint)hModCommon + ADDR_COMMON_VFTABLE_THRUSTER;
		uint iVFTableShieldBat = (uint)hModCommon + ADDR_COMMON_VFTABLE_SHIELDBAT;
		uint iVFTableNanoBot = (uint)hModCommon + ADDR_COMMON_VFTABLE_NANOBOT;
		uint iVFTableMunition = (uint)hModCommon + ADDR_COMMON_VFTABLE_MUNITION;
		uint iVFTableEngine = (uint)hModCommon + ADDR_COMMON_VFTABLE_ENGINE;
		uint iVFTableScanner = (uint)hModCommon + ADDR_COMMON_VFTABLE_SCANNER;
		uint iVFTableTractor = (uint)hModCommon + ADDR_COMMON_VFTABLE_TRACTOR;
		uint iVFTableLight = (uint)hModCommon + ADDR_COMMON_VFTABLE_LIGHT;

		uint iVFTable = *((uint*)eq);
		if (iVFTable == iVFTableGun)
		{
			Archetype::Gun const* gun = (Archetype::Gun*)eq;
			Archetype::Equipment* eqAmmo = Archetype::GetEquipment(gun->iProjectileArchId);
			int iMissile;
			memcpy(&iMissile, (char*)eqAmmo + 0x90, 4);
			uint iGunType = gun->get_hp_type_by_index(0);
			if (iGunType == 36)
				return ET_TORPEDO;
			else if (iGunType == 35)
				return ET_CD;
			else if (iMissile)
				return ET_MISSILE;
			else
				return ET_GUN;
		}
		else if (iVFTable == iVFTableCM)
			return ET_CM;
		else if (iVFTable == iVFTableShieldGen)
			return ET_SHIELDGEN;
		else if (iVFTable == iVFTableThruster)
			return ET_THRUSTER;
		else if (iVFTable == iVFTableShieldBat)
			return ET_SHIELDBAT;
		else if (iVFTable == iVFTableNanoBot)
			return ET_NANOBOT;
		else if (iVFTable == iVFTableMunition)
			return ET_MUNITION;
		else if (iVFTable == iVFTableMine)
			return ET_MINE;
		else if (iVFTable == iVFTableEngine)
			return ET_ENGINE;
		else if (iVFTable == iVFTableLight)
			return ET_LIGHT;
		else if (iVFTable == iVFTableScanner)
			return ET_SCANNER;
		else if (iVFTable == iVFTableTractor)
			return ET_TRACTOR;
		else
			return ET_OTHER;
	}
#endif

	uint ExtractClientID(const std::variant<uint, std::wstring>& player)
	{
		// If index is 0, we just use the client Id we are given
		if (!player.index())
		{
			const uint id = std::get<uint>(player);
			return IsValidClientID(id) ? id : -1;
		}

		// Otherwise we have a character name
		const std::wstring characterName = std::get<std::wstring>(player);

		// Check if its an id string
		if (characterName.rfind(L"id ", 0) != std::wstring::npos)
		{
			const auto val = ResolveID(characterName);
			if (val.has_error())
			{
				return -1;
			}

			return val.value();
		}

		const auto client = GetClientIdFromCharName(characterName);
		if (client.has_error())
		{
			return -1;
		}

		return client.value();
	}

	cpp::result<CAccount*, Error> ExtractAccount(const std::variant<uint, std::wstring>& player)
	{
		if (ClientId client = Hk::Client::ExtractClientID(player); client != UINT_MAX)
			return Players.FindAccountFromClientID(client);

		if (!player.index())
			return nullptr;

		const auto acc = GetAccountByCharName(std::get<std::wstring>(player));
		if (acc.has_error())
		{
			return cpp::fail(acc.error());
		}

		return acc.value();
	}

	CAccount* GetAccountByClientID(ClientId client)
	{
		if (!Hk::Client::IsValidClientID(client))
			return nullptr;

		return Players.FindAccountFromClientID(client);
	}

	std::wstring GetAccountIdByClientID(ClientId client)
	{
		if (Hk::Client::IsValidClientID(client))
		{
			CAccount const* acc = GetAccountByClientID(client);
			if (acc && !acc->Name.empty())
			{
				return std::wstring(acc->Name.c_str());
			}
		}
		return L"";
	}

	cpp::result<void, Error> PlaySoundEffect(ClientId client, uint soundId) { 
		if (Hk::Client::IsValidClientID(client))
		{
			pub::Audio::PlaySoundEffect(client, soundId);
			return {};
		}
		return cpp::fail(Error::PlayerNotLoggedIn);
	}

	std::vector<uint> getAllPlayersInSystem(SystemId system)
	{
		PlayerData* playerData = nullptr;
		std::vector<uint> playersInSystem;
		while ((playerData = Players.TraverseActive(playerData)))
		{
			if (playerData->SystemID == system)
				playersInSystem.push_back(playerData->ClientID);
		}
		return playersInSystem;
	}
}