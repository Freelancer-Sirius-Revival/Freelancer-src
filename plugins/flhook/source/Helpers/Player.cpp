#include "Global.hpp"
#if FLHOOK_PORT_FULL
#include "Features/TempBan.hpp"
#endif
#include "DecompApi.hpp"
#include "Common/EqObjArchetype.h"

#include <filesystem>


namespace Hk::Player
{
	// Decomp port: the values this file needs that FLHook read from Server.dll or from the character file.
	namespace
	{
		using CharFileLine = std::pair<std::wstring, std::wstring>;

		// The keys and values of the [Player] section of a character file.
		std::vector<CharFileLine> PlayerSection(const std::list<std::wstring>& lines)
		{
			std::vector<CharFileLine> section;
			bool inPlayer = false;
			for (const auto& line : lines)
			{
				const auto trimmed = Trim(line);
				if (trimmed.starts_with(L"["))
				{
					inPlayer = ToLower(trimmed) == L"[player]";
					continue;
				}

				const auto equal = line.find(L'=');
				if (inPlayer && equal != std::wstring::npos)
					section.emplace_back(ToLower(Trim(line.substr(0, equal))), Trim(line.substr(equal + 1)));
			}
			return section;
		}

		// A number of decomp_extended.ini.
		float ServerSetting(const char* section, const char* key, float fallback)
		{
			char value[64] = "";
			if (!DecompApi::g_Host || DecompApi::g_Host->GetSetting(section, key, value, sizeof(value)) <= 0)
				return fallback;
			return static_cast<float>(atof(value));
		}

		cpp::result<ClientId, Error> SelectedClient(const std::variant<uint, std::wstring>& player)
		{
			const ClientId client = Hk::Client::ExtractClientID(player);
			if (client == UINT_MAX || Client::IsInCharSelectMenu(client))
				return cpp::fail(Error::PlayerNotLoggedIn);
			return client;
		}
	} // namespace

	// Decomp port: a player who is in a group already and a full group are refused.
	cpp::result<void, Error> AddToGroup(ClientId client, uint iGroupId)
	{
		if (!Client::IsValidClientID(client))
			return cpp::fail(Error::InvalidClientId);

		if (Players.GetGroupID(client))
			return cpp::fail(Error::InvalidGroupId);

		CPlayerGroup* group = CPlayerGroup::FromGroupID(iGroupId);
		if (!group || group->IsFull())
			return cpp::fail(Error::InvalidGroupId);

		if (!group->AddMember(client))
			return cpp::fail(Error::UnknownError);
		return {};
	}

	cpp::result<const uint, Error> GetGroupID(ClientId client)
	{
		if (!Client::IsValidClientID(client))
			return cpp::fail(Error::InvalidClientId);

		return Players.GetGroupID(client);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const uint, Error> GetCash(const std::variant<uint, std::wstring>& player)
	{
		if (ClientId client = Hk::Client::ExtractClientID(player); client != UINT_MAX)
		{
			if (Client::IsInCharSelectMenu(client))
				return cpp::fail(Error::CharacterNotSelected);

			int cash = 0;
			pub::Player::InspectCash(client, cash);
			return static_cast<uint>(cash);
		}

		if (!player.index())
			return cpp::fail(Error::InvalidClientId);

		const auto lines = ReadCharFile(player);
		if (lines.has_error())
			return cpp::fail(lines.error());

		for (const auto& [key, value] : PlayerSection(lines.value()))
		{
			if (key == L"money")
				return ToUInt(value);
		}
		return cpp::fail(Error::CouldNotDecodeCharFile);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	// Decomp port: the money of a character who is not in the game stays between 0 and [Economy] max_cash,
	// as the server keeps it for the others.
	cpp::result<void, Error> AdjustCash(const std::variant<uint, std::wstring>& player, int iAmount)
	{
		if (ClientId client = Hk::Client::ExtractClientID(player); client != UINT_MAX)
		{
			if (Client::IsInCharSelectMenu(client))
				return cpp::fail(Error::CharacterNotSelected);

			pub::Player::AdjustCash(client, iAmount);
			return {};
		}

		if (!player.index())
			return cpp::fail(Error::InvalidClientId);

		const auto cash = GetCash(player);
		if (cash.has_error())
			return cpp::fail(cash.error());

		const auto lines = ReadCharFile(player);
		if (lines.has_error())
			return cpp::fail(lines.error());

		const int64_t maxCash = static_cast<int64_t>(ServerSetting("Economy", "max_cash", 999999999.0f));
		const int64_t newCash = std::clamp<int64_t>(static_cast<int64_t>(cash.value()) + iAmount, 0, maxCash);

		// WriteCharFile takes the lines with a written "\n" behind each.
		std::wstring data;
		bool inPlayer = false;
		bool replaced = false;
		for (const auto& line : lines.value())
		{
			const auto trimmed = ToLower(Trim(line));
			if (trimmed.starts_with(L"["))
				inPlayer = trimmed == L"[player]";

			if (inPlayer && !replaced && Trim(trimmed.substr(0, trimmed.find(L'='))) == L"money")
			{
				data += std::format(L"money = {}", newCash);
				replaced = true;
			}
			else
				data += line;
			data += L"\\n";
		}
		return WriteCharFile(player, data);
	}

	cpp::result<void, Error> AddCash(const std::variant<uint, std::wstring>& player, uint uAmount)
	{
		return AdjustCash(player, static_cast<int>(uAmount));
	}

	cpp::result<void, Error> RemoveCash(const std::variant<uint, std::wstring>& player, uint uAmount)
	{
		return AdjustCash(player, -static_cast<int>(uAmount));
	}

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Kick(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UINT_MAX)
			return cpp::fail(Error::PlayerNotLoggedIn);

		CAccount* acc = Players.FindAccountFromClientID(client);
		acc->ForceLogout();
		return {};
	}
#endif

#if FLHOOK_PORT_FULL

	cpp::result<void, Error> KickReason(const std::variant<uint, std::wstring>& player, const std::wstring& wscReason)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UINT_MAX)
			return cpp::fail(Error::PlayerNotLoggedIn);

