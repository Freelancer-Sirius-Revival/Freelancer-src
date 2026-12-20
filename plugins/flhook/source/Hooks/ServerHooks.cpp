#include "Global.hpp"
#include "Features/Mail.hpp"
#include "Features/TempBan.hpp"

#include <random>

namespace IServerImplHook
{
	Timer g_Timers[] = {
	    {ProcessPendingCommands, 50},
	    {TimerCheckKick, 1000},
	    {TimerNPCAndF1Check, 50},
	    {TimerCheckResolveResults, 0},
	    {TimerTempBanCheck, 15000},
	};

	void Update__Inner()
	{
		static bool firstTime = true;
		if (firstTime)
		{
			FLHookInit();
			firstTime = false;
		}

		const auto currentTime = Hk::Time::GetUnixMiliseconds();
		for (auto& timer : g_Timers)
		{
			// This one isn't actually in seconds, but the plugins should be
			if ((currentTime - timer.lastTime) >= timer.intervalInSeconds)
			{
				timer.lastTime = currentTime;
				timer.func();
			}
		}

		for (std::shared_ptr<PluginData> plugin : PluginManager::ir())
		{
			if (plugin->timers)
			{
				for (auto& timer : *plugin->timers)
				{
					if ((currentTime - timer.lastTime) >= (timer.intervalInSeconds * 1000))
					{
						timer.lastTime = currentTime;
						timer.func();
					}
				}
			}
		}

		auto globals = CoreGlobals::i();
		char* data;
		memcpy(&data, g_FLServerDataPtr + 0x40, 4);
		memcpy(&globals->serverLoadInMs, data + 0x204, 4);
		memcpy(&globals->playerCount, data + 0x208, 4);
	}

	CInGame g_Admin;
	const std::unique_ptr<SubmitData> chatData = std::make_unique<SubmitData>();

