#include "Global.hpp"
#include "DecompApi.hpp"
#include "Server/IServerImpl.h"

#include <WS2tcpip.h>
#include "Features/TempBan.hpp"

CTimer::CTimer(const std::string& sFunc, uint iWarn) : sFunction(sFunc), iWarning(iWarn)
{
}

void CTimer::start()
{
	tmStart = Hk::Time::GetUnixMiliseconds();
}

uint CTimer::stop()
{
	auto timeDelta = static_cast<uint>(Hk::Time::GetUnixMiliseconds() - tmStart);

	if (FLHookConfig::i()->general.logPerformanceTimers)
	{
		if (timeDelta > iMax && timeDelta > iWarning)
		{
			AddLog(LogType::PerfTimers, LogLevel::Info, std::format("Spent {} ms in {}, longest so far.", timeDelta, sFunction));
			iMax = timeDelta;
		}
		else if (timeDelta > 100)
		{
			AddLog(LogType::PerfTimers, LogLevel::Info, std::format("Spent {} ms in {}", timeDelta, sFunction));
		}
	}
	return timeDelta;
}

/*************************************************************************************************************
check if temporary ban has expired
**************************************************************************************************************/

void TimerTempBanCheck()
{
	const auto* config = FLHookConfig::c();
	if (config->general.tempBansEnabled)
	{
		TempBanManager::i()->ClearFinishedTempBans();
	}
}

/**************************************************************************************************************
check if players should be kicked
**************************************************************************************************************/

void TimerCheckKick()
{
	CallPluginsBefore(HookedCall::FLHook__TimerCheckKick);

	TRY_HOOK
	{
		// for all players
		// Decomp port: by client id, since a kick empties the player's slot at once.
		for (uint number = DecompApi::Server().NextPlayer(0); number; number = DecompApi::Server().NextPlayer(number))
		{
			ClientId client = (GameClientID)number;
			if (client == NO_CLIENT_ID || client > MaxClientId)
				continue;

			if (ClientInfo[client].tmKickTime)
			{
				if (Hk::Time::GetUnixMiliseconds() >= ClientInfo[client].tmKickTime)
				{
					Hk::Player::Kick(client); // kick time expired
					ClientInfo[client].tmKickTime = 0;
				}
				continue; // player will be kicked anyway
			}
			const auto* config = FLHookConfig::c();
			if (config->general.antiBaseIdle)
			{ // anti base-idle check
				UniverseBaseID baseId = NO_BASE_ID;
				pub::Player::GetBase(client, baseId);
				// Decomp port: also for a player who was docked before the setting was switched on.
				if (baseId != NO_BASE_ID && !ClientInfo[client].iBaseEnterTime)
					ClientInfo[client].iBaseEnterTime = static_cast<uint>(time(nullptr));
				if (baseId != NO_BASE_ID && ClientInfo[client].iBaseEnterTime
				&&	(time(0) - ClientInfo[client].iBaseEnterTime) >= config->general.antiBaseIdle)
				{
					AddKickLog(client, "Base idling");
					Hk::Player::MsgAndKick(client, L"Base idling", 10);
					ClientInfo[client].iBaseEnterTime = 0;
				}
			}

			if (config->general.antiCharMenuIdle)
			{ // anti charmenu-idle check
				if (Hk::Client::IsInCharSelectMenu(client))
				{
					if (!ClientInfo[client].iCharMenuEnterTime)
						ClientInfo[client].iCharMenuEnterTime = static_cast<uint>(time(nullptr));
					else if ((time(0) - ClientInfo[client].iCharMenuEnterTime) >= config->general.antiCharMenuIdle)
					{
						AddKickLog(client, "Charmenu idling");
						Hk::Player::Kick(client);
						ClientInfo[client].iCharMenuEnterTime = 0;
						continue;
					}
				}
				else
					ClientInfo[client].iCharMenuEnterTime = 0;
			}
		}
	}
	CATCH_HOOK({})
}

/**************************************************************************************************************
Check if NPC spawns should be disabled
**************************************************************************************************************/

void TimerNPCAndF1Check()
{
	CallPluginsBefore(HookedCall::FLHook__TimerNPCAndF1Check);

	TRY_HOOK
	{
		// Decomp port: by client id, since a kick empties the player's slot at once.
		for (uint number = DecompApi::Server().NextPlayer(0); number; number = DecompApi::Server().NextPlayer(number))
		{
			ClientId client = (GameClientID)number;
			if (client == NO_CLIENT_ID || client > MaxClientId)
				continue;

			if (ClientInfo[client].tmF1Time && (Hk::Time::GetUnixMiliseconds() >= ClientInfo[client].tmF1Time))
			{ // f1
				// Decomp port: past the hook that started the delay.
				g_Server.CharacterInfoReq(client, false);
				ClientInfo[client].tmF1Time = 0;
			}
		}

		const auto* config = FLHookConfig::c();
		if (config->general.disableNPCSpawns && (CoreGlobals::c()->serverLoadInMs >= config->general.disableNPCSpawns))
			Hk::Admin::ChangeNPCSpawn(true); // serverload too high, disable npcs
		else
			Hk::Admin::ChangeNPCSpawn(false);
	}
	CATCH_HOOK({})
}

