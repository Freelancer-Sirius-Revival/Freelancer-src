#include "Global.hpp"
#include "DecompApi.hpp"

namespace Hk::Admin
{
	// Decomp port: a copy of the connection's state from the server, which owns the connection.
	static bool GetConnection(ClientId client, DecompConnectionInfo& info)
	{
		info = {sizeof(info)};
		return DecompApi::Server().GetConnection(client, &info) != 0;
	}

	std::wstring GetPlayerIP(ClientId client)
	{
		DecompConnectionInfo info;
		return GetConnection(client, info) ? info.Address : L"";
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<PlayerInfo, Error> GetPlayerInfo(const std::variant<uint, std::wstring>& player, bool bAlsoCharmenu)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UINT_MAX || (Hk::Client::IsInCharSelectMenu(client) && !bAlsoCharmenu))
			return cpp::fail(Error::PlayerNotLoggedIn);

		PlayerInfo pi {};
		const wchar_t* wszActiveCharname = (wchar_t*)Players.GetActiveCharacterName(client);

		pi.client = client;
		pi.character = wszActiveCharname ? wszActiveCharname : L"";
		pi.wscBase = pi.wscSystem = L"";

		uint iBase = 0;
		uint iSystem = 0;
		pub::Player::GetBase(client, iBase);
		pub::Player::GetSystem(client, iSystem);
		pub::Player::GetShip(client, pi.ship);

		if (iBase)
		{
			char szBasename[1024] = "";
			pub::GetBaseNickname(szBasename, sizeof(szBasename), iBase);
			pi.wscBase = stows(szBasename);
		}

		if (iSystem)
		{
			char szSystemname[1024] = "";
			pub::GetSystemNickname(szSystemname, sizeof(szSystemname), iSystem);
			pi.wscSystem = stows(szSystemname);
			pi.iSystem = iSystem;
		}

		// get ping
		// Decomp port: a player whose logout is delayed (disconnectDelay) has no connection any more.
		if (auto ci = GetConnectionStats(client); !ci.has_error())
			pi.connectionInfo = ci.value();

		// get ip
		pi.wscIP = GetPlayerIP(client);

		pi.wscHostname = ClientInfo[client].wscHostname;

