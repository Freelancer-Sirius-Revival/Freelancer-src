// Decomp port: the parts of HkClientServerInterface.cpp the pilot needs. The server's start-up,
// shutdown, update, connect and chat reach these functions through the decomp's plugin hooks
// (port/DecompHost.cpp) instead of patched vtable slots.

#include "Global.hpp"
#include "DecompApi.hpp"
#include "Features/Mail.hpp"
#include "RemoteClient/RemoteClient.h"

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
						// Decomp port: an error in one timer does not stop the others.
						TRY_HOOK
						{
							timer.func();
						}
						CATCH_HOOK({ Console::ConErr(std::format("A timer of the plugin {} failed.", plugin->name)); })
					}
				}
			}
		}

		auto globals = CoreGlobals::i();
		globals->serverLoadInMs = DecompApi::Server().GetFrameTime();
		globals->playerCount = 0;
		for (uint client = DecompApi::Server().NextPlayer(0); client; client = DecompApi::Server().NextPlayer(client))
			globals->playerCount++;
	}

	CInGame g_Admin;
	const std::unique_ptr<SubmitData> chatData = std::make_unique<SubmitData>();

	// Decomp port: text is the line's plain text, which the server decodes (null for a group control
	// or a payload that is not whole display list records).
	bool SubmitChat__Inner(CHAT_ID cidFrom, const wchar_t* text, CHAT_ID& cidTo)
	{
		TRY_HOOK
		{
			const auto* config = FLHookConfig::i();

			// Group join/leave commands are not parsed
			if (cidTo.ID == SpecialChatIds::GROUP_EVENT)
				return true;

			// Anything outside normal bounds is aborted to prevent crashes
			if (cidTo.ID > SpecialChatIds::GROUP_EVENT || cidTo.ID > SpecialChatIds::PLAYER_MAX && cidTo.ID < SpecialChatIds::SPECIAL_BASE)
				return false;

			// A payload the server does not decode is passed on untouched.
			if (text == nullptr)
				return true;

			const GameClientID fromId = (GameClientID)cidFrom.ID;
			if (fromId == NO_CLIENT_ID)
			{
				chatData->characterName = L"CONSOLE";
			}
			else if (Hk::Client::IsValidClientID(fromId))
			{
				const auto name = Hk::Client::GetCharacterNameByID(fromId);
				chatData->characterName = name.has_error() ? L"" : name.value();
			}
			else
			{
				chatData->characterName = L"";
			}

			const std::wstring buffer = text;

			// Decomp port: an empty line has no first character to test.
			if (buffer.empty())
				return true;

			// if this is a message in system chat then convert it to local unless
			// explicitly overriden by the player using /s.
			if (config->messages.defaultLocalChat && cidTo.ID == SpecialChatIds::SYSTEM)
			{
				cidTo.ID = SpecialChatIds::LOCAL;
			}

			// fix flserver commands and change chat to id so that event logging is accurate.
			bool foundCommand = false;
			if (buffer[0] == '/')
			{
				if (UserCmd_Process(fromId, buffer))
				{
					if (FLHookConfig::c()->messages.echoCommands)
					{
						const std::wstring xml =
						    L"<TRA data=\"" + FLHookConfig::c()->messages.msgStyle.msgEchoStyle + L"\" mask=\"-1\"/><TEXT>" + XMLText(buffer) + L"</TEXT>";
						Hk::Message::FMsg(fromId, xml);
					}

					return false;
				}

				// Decomp port: the line "/" has no third character.
				if (buffer.length() == 2 || (buffer.length() > 2 && buffer[2] == ' '))
				{
					if (buffer[1] == 'g')
					{
						foundCommand = true;
						cidTo.ID = SpecialChatIds::GROUP;
					}
					else if (buffer[1] == 's')
					{
						foundCommand = true;
						cidTo.ID = SpecialChatIds::SYSTEM;
					}
					else if (buffer[1] == 'l')
					{
						foundCommand = true;
						cidTo.ID = SpecialChatIds::LOCAL;
					}
				}

				// Decomp port: the server's own commands (invite, join, teleport, ...) are not invalid.
				if (!foundCommand && DecompApi::IsServerChatCommand(buffer.c_str() + 1))
					foundCommand = true;
			}
			else if (buffer[0] == '.')
			{
				const CAccount* acc = Players.FindAccountFromClientID(fromId);
				std::wstring accDirname = Hk::Client::GetAccountDirName(acc);
				std::string adminFile = CoreGlobals::c()->accPath + wstos(accDirname) + "\\flhookadmin.ini";
				WIN32_FIND_DATA fd;
				// Decomp port: without an account folder the path would name a file for all accounts.
				HANDLE hFind = accDirname.empty() ? INVALID_HANDLE_VALUE : FindFirstFile(adminFile.c_str(), &fd);
				if (hFind != INVALID_HANDLE_VALUE)
				{
					if (FLHookConfig::c()->messages.echoCommands)
					{
						const std::wstring XML =
						    L"<TRA data=\"" + FLHookConfig::c()->messages.msgStyle.msgEchoStyle + L"\" mask=\"-1\"/><TEXT>" + XMLText(buffer) + L"</TEXT>";
						Hk::Message::FMsg(fromId, XML);
					}

					FindClose(hFind);
					g_Admin.ReadRights(adminFile);
					g_Admin.client = fromId;
					g_Admin.wscAdminName = chatData->characterName;
					g_Admin.ExecuteCommandString(buffer.data() + 1);
					return false;
				}
			}

			std::wstring eventString;
			eventString.reserve(256);
			eventString = L"chat";
			eventString += L" from=";
			if (cidFrom.ID == SpecialChatIds::CONSOLE)
				eventString += L"console";
			else
			{
				const auto* fromName = ToWChar(Players.GetActiveCharacterName(fromId));
				if (!fromName)
					eventString += L"unknown";
				else
					eventString += fromName;
			}

			eventString += L" id=";
			eventString += std::to_wstring((uint)fromId);

			eventString += L" type=";
			if (cidTo.ID == SpecialChatIds::UNIVERSE)
				eventString += L"universe";
			else if (cidTo.ID == SpecialChatIds::GROUP)
			{
				eventString += L"group";
				eventString += L" grpidto=";
				eventString += std::to_wstring((uint)Players.GetGroupID(fromId));
			}
			else if (cidTo.ID == SpecialChatIds::SYSTEM)
				eventString += L"system";
			else if (cidTo.ID == SpecialChatIds::LOCAL)
				eventString += L"local";
			else
			{
				eventString += L"player";
				eventString += L" to=";

				if (cidTo.ID == SpecialChatIds::CONSOLE)
					eventString += L"console";
				else
				{
					const auto* toName = ToWChar(Players.GetActiveCharacterName((GameClientID)cidTo.ID));
					if (!toName)
						eventString += L"unknown";
					else
						eventString += toName;
				}

				eventString += L" idto=";
				eventString += std::to_wstring(cidTo.ID);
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
					Hk::Message::FMsg(fromId, XML);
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
			ForceClientLogout(client);
			return false;
		}

		// Decomp port: the server gives a client id to a new connection only after the delayed logout
		// of its last player (HkIEngineDisconnect.cpp), so no newcomer has to be refused here.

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

// Decomp port: the player-slot patches of the original start-up are gone; the server sizes its
// player list itself.
void Startup__Inner()
{
	FLHookInit_Pre();

	// Decomp port: the settings the server shares with FLHook, while the server may still take them.
	HookRehashed();
}

void Startup__InnerAfter()
{
	// Clean up any mail to chars that no longer exist
	MailManager::i()->CleanUpOldMail();

	Console::ConInfo("FLHook Ready");
	Console::ConInfo("This port of FLHook exists only for feature parity, and no further work on FLHook is planned. "
	                 "For new server extensions use a framework that is better integrated into the open-source game.");
	Console::ConInfo("Type help for the list of admin commands.");

	CoreGlobals::i()->flhookReady = true;
}
}

// Decomp port: FLHook's wrappers of the server functions, as the hook functions of the decomp's
// plugin interface. The server runs its own function between the BEFORE and AFTER hooks; a
// SKIP of a BEFORE hook stands for FLHook's not calling the original.
namespace IServerImplHook
{
	void Startup_Before()
	{
		Startup__Inner();
	}

	void Startup_After(bool result)
	{
		Startup__InnerAfter();
	}
} // namespace IServerImplHook

namespace IServerImplHook
{
	void Shutdown_Before()
	{
		AddLog(LogType::Normal, LogLevel::Debug, "Shutdown()");

		CallPluginsBefore<void>(HookedCall::IServerImpl__Shutdown);
	}

	void Shutdown_After()
	{
		Shutdown__InnerAfter();
	}
} // namespace IServerImplHook

namespace IServerImplHook
{
	void Update_Before()
	{
		CallPluginsBefore<int>(HookedCall::IServerImpl__Update);

		Update__Inner();
	}

	void Update_After()
	{
		CallPluginsAfter(HookedCall::IServerImpl__Update);
	}
} // namespace IServerImplHook

namespace IServerImplHook
{
	// The connects whose BEFORE step stopped FLHook's own handling; the AFTER step skips them.
	std::set<GameClientID> g_RefusedConnects;

	void OnConnect_Before(ClientId client)
	{
		AddLog(LogType::Normal, LogLevel::Debug, wstos(std::format(L"OnConnect(\n\tClientId client = {}\n)", client)));

		CallPluginsBefore<void>(HookedCall::IServerImpl__OnConnect, client);

		if (bool innerCheck = OnConnect__Inner(client);
			!innerCheck)
			g_RefusedConnects.insert(client);
	}

	void OnConnect_After(ClientId client)
	{
		if (g_RefusedConnects.erase(client) != 0)
			return;
		OnConnect__InnerAfter(client);

		CallPluginsAfter(HookedCall::IServerImpl__OnConnect, client);
	}
} // namespace IServerImplHook

namespace IServerImplHook
{
	// The chat lines in progress, innermost last (a hook may submit a line inside another).
	struct ChatLine
	{
		const DecompServerSubmitChatArgs* args;
		bool passedThrough;
		bool consumed;
		bool wasInSubmitChat;
	};
	std::vector<ChatLine> g_ChatLines;

	bool SubmitChat_Before(DecompServerSubmitChatArgs& args)
	{
		ChatLine line = {&args, false, false, chatData->inSubmitChat};

		// A line FLHook itself sends past its own hook, as it called the original function.
		if (DecompApi::IsSubmittingPastFlhook())
		{
			line.passedThrough = true;
			g_ChatLines.push_back(line);
			return false;
		}

		uint from = args.Sender;
		ulong size = args.DataSize;
		const void* rdlReader = args.Data;
		uint to = args.Target;
		int systemId = args.SystemID;

		AddLog(LogType::Normal, LogLevel::Debug, std::format("SubmitChat(\n\tuint From = {}\n\tulong size = {}\n\tuint cidTo = {}", from, size, to));

		auto skip = CallPluginsBefore<void>(HookedCall::IServerImpl__SubmitChat, from, size, rdlReader, to, systemId);

		CHAT_ID cidFrom(from);
		CHAT_ID cidTo(to);
		bool innerCheck = SubmitChat__Inner(cidFrom, args.Text, cidTo);
		args.Target = cidTo.ID;
		if (!innerCheck)
		{
			// FLHook handled the line itself: no original and no AFTER hooks of its plugins.
			line.consumed = true;
			g_ChatLines.push_back(line);
			return true;
		}
		g_ChatLines.push_back(line);
		chatData->inSubmitChat = !skip;
		return skip;
	}

	void SubmitChat_After(const DecompServerSubmitChatArgs& args)
	{
		if (g_ChatLines.empty() || g_ChatLines.back().args != &args)
			return;
		const ChatLine line = g_ChatLines.back();
		g_ChatLines.pop_back();
		chatData->inSubmitChat = line.wasInSubmitChat;
		if (line.passedThrough || line.consumed)
			return;

		uint from = args.Sender;
		ulong size = args.DataSize;
		const void* rdlReader = args.Data;
		uint to = args.Target;
		int systemId = args.SystemID;
		CallPluginsAfter(HookedCall::IServerImpl__SubmitChat, from, size, rdlReader, to, systemId);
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