	bool SubmitChat__Inner(CHAT_ID cidFrom, ulong size, void const* rdlReader, CHAT_ID& cidTo, int)
	{
		TRY_HOOK
		{
			const auto* config = FLHookConfig::i();

			// Group join/leave commands are not parsed
			if (cidTo.iId == SpecialChatIds::GROUP_EVENT)
				return true;

			// Anything outside normal bounds is aborted to prevent crashes
			if (cidTo.iId > SpecialChatIds::GROUP_EVENT || cidTo.iId > SpecialChatIds::PLAYER_MAX && cidTo.iId < SpecialChatIds::SPECIAL_BASE)
				return false;

			if (cidFrom.iId == 0)
			{
				chatData->characterName = L"CONSOLE";
			}
			else if (Hk::Client::IsValidClientID(cidFrom.iId))
			{
				chatData->characterName = Hk::Client::GetCharacterNameByID(cidFrom.iId).value();
			}
			else
			{
				chatData->characterName = L"";
			}

			// extract text from rdlReader
			BinaryRDLReader rdl;
			std::wstring buffer;
			buffer.resize(size);
			uint iRet1;
			rdl.extract_text_from_buffer((unsigned short*)buffer.data(), buffer.size(), iRet1, (const char*)rdlReader, size);
			std::erase(buffer, '\0');

			// if this is a message in system chat then convert it to local unless
			// explicitly overriden by the player using /s.
			if (config->messages.defaultLocalChat && cidTo.iId == SpecialChatIds::SYSTEM)
			{
				cidTo.iId = SpecialChatIds::LOCAL;
			}

			// fix flserver commands and change chat to id so that event logging is accurate.
			bool foundCommand = false;
			if (buffer[0] == '/')
			{
				if (UserCmd_Process(cidFrom.iId, buffer))
				{
					if (FLHookConfig::c()->messages.echoCommands)
					{
						const std::wstring xml =
						    L"<TRA data=\"" + FLHookConfig::c()->messages.msgStyle.msgEchoStyle + L"\" mask=\"-1\"/><TEXT>" + XMLText(buffer) + L"</TEXT>";
						Hk::Message::FMsg(cidFrom.iId, xml);
					}

					return false;
				}

				if (buffer.length() == 2 || buffer[2] == ' ')
				{
					if (buffer[1] == 'g')
					{
						foundCommand = true;
						cidTo.iId = SpecialChatIds::GROUP;
					}
					else if (buffer[1] == 's')
					{
						foundCommand = true;
						cidTo.iId = SpecialChatIds::SYSTEM;
					}
					else if (buffer[1] == 'l')
					{
						foundCommand = true;
						cidTo.iId = SpecialChatIds::LOCAL;
					}
				}
			}
			else if (buffer[0] == '.')
			{
				const CAccount* acc = Players.FindAccountFromClientID(cidFrom.iId);
				std::wstring accDirname = Hk::Client::GetAccountDirName(acc);
				std::string adminFile = CoreGlobals::c()->accPath + wstos(accDirname) + "\\flhookadmin.ini";
				WIN32_FIND_DATA fd;
				HANDLE hFind = FindFirstFile(adminFile.c_str(), &fd);
				if (hFind != INVALID_HANDLE_VALUE)
				{
					if (FLHookConfig::c()->messages.echoCommands)
					{
						const std::wstring XML =
						    L"<TRA data=\"" + FLHookConfig::c()->messages.msgStyle.msgEchoStyle + L"\" mask=\"-1\"/><TEXT>" + XMLText(buffer) + L"</TEXT>";
						Hk::Message::FMsg(cidFrom.iId, XML);
					}

					FindClose(hFind);
					g_Admin.ReadRights(adminFile);
					g_Admin.client = cidFrom.iId;
					g_Admin.wscAdminName = ToWChar(Players.GetActiveCharacterName(cidFrom.iId));
					g_Admin.ExecuteCommandString(buffer.data() + 1);
					return false;
				}
			}

			std::wstring eventString;
			eventString.reserve(256);
			eventString = L"chat";
			eventString += L" from=";
			if (cidFrom.iId == SpecialChatIds::CONSOLE)
				eventString += L"console";
			else
			{
				const auto* fromName = ToWChar(Players.GetActiveCharacterName(cidFrom.iId));
				if (!fromName)
					eventString += L"unknown";
				else
					eventString += fromName;
			}

			eventString += L" id=";
			eventString += std::to_wstring(cidFrom.iId);

			eventString += L" type=";
			if (cidTo.iId == SpecialChatIds::UNIVERSE)
				eventString += L"universe";
			else if (cidTo.iId == SpecialChatIds::GROUP)
			{
				eventString += L"group";
				eventString += L" grpidto=";
				eventString += std::to_wstring(Players.GetGroupID(cidFrom.iId));
			}
			else if (cidTo.iId == SpecialChatIds::SYSTEM)
				eventString += L"system";
			else if (cidTo.iId == SpecialChatIds::LOCAL)
				eventString += L"local";
			else
			{
				eventString += L"player";
				eventString += L" to=";

				if (cidTo.iId == SpecialChatIds::CONSOLE)
					eventString += L"console";
				else
				{
					const auto* toName = ToWChar(Players.GetActiveCharacterName(cidTo.iId));
					if (!toName)
						eventString += L"unknown";
					else
						eventString += toName;
				}

				eventString += L" idto=";
				eventString += std::to_wstring(cidTo.iId);
			}

			eventString += L" text=";
			eventString += buffer;
			ProcessEvent(eventString);

			// check if chat should be suppressed for in-built command prefixes
			if (buffer[0] == L'/' || buffer[0] == L'.')
			{
				if (FLHookConfig::c()->messages.echoCommands)
				{
					const std::wstring XML =
					    L"<TRA data=\"" + FLHookConfig::c()->messages.msgStyle.msgEchoStyle + L"\" mask=\"-1\"/><TEXT>" + XMLText(buffer) + L"</TEXT>";
					Hk::Message::FMsg(cidFrom.iId, XML);
				}

				if (config->messages.suppressInvalidCommands && !foundCommand)
				{
					return false;
				}
			}

			// Check if any other custom prefixes have been added
			if (!config->general.chatSuppressList.empty())
			{
				auto lcBuffer = ToLower(buffer);
				for (const auto& chat : config->general.chatSuppressList)
				{
					if (lcBuffer.rfind(chat, 0) == 0)
						return false;
				}
			}
		}
		CATCH_HOOK({})

		return true;
	}
bool OnConnect__Inner(ClientId client)
{
	TRY_HOOK
	{
		// If Id is too high due to disconnect buffer time then manually drop
		// the connection.
		if (client > MaxClientId)
		{
			AddLog(LogType::Normal, LogLevel::Warn, std::format("INFO: Blocking connect in {} due to invalid id, id={}", __FUNCTION__, client));
			CDPClientProxy* cdpClient = clientProxyArray[client - 1];
			if (!cdpClient)
				return false;
			cdpClient->Disconnect();
			return false;
		}

		// If this client is in the anti-F1 timeout then force the disconnect.
		if (ClientInfo[client].tmF1TimeDisconnect > Hk::Time::GetUnixMiliseconds())
		{
			// manual disconnect
			CDPClientProxy* cdpClient = clientProxyArray[client - 1];
			if (!cdpClient)
				return false;
			cdpClient->Disconnect();
			return false;
		}

		ClientInfo[client].iConnects++;
		ClearClientInfo(client);
	}
	CATCH_HOOK({})

	return true;
}

void OnConnect__InnerAfter(ClientId client)
{
	TRY_HOOK
	{
		// event
		std::wstring ip = Hk::Admin::GetPlayerIP(client);
		ProcessEvent(std::format(L"connect id={} ip={}", client, ip));
	}
	CATCH_HOOK({})
}

void Shutdown__InnerAfter()
{
	FLHookShutdown();
}

// The maximum number of players we can support is MaxClientId
// Add one to the maximum number to allow renames
const int g_MaxPlayers = MaxClientId + 1;

void Startup__Inner(const SStartupInfo& si)
{
	FLHookInit_Pre();

	// Startup the server with this number of players.
	char* address = (reinterpret_cast<char*>(hModServer) + ADDR_SRV_PLAYERDBMAXPLAYERSPATCH);
	char nop[] = {'\x90'};
	char movECX[] = {'\xB9'};
	WriteProcMem(address, movECX, sizeof(movECX));
	WriteProcMem(address + 1, &g_MaxPlayers, sizeof(g_MaxPlayers));
	WriteProcMem(address + 5, nop, sizeof(nop));

	StartupCache::Init();
}

void Startup__InnerAfter(const SStartupInfo& si)
{
	// Patch to set maximum number of players to connect. This is normally
	// less than MaxClientId
	char* address = (reinterpret_cast<char*>(hModServer) + ADDR_SRV_PLAYERDBMAXPLAYERS);
	WriteProcMem(address, reinterpret_cast<const void*>(&si.iMaxPlayers), sizeof(g_MaxPlayers));

	// read base market data from ini
	LoadBaseMarket();

	// Clean up any mail to chars that no longer exist
	MailManager::i()->CleanUpOldMail();

	StartupCache::Done();

	Console::ConInfo("FLHook Ready");

	CoreGlobals::i()->flhookReady = true;
}
}