		if (wscReason.length())
			MsgAndKick(client, wscReason, FLHookConfig::i()->messages.msgStyle.kickMsgPeriod);
		else
			Players.FindAccountFromClientID(client)->ForceLogout();

		return {};
	}
#endif

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Ban(const std::variant<uint, std::wstring>& player, bool bBan)
	{
		auto acc = Hk::Client::ExtractAccount(player);
		if (acc.has_error())
			return cpp::fail(Error::CharacterDoesNotExist);

		auto id = Client::GetAccountID(acc.value());
		if (id.has_error())
			return cpp::fail(id.error());

		st6::wstring flStr((ushort*)id.value().c_str());
		Players.BanAccount(flStr, bBan);
		return {};
	}
#endif

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> TempBan(const std::variant<uint, std::wstring>& player, uint duration)
	{
		uint clientId; 
		if (player.index() != 0)
		{
			const auto& charName = std::get<std::wstring>(player);
			auto client = Hk::Client::GetClientIdFromCharName(charName);
			if (client.has_error())
			{
				return cpp::fail(client.error());
			}
			clientId = client.value();
		}
		else
		{
			clientId = std::get<uint>(player);
		}

		if (!Hk::Client::IsValidClientID(clientId))
			return cpp::fail(Error::InvalidClientId);

		TempBanManager::i()->AddTempBan(clientId, duration);

		return {};
	}
#endif

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Beam(const std::variant<uint, std::wstring>& player, const std::variant<uint, std::wstring>& baseVar)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		uint baseId = 0;

		// check if logged in
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}
		// check if ship in space
		const auto ship = Hk::Player::GetShip(client);
		if (ship.has_error())
		{
			return cpp::fail(ship.error());
		}

		// if basename was passed as string
		if (baseVar.index() == 1)
		{
			const std::string baseName = wstos(std::get<std::wstring>(baseVar));

			// get base id
			if (pub::GetBaseID(baseId, baseName.c_str()) != 0)
			{
				return cpp::fail(Error::InvalidBaseName);
			}
		}
		else
		{
			baseId = std::get<uint>(baseVar);
		}

		if (std::ranges::find(FLHookConfig::c()->general.noBeamBasesHashed, baseId) != FLHookConfig::c()->general.noBeamBasesHashed.end())
		{
			return cpp::fail(Error::InvalidBaseName);
		}

		if (!Universe::GetBase(baseId))
		{
			return cpp::fail(Error::InvalidBase);
		}

		// Decomp port: the server lands no ship that is between two systems.
		if (const auto system = Hk::Solar::GetSystemBySpaceId(ship.value()); system.has_error())
		{
			return cpp::fail(Error::PlayerNotInSpace);
		}

		// Decomp port: a trade needs both ships in space.
		if (Players[client].TradeOffer)
			g_Server.TerminateTrade(client, TRADE_END_INTERRUPTED);
		g_Server.StopTradeRequest(client);

		// Decomp port: the server moves the player to the system of the base itself. FLHook entered and left
		// the base for the player and selected the character again.
		pub::Player::ForceLand(client, baseId); // beam
		return {};
	}

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> SaveChar(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UINT_MAX)
			return cpp::fail(Error::PlayerNotLoggedIn);

		void* pJmp = (char*)hModServer + 0x7EFA8;
		char szNop[2] = {'\x90', '\x90'};
		char szTestAlAl[2] = {'\x74', '\x44'};
		WriteProcMem(pJmp, szNop, sizeof(szNop)); // nop the SinglePlayer() check
		try
		{
			pub::Save(client, 1);
		}
		catch (...)
		{
			WriteProcMem(pJmp, szTestAlAl, sizeof(szTestAlAl)); // restore
			throw;
		}
		WriteProcMem(pJmp, szTestAlAl, sizeof(szTestAlAl)); // restore

		return {};
	}