/**************************************************************************************************************
**************************************************************************************************************/

CRITICAL_SECTION csIPResolve;
std::list<RESOLVE_IP> g_lstResolveIPs;
std::list<RESOLVE_IP> g_lstResolveIPsResult;
HANDLE hThreadResolver;
HANDLE hStopResolver;

// Decomp port: module is a reference to this DLL that the thread gives back at its end, so the DLL
// stays loaded while a name query is still running.
DWORD WINAPI ThreadResolver(void* module)
{
	WSADATA wsa;
	const bool started = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;

	TRY_HOOK
	{
		while (started && WaitForSingleObject(hStopResolver, 50) == WAIT_TIMEOUT)
		{
			EnterCriticalSection(&csIPResolve);
			std::list<RESOLVE_IP> lstMyResolveIPs = g_lstResolveIPs;
			g_lstResolveIPs.clear();
			LeaveCriticalSection(&csIPResolve);

			for (auto& ip : lstMyResolveIPs)
			{
				if (WaitForSingleObject(hStopResolver, 0) != WAIT_TIMEOUT)
					break;

				SOCKADDR_IN addr { AF_INET, 2302, {}, { 0 } };
				if (InetPtonW(AF_INET, ip.wscIP.c_str(), &addr.sin_addr) != 1)
					continue;

				wchar_t hostbuf[255];
				if (GetNameInfoW(
				        reinterpret_cast<const SOCKADDR*>(&addr), sizeof(addr), hostbuf, std::size(hostbuf), nullptr, 0, 0) == 0)
					ip.wscHostname = hostbuf;
			}

			EnterCriticalSection(&csIPResolve);
			for (auto& ip : lstMyResolveIPs)
			{
				if (ip.wscHostname.length())
					g_lstResolveIPsResult.push_back(ip);
			}
			LeaveCriticalSection(&csIPResolve);
		}
	}
	CATCH_HOOK({})

	if (started)
		WSACleanup();
	FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
}

// Decomp port: the start and the stop of the thread.
void StartResolver()
{
	InitializeCriticalSection(&csIPResolve);
	hStopResolver = CreateEvent(nullptr, TRUE, FALSE, nullptr);

	HMODULE module = nullptr;
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<const wchar_t*>(&ThreadResolver), &module))
		return;
	hThreadResolver = CreateThread(nullptr, 0, ThreadResolver, module, 0, nullptr);
	if (!hThreadResolver)
		FreeLibrary(module);
}

void StopResolver()
{
	if (!hThreadResolver)
		return;

	SetEvent(hStopResolver);
	if (WaitForSingleObject(hThreadResolver, 5000) == WAIT_TIMEOUT)
		AddLog(LogType::Normal, LogLevel::Warn, "The host name query of the resolver thread did not end in time");
	CloseHandle(hThreadResolver);
	hThreadResolver = nullptr;
}

/**************************************************************************************************************
**************************************************************************************************************/

void TimerCheckResolveResults()
{
	TRY_HOOK
	{
		// Decomp port: the lock is not held while players are kicked.
		std::list<RESOLVE_IP> lstResults;
		EnterCriticalSection(&csIPResolve);
		lstResults.swap(g_lstResolveIPsResult);
		LeaveCriticalSection(&csIPResolve);

		for (const auto& ip : lstResults)
		{
			if (ip.iConnects != ClientInfo[ip.client].iConnects || !Hk::Client::IsValidClientID(ip.client))
				continue; // outdated

			ClientInfo[ip.client].wscHostname = ip.wscHostname;

			// check if banned
			for (const auto* config = FLHookConfig::c(); 
				const auto& ban : config->bans.banWildcardsAndIPs)
			{
				if (Wildcard::Fit(wstos(ban).c_str(), wstos(ip.wscHostname).c_str()))
				{
					AddKickLog(ip.client, wstos(std::format(L"IP/Hostname ban({} matches {})", ip.wscHostname.c_str(), ban.c_str())));
					if (config->bans.banAccountOnMatch)
						Hk::Player::Ban(ip.client, true);
					Hk::Player::Kick(ip.client);
					break;
				}
			}
		}
	}
	CATCH_HOOK({})
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////