		return pi;
	}

	std::list<PlayerInfo> GetPlayers()
	{
		std::list<PlayerInfo> lstRet;
		std::wstring wscRet;

		PlayerData* playerDb = nullptr;
		while ((playerDb = Players.TraverseActive(playerDb)))
		{
			ClientId client = playerDb->ClientID;

			if (Hk::Client::IsInCharSelectMenu(client))
				continue;

			auto pi = GetPlayerInfo(client, false);
			if (pi.has_error())
				continue;
			lstRet.emplace_back(pi.value());
		}
		return lstRet;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<DPN_CONNECTION_INFO, Error> GetConnectionStats(ClientId client)
	{
		if (client < 1 || client > MaxClientId)
			return cpp::fail(Error::InvalidClientId);

		DecompConnectionInfo info;
		if (!GetConnection(client, info))
			return cpp::fail(Error::InvalidClientId);

		DPN_CONNECTION_INFO ci {};
		ci.dwSize = sizeof(ci);
		ci.dwRoundTripLatencyMS = info.RoundTripMs;
		ci.dwThroughputBPS = info.ThroughputBytesPerSecond;
		ci.dwPeakThroughputBPS = info.PeakThroughputBytesPerSecond;
		ci.dwBytesSentGuaranteed = info.BytesSentGuaranteed;
		ci.dwPacketsSentGuaranteed = info.PacketsSentGuaranteed;
		ci.dwBytesSentNonGuaranteed = info.BytesSentNonGuaranteed;
		ci.dwPacketsSentNonGuaranteed = info.PacketsSentNonGuaranteed;
		ci.dwBytesRetried = info.BytesRetried;
		ci.dwPacketsRetried = info.PacketsRetried;
		ci.dwBytesDropped = info.BytesDropped;
		ci.dwPacketsDropped = info.PacketsDropped;
		ci.dwBytesReceivedGuaranteed = info.BytesReceivedGuaranteed;
		ci.dwPacketsReceivedGuaranteed = info.PacketsReceivedGuaranteed;
		ci.dwBytesReceivedNonGuaranteed = info.BytesReceivedNonGuaranteed;
		ci.dwPacketsReceivedNonGuaranteed = info.PacketsReceivedNonGuaranteed;
		return ci;
	}
	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> SetAdmin(const std::variant<uint, std::wstring>& player, const std::wstring& wscRights)
	{
		auto acc = Hk::Client::ExtractAccount(player);
		if (acc.has_error())
		{
			return cpp::fail(Error::CharacterDoesNotExist);
		}

		auto dir = Hk::Client::GetAccountDirName(acc.value());
		if (dir.empty())
			return cpp::fail(Error::CannotGetAccount);

		std::string scAdminFile = CoreGlobals::c()->accPath + wstos(dir) + "\\flhookadmin.ini";
		IniWrite(scAdminFile, "admin", "rights", wstos(wscRights));
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<std::wstring, Error> GetAdmin(const std::variant<uint, std::wstring>& player)
	{
		auto acc = Hk::Client::ExtractAccount(player);
		if (acc.has_error())
		{
			return cpp::fail(acc.error());
		}

		std::wstring dir = Hk::Client::GetAccountDirName(acc.value());
		if (dir.empty())
			return cpp::fail(Error::CannotGetAccount);
		std::string scAdminFile = CoreGlobals::c()->accPath + wstos(dir) + "\\flhookadmin.ini";

		WIN32_FIND_DATA fd;
		HANDLE hFind = FindFirstFile(scAdminFile.c_str(), &fd);
		if (hFind == INVALID_HANDLE_VALUE)
		{
			return cpp::fail(Error::NoAdmin);
		}

		FindClose(hFind);
		return stows(IniGetS(scAdminFile, "admin", "rights", ""));
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> DelAdmin(const std::variant<uint, std::wstring>& player)
	{
		auto acc = Hk::Client::ExtractAccount(player);
		if (acc.has_error())
		{
			return cpp::fail(acc.error());
		}

		std::wstring dir = Hk::Client::GetAccountDirName(acc.value());
		if (dir.empty())
			return cpp::fail(Error::CannotGetAccount);
		std::string scAdminFile = CoreGlobals::c()->accPath + wstos(dir) + "\\flhookadmin.ini";
		DeleteFile(scAdminFile.c_str());
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<void, Error> ChangeNPCSpawn(bool bDisable)
	{
		if (CoreGlobals::c()->disableNpcs && bDisable)
			return {};
		else if (!CoreGlobals::c()->disableNpcs && !bDisable)
			return {};

		// Decomp port: the server's setting for the encounters that FLHook's patches switched off.
		if (!DecompApi::g_Host->SetSetting("SpacePop", "random_encounters", bDisable ? "false" : "true"))
			return cpp::fail(Error::UnknownError);
		CoreGlobals::i()->disableNpcs = bDisable;
		return {};
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<BaseHealth, Error> GetBaseStatus(const std::wstring& wscBasename)
	{
		uint baseId = 0;
		pub::GetBaseID(baseId, wstos(wscBasename).c_str());
		if (!baseId)
		{
			return cpp::fail(Error::InvalidBaseName);
		}

		float curHealth;
		float maxHealth;

		Universe::IBase const* base = Universe::GetBase(baseId);
		// Decomp port: the base has health once its system is loaded. FLHook loaded all systems at the start.
		if (!base || pub::System::LoadSystem(base->SystemID) != 0 || pub::SpaceObj::GetHealth(base->SpaceObjectID, curHealth, maxHealth) != 0)
			return cpp::fail(Error::InvalidBase);
		BaseHealth bh = {curHealth, maxHealth};
		return bh;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	// Decomp port: takes the ship's id and the fuse's nickname. FLHook called the ship object itself.
	bool LightFuse(ShipId ship, const char* fuse, float fDelay)
	{
		return pub::SpaceObj::LightFuse(ship, fuse, fDelay) == 0;
	}
} // namespace Hk::Admin