#endif

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::list<CARGO_INFO>, Error> EnumCargo(const std::variant<uint, std::wstring>& player, int& iRemainingHoldSize)
	{
		const auto client = SelectedClient(player);
		if (client.has_error())
			return cpp::fail(client.error());

		std::list<CARGO_INFO> cargo;
		for (const auto& eq : Players[client.value()].Equipment)
		{
			cargo.push_back({eq.ID, eq.Count, eq.ArchID, eq.Health, eq.Mission, eq.Equipped != 0, eq.Hardpoint});
		}

		float fRemHold = 0.0f;
		pub::Player::GetRemainingHoldSize(client.value(), fRemHold);
		iRemainingHoldSize = static_cast<int>(fRemHold);
		return cargo;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> RemoveCargo(const std::variant<uint, std::wstring>& player, ushort cargoId, int count)
	{
		const auto client = SelectedClient(player);
		if (client.has_error())
			return cpp::fail(client.error());

		int iHold;
		const auto cargo = EnumCargo(player, iHold);
		if (cargo.has_error())
		{
			return cpp::fail(cargo.error());
		}

		for (auto& item : cargo.value())
		{
			if ((item.iId == cargoId) && (item.iCount < count))
				count = item.iCount; // trying to remove more than actually there
		}

		if (pub::Player::RemoveCargo(client.value(), cargoId, count) != 0)
			return cpp::fail(Error::UnknownError);
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	// Decomp port: DecompServerApi::AddEquipment gives a docked player the item in a way that the server's cheat
	// test accepts. FLHook left the base and entered it again for the player. Cargo that does not fit into the hold
	// is refused, since the server disconnects a player with too much cargo.
	cpp::result<void, Error> AddCargo(const std::variant<uint, std::wstring>& player, uint iGoodId, int iCount, bool bMission)
	{
		const auto selected = SelectedClient(player);
		if (selected.has_error())
			return cpp::fail(selected.error());
		const ClientId client = selected.value();

		// add
		const CGoodInfo* gi = GoodList::FindByID(iGoodId);
		const uint archId = Good2Arch(iGoodId);
		if (!gi || !Archetype::GetEquipment(archId))
			return cpp::fail(Error::InvalidGood);
		if (iCount <= 0)
			return {};

		float volume = 0.0f;
		float mass = 0.0f;
		float remaining = 0.0f;
		pub::GetGoodProperties(iGoodId, volume, mass);
		pub::Player::GetRemainingHoldSize(client, remaining);
		if (volume > 0.0f && volume * static_cast<float>(iCount) > remaining)
			return cpp::fail(Error::NotEnoughCargoSpace);

		uint iBase = 0;
		pub::Player::GetBase(client, iBase);

		const auto add = [client, iBase, iGoodId, archId, bMission](int count) {
			if (iBase)
				return DecompApi::Server().AddEquipment(client, archId, count, 1.0f, nullptr, bMission) != 0;
			return pub::Player::AddCargo(client, iGoodId, count, 1.0f, bMission) == 0;
		};

		if (gi->Combinable)
		{
			// it's a good that can have multiple units(commodities missile ammo, etc)
			int ret;

			// we need to do this, else server or client may crash
			const auto cargo = EnumCargo(player, ret);
			if (cargo.has_error())
				return cpp::fail(cargo.error());
			for (const auto& item : cargo.value())
			{
				if ((item.iArchId == archId) && !item.bMounted && (item.bMission != bMission))
				{
					if (RemoveCargo(player, static_cast<ushort>(item.iId), item.iCount).has_value())
						iCount += item.iCount;
				}
			}

			if (!add(iCount))
				return cpp::fail(Error::UnknownError);
		}
		else
		{
			for (int i = 0; (i < iCount); i++)
			{
				if (!add(1))
					return cpp::fail(Error::UnknownError);
			}
		}

		return {};
	}

	cpp::result<void, Error> AddCargo(const std::variant<uint, std::wstring>& player, const std::wstring& wscGood, int iCount, bool bMission)
	{
		uint iGoodId = ToInt(wscGood.c_str());
		if (!iGoodId)
			pub::GetGoodID(iGoodId, wstos(wscGood).c_str());
		if (!iGoodId)
			return cpp::fail(Error::InvalidGood);

		return AddCargo(player, iGoodId, iCount, bMission);
	}

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Rename(const std::variant<uint, std::wstring>& player, const std::wstring& wscNewCharname, bool bOnlyDelete)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if ((client == UINT_MAX) && player.index() && !Hk::Client::GetAccountByClientID(client))
			return cpp::fail(Error::CharacterDoesNotExist);

		if (!bOnlyDelete && Hk::Client::GetAccountByCharName(wscNewCharname))
			return cpp::fail(Error::AlreadyExists);

		if (!bOnlyDelete && (wscNewCharname.length() > 23))
			return cpp::fail(Error::CharacterNameTooLong);

		if (!bOnlyDelete && !wscNewCharname.length())
			return cpp::fail(Error::CharacterNameTooShort);

		INI_Reader ini;
		if (!bOnlyDelete && !(ini.open("..\\DATA\\CHARACTERS\\newcharacter.ini", false)))
			return cpp::fail(Error::MpNewCharacterFileNotFoundOrInvalid);

		CAccount* acc;
		std::wstring oldCharName;
		if (client != UINT_MAX)
		{
			acc = Players.FindAccountFromClientID(client);
			oldCharName = (wchar_t*)Players.GetActiveCharacterName(client);
		}
		else
		{
			oldCharName = std::get<std::wstring>(player);
			acc = Hk::Client::GetAccountByCharName(std::get<std::wstring>(player)).value();
		}

		const std::wstring wscAccountDirname = Hk::Client::GetAccountDirName(acc);
		const auto newFileName = Hk::Client::GetCharFileName(wscNewCharname);
		if (newFileName.has_error())
		{
			return cpp::fail(newFileName.error());
		}

		const auto oldFileName = Hk::Client::GetCharFileName(oldCharName);
		if (oldFileName.has_error())
		{
			return cpp::fail(oldFileName.error());
		}

		std::string scNewCharfilePath = CoreGlobals::c()->accPath + wstos(wscAccountDirname) + "\\" + wstos(newFileName.value()) + ".fl";
		std::string scOldCharfilePath = CoreGlobals::c()->accPath + wstos(wscAccountDirname) + "\\" + wstos(oldFileName.value()) + ".fl";

		if (bOnlyDelete)
		{
			// delete character
			st6::wstring str((ushort*)oldCharName.c_str());
			Hk::Client::LockAccountAccess(acc, true); // also kicks player on this account
			Players.DeleteCharacterFromName(str);
			Hk::Client::UnlockAccountAccess(acc);
			return {};
		}

		Hk::Client::LockAccountAccess(acc, true); // kick player if online
		Hk::Client::UnlockAccountAccess(acc);

		// Copy existing char file into tmp
		std::string scTmpPath = scOldCharfilePath + ".tmp";
		DeleteFile(scTmpPath.c_str());
		CopyFile(scOldCharfilePath.c_str(), scTmpPath.c_str(), FALSE);

		// Delete existing char otherwise a rename of the char in slot 5 fails.
		st6::wstring str((ushort*)oldCharName.c_str());
		Players.DeleteCharacterFromName(str);

		// Emulate char create
		SLoginInfo logindata;
		wcsncpy_s(logindata.wszAccount, Hk::Client::GetAccountID(acc).value().c_str(), 36);
		Players.login(logindata, MaxClientId + 1);

		SCreateCharacterInfo newcharinfo;
		wcsncpy_s(newcharinfo.wszCharname, wscNewCharname.c_str(), 23);
		newcharinfo.wszCharname[23] = 0;

		newcharinfo.iNickName = 0;
		newcharinfo.iBase = 0;
		newcharinfo.iPackage = 0;
		newcharinfo.iPilot = 0;

		while (ini.read_header())
		{
			if (ini.is_header("Faction"))
			{
				while (ini.read_value())
				{
					if (ini.is_value("nickname"))
						newcharinfo.iNickName = CreateID(ini.get_value_string());
					else if (ini.is_value("base"))
						newcharinfo.iBase = CreateID(ini.get_value_string());
					else if (ini.is_value("Package"))
						newcharinfo.iPackage = CreateID(ini.get_value_string());
					else if (ini.is_value("Pilot"))
						newcharinfo.iPilot = CreateID(ini.get_value_string());
				}
				break;
			}
		}
		ini.close();

		if (newcharinfo.iNickName == 0)
			newcharinfo.iNickName = CreateID("new_player");
		if (newcharinfo.iBase == 0)
			newcharinfo.iBase = CreateID("Li01_01_Base");
		if (newcharinfo.iPackage == 0)
			newcharinfo.iPackage = CreateID("ge_fighter");
		if (newcharinfo.iPilot == 0)
			newcharinfo.iPilot = CreateID("trent");

		// Fill struct with valid data (though it isnt used it is needed)
		newcharinfo.iDunno[4] = 65536;
		newcharinfo.iDunno[5] = 65538;
		newcharinfo.iDunno[6] = 0;
		newcharinfo.iDunno[7] = 1058642330;
		newcharinfo.iDunno[8] = 3206125978;
		newcharinfo.iDunno[9] = 65537;
		newcharinfo.iDunno[10] = 0;
		newcharinfo.iDunno[11] = 3206125978;
		newcharinfo.iDunno[12] = 65539;
		newcharinfo.iDunno[13] = 65540;
		newcharinfo.iDunno[14] = 65536;
		newcharinfo.iDunno[15] = 65538;
		Server.CreateNewCharacter(newcharinfo, MaxClientId + 1);
		SaveChar(wscNewCharname);
		Players.logout(MaxClientId + 1);

		// Decode the backup of the old char and overwrite the new char file
		if (!FlcDecodeFile(scTmpPath.c_str(), scNewCharfilePath.c_str()))
		{                                          // file wasn't encoded, thus
			                                       // simply rename it
			DeleteFile(scNewCharfilePath.c_str()); // just to get sure...
			CopyFile(scTmpPath.c_str(), scNewCharfilePath.c_str(), FALSE);
		}
		DeleteFile(scTmpPath.c_str());

		// Update the char name in the new char file.
		// Add a space to the value so the ini file line looks like "<key> =
		// <value>" otherwise Ioncross Server Operator can't decode the file
		// correctly
		std::string scValue = " ";
		for (uint i = 0; (i < wscNewCharname.length()); i++)
		{
			char cHiByte = wscNewCharname[i] >> 8;
			char cLoByte = wscNewCharname[i] & 0xFF;
			char szBuf[8];
			sprintf_s(szBuf, "%02X%02X", ((uint)cHiByte) & 0xFF, ((uint)cLoByte) & 0xFF);
			scValue += szBuf;
		}
		IniWrite(scNewCharfilePath, "Player", "Name", scValue);

		// Re-encode the char file if needed.
		if (!FLHookConfig::i()->general.disableCharfileEncryption && !FlcEncodeFile(scNewCharfilePath.c_str(), scNewCharfilePath.c_str()))
			return cpp::fail(Error::CouldNotEncodeCharFile);

		return {};
	}
#endif

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> MsgAndKick(ClientId client, const std::wstring& wscReason, uint iIntervall)
	{
		if (!ClientInfo[client].tmKickTime)
		{
			std::wstring wscMsg = ReplaceStr(FLHookConfig::i()->messages.msgStyle.kickMsg, L"%reason", XMLText(wscReason));
			Hk::Message::FMsg(client, wscMsg);
			ClientInfo[client].tmKickTime = Hk::Time::GetUnixMiliseconds() + iIntervall;
		}

		return {};
	}
#endif

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Kill(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		// check if logged in
		if (client == UINT_MAX)
			return cpp::fail(Error::PlayerNotLoggedIn);

		uint ship = 0;
		pub::Player::GetShip(client, ship);
		if (!ship)
			return cpp::fail(Error::PlayerNotInSpace);

		pub::SpaceObj::SetRelativeHealth(ship, 0.0f);

		return {};
	}

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<bool, Error> GetReservedSlot(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		const CAccount* acc;
		if (client != UINT_MAX)
			acc = Players.FindAccountFromClientID(client);
		else
			acc = player.index() ? Hk::Client::GetAccountByCharName(std::get<std::wstring>(player)).value() : nullptr;

		if (!acc)
			return cpp::fail(Error::CharacterDoesNotExist);

		const auto dir = Hk::Client::GetAccountDirName(acc);
		std::string scUserFile = CoreGlobals::c()->accPath + wstos(dir) + "\\flhookuser.ini";

		return IniGetB(scUserFile, "Settings", "ReservedSlot", false);
	}
#endif

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> SetReservedSlot(const std::variant<uint, std::wstring>& player, bool bReservedSlot)
	{
		auto acc = Hk::Client::ExtractAccount(player);
		if (acc.has_error())
			return cpp::fail(Error::CharacterDoesNotExist);

		const auto dir = Hk::Client::GetAccountDirName(acc.value());
		std::string scUserFile = CoreGlobals::c()->accPath + wstos(dir) + "\\flhookuser.ini";

		if (bReservedSlot)
			IniWrite(scUserFile, "Settings", "ReservedSlot", "yes");
		else
			IniWrite(scUserFile, "Settings", "ReservedSlot", "no");

		return {};
	}
#endif

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> ResetRep(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		// check if logged in
		if (client == UINT_MAX)
			return cpp::fail(Error::PlayerNotLoggedIn);

		// Decomp port: beside FLServer.exe, where the server reads it.
		char path[MAX_PATH];
		GetModuleFileNameA(nullptr, path, MAX_PATH);
		const std::string file = std::filesystem::path(path).replace_filename("mpnewcharacter.fl").string();

		INI_Reader ini;
		if (!ini.Open(file.c_str(), false))
			return cpp::fail(Error::MpNewCharacterFileNotFoundOrInvalid);

		if (!ini.ReadHeader() || !ini.IsHeader("Player"))
			return cpp::fail(Error::MpNewCharacterFileNotFoundOrInvalid);

		int iPlayerRep;
		pub::Player::GetRep(client, iPlayerRep);
		while (ini.ReadValue())
		{
			if (ini.IsValue("house"))
			{
				const float fRep = static_cast<float>(ini.GetValueFloat(0));

				uint iRepGroupId = UINT_MAX;
				pub::Reputation::GetReputationGroup(iRepGroupId, ini.GetValueString(1));
				// Decomp port: the file can name a group that the data does not have.
				if (iRepGroupId != UINT_MAX)
					pub::Reputation::SetReputation(iPlayerRep, iRepGroupId, fRep);
			}
		}

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> SetRep(const std::variant<uint, std::wstring>& player, const std::wstring& wscRepGroup, float fValue)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		// check if logged in
		if (client == UINT_MAX)
			return cpp::fail(Error::PlayerNotLoggedIn);

		uint iRepGroupId = UINT_MAX;
		pub::Reputation::GetReputationGroup(iRepGroupId, wstos(wscRepGroup).c_str());
		if (iRepGroupId == UINT_MAX)
			return cpp::fail(Error::InvalidRepGroup);

		int iPlayerRep = 0;
		pub::Player::GetRep(client, iPlayerRep);
		pub::Reputation::SetReputation(iPlayerRep, iRepGroupId, fValue);
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<float, Error> GetRep(const std::variant<uint, std::wstring>& player, const std::variant<uint, std::wstring>& repGroup)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
			return cpp::fail(Error::PlayerNotLoggedIn);

		uint repGroupId = UINT_MAX;
		if (repGroup.index() == 1)
		{
			pub::Reputation::GetReputationGroup(repGroupId, wstos(std::get<std::wstring>(repGroup)).c_str());
			if (repGroupId == UINT_MAX)
				return cpp::fail(Error::InvalidRepGroup);
		}
		else
		{
			repGroupId = std::get<uint>(repGroup);
		}

		int playerRep = 0;
		pub::Player::GetRep(client, playerRep);
		float playerFactionRep = 0.0f;
		if (pub::Reputation::GetGroupFeelingsTowards(playerRep, repGroupId, playerFactionRep) != 0)
			return cpp::fail(Error::InvalidRepGroup);
		return playerFactionRep;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<std::vector<GroupMember>, Error> GetGroupMembers(const std::variant<uint, std::wstring>& player)
	{
		std::vector<GroupMember> members;
		ClientId client = Hk::Client::ExtractClientID(player);

		// check if logged in
		if (client == UINT_MAX)
			return cpp::fail(Error::PlayerNotLoggedIn);

		std::vector<uint> vMembers;
		pub::Player::GetGroupMembers(client, vMembers);

		for (uint i : vMembers)
		{
			const wchar_t* name = Players.GetActiveCharacterName(i);
			members.push_back({i, name ? name : L""});
		}

		return members;
	}

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<std::list<std::wstring>, Error> ReadCharFile(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		std::wstring dir;
		cpp::result<CAccount*, Error> acc;
		if (client != UINT_MAX)
		{
			acc = Players.FindAccountFromClientID(client);
			if (const wchar_t* wszCharname = (wchar_t*)Players.GetActiveCharacterName(client); !wszCharname)
				return cpp::fail(Error::CharacterNotSelected);

			if (!acc.value())
				return cpp::fail(Error::CannotGetAccount);

			dir = Hk::Client::GetAccountDirName(acc.value());
		}
		else
		{
			acc = Hk::Client::ExtractAccount(player);
			if (!acc)
				return cpp::fail(Error::CharacterDoesNotExist);
		}

		auto file = Hk::Client::GetCharFileName(player);
		if (file.has_error())
		{
			return cpp::fail(file.error());
		}

		std::string scCharFile = CoreGlobals::c()->accPath + wstos(dir) + "\\" + wstos(file.value()) + ".fl";
		std::string scFileToRead;
		bool bDeleteAfter;
		if (Hk::Client::IsEncoded(scCharFile))
		{
			std::string scCharFileNew = scCharFile + ".ini";
			if (!FlcDecodeFile(scCharFile.c_str(), scCharFileNew.c_str()))
				return cpp::fail(Error::CouldNotDecodeCharFile);
			scFileToRead = scCharFileNew;
			bDeleteAfter = true;
		}
		else
		{
			scFileToRead = scCharFile;
			bDeleteAfter = false;
		}

		std::ifstream ifs;
		ifs.open(scFileToRead.c_str(), std::ios_base::in);
		if (!ifs.is_open())
			return cpp::fail(Error::UnknownError);

		std::list<std::wstring> output;
		std::string scLine;
		while (getline(ifs, scLine))
			output.emplace_back(stows(scLine));
		ifs.close();
		if (bDeleteAfter)
			DeleteFile(scFileToRead.c_str());

		return output;
	}
#endif

#if FLHOOK_PORT_FULL

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> WriteCharFile(const std::variant<uint, std::wstring>& player, std::wstring wscData)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UINT_MAX)
		{
			return cpp::fail(Error::InvalidClientId);
		}

		const auto acc = Players.FindAccountFromClientID(client);
		if (const wchar_t* wszCharname = (wchar_t*)Players.GetActiveCharacterName(client); !wszCharname)
			return cpp::fail(Error::CharacterNotSelected);

		auto dir = Hk::Client::GetAccountDirName(acc);

		const auto file = Hk::Client::GetCharFileName(player);
		if (file.has_error())
		{
			return cpp::fail(file.error());
		}

		std::string scCharFile = CoreGlobals::c()->accPath + wstos(dir) + "\\" + wstos(file.value()) + ".fl";
		std::string scFileToWrite;
		bool bEncode;
		if (Hk::Client::IsEncoded(scCharFile))
		{
			scFileToWrite = scCharFile + ".ini";
			bEncode = true;
		}
		else
		{
			scFileToWrite = scCharFile;
			bEncode = false;
		}

		std::ofstream ofs;
		ofs.open(scFileToWrite.c_str(), std::ios_base::out);
		if (!ofs.is_open())
			return cpp::fail(Error::UnknownError);

		size_t iPos;
		while ((iPos = wscData.find(L"\\n")) != -1)
		{
			std::wstring wscLine = wscData.substr(0, iPos);
			ofs << wstos(wscLine) << std::endl;
			wscData.erase(0, iPos + 2);
		}

		if (wscData.length())
			ofs << wstos(wscData);

		ofs.close();
		if (bEncode)
		{
			FlcEncodeFile(scFileToWrite.c_str(), scCharFile.c_str());
			DeleteFile(scFileToWrite.c_str());
		}
		return {};
	}