namespace IServerImplHook
{
	bool __stdcall Startup(SStartupInfo const& si)
	{
		Startup__Inner(si);

		auto [retVal, skip] = CallPluginsBefore<bool>(HookedCall::IServerImpl__Startup, si);

		if (!skip)
		{
			CALL_SERVER_PREAMBLE
			{
				retVal = Server.Startup(si);
			}
			CALL_SERVER_POSTAMBLE(true, bool());
		}
		Startup__InnerAfter(si);

		CallPluginsAfter(HookedCall::IServerImpl__Startup, si);

		return retVal;
	}
} // namespace IServerImplHook

namespace IServerImplHook
{
	void __stdcall Shutdown()
	{
		AddLog(LogType::Normal, LogLevel::Debug, "Shutdown()");


		if (auto skip = CallPluginsBefore<void>(HookedCall::IServerImpl__Shutdown); 
			!skip)
		{
			CALL_SERVER_PREAMBLE
			{
				Server.Shutdown();
			}
			CALL_SERVER_POSTAMBLE(true, );
		}
		Shutdown__InnerAfter();
	}
} // namespace IServerImplHook

namespace IServerImplHook
{
	int __stdcall Update()
	{
		auto [retVal, skip] = CallPluginsBefore<int>(HookedCall::IServerImpl__Update);

		Update__Inner();

		if (!skip)
		{
			CALL_SERVER_PREAMBLE
			{
				retVal = Server.Update();
			}
			CALL_SERVER_POSTAMBLE(true, int());
		}

		CallPluginsAfter(HookedCall::IServerImpl__Update);

		return retVal;
	}
} // namespace IServerImplHook

