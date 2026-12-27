#include "Global.hpp"
#include "CharacterText.hpp"
#include "Features/TempBan.hpp"
#include "DecompApi.hpp"
#include "Common/EqObjArchetype.h"

#include <filesystem>

namespace Hk::Player
{
	// Decomp port: the values this file needs that FLHook read from Server.dll or from the character file.
	namespace
	{
		// A number of decomp_extended.ini.
		double ServerSetting(const char* section, const char* key, double fallback)
		{
			char value[64] = "";
			if (!DecompApi::g_Host || DecompApi::g_Host->GetSetting(section, key, value, sizeof(value)) <= 0)
				return fallback;
			return atof(value);
		}

		int64_t MaxCash()
		{
			return static_cast<int64_t>(ServerSetting("Economy", "max_cash", 999999999.0));
		}

		cpp::result<ClientId, Error> SelectedClient(const std::variant<GameClientID, std::wstring>& player)
		{
			const ClientId client = Hk::Client::ExtractClientID(player);
			if (client == UnknownClientId || Client::IsInCharSelectMenu(client))
				return cpp::fail(Error::PlayerNotLoggedIn);
			return client;
		}
	} // namespace

	// Decomp port: a player who is in a group already and a full group are refused.
	cpp::result<void, Error> AddToGroup(ClientId client, PlayerGroupID iGroupId)
	{
		if (!Client::IsValidClientID(client))
			return cpp::fail(Error::InvalidClientId);

		if (Players.GetGroupID(client) != NO_PLAYER_GROUP_ID)
			return cpp::fail(Error::InvalidGroupId);

		CPlayerGroup* group = CPlayerGroup::FromGroupID(iGroupId);
		if (!group || group->IsFull())
			return cpp::fail(Error::InvalidGroupId);

		if (!group->AddMember(client))
			return cpp::fail(Error::UnknownError);
		return {};
	}