#endif


	/** Move the client to the specified location */
	// Decomp port: DecompServerApi::MovePlayer tells the client and the server's movement test. The fork sent the
	// launch packet and moved the ship itself.
	void RelocateClient(ClientId client, Vector vDestination, const Matrix& mOrientation)
	{
		if (!Hk::Client::IsValidClientID(client))
			return;

		uint iSystem = 0;
		pub::Player::GetSystem(client, iSystem);
		const float position[3] = {vDestination.x, vDestination.y, vDestination.z};
		DecompApi::Server().MovePlayer(client, iSystem, position, &mOrientation.e[0][0]);
	}

	/** Dock the client immediately */
	cpp::result<void, Error> InstantDock(ClientId client, uint iDockObj)
	{
		// check if logged in
		if (!Hk::Client::IsValidClientID(client))
			return cpp::fail(Error::PlayerNotLoggedIn);

		uint ship = 0;
		pub::Player::GetShip(client, ship);
		if (!ship)
			return cpp::fail(Error::PlayerNotInSpace);

		uint iSystem = 0;
		uint iSystem2 = 0;
		pub::SpaceObj::GetSystem(ship, iSystem);
		pub::SpaceObj::GetSystem(iDockObj, iSystem2);
		if (!iSystem || iSystem != iSystem2)
		{
			return cpp::fail(Error::PlayerNotInSpace);
		}

		// Decomp port: the first port that lands the ship. The fork took port 1, which moors at a small station
		// and does not exist at every object.
		uint archId = 0;
		pub::SpaceObj::GetSolarArchetypeID(iDockObj, archId);
		const auto* arch = Archetype::GetSolar(archId);
		if (!arch)
			return cpp::fail(Error::InvalidSpaceObjId);
		const auto port = std::ranges::find_if(arch->DockingSpheres,
		    [](const auto& sphere) { return sphere.Type != TERM_MOOR_SMALL && sphere.Type != TERM_MOOR_MEDIUM && sphere.Type != TERM_MOOR_LARGE; });
		if (port == arch->DockingSpheres.end())
			return cpp::fail(Error::InvalidSpaceObjId);

		pub::SpaceObj::InstantDock(ship, iDockObj, static_cast<int>(port - arch->DockingSpheres.begin()));
		return {};
	}

	// Decomp port: the rank of an online player comes from the server, not from the last save.
	cpp::result<int, Error> GetRank(const std::variant<uint, std::wstring>& player)
	{
		if (ClientId client = Hk::Client::ExtractClientID(player); client != UINT_MAX)
		{
			if (Client::IsInCharSelectMenu(client))
				return cpp::fail(Error::CharacterNotSelected);

			int rank = 0;
			pub::Player::GetRank(client, rank);
			return rank;
		}

		if (!player.index())
			return cpp::fail(Error::InvalidClientId);

		const auto lines = ReadCharFile(player);
		if (lines.has_error())
			return cpp::fail(lines.error());

		for (const auto& [key, value] : PlayerSection(lines.value()))
		{
			if (key == L"rank")
				return ToInt(value);
		}
		return 0;
	}