namespace IServerImplHook
{
	void __stdcall DisConnect(ClientId client, EFLConnection conn)
	{
		AddLog(LogType::Normal,
		    LogLevel::Debug,
		    wstos(std::format(L"DisConnect(\n\tClientId client = {}\n\tEFLConnection conn = {}\n)", client, ToLogString(conn))));

		auto skip = CallPluginsBefore<void>(HookedCall::IServerImpl__DisConnect, client, conn);

		DisConnect__Inner(client, conn);

		if (!skip)
		{
			CALL_SERVER_PREAMBLE
			{
				Server.DisConnect(client, conn);
			}
			CALL_SERVER_POSTAMBLE(true, );
		}

		CallPluginsAfter(HookedCall::IServerImpl__DisConnect, client, conn);
	}
} // namespace IServerImplHook

namespace IServerImplHook
{
	void __stdcall OnConnect(ClientId client)
	{
		AddLog(LogType::Normal, LogLevel::Debug, wstos(std::format(L"OnConnect(\n\tClientId client = {}\n)", client)));

		auto skip = CallPluginsBefore<void>(HookedCall::IServerImpl__OnConnect, client);

		if (bool innerCheck = OnConnect__Inner(client); 
			!innerCheck)
			return;
		if (!skip)
		{
			CALL_SERVER_PREAMBLE
			{
				Server.OnConnect(client);
			}
			CALL_SERVER_POSTAMBLE(true, );
		}
		OnConnect__InnerAfter(client);

		CallPluginsAfter(HookedCall::IServerImpl__OnConnect, client);
	}
} // namespace IServerImplHook
namespace IServerImplHook
{
	void __stdcall SubmitChat(CHAT_ID cidFrom, ulong size, void const* rdlReader, CHAT_ID cidTo, int _genArg1)
	{
		AddLog(
		    LogType::Normal, LogLevel::Debug, std::format("SubmitChat(\n\tuint From = {}\n\tulong size = {}\n\tuint cidTo = {}", cidFrom.iId, size, cidTo.iId));

		auto skip = CallPluginsBefore<void>(HookedCall::IServerImpl__SubmitChat, cidFrom.iId, size, rdlReader, cidTo.iId, _genArg1);

		bool innerCheck = SubmitChat__Inner(cidFrom, size, rdlReader, cidTo, _genArg1);
		if (!innerCheck)
			return;
		chatData->inSubmitChat = true;
		if (!skip)
		{
			CALL_SERVER_PREAMBLE
			{
				Server.SubmitChat(cidFrom, size, rdlReader, cidTo, _genArg1);
			}
			CALL_SERVER_POSTAMBLE(true, );
		}
		chatData->inSubmitChat = false;

		CallPluginsAfter(HookedCall::IServerImpl__SubmitChat, cidFrom.iId, size, rdlReader, cidTo.iId, _genArg1);
	}
} // namespace IServerImplHook
void PluginManager::setupProps()
{
	setProps(HookedCall::IEngine__CShip__Init, true, false);
	setProps(HookedCall::IEngine__CShip__Destroy, true, false);
	setProps(HookedCall::IEngine__UpdateTime, true, true);
	setProps(HookedCall::IEngine__ElapseTime, true, true);
	setProps(HookedCall::IEngine__DockCall, true, false);
	setProps(HookedCall::IEngine__LaunchPosition, true, false);
	setProps(HookedCall::IEngine__ShipDestroyed, true, false);
	setProps(HookedCall::IEngine__BaseDestroyed, true, false);
	setProps(HookedCall::IEngine__GuidedHit, true, false);
	setProps(HookedCall::IEngine__AddDamageEntry, true, true);
	setProps(HookedCall::IEngine__DamageHit, true, false);
	setProps(HookedCall::IEngine__AllowPlayerDamage, true, false);
	setProps(HookedCall::IEngine__SendDeathMessage, true, false);
	setProps(HookedCall::FLHook__TimerCheckKick, true, false);
	setProps(HookedCall::FLHook__TimerNPCAndF1Check, true, false);
	setProps(HookedCall::FLHook__UserCommand__Process, true, false);
	setProps(HookedCall::FLHook__AdminCommand__Help, true, true);
	setProps(HookedCall::FLHook__AdminCommand__Process, true, false);
	setProps(HookedCall::FLHook__LoadSettings, true, true);
	setProps(HookedCall::FLHook__LoadCharacterSettings, true, true);
	setProps(HookedCall::FLHook__ClearClientInfo, true, true);
	setProps(HookedCall::FLHook__ProcessEvent, true, false);
	setProps(HookedCall::IChat__SendChat, true, false);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_COMMON_FIREWEAPON, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_COMMON_ACTIVATEEQUIP, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_COMMON_ACTIVATECRUISE, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_COMMON_ACTIVATETHRUSTERS, true, true);
	setProps(HookedCall::IClientImpl__CDPClientProxy__GetLinkSaturation, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SETSHIPARCH, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SETHULLSTATUS, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SETCOLLISIONGROUPS, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SETEQUIPMENT, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SETADDITEM, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SETSTARTROOM, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_CREATESOLAR, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_CREATESHIP, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_CREATELOOT, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_CREATEMINE, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_CREATEGUIDED, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_CREATECOUNTER, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_COMMON_UPDATEOBJECT, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_DESTROYOBJECT, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_ACTIVATEOBJECT, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_LAUNCH, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_REQUESTCREATESHIPRESP, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_USE_ITEM, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SETREPUTATION, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SENDCOMM, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SET_MISSION_MESSAGE, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SETMISSIONOBJECTIVES, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SETCASH, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_BURNFUSE, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_SCANNOTIFY, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_PLAYERLIST, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_PLAYERLIST_2, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_MISCOBJUPDATE_6, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_MISCOBJUPDATE_7, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_MISCOBJUPDATE, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_MISCOBJUPDATE_2, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_MISCOBJUPDATE_3, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_MISCOBJUPDATE_4, true, true);
	setProps(HookedCall::IClientImpl__Send_FLPACKET_SERVER_MISCOBJUPDATE_5, true, true);
	setProps(HookedCall::IServerImpl__FireWeapon, true, true);
	setProps(HookedCall::IServerImpl__ActivateEquip, true, true);
	setProps(HookedCall::IServerImpl__ActivateCruise, true, true);
	setProps(HookedCall::IServerImpl__ActivateThrusters, true, true);
	setProps(HookedCall::IServerImpl__SetTarget, true, true);
	setProps(HookedCall::IServerImpl__TractorObjects, true, true);
	setProps(HookedCall::IServerImpl__GoTradelane, true, true);
	setProps(HookedCall::IServerImpl__StopTradelane, true, true);
	setProps(HookedCall::IServerImpl__JettisonCargo, true, true);
	setProps(HookedCall::IServerImpl__Startup, true, true);
	setProps(HookedCall::IServerImpl__Shutdown, true, false);
	setProps(HookedCall::IServerImpl__Update, true, true);
	setProps(HookedCall::IServerImpl__DisConnect, true, true);
	setProps(HookedCall::IServerImpl__OnConnect, true, true);
	setProps(HookedCall::IServerImpl__Login, true, true);
	setProps(HookedCall::IServerImpl__CharacterInfoReq, true, true);
	setProps(HookedCall::IServerImpl__CharacterSelect, true, true);
	setProps(HookedCall::IServerImpl__CreateNewCharacter, true, true);
	setProps(HookedCall::IServerImpl__DestroyCharacter, true, true);
	setProps(HookedCall::IServerImpl__ReqShipArch, true, true);
	setProps(HookedCall::IServerImpl__ReqHullStatus, true, true);
	setProps(HookedCall::IServerImpl__ReqCollisionGroups, true, true);
	setProps(HookedCall::IServerImpl__ReqEquipment, true, true);
	setProps(HookedCall::IServerImpl__ReqAddItem, true, true);
	setProps(HookedCall::IServerImpl__ReqRemoveItem, true, true);
	setProps(HookedCall::IServerImpl__ReqModifyItem, true, true);
	setProps(HookedCall::IServerImpl__ReqSetCash, true, true);
	setProps(HookedCall::IServerImpl__ReqChangeCash, true, true);
	setProps(HookedCall::IServerImpl__BaseEnter, true, true);
	setProps(HookedCall::IServerImpl__BaseExit, true, true);
	setProps(HookedCall::IServerImpl__LocationEnter, true, true);
	setProps(HookedCall::IServerImpl__LocationExit, true, true);
	setProps(HookedCall::IServerImpl__BaseInfoRequest, true, true);
	setProps(HookedCall::IServerImpl__LocationInfoRequest, true, true);
	setProps(HookedCall::IServerImpl__GFObjSelect, true, true);
	setProps(HookedCall::IServerImpl__GFGoodVaporized, true, true);
	setProps(HookedCall::IServerImpl__MissionResponse, true, true);
	setProps(HookedCall::IServerImpl__TradeResponse, true, true);
	setProps(HookedCall::IServerImpl__GFGoodBuy, true, true);
	setProps(HookedCall::IServerImpl__GFGoodSell, true, true);
	setProps(HookedCall::IServerImpl__SystemSwitchOutComplete, true, true);
	setProps(HookedCall::IServerImpl__PlayerLaunch, true, true);
	setProps(HookedCall::IServerImpl__LaunchComplete, true, true);
	setProps(HookedCall::IServerImpl__JumpInComplete, true, true);
	setProps(HookedCall::IServerImpl__Hail, true, true);
	setProps(HookedCall::IServerImpl__SPObjUpdate, true, true);
	setProps(HookedCall::IServerImpl__SPMunitionCollision, true, true);
	setProps(HookedCall::IServerImpl__SPObjCollision, true, true);
	setProps(HookedCall::IServerImpl__SPRequestUseItem, true, true);
	setProps(HookedCall::IServerImpl__SPRequestInvincibility, true, true);
	setProps(HookedCall::IServerImpl__RequestEvent, true, true);
	setProps(HookedCall::IServerImpl__RequestCancel, true, true);
	setProps(HookedCall::IServerImpl__MineAsteroid, true, true);
	setProps(HookedCall::IServerImpl__RequestCreateShip, true, true);
	setProps(HookedCall::IServerImpl__SPScanCargo, true, true);
	setProps(HookedCall::IServerImpl__SetManeuver, true, true);
	setProps(HookedCall::IServerImpl__InterfaceItemUsed, true, true);
	setProps(HookedCall::IServerImpl__AbortMission, true, true);
	setProps(HookedCall::IServerImpl__SetWeaponGroup, true, true);
	setProps(HookedCall::IServerImpl__SetVisitedState, true, true);
	setProps(HookedCall::IServerImpl__RequestBestPath, true, true);
	setProps(HookedCall::IServerImpl__RequestPlayerStats, true, true);
	setProps(HookedCall::IServerImpl__PopupDialog, true, true);
	setProps(HookedCall::IServerImpl__RequestGroupPositions, true, true);
	setProps(HookedCall::IServerImpl__SetInterfaceState, true, true);
	setProps(HookedCall::IServerImpl__RequestRankLevel, true, true);
	setProps(HookedCall::IServerImpl__InitiateTrade, true, true);
	setProps(HookedCall::IServerImpl__TerminateTrade, true, true);
	setProps(HookedCall::IServerImpl__AcceptTrade, true, true);
	setProps(HookedCall::IServerImpl__SetTradeMoney, true, true);
	setProps(HookedCall::IServerImpl__AddTradeEquip, true, true);
	setProps(HookedCall::IServerImpl__DelTradeEquip, true, true);
	setProps(HookedCall::IServerImpl__RequestTrade, true, true);
	setProps(HookedCall::IServerImpl__StopTradeRequest, true, true);
	setProps(HookedCall::IServerImpl__SubmitChat, true, true);
}