#include "Global.hpp"

#if FLHOOK_PORT_FULL
bool g_bNPCDisabled;
#endif

namespace Hk::Admin
{
#if FLHOOK_PORT_FULL
	std::wstring GetPlayerIP(ClientId client)
	{
		CDPClientProxy const* cdpClient = clientProxyArray[client - 1];
		if (!cdpClient)
			return L"";

		// get ip
		char* szP1;
		char* szIdirectPlay8Address;
		wchar_t wszHostname[] = L"hostname";
		memcpy(&szP1, (char*)cdpSrv + 4, 4);

		wchar_t wszIP[1024] = L"";
		long lSize = sizeof(wszIP);
		long lDataType = 1;
		__asm {
        push 0                          ; dwFlags
        lea edx, szIdirectPlay8Address
        push edx                        ; pAddress 
        mov edx, [cdpClient]
        mov edx, [edx+8]
        push edx                        ; dpnid
        mov eax, [szP1]
        push eax
        mov ecx, [eax]
        call dword ptr[ecx + 0x28]      ; GetClientAddress
        cmp eax, 0
        jnz some_error

        lea eax, lDataType
        push eax
        lea eax, lSize
        push eax
        lea eax, wszIP
        push eax
        lea eax, wszHostname
        push eax
        mov ecx, [szIdirectPlay8Address]
        push ecx
        mov ecx, [ecx]
        call dword ptr[ecx+0x40]        ; GetComponentByName

        mov ecx, [szIdirectPlay8Address]
        push ecx
        mov ecx, [ecx]
        call dword ptr[ecx+0x08]        ; Release
some_error:
		}

		return wszIP;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<PlayerInfo, Error> GetPlayerInfo(const std::variant<uint, std::wstring>& player, bool bAlsoCharmenu)
	{
		ClientId client = Hk::Client::ExtractClientID(player);

		if (client == UINT_MAX || (Hk::Client::IsInCharSelectMenu(client) && !bAlsoCharmenu))
			return cpp::fail(Error::PlayerNotLoggedIn);

		PlayerInfo pi;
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
		auto ci = GetConnectionStats(client);
		if (ci.has_error())
		{
			AddLog(LogType::Normal, LogLevel::Warn, wstos(Hk::Err::ErrGetText(ci.error())));
			return cpp::fail(Error::PlayerNotLoggedIn);
		}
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
		while ((playerDb = Players.traverse_active(playerDb)))
		{
			ClientId client = playerDb->iOnlineId;

			if (Hk::Client::IsInCharSelectMenu(client))
				continue;

			auto pi = GetPlayerInfo(client, false);
			auto a = std::move(pi).value();
			lstRet.emplace_back(a);
		}
		return lstRet;
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////

	cpp::result<DPN_CONNECTION_INFO, Error> GetConnectionStats(ClientId client)
	{
		if (client < 1 || client > MaxClientId)
			return cpp::fail(Error::InvalidClientId);

		CDPClientProxy* cdpClient = clientProxyArray[client - 1];

		DPN_CONNECTION_INFO ci;
		if (!cdpClient || !cdpClient->GetConnectionStats(&ci))
			return cpp::fail(Error::InvalidClientId);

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

		char szJump[1];
		char szCmp[1];
		if (bDisable)
		{
			szJump[0] = '\xEB';
			szCmp[0] = '\xFF';
		}
		else
		{
			szJump[0] = '\x75';
			szCmp[0] = '\xF9';
		}

		void* pAddress = CONTENT_ADDR(ADDR_DISABLENPCSPAWNS1);
		WriteProcMem(pAddress, &szJump, 1);
		pAddress = CONTENT_ADDR(ADDR_DISABLENPCSPAWNS2);
		WriteProcMem(pAddress, &szCmp, 1);
		g_bNPCDisabled = bDisable;
		return {};
	}

#endif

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