#if FLHOOK_PORT_FULL

	/// Get online time.
	cpp::result<int, Error> GetOnlineTime(const std::variant<uint, std::wstring>& player)
	{
		const auto client = Hk::Client::ExtractClientID(player);
		const auto acc = Hk::Client::GetAccountByClientID(client);
		auto dir = Hk::Client::GetAccountDirName(acc);

		const auto file = Hk::Client::GetCharFileName(player);
		if (file.has_error())
		{
			return cpp::fail(file.error());
		}

		std::string scCharFile = CoreGlobals::c()->accPath + wstos(dir) + "\\" + wstos(file.value()) + ".fl";
		if (Hk::Client::IsEncoded(scCharFile))
		{
			std::string scCharFileNew = scCharFile + ".ini";
			if (!FlcDecodeFile(scCharFile.c_str(), scCharFileNew.c_str()))
				return cpp::fail(Error::CouldNotDecodeCharFile);

			int secs = IniGetI(scCharFileNew, "mPlayer", "total_time_played", 0);
			DeleteFile(scCharFileNew.c_str());
			return secs;
		}
		else
		{
			return IniGetI(scCharFile, "mPlayer", "total_time_played", 0);
		}
	}
#endif

	cpp::result<const uint, Error> GetSystemByNickname(std::variant<std::string, std::wstring> nickname)
	{
		uint system = 0;
		const std::string nick = nickname.index() == 0 ? std::get<std::string>(nickname) : wstos(std::get<std::wstring>(nickname));
		pub::GetSystemID(system, nick.c_str());
		if (!system)
			return cpp::fail(Error::InvalidSystem);

		return system;
	}