	cpp::result<const PlayerGroupID, Error> GetGroupID(ClientId client)
	{
		if (!Client::IsValidClientID(client))
			return cpp::fail(Error::InvalidClientId);

		return Players.GetGroupID(client);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const uint, Error> GetCash(const std::variant<GameClientID, std::wstring>& player)
	{
		if (ClientId client = Hk::Client::ExtractClientID(player); client != UnknownClientId)
		{
			if (Client::IsInCharSelectMenu(client))
				return cpp::fail(Error::CharacterNotSelected);

			int cash = 0;
			pub::Player::InspectCash(client, cash);
			return static_cast<uint>(cash);
		}

		if (!player.index())
			return cpp::fail(Error::InvalidClientId);

		const auto money = Hk::Ini::GetFromPlayerFile(player, L"money");
		if (money.has_error())
			return cpp::fail(money.error());
		if (money.value().empty())
			return cpp::fail(Error::CouldNotDecodeCharFile);
		return ToUInt(money.value());
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	// Decomp port: the money of a character who is not in the game stays between 0 and [Economy] max_cash,
	// as the server keeps it for the others.
	cpp::result<void, Error> AdjustCash(const std::variant<GameClientID, std::wstring>& player, int iAmount)
	{
		if (ClientId client = Hk::Client::ExtractClientID(player); client != UnknownClientId)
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

		auto text = CharacterText::Read(player);
		if (text.has_error())
			return cpp::fail(text.error());

		const int64_t newCash = std::clamp<int64_t>(static_cast<int64_t>(cash.value()) + iAmount, 0, MaxCash());
		CharacterText::SetValue(text.value(), "Player", "money", std::to_string(newCash));
		return CharacterText::Write(player, text.value());
	}

	cpp::result<void, Error> AddCash(const std::variant<GameClientID, std::wstring>& player, uint uAmount)
	{
		return AdjustCash(player, static_cast<int>(uAmount));
	}

	cpp::result<void, Error> RemoveCash(const std::variant<GameClientID, std::wstring>& player, uint uAmount)
	{
		return AdjustCash(player, -static_cast<int>(uAmount));
	}

	cpp::result<const uint, Error> GetFreeCash(const std::variant<GameClientID, std::wstring>& player)
	{
		const auto cash = GetCash(player);
		if (cash.has_error())
			return cpp::fail(cash.error());
		return static_cast<uint>(std::max<int64_t>(MaxCash() - cash.value(), 0));
	}

	cpp::result<const uint, Error> PayCash(const std::wstring& character, uint amount)
	{
		const auto freeCash = GetFreeCash(character);
		if (freeCash.has_error())
			return cpp::fail(freeCash.error());

		const uint paid = std::min(amount, freeCash.value());
		if (const auto payment = AddCash(character, paid); payment.has_error())
			return cpp::fail(payment.error());

		if (const uint lost = amount - paid)
		{
			if (const auto client = Hk::Client::GetClientIdFromCharName(character); client.has_value())
				PrintUserCmdText(client.value(), std::format(L"You have reached the limit of {} credits. {} of {} credits are lost.", MaxCash(), lost, amount));
			AddLog(LogType::Normal, LogLevel::Info, std::format("{} got {} of {} credits. The rest is lost because of the limit of {} credits.", wstos(character), paid, amount, MaxCash()));
		}
		return paid;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Kick(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UnknownClientId)
			return cpp::fail(Error::PlayerNotLoggedIn);

		CAccount* acc = Players.FindAccountFromClientID(client);
		if (!acc)
			return cpp::fail(Error::CannotGetAccount);
		acc->ForceLogout();
		return {};
	}

	cpp::result<void, Error> KickReason(const std::variant<GameClientID, std::wstring>& player, const std::wstring& wscReason)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UnknownClientId)
			return cpp::fail(Error::PlayerNotLoggedIn);

		if (wscReason.length())
			MsgAndKick(client, wscReason, FLHookConfig::i()->messages.msgStyle.kickMsgPeriod);
		else
			return Kick(client);

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Ban(const std::variant<GameClientID, std::wstring>& player, bool bBan)
	{
		auto acc = Hk::Client::ExtractAccount(player);
		if (acc.has_error())
			return cpp::fail(Error::CharacterDoesNotExist);

		auto id = Client::GetAccountID(acc.value());
		if (id.has_error())
			return cpp::fail(id.error());

		CaseInsensitiveWString flStr(id.value().c_str());
		if (!Players.BanAccount(flStr, bBan))
			return cpp::fail(Error::CannotGetAccount);
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> TempBan(const std::variant<GameClientID, std::wstring>& player, uint duration)
	{
		GameClientID clientId; 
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
			clientId = std::get<GameClientID>(player);
		}

		if (!Hk::Client::IsValidClientID(clientId))
			return cpp::fail(Error::InvalidClientId);

		TempBanManager::i()->AddTempBan(clientId, duration);

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Beam(const std::variant<GameClientID, std::wstring>& player, const std::variant<UniverseBaseID, std::wstring>& baseVar)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		UniverseBaseID baseId = NO_BASE_ID;

		// check if logged in
		if (client == UnknownClientId)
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
			baseId = std::get<UniverseBaseID>(baseVar);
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

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> SaveChar(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UnknownClientId)
			return cpp::fail(Error::PlayerNotLoggedIn);

		if (!DecompApi::Server().SaveCharacter((uint)client))
			return cpp::fail(Error::CharacterNotSelected);

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<const std::list<CARGO_INFO>, Error> EnumCargo(const std::variant<GameClientID, std::wstring>& player, int& iRemainingHoldSize)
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

	cpp::result<void, Error> RemoveCargo(const std::variant<GameClientID, std::wstring>& player, ushort cargoId, int count)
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
	cpp::result<void, Error> AddCargo(const std::variant<GameClientID, std::wstring>& player, GoodId iGoodId, int iCount, bool bMission)
	{
		const auto selected = SelectedClient(player);
		if (selected.has_error())
			return cpp::fail(selected.error());
		const ClientId client = selected.value();

		// add
		const CGoodInfo* gi = GoodList::FindByID(iGoodId);
		const ArchId archId = Good2Arch(iGoodId);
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

		UniverseBaseID iBase = NO_BASE_ID;
		pub::Player::GetBase(client, iBase);

		const auto add = [client, iBase, iGoodId, archId, bMission](int count) {
			if (iBase != NO_BASE_ID)
				return DecompApi::Server().AddEquipment((uint)client, (uint)archId, count, 1.0f, nullptr, bMission) != 0;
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

	cpp::result<void, Error> AddCargo(const std::variant<GameClientID, std::wstring>& player, const std::wstring& wscGood, int iCount, bool bMission)
	{
		TradeGoodID iGoodId = (TradeGoodID)ToInt(wscGood.c_str());
		if (iGoodId == NO_GOOD_ID)
			pub::GetGoodID(iGoodId, wstos(wscGood).c_str());
		if (iGoodId == NO_GOOD_ID)
			return cpp::fail(Error::InvalidGood);

		return AddCargo(player, iGoodId, iCount, bMission);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Rename(const std::variant<GameClientID, std::wstring>& player, const std::wstring& wscNewCharname, bool bOnlyDelete)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UnknownClientId && (!player.index() || Hk::Client::GetAccountByCharName(std::get<std::wstring>(player)).has_error()))
			return cpp::fail(Error::CharacterDoesNotExist);

		if (!bOnlyDelete && Hk::Client::GetAccountByCharName(wscNewCharname).has_value())
			return cpp::fail(Error::AlreadyExists);

		if (!bOnlyDelete && (wscNewCharname.length() > 23))
			return cpp::fail(Error::CharacterNameTooLong);

		if (!bOnlyDelete && !wscNewCharname.length())
			return cpp::fail(Error::CharacterNameTooShort);

		CAccount* acc;
		std::wstring oldCharName;
		if (client != UnknownClientId)
		{
			acc = Players.FindAccountFromClientID(client);
			const wchar_t* activeName = Players.GetActiveCharacterName(client);
			if (!acc || !activeName)
				return cpp::fail(Error::CharacterNotSelected);
			oldCharName = activeName;
		}
		else
		{
			oldCharName = std::get<std::wstring>(player);
			acc = Hk::Client::GetAccountByCharName(std::get<std::wstring>(player)).value();
		}

		if (bOnlyDelete)
		{
			// delete character
			CaseInsensitiveWString str(oldCharName.c_str());
			Hk::Client::LockAccountAccess(acc, true); // also kicks player on this account
			Players.DeleteCharacterFromName(str);
			Hk::Client::UnlockAccountAccess(acc);
			return {};
		}

		Hk::Client::LockAccountAccess(acc, true); // kick player if online
		Hk::Client::UnlockAccountAccess(acc);

		// Decomp port: the server moves the file and its entries of the name in one step, and keeps the
		// old character when that fails.
		if (!DecompApi::Server().MoveCharacter(oldCharName.c_str(), wscNewCharname.c_str(), nullptr))
			return cpp::fail(Error::UnknownError);

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> MoveToAccount(const std::wstring& character, CAccount* acc)
	{
		const auto oldAcc = Hk::Client::GetAccountByCharName(character);
		if (oldAcc.has_error())
			return cpp::fail(oldAcc.error());

		for (CAccount* account : {oldAcc.value(), acc})
		{
			if (const auto locked = Hk::Client::LockAccountAccess(account, true); locked.has_error())
				return cpp::fail(locked.error());
			Hk::Client::UnlockAccountAccess(account);
		}

		const auto accountId = Hk::Client::GetAccountID(acc);
		if (!DecompApi::Server().MoveCharacter(character.c_str(), character.c_str(), accountId.value().c_str()))
			return cpp::fail(Error::UnknownError);

		return {};
	}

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

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> Kill(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		// check if logged in
		if (client == UnknownClientId)
			return cpp::fail(Error::PlayerNotLoggedIn);

		WorldObjectID ship = NO_OBJECT_ID;
		pub::Player::GetShip(client, ship);
		if (ship == NO_OBJECT_ID)
			return cpp::fail(Error::PlayerNotInSpace);

		pub::SpaceObj::SetRelativeHealth(ship, 0.0f);

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<bool, Error> GetReservedSlot(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		const CAccount* acc;
		if (client != UnknownClientId)
			acc = Players.FindAccountFromClientID(client);
		else
			acc = player.index() ? Hk::Client::GetAccountByCharName(std::get<std::wstring>(player)).value_or(nullptr) : nullptr;

		if (!acc)
			return cpp::fail(Error::CharacterDoesNotExist);

		const auto dir = Hk::Client::GetAccountDirName(acc);
		std::string scUserFile = CoreGlobals::c()->accPath + wstos(dir) + "\\flhookuser.ini";

		return IniGetB(scUserFile, "Settings", "ReservedSlot", false);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> SetReservedSlot(const std::variant<GameClientID, std::wstring>& player, bool bReservedSlot)
	{
		auto acc = Hk::Client::ExtractAccount(player);
		if (acc.has_error())
			return cpp::fail(Error::CharacterDoesNotExist);

		const auto dir = Hk::Client::GetAccountDirName(acc.value());
		if (dir.empty())
			return cpp::fail(Error::CannotGetAccount);
		std::string scUserFile = CoreGlobals::c()->accPath + wstos(dir) + "\\flhookuser.ini";

		if (bReservedSlot)
			IniWrite(scUserFile, "Settings", "ReservedSlot", "yes");
		else
			IniWrite(scUserFile, "Settings", "ReservedSlot", "no");

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> ResetRep(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		// check if logged in
		if (client == UnknownClientId)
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

				ReputationGroupID iRepGroupId = NO_AFFILIATION;
				pub::Reputation::GetReputationGroup(iRepGroupId, ini.GetValueString(1));
				// Decomp port: the file can name a group that the data does not have.
				if (iRepGroupId != NO_AFFILIATION)
					pub::Reputation::SetReputation(iPlayerRep, iRepGroupId, fRep);
			}
		}

		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> SetRep(const std::variant<GameClientID, std::wstring>& player, const std::wstring& wscRepGroup, float fValue)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		// check if logged in
		if (client == UnknownClientId)
			return cpp::fail(Error::PlayerNotLoggedIn);

		ReputationGroupID iRepGroupId = NO_AFFILIATION;
		pub::Reputation::GetReputationGroup(iRepGroupId, wstos(wscRepGroup).c_str());
		if (iRepGroupId == NO_AFFILIATION)
			return cpp::fail(Error::InvalidRepGroup);

		int iPlayerRep = 0;
		pub::Player::GetRep(client, iPlayerRep);
		pub::Reputation::SetReputation(iPlayerRep, iRepGroupId, fValue);
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<float, Error> GetRep(const std::variant<GameClientID, std::wstring>& player, const std::variant<ReputationGroupID, std::wstring>& repGroup)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
			return cpp::fail(Error::PlayerNotLoggedIn);

		ReputationGroupID repGroupId = NO_AFFILIATION;
		if (repGroup.index() == 1)
		{
			pub::Reputation::GetReputationGroup(repGroupId, wstos(std::get<std::wstring>(repGroup)).c_str());
			if (repGroupId == NO_AFFILIATION)
				return cpp::fail(Error::InvalidRepGroup);
		}
		else
		{
			repGroupId = std::get<ReputationGroupID>(repGroup);
		}

		int playerRep = 0;
		pub::Player::GetRep(client, playerRep);
		float playerFactionRep = 0.0f;
		if (pub::Reputation::GetGroupFeelingsTowards(playerRep, repGroupId, playerFactionRep) != 0)
			return cpp::fail(Error::InvalidRepGroup);
		return playerFactionRep;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<std::vector<GroupMember>, Error> GetGroupMembers(const std::variant<GameClientID, std::wstring>& player)
	{
		std::vector<GroupMember> members;
		ClientId client = Hk::Client::ExtractClientID(player);

		// check if logged in
		if (client == UnknownClientId)
			return cpp::fail(Error::PlayerNotLoggedIn);

		std::vector<GameClientID> vMembers;
		pub::Player::GetGroupMembers(client, vMembers);

		for (GameClientID i : vMembers)
		{
			const wchar_t* name = Players.GetActiveCharacterName(i);
			members.push_back({i, name ? name : L""});
		}

		return members;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<std::list<std::wstring>, Error> ReadCharFile(const std::variant<GameClientID, std::wstring>& player)
	{
		const auto text = CharacterText::Read(player);
		if (text.has_error())
			return cpp::fail(text.error());

		std::list<std::wstring> output;
		std::istringstream lines(text.value());
		std::string scLine;
		while (getline(lines, scLine))
			output.emplace_back(stows(scLine));

		return output;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> WriteCharFile(const std::variant<GameClientID, std::wstring>& player, std::wstring wscData)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UnknownClientId)
		{
			return cpp::fail(Error::InvalidClientId);
		}

		if (const wchar_t* wszCharname = Players.GetActiveCharacterName(client); !wszCharname)
			return cpp::fail(Error::CharacterNotSelected);

		std::string text;
		size_t iPos;
		while ((iPos = wscData.find(L"\\n")) != -1)
		{
			std::wstring wscLine = wscData.substr(0, iPos);
			text += wstos(wscLine) + "\n";
			wscData.erase(0, iPos + 2);
		}

		if (wscData.length())
			text += wstos(wscData);

		return CharacterText::Write(player, text);
	}


	/** Move the client to the specified location */
	// Decomp port: DecompServerApi::MovePlayer tells the client and the server's movement test. The fork sent the
	// launch packet and moved the ship itself.
	void RelocateClient(ClientId client, Vector vDestination, const Matrix& mOrientation)
	{
		if (!Hk::Client::IsValidClientID(client))
			return;

		StarSystemID iSystem = NO_SYSTEM_ID;
		pub::Player::GetSystem(client, iSystem);
		const float position[3] = {vDestination.x, vDestination.y, vDestination.z};
		DecompApi::Server().MovePlayer((uint)client, (uint)iSystem, position, &mOrientation.e[0][0]);
	}

	/** Dock the client immediately */
	cpp::result<void, Error> InstantDock(ClientId client, WorldObjectID iDockObj)
	{
		// check if logged in
		if (!Hk::Client::IsValidClientID(client))
			return cpp::fail(Error::PlayerNotLoggedIn);

		WorldObjectID ship = NO_OBJECT_ID;
		pub::Player::GetShip(client, ship);
		if (ship == NO_OBJECT_ID)
			return cpp::fail(Error::PlayerNotInSpace);

		StarSystemID iSystem = NO_SYSTEM_ID;
		StarSystemID iSystem2 = NO_SYSTEM_ID;
		pub::SpaceObj::GetSystem(ship, iSystem);
		pub::SpaceObj::GetSystem(iDockObj, iSystem2);
		if (iSystem == NO_SYSTEM_ID || iSystem != iSystem2)
		{
			return cpp::fail(Error::PlayerNotInSpace);
		}

		// Decomp port: the first port that lands the ship. The fork took port 1, which moors at a small station
		// and does not exist at every object.
		GameArchetypeID archId = NO_ARCHETYPE_ID;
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
	cpp::result<int, Error> GetRank(const std::variant<GameClientID, std::wstring>& player)
	{
		if (ClientId client = Hk::Client::ExtractClientID(player); client != UnknownClientId)
		{
			if (Client::IsInCharSelectMenu(client))
				return cpp::fail(Error::CharacterNotSelected);

			int rank = 0;
			pub::Player::GetRank(client, rank);
			return rank;
		}

		if (!player.index())
			return cpp::fail(Error::InvalidClientId);

		const auto rank = Hk::Ini::GetFromPlayerFile(player, L"rank");
		if (rank.has_error())
			return cpp::fail(rank.error());
		return rank.value().empty() ? 0 : ToInt(rank.value());
	}

	/// Get online time.
	cpp::result<int, Error> GetOnlineTime(const std::variant<GameClientID, std::wstring>& player)
	{
		const auto text = CharacterText::Read(player);
		if (text.has_error())
			return cpp::fail(text.error());

		return atoi(CharacterText::GetValue(text.value(), "mPlayer", "total_time_played").c_str());
	}

	cpp::result<const SystemId, Error> GetSystemByNickname(std::variant<std::string, std::wstring> nickname)
	{
		StarSystemID system = NO_SYSTEM_ID;
		const std::string nick = nickname.index() == 0 ? std::get<std::string>(nickname) : wstos(std::get<std::wstring>(nickname));
		pub::GetSystemID(system, nick.c_str());
		if (system == NO_SYSTEM_ID)
			return cpp::fail(Error::InvalidSystem);

		return system;
	}


	/// Return true if this player is within the specified distance of any other player.
	bool IsInRange(ClientId client, float fDistance)
	{
		const auto lstMembers = GetGroupMembers(client);
		if (lstMembers.has_error())
		{
			return false;
		}

		// Decomp port: only ships in space have a distance.
		WorldObjectID ship = NO_OBJECT_ID;
		pub::Player::GetShip(client, ship);
		if (ship == NO_OBJECT_ID)
			return false;

		// For all players in system...
		PlayerData* playerDb = nullptr;
		while ((playerDb = Players.TraverseActive(playerDb)))
		{
			// Get the this player's current system and location in the system.
			ClientId client2 = playerDb->ClientID;
			if (client2 == client || playerDb->ShipObjectID == NO_OBJECT_ID || playerDb->SystemID != Players[client].SystemID)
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

	/**
	Delete a character.
	*/
	void DeleteCharacter(CAccount* acc, const std::wstring& character)
	{
		Hk::Client::LockAccountAccess(acc, true);
		CaseInsensitiveWString str(character.c_str());
		Players.DeleteCharacterFromName(str);
		Hk::Client::UnlockAccountAccess(acc);
	}

	/**
	Create a new character in the specified account by emulating a
	create character.
	*/
	cpp::result<void, Error> NewCharacter(CAccount* acc, std::wstring& character)
	{
		Hk::Client::LockAccountAccess(acc, true);
		Hk::Client::UnlockAccountAccess(acc);

		INI_Reader ini;
		if (!ini.Open("..\\DATA\\CHARACTERS\\newcharacter.ini", false))
			return cpp::fail(Error::MpNewCharacterFileNotFoundOrInvalid);

		CreateCharacterInfo newcharinfo;
		wcsncpy_s(newcharinfo.Name, character.c_str(), 23);

		newcharinfo.FactionID = 0;
		newcharinfo.BaseID = NO_BASE_ID;
		newcharinfo.PackageID = 0;
		newcharinfo.PilotID = 0;

		while (ini.ReadHeader())
		{
			if (ini.IsHeader("Faction"))
			{
				while (ini.ReadValue())
				{
					if (ini.IsValue("nickname"))
						newcharinfo.FactionID = CreateID(ini.GetValueString());
					else if (ini.IsValue("base"))
						newcharinfo.BaseID = (BaseId)CreateID(ini.GetValueString());
					else if (ini.IsValue("package"))
						newcharinfo.PackageID = CreateID(ini.GetValueString());
					else if (ini.IsValue("pilot"))
						newcharinfo.PilotID = CreateID(ini.GetValueString());
				}
				break;
			}
		}
		ini.Close();

		if (newcharinfo.FactionID == 0)
			newcharinfo.FactionID = CreateID("new_player");
		if (newcharinfo.BaseID == NO_BASE_ID)
			newcharinfo.BaseID = (BaseId)CreateID("Li01_01_Base");
		if (newcharinfo.PackageID == 0)
			newcharinfo.PackageID = CreateID("ge_fighter");
		if (newcharinfo.PilotID == 0)
			newcharinfo.PilotID = CreateID("trent");

		const auto accountId = Hk::Client::GetAccountID(acc);
		if (accountId.has_error())
			return cpp::fail(accountId.error());

		if (!DecompApi::Server().CreateCharacter(accountId.value().c_str(), &newcharinfo))
			return cpp::fail(Error::UnknownError);

		return {};
	}


	// Decomp port: DecompServerApi::SetEquipment sends the packet and tells the server's cheat test. A player in
	// space is refused, since the ship would keep its own equipment.
	cpp::result<void, Error> SetEquip(const std::variant<GameClientID, std::wstring>& player, const st6::list<EquipDesc>& equip)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if ((client == UnknownClientId) || Hk::Client::IsInCharSelectMenu(client))
			return cpp::fail(Error::CharacterNotSelected);

		EquipDescList equipment;
		equipment.Assign(equip.begin(), equip.end());
		if (!DecompApi::Server().SetEquipment((uint)client, &equipment))
			return cpp::fail(Error::PlayerNotDocked);
		return {};
	}

	// Decomp port: DecompServerApi::AddEquipment tells the client and the server's cheat test.
	cpp::result<void, Error> AddEquip(const std::variant<GameClientID, std::wstring>& player, GoodId iGoodId, const std::string& scHardpoint)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if ((client == UnknownClientId) || Hk::Client::IsInCharSelectMenu(client))
			return cpp::fail(Error::CharacterNotSelected);

		const ArchId archId = Good2Arch(iGoodId);
		if (archId == NO_ARCHETYPE_ID || !Archetype::GetEquipment(archId))
			return cpp::fail(Error::InvalidGood);

		if (!DecompApi::Server().AddEquipment((uint)client, (uint)archId, 1, 1.0f, scHardpoint.c_str(), false))
			return cpp::fail(Error::PlayerNotDocked);
		return {};
	}


	void DelayedKick(ClientId client, uint secs)
	{
		mstime kick_time = Hk::Time::GetUnixMiliseconds() + (static_cast<mstime>(secs) * 1000);
		if (!ClientInfo[client].tmKickTime || ClientInfo[client].tmKickTime > kick_time)
			ClientInfo[client].tmKickTime = kick_time;
	}

	std::string GetPlayerSystemS(ClientId client)
	{
		StarSystemID iSystemId = NO_SYSTEM_ID;
		pub::Player::GetSystem(client, iSystemId);
		char szSystemname[1024] = "";
		pub::GetSystemNickname(szSystemname, sizeof(szSystemname), iSystemId);
		return szSystemname;
	}

	// Decomp port: the value of an online player comes from the server's data, without a save.
	cpp::result<const uint, Error> GetShipValue(const std::variant<GameClientID, std::wstring>& player)
	{
		struct Item
		{
			GameArchetypeID archId;
			int count;
		};

		std::vector<Item> items;
		UniverseBaseID iBaseId = NO_BASE_ID;
		GameArchetypeID shipArchId = NO_ARCHETYPE_ID;
		double fValue = 0.0;

		if (ClientId client = Hk::Client::ExtractClientID(player); client != UnknownClientId && !Hk::Client::IsInCharSelectMenu(client))
		{
			const PlayerData& data = Players[client];
			iBaseId = data.CurrentBase != NO_BASE_ID ? data.CurrentBase : data.LastBaseID;
			shipArchId = data.ShipArchetype;
			fValue = data.Cash;
			for (const auto& item : data.Equipment)
				items.push_back({item.ArchID, item.Count});
		}
		else
		{
			const auto text = CharacterText::Read(player);
			if (text.has_error())
				return cpp::fail(text.error());

			for (const auto& [name, textValue] : CharacterText::GetSection(text.value(), "Player"))
			{
				const std::wstring key = ToLower(stows(name));
				const std::wstring value = stows(textValue);
				if (iBaseId == NO_BASE_ID && (key == L"base" || key == L"last_base"))
					iBaseId = (BaseId)CreateID(textValue.c_str());
				else if (key == L"cargo" || key == L"equip")
					items.push_back({(ArchId)ToUInt(Trim(GetParam(value, ',', 0))), ToInt(Trim(GetParam(value, ',', 1)))});
				else if (key == L"money")
					fValue += ToUInt(value);
				else if (key == L"ship_archetype")
					shipArchId = (ArchId)ToUInt(value);
			}
		}

		// What a dealer pays: the full price for goods that stack, a part of it for used equipment and the hull.
		const double equipmentFraction = ServerSetting("Economy", "used_equipment_resale_fraction", 0.3);
		for (const auto& item : items)
		{
			const GoodId goodId = Arch2Good(item.archId);
			float fItemValue = 0.0f;
			if (iBaseId == NO_BASE_ID || goodId == NO_GOOD_ID || !GoodList::FindByID(goodId) || pub::Market::GetPrice(iBaseId, goodId, fItemValue) != 0)
				continue;

			if (ArchIsCombinable(item.archId))
				fValue += static_cast<double>(fItemValue) * item.count;
			else
				fValue += static_cast<double>(fItemValue) * equipmentFraction;
		}

		if (const GoodInfoList* goodList = GoodListGet(); goodList && shipArchId != NO_ARCHETYPE_ID)
		{
			if (const CGoodInfo* hull = goodList->FindByShipArch(shipArchId))
				fValue += static_cast<double>(hull->Price) * ServerSetting("Economy", "ship_resale_fraction", 0.8);
		}

		return static_cast<uint>(std::clamp(fValue, 0.0, static_cast<double>(UINT_MAX)));
	}

	uint GetMaxCharacters()
	{
		return static_cast<uint>(ServerSetting("Accounts", "max_characters", 5));
	}

	void SaveChar(ClientId client)
	{
		SaveChar(std::variant<GameClientID, std::wstring>(client));
	}

	cpp::result<const ShipId, Error> GetTarget(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		const auto ship = GetShip(client);
		if (ship.has_error())
			return cpp::fail(ship.error());

		WorldObjectID target = NO_OBJECT_ID;
		if (pub::SpaceObj::GetTarget(ship.value(), target) != 0 || target == NO_OBJECT_ID)
			return cpp::fail(Error::NoTargetSelected);

		return target;
	}

	cpp::result<ClientId, Error> GetTargetClientID(const std::variant<GameClientID, std::wstring>& player)
	{
		const auto target = GetTarget(player);
		if (target.has_error())
			return cpp::fail(target.error());

		auto targetClientId = Hk::Client::GetClientIdByShip(target.value());
		if (targetClientId.has_error())
			return cpp::fail(Error::TargetIsNotPlayer);

		return targetClientId.value();
	}

	cpp::result<const BaseId, Error> GetCurrentBase(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		UniverseBaseID base = NO_BASE_ID;
		pub::Player::GetBase(client, base);
		if (base != NO_BASE_ID)
		{
			return base;
		}

		return cpp::fail(Error::PlayerNotDocked);
	}

	cpp::result<const SystemId, Error> GetSystem(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		StarSystemID system = NO_SYSTEM_ID;
		pub::Player::GetSystem(client, system);
		if (system == NO_SYSTEM_ID)
			return cpp::fail(Error::InvalidSystem);

		return system;
	}
	// returns ship instance ID
	cpp::result<const ShipId, Error> GetShip(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		WorldObjectID ship = NO_OBJECT_ID;
		pub::Player::GetShip(client, ship);
		if (ship == NO_OBJECT_ID)
			return cpp::fail(Error::PlayerNotInSpace);

		return ship;
	}

	// returns Ship Type
	cpp::result<const ArchId, Error> GetShipID(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		GameArchetypeID shipArchId = NO_ARCHETYPE_ID;
		pub::Player::GetShipID(client, shipArchId);
		if (shipArchId == NO_ARCHETYPE_ID)
			return cpp::fail(Error::PlayerNotInSpace);

		return shipArchId;
	}

	cpp::result<void, Error> MarkObj(const std::variant<GameClientID, std::wstring>& player, WorldObjectID objId, int markStatus)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}
		if (pub::Player::MarkObj(client, objId, static_cast<MarkObjMode>(markStatus)) != 0)
			return cpp::fail(Error::InvalidSpaceObjId);

		return {};
	}

	cpp::result<int, Error> GetPvpKills(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}
		int kills = 0;
		pub::Player::GetNumKills(client, kills);
		return kills;
	}

	cpp::result<void, Error> SetPvpKills(const std::variant<GameClientID, std::wstring>& player, int killAmount)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		pub::Player::SetNumKills(client, killAmount);

		return {};
	}

	cpp::result<int, Error> IncrementPvpKills(const std::variant<GameClientID, std::wstring>& player)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
		{
			return cpp::fail(Error::PlayerNotLoggedIn);
		}

		int kills = 0;
		pub::Player::GetNumKills(client, kills);
		kills++;
		pub::Player::SetNumKills(client, kills);

		return kills;
	}

	cpp::result<int, Error> SendBestPath(const std::variant<GameClientID, std::wstring>& player, SystemId iStartSysId, Vector vStartPos, SystemId iTargetSysId, Vector vTargetPos)
	{
		ClientId client = Hk::Client::ExtractClientID(player);
		if (client == UnknownClientId)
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