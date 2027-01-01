#include "Global.hpp"
#include "DecompApi.hpp"

namespace Hk::Client
{
	cpp::result<const GameClientID, Error> GetClientID(const std::wstring& character)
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

	cpp::result<const GameClientID, Error> GetClientIdFromAccount(const CAccount* acc)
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

	cpp::result<const GameClientID, Error> GetClientIdFromCharName(const std::wstring& character)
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

	bool IsInCharSelectMenu(const GameClientID& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
			return false;

		UniverseBaseID iBase = NO_BASE_ID;
		StarSystemID iSystem = NO_SYSTEM_ID;
		pub::Player::GetBase(client, iBase);
		pub::Player::GetSystem(client, iSystem);
		if (iBase == NO_BASE_ID && iSystem == NO_SYSTEM_ID)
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

		// Decomp port: null in the character selection.
		const wchar_t* name = Players.GetActiveCharacterName(client);
		if (!name)
			return cpp::fail(Error::CharacterNotSelected);
		return name;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const GameClientID, Error> ResolveID(const std::wstring& character)
	{
		if (const std::wstring characterLower = ToLower(character); characterLower.find(L"id ") == 0)
		{
			uint iId = 0;
			swscanf_s(characterLower.c_str(), L"id %u", &iId);
			const auto client = (GameClientID)iId;
			if (!IsValidClientID(client))
				return cpp::fail(Error::InvalidClientId);

			return client;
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

		GameClientID clientFound = UnknownClientId;
		PlayerData* playerDb = nullptr;
		while ((playerDb = Players.TraverseActive(playerDb)))
		{
			const auto characterName = GetCharacterNameByID(playerDb->ClientID);
			if (characterName.has_error())
				continue;

			if (ToLower(characterName.value()).find(wscShortcutLower) != -1)
			{
				if (clientFound == UnknownClientId)
					clientFound = playerDb->ClientID;
				else
					return cpp::fail(Error::AmbiguousShortcut);
			}
		}

		if (clientFound == UnknownClientId)
			return cpp::fail(Error::NoMatchingPlayer);

		return clientFound;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<ClientId, Error> GetClientIdByShip(const ShipId ship)
	{
		// Decomp port: asks the server's player list, so that an old ship id finds nobody.
		PlayerData* playerDb = nullptr;
		while (ship != NO_OBJECT_ID && (playerDb = Players.TraverseActive(playerDb)))
		{
			if (playerDb->ShipObjectID == ship)
				return playerDb->ClientID;
		}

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

		// Decomp port: the server names the folder of an account like the file of a character.
		char dir[MAX_PATH] = "";
		DecompApi::Server().GetCharacterFileName(acc->Name.c_str(), dir, sizeof(dir));
		return stows(dir);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetCharFileName(const std::variant<GameClientID, std::wstring>& player, bool returnValueIfNoFile)
	{
		std::array<char, MAX_PATH> buffer {};

		if (ClientId client = Hk::Client::ExtractClientID(player); client != UnknownClientId)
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

	cpp::result<const std::wstring, Error> GetCharFileName(const std::variant<GameClientID, std::wstring>& player)
	{
		return GetCharFileName(player, false);
	}
	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetBaseNickByID(UniverseBaseID baseId)
	{
		char base[1024] = "";
		pub::GetBaseNickname(base, sizeof(base), baseId);

		if (!base[0])
			return cpp::fail(Error::InvalidBase);

		return stows(base);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetSystemNickByID(SystemId systemId)
	{
		char system[1024] = "";
		pub::GetSystemNickname(system, sizeof(system), systemId);

		if (!system[0])
			return cpp::fail(Error::InvalidSystem);
		
		return stows(system);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::wstring, Error> GetPlayerSystem(ClientId client)
	{
		if (!IsValidClientID(client))
			return cpp::fail(Error::InvalidClientId);

		StarSystemID systemId;
		pub::Player::GetSystem(client, systemId);
		return GetSystemNickByID(systemId);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> LockAccountAccess(CAccount* acc, bool bKick)
	{
		const auto accountId = GetAccountID(acc);
		if (accountId.has_error())
			return cpp::fail(accountId.error());

		if (!bKick)
		{
			acc->Locked = true;
			return {};
		}

		CaseInsensitiveWString flStr(accountId.value().c_str());
		Players.LockAccountAccess(flStr); // also kicks player on this account
		return {};
	}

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

	void GetItemsForSale(UniverseBaseID baseId, std::list<TradeGoodID>& lstItems)
	{
		std::array<uint, 1024> goods;
		const uint count = DecompApi::Server().GetGoodsForSale((uint)baseId, goods.data(), goods.size());
		lstItems.clear();
		for (uint i = 0; i < count; i++)
			lstItems.push_back((TradeGoodID)goods[i]);
	}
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

	// Decomp port: by the class of the archetype. FLHook compared the addresses of Common.dll's class tables.
	EquipmentType GetEqType(Archetype::Equipment* eq)
	{
		if (!eq)
			return ET_OTHER;

		switch (eq->GetClassType())
		{
			case Archetype::A_CLASS_GUN: {
				const auto* gun = static_cast<const Archetype::CGunArchetype*>(eq);
				static const unsigned TORPEDO_ID = CreateID("hp_torpedo_special_1");
				static const unsigned DISRUPTOR_ID = CreateID("hp_torpedo_special_2");
				if (gun->HPType.ID == TORPEDO_ID)
					return ET_TORPEDO;
				if (gun->HPType.ID == DISRUPTOR_ID)
					return ET_CD;

				const auto* ammo = Archetype::GetEquipment((ArchId)gun->ProjectileArchetype.ID);
				if (ammo && ammo->GetClassType() == Archetype::A_CLASS_MUNITION && static_cast<const Archetype::CMunitionArchetype*>(ammo)->IsGuided())
					return ET_MISSILE;
				return ET_GUN;
			}
			case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
				return ET_CM;
			case Archetype::A_CLASS_SHIELD_GENERATOR:
				return ET_SHIELDGEN;
			case Archetype::A_CLASS_THRUSTER:
				return ET_THRUSTER;
			case Archetype::A_CLASS_SHIELD_BATTERY:
				return ET_SHIELDBAT;
			case Archetype::A_CLASS_REPAIR_KIT:
				return ET_NANOBOT;
			case Archetype::A_CLASS_MUNITION:
				return ET_MUNITION;
			case Archetype::A_CLASS_MINE_DROPPER:
				return ET_MINE;
			case Archetype::A_CLASS_ENGINE:
				return ET_ENGINE;
			case Archetype::A_CLASS_LIGHT:
				return ET_LIGHT;
			case Archetype::A_CLASS_SCANNER:
				return ET_SCANNER;
			case Archetype::A_CLASS_TRACTOR:
				return ET_TRACTOR;
			default:
				return ET_OTHER;
		}
	}

	GameClientID ExtractClientID(const std::variant<GameClientID, std::wstring>& player)
	{
		// If index is 0, we just use the client Id we are given
		if (!player.index())
		{
			const GameClientID id = std::get<GameClientID>(player);
			return IsValidClientID(id) ? id : UnknownClientId;
		}

		// Otherwise we have a character name
		const std::wstring characterName = std::get<std::wstring>(player);

		// Check if its an id string
		if (characterName.rfind(L"id ", 0) != std::wstring::npos)
		{
			const auto val = ResolveID(characterName);
			if (val.has_error())
			{
				return UnknownClientId;
			}

			return val.value();
		}

		const auto client = GetClientIdFromCharName(characterName);
		if (client.has_error())
		{
			return UnknownClientId;
		}

		return client.value();
	}

	cpp::result<CAccount*, Error> ExtractAccount(const std::variant<GameClientID, std::wstring>& player)
	{
		if (ClientId client = Hk::Client::ExtractClientID(player); client != UnknownClientId)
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

	std::vector<GameClientID> getAllPlayersInSystem(SystemId system)
	{
		PlayerData* playerData = nullptr;
		std::vector<GameClientID> playersInSystem;
		while ((playerData = Players.TraverseActive(playerData)))
		{
			if (playerData->SystemID == system)
				playersInSystem.push_back(playerData->ClientID);
		}
		return playersInSystem;
	}
}