#if FLHOOK_PORT_FULL

	CShip* CShipFromShipDestroyed(const DWORD** ecx)
	{
		return reinterpret_cast<CShip*>((*ecx)[4]); // NOLINT(performance-no-int-to-ptr)
	}
#endif

	/// Return true if this player is within the specified distance of any other player.
	bool IsInRange(ClientId client, float fDistance)
	{
		const auto lstMembers = GetGroupMembers(client);
		if (lstMembers.has_error())
		{
			return false;
		}

		// Decomp port: only ships in space have a distance.
		uint ship = 0;
		pub::Player::GetShip(client, ship);
		if (!ship)
			return false;

		// For all players in system...
		PlayerData* playerDb = nullptr;
		while ((playerDb = Players.TraverseActive(playerDb)))
		{
			// Get the this player's current system and location in the system.
			ClientId client2 = playerDb->ClientID;
			if (client2 == client || !playerDb->ShipObjectID || playerDb->SystemID != Players[client].SystemID)
				continue;

			// Ignore players who are in your group.
			if (std::ranges::any_of(lstMembers.value(), [client2](const GroupMember& gm) { return gm.client == client2; }))
				continue;

			// Is player within the specified range of the sending char.
			const auto distance = Hk::Math::Distance3DByShip(ship, playerDb->ShipObjectID);
			if (distance.has_value() && distance.value() < fDistance)
				return true;
		}
		return false;
	}

#if FLHOOK_PORT_FULL

	/**
	Delete a character.
	*/
	void DeleteCharacter(CAccount* acc, const std::wstring& character)
	{
		Hk::Client::LockAccountAccess(acc, true);
		st6::wstring str((ushort*)character.c_str());
		Players.DeleteCharacterFromName(str);
		Hk::Client::UnlockAccountAccess(acc);
	}
#endif

#if FLHOOK_PORT_FULL

	/**
	Create a new character in the specified account by emulating a
	create character.
	*/
	cpp::result<void, Error> NewCharacter(CAccount* acc, std::wstring& character)
	{
		Hk::Client::LockAccountAccess(acc, true);
		Hk::Client::UnlockAccountAccess(acc);

		INI_Reader ini;
		if (!ini.open("..\\DATA\\CHARACTERS\\newcharacter.ini", false))
			return cpp::fail(Error::MpNewCharacterFileNotFoundOrInvalid);

		// Emulate char create by logging in.
		SLoginInfo logindata;
		wcsncpy_s(logindata.wszAccount, Hk::Client::GetAccountID(acc).value().c_str(), 36);
		Players.login(logindata, Players.GetMaxPlayerCount() + 1);

		SCreateCharacterInfo newcharinfo;
		wcsncpy_s(newcharinfo.wszCharname, character.c_str(), 23);
		newcharinfo.wszCharname[23] = 0;

		newcharinfo.iNickName = 0;
		newcharinfo.iBase = 0;
		newcharinfo.iPackage = 0;
		newcharinfo.iPilot = 0;

		while (ini.read_header())
		{
			if (ini.is_header("Faction"))
			{
				while (ini.read_value())
				{
					if (ini.is_value("nickname"))
						newcharinfo.iNickName = CreateID(ini.get_value_string());
					else if (ini.is_value("base"))
						newcharinfo.iBase = CreateID(ini.get_value_string());
					else if (ini.is_value("package"))
						newcharinfo.iPackage = CreateID(ini.get_value_string());
					else if (ini.is_value("pilot"))
						newcharinfo.iPilot = CreateID(ini.get_value_string());
				}
				break;
			}
		}
		ini.close();

		if (newcharinfo.iNickName == 0)
			newcharinfo.iNickName = CreateID("new_player");
		if (newcharinfo.iBase == 0)
			newcharinfo.iBase = CreateID("Li01_01_Base");
		if (newcharinfo.iPackage == 0)
			newcharinfo.iPackage = CreateID("ge_fighter");
		if (newcharinfo.iPilot == 0)
			newcharinfo.iPilot = CreateID("trent");

		// Fill struct with valid data (though it isnt used it is needed)
		newcharinfo.iDunno[4] = 65536;
		newcharinfo.iDunno[5] = 65538;
		newcharinfo.iDunno[6] = 0;
		newcharinfo.iDunno[7] = 1058642330;
		newcharinfo.iDunno[8] = 3206125978;
		newcharinfo.iDunno[9] = 65537;
		newcharinfo.iDunno[10] = 0;
		newcharinfo.iDunno[11] = 3206125978;
		newcharinfo.iDunno[12] = 65539;
		newcharinfo.iDunno[13] = 65540;
		newcharinfo.iDunno[14] = 65536;
		newcharinfo.iDunno[15] = 65538;
		Server.CreateNewCharacter(newcharinfo, Players.GetMaxPlayerCount() + 1);
		SaveChar(character);
		Players.logout(Players.GetMaxPlayerCount() + 1);

		return {};
	}
#endif


	// Decomp port: DecompServerApi::SetEquipment sends the packet and tells the server's cheat test. A player in
	// space is refused, since the ship would keep its own equipment.
	cpp::result<void, Error> SetEquip(const std::variant<uint, std::wstring>& player, const st6::list<EquipDesc>& equip)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if ((client == UINT_MAX) || Hk::Client::IsInCharSelectMenu(client))
			return cpp::fail(Error::CharacterNotSelected);

		EquipDescList equipment;
		equipment.Assign(equip.begin(), equip.end());
		if (!DecompApi::Server().SetEquipment(client, &equipment))
			return cpp::fail(Error::PlayerNotDocked);
		return {};
	}

	// Decomp port: DecompServerApi::AddEquipment tells the client and the server's cheat test.
	cpp::result<void, Error> AddEquip(const std::variant<uint, std::wstring>& player, uint iGoodId, const std::string& scHardpoint)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if ((client == UINT_MAX) || Hk::Client::IsInCharSelectMenu(client))
			return cpp::fail(Error::CharacterNotSelected);

		const uint archId = Good2Arch(iGoodId);
		if (!archId || !Archetype::GetEquipment(archId))
			return cpp::fail(Error::InvalidGood);

		if (!DecompApi::Server().AddEquipment(client, archId, 1, 1.0f, scHardpoint.c_str(), false))
			return cpp::fail(Error::PlayerNotDocked);
		return {};
	}


#if FLHOOK_PORT_FULL

	void DelayedKick(ClientId client, uint secs)
	{
		mstime kick_time = Hk::Time::GetUnixMiliseconds() + (secs * 1000);
		if (!ClientInfo[client].tmKickTime || ClientInfo[client].tmKickTime > kick_time)
			ClientInfo[client].tmKickTime = kick_time;
	}
#endif

	std::string GetPlayerSystemS(ClientId client)
	{
		uint iSystemId = 0;
		pub::Player::GetSystem(client, iSystemId);
		char szSystemname[1024] = "";
		pub::GetSystemNickname(szSystemname, sizeof(szSystemname), iSystemId);
		return szSystemname;
	}

	// Decomp port: the value of an online player comes from the server's data, without a save.
	cpp::result<const uint, Error> GetShipValue(const std::variant<uint, std::wstring>& player)
	{
		struct Item
		{
			uint archId;
			int count;
		};

		std::vector<Item> items;
		uint iBaseId = 0;
		uint shipArchId = 0;
		double fValue = 0.0;

		if (ClientId client = Hk::Client::ExtractClientID(player); client != UINT_MAX && !Hk::Client::IsInCharSelectMenu(client))
		{
			const PlayerData& data = Players[client];
			iBaseId = data.CurrentBase ? data.CurrentBase : data.LastBaseID;
			shipArchId = data.ShipArchetype;
			fValue = data.Cash;
			for (const auto& item : data.Equipment)
				items.push_back({item.ArchID, item.Count});
		}
		else
		{
			const auto lstCharFile = ReadCharFile(player);
			if (lstCharFile.has_error())
				return cpp::fail(lstCharFile.error());

			for (const auto& [key, value] : PlayerSection(lstCharFile.value()))
			{
				if (!iBaseId && (key == L"base" || key == L"last_base"))
					iBaseId = CreateID(wstos(value).c_str());
				else if (key == L"cargo" || key == L"equip")
					items.push_back({ToUInt(Trim(GetParam(value, ',', 0))), ToInt(Trim(GetParam(value, ',', 1)))});
				else if (key == L"money")
					fValue += ToUInt(value);
				else if (key == L"ship_archetype")
					shipArchId = ToUInt(value);
			}
		}

		// What a dealer pays: the full price for goods that stack, a part of it for used equipment and the hull.
		const float equipmentFraction = ServerSetting("Economy", "used_equipment_resale_fraction", 0.3f);
		for (const auto& item : items)
		{
			const uint goodId = Arch2Good(item.archId);
			float fItemValue = 0.0f;
			if (!iBaseId || !goodId || !GoodList::FindByID(goodId) || pub::Market::GetPrice(iBaseId, goodId, fItemValue) != 0)
				continue;

			if (ArchIsCombinable(item.archId))
				fValue += static_cast<double>(fItemValue) * item.count;
			else
				fValue += static_cast<double>(fItemValue) * equipmentFraction;
		}

		if (const GoodInfoList* goodList = GoodListGet(); goodList && shipArchId)
		{
			if (const CGoodInfo* hull = goodList->FindByShipArch(shipArchId))
				fValue += static_cast<double>(hull->Price) * ServerSetting("Economy", "ship_resale_fraction", 0.8f);
		}

		return static_cast<uint>(std::clamp(fValue, 0.0, static_cast<double>(UINT_MAX)));
	}

#if FLHOOK_PORT_FULL

	void SaveChar(ClientId client)
	{
		SaveChar(std::variant<uint, std::wstring>(client));
	}
#endif

	cpp::result<const ShipId, Error> GetTarget(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		const auto ship = GetShip(client);
		if (ship.has_error())
			return cpp::fail(ship.error());

		uint target = 0;
		if (pub::SpaceObj::GetTarget(ship.value(), target) != 0 || !target)
			return cpp::fail(Error::NoTargetSelected);

		return target;
	}

	cpp::result<ClientId, Error> GetTargetClientID(const std::variant<uint, std::wstring>& player)
	{
		const auto target = GetTarget(player);
		if (target.has_error())
			return cpp::fail(target.error());

		auto targetClientId = Hk::Client::GetClientIdByShip(target.value());
		if (targetClientId.has_error())
			return cpp::fail(Error::TargetIsNotPlayer);

		return targetClientId.value();
	}

	cpp::result<const BaseId, Error> GetCurrentBase(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		uint base = 0;
		pub::Player::GetBase(client, base);
		if (base)
		{
			return base;
		}

		return cpp::fail(Error::PlayerNotDocked);
	}

	cpp::result<const SystemId, Error> GetSystem(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		uint system = 0;
		pub::Player::GetSystem(client, system);
		if (!system)
			return cpp::fail(Error::InvalidSystem);

		return system;
	}
	// returns ship instance ID
	cpp::result<const ShipId, Error> GetShip(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		uint ship = 0;
		pub::Player::GetShip(client, ship);
		if (!ship)
			return cpp::fail(Error::PlayerNotInSpace);

		return ship;
	}

	// returns Ship Type
	cpp::result<const uint, Error> GetShipID(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		uint shipId = 0;
		pub::Player::GetShipID(client, shipId);
		if (!shipId)
			return cpp::fail(Error::PlayerNotInSpace);

		return shipId;
	}

	cpp::result<void, Error> MarkObj(const std::variant<uint, std::wstring>& player, uint objId, int markStatus)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}
		if (pub::Player::MarkObj(client, objId, static_cast<MarkObjMode>(markStatus)) != 0)
			return cpp::fail(Error::InvalidSpaceObjId);

		return {};
	}

	cpp::result<int, Error> GetPvpKills(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}
		int kills = 0;
		pub::Player::GetNumKills(client, kills);
		return kills;
	}

	cpp::result<void, Error> SetPvpKills(const std::variant<uint, std::wstring>& player, int killAmount)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		pub::Player::SetNumKills(client, killAmount);

		return {};
	}

	cpp::result<int, Error> IncrementPvpKills(const std::variant<uint, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		int kills = 0;
		pub::Player::GetNumKills(client, kills);
		kills++;
		pub::Player::SetNumKills(client, kills);

		return kills;
	}

	cpp::result<int, Error> SendBestPath(const std::variant<uint, std::wstring>& player, int iStartSysId, Vector vStartPos, int iTargetSysId, Vector vTargetPos)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UINT_MAX)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		BestPathRequest request {};
		request.Header.ClientCookie = 1; //Use 1 as start index so the waypoints of the player get overwritten
		request.Header.Count = 2;
		request.From.SystemID = iStartSysId;
		request.From.Position = vStartPos;
		request.To.SystemID = iTargetSysId;
		request.To.Position = vTargetPos;

		g_Server.RequestBestPath(client, reinterpret_cast<uchar*>(&request), sizeof(request));

		return 0;
	}
} // namespace Hk::Player