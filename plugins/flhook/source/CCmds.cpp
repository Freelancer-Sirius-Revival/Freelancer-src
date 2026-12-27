#include "Global.hpp"
#include "DecompApi.hpp"

#define RIGHT_CHECK(a)               \
	if (!(this->rights & a))         \
	{                                \
		Print("ERR No permission"); \
		return;                      \
	}
#define RIGHT_CHECK_SUPERADMIN()             \
	if (!(this->rights == RIGHT_SUPERADMIN)) \
	{                                        \
		Print("ERR No permission");         \
		return;                              \
	}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdGetCash(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_CASH);

	const auto res = Hk::Player::GetCash(player);
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print(std::format("cash={}\nOK\n", res.value()));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdSetCash(const std::variant<GameClientID, std::wstring>& player, uint iAmount)
{
	RIGHT_CHECK(RIGHT_CASH);

	const auto res = Hk::Player::GetCash(player);
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	if (const auto adjusted = Hk::Player::AdjustCash(player, iAmount - res.value()); adjusted.has_error())
	{
		PrintError(adjusted.error());
		return;
	}
	CmdGetCash(player);
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdAddCash(const std::variant<GameClientID, std::wstring>& player, uint amount)
{
	RIGHT_CHECK(RIGHT_CASH);

	if (const auto res = Hk::Player::AddCash(player, amount); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	CmdGetCash(player);
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdKick(const std::variant<GameClientID, std::wstring>& player, const std::wstring& reason)
{
	RIGHT_CHECK(RIGHT_KICKBAN);

	if (const auto res = Hk::Player::KickReason(player, reason); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdBan(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_KICKBAN);

	if (const auto res = Hk::Player::Ban(player, true); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("Player banned");
	CmdKick(player, L"Player banned");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdTempBan(const std::variant<GameClientID, std::wstring>& player, uint duration)
{
	RIGHT_CHECK(RIGHT_KICKBAN);

	if (!FLHookConfig::i()->general.tempBansEnabled)
	{
		Print("TempBan disabled");
		return;
	}

	if (const auto res = Hk::Player::TempBan(player, duration); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	// Decomp port: TempBan has ended the session already, so there is nobody left to kick.
	Print("Player tempbanned");
	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdUnban(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_KICKBAN);

	if (const auto res = Hk::Player::Ban(player, false); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdGetClientID(const std::wstring& player)
{
	RIGHT_CHECK(RIGHT_OTHER);

	auto client = Hk::Client::GetClientIdFromCharName(player);
	if (client.has_error())
	{
		PrintError(client.error());
		return;
	}

	Print(std::format("clientid={}\nOK\n", client.value()));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdKill(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_BEAMKILL);

	if (const auto res = Hk::Player::Kill(player); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdResetRep(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_REPUTATION);

	if (const auto res = Hk::Player::ResetRep(player); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdSetRep(const std::variant<GameClientID, std::wstring>& player, const std::wstring& repGroup, float value)
{
	RIGHT_CHECK(RIGHT_REPUTATION);

	if (const auto res = Hk::Player::SetRep(player, repGroup, value); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdGetRep(const std::variant<GameClientID, std::wstring>& player, const std::wstring& repGroup)
{
	RIGHT_CHECK(RIGHT_REPUTATION);

	const auto res = Hk::Player::GetRep(player, repGroup);
	if ( res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print(std::format("feelings={}", res.value()));
	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdMsg(const std::variant<GameClientID, std::wstring>& player, const std::wstring& text)
{
	RIGHT_CHECK(RIGHT_MSG);

	if (const auto res = Hk::Message::Msg(player, text); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdMsgS(const std::wstring& system, const std::wstring& text)
{
	RIGHT_CHECK(RIGHT_MSG);

	if (const auto res = Hk::Message::MsgS(system, text); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdMsgU(const std::wstring& text)
{
	RIGHT_CHECK(RIGHT_MSG);

	if (const auto res = Hk::Message::MsgU(text); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdFMsg(const std::variant<GameClientID, std::wstring>& player, const std::wstring& xml)
{
	RIGHT_CHECK(RIGHT_MSG);

	if (const auto res = Hk::Message::FMsg(player, xml); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdFMsgS(const std::wstring& system, const std::wstring& xml)
{
	RIGHT_CHECK(RIGHT_MSG);

	StarSystemID systemId;
	pub::GetSystemID(systemId, wstos(system).c_str());
	if (systemId == NO_SYSTEM_ID)
	{
		Print("Invalid System");
		return;
	}

	if (const auto res = Hk::Message::FMsgS(systemId, xml); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdFMsgU(const std::wstring& xml)
{
	RIGHT_CHECK(RIGHT_MSG);

	if (const auto res = Hk::Message::FMsgU(xml); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdEnumCargo(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_CARGO);

	int holdSize = 0;
	auto cargo = Hk::Player::EnumCargo(player, holdSize);
	if (cargo.has_error())
	{
		PrintError(cargo.error());
		return;
	}

	Print(std::format("remainingholdsize={}", holdSize));
	for (auto& item : cargo.value())
	{
		if (!item.bMounted)
			Print(std::format("id={} archid={} count={} mission={}", item.iId, (uint)item.iArchId, item.iCount, item.bMission ? 1 : 0));
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdRemoveCargo(const std::variant<GameClientID, std::wstring>& player, ushort id, uint count)
{
	RIGHT_CHECK(RIGHT_CARGO);

	if (const auto res = Hk::Player::RemoveCargo(player, id, count); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdAddCargo(const std::variant<GameClientID, std::wstring>& player, const std::wstring& good, uint count, bool mission)
{
	RIGHT_CHECK(RIGHT_CARGO);

	if (const auto res = Hk::Player::AddCargo(player, good, count, mission); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdRename(const std::variant<GameClientID, std::wstring>& player, const std::wstring& newName)
{
	RIGHT_CHECK(RIGHT_CHARACTERS);

	if (const auto res = Hk::Player::Rename(player, newName, false); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdDeleteChar(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_CHARACTERS);

	if (const auto res = Hk::Player::Rename(player, L"", true); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdReadCharFile(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_CHARACTERS);

	const auto res = Hk::Player::ReadCharFile(player); 
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	for (const auto& line : res.value())
	{
		Print(wstos(line));
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdWriteCharFile(const std::variant<GameClientID, std::wstring>& player, const std::wstring& data)
{
	RIGHT_CHECK(RIGHT_CHARACTERS);

	if (const auto res = Hk::Player::WriteCharFile(player, data); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::PrintPlayerInfo(PlayerInfo& pi)
{
	RIGHT_CHECK(RIGHT_OTHER);

	Print(wstos(std::format(L"charname={} clientid={} ip={} host={} ping={} base={} system={}", pi.character, pi.client,
	    pi.wscIP, pi.wscHostname, pi.connectionInfo.dwRoundTripLatencyMS, pi.wscBase, pi.wscSystem)));
}

void CCmds::CmdGetPlayerInfo(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_OTHER);

	const auto res = Hk::Admin::GetPlayerInfo(player, false);
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	auto info = res.value();
	PrintPlayerInfo(info);
}

void CCmds::CmdGetPlayers()
{
	RIGHT_CHECK(RIGHT_OTHER);

	for (auto& p : Hk::Admin::GetPlayers())
		PrintPlayerInfo(p);

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::XPrintPlayerInfo(const PlayerInfo& pi)
{
	RIGHT_CHECK(RIGHT_OTHER);

	Print(wstos(std::format(L"Name: {}, Id: {}, IP: {}, Host: {}, Ping: {}, Base: {}, System: {}\n", pi.character, pi.client,
	    pi.wscIP, pi.wscHostname, pi.connectionInfo.dwRoundTripLatencyMS, pi.wscBase, pi.wscSystem)));
}

void CCmds::CmdXGetPlayerInfo(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_OTHER);

	const auto res = Hk::Admin::GetPlayerInfo(player, false);
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	XPrintPlayerInfo(res.value());
}

void CCmds::CmdXGetPlayers()
{
	RIGHT_CHECK(RIGHT_OTHER);

	for (const auto& p : Hk::Admin::GetPlayers())
		XPrintPlayerInfo(p);

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdGetPlayerIds()
{
	RIGHT_CHECK(RIGHT_OTHER);

	for (auto& p : Hk::Admin::GetPlayers())
	{
		Print(std::format("{} = {} | ", wstos(p.character), p.client));
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdGetAccountDirName(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_OTHER);

	const auto acc = Hk::Client::GetAccountByCharName(std::get<std::wstring>(player));
	if (acc.has_error())
	{
		PrintError(acc.error());
		return;
	}

	auto dir = Hk::Client::GetAccountDirName(acc.value());

	Print(std::format("dirname={}\nOK", wstos(dir)));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdGetCharFileName(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_OTHER);

	const auto res = Hk::Client::GetCharFileName(player);
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print(std::format("filename={}", wstos(res.value())));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdIsOnServer(const std::wstring& player)
{
	RIGHT_CHECK(RIGHT_OTHER);

	const auto res = Hk::Client::GetAccountByCharName(player);
	if ( res.has_error())
	{
		PrintError(res.error());
		return;
	}

	const auto id = Hk::Client::GetClientIdFromAccount(res.value());
	if (id.has_error())
		Print("onserver=no\nOK\n");
	else
		Print("onserver=yes\nOK\n");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdMoneyFixList()
{
	RIGHT_CHECK(RIGHT_OTHER);

	PlayerData* playerDb = nullptr;
	while ((playerDb = Players.TraverseActive(playerDb)))
	{
		ClientId client = playerDb->ClientID;

		if (ClientInfo[client].lstMoneyFix.size())
			Print(std::format("id={}", client));
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdServerInfo()
{
	RIGHT_CHECK(RIGHT_OTHER);

	// calculate uptime
	FILETIME ftCreation;
	FILETIME ft;
	GetProcessTimes(GetCurrentProcess(), &ftCreation, &ft, &ft, &ft);
	SYSTEMTIME st;
	GetSystemTime(&st);
	FILETIME ftNow;
	SystemTimeToFileTime(&st, &ftNow);
	int64 iTimeCreation = (((int64)ftCreation.dwHighDateTime) << 32) + ftCreation.dwLowDateTime;
	int64 iTimeNow = (((int64)ftNow.dwHighDateTime) << 32) + ftNow.dwLowDateTime;

	auto iUptime = static_cast<uint>((iTimeNow - iTimeCreation) / 10000000);
	uint iDays = (iUptime / (60 * 60 * 24));
	iUptime %= (60 * 60 * 24);
	uint iHours = (iUptime / (60 * 60));
	iUptime %= (60 * 60);
	uint iMinutes = (iUptime / 60);
	iUptime %= 60;
	uint iSeconds = iUptime;
	std::string time = std::format("{}:{}:{}:{}", iDays, iHours, iMinutes, iSeconds);

	// print
	Print(std::format(
	    "serverload={} npcspawn={} uptime={}\nOK\n", CoreGlobals::c()->serverLoadInMs, CoreGlobals::c()->disableNpcs ? "disabled" : "enabled", time));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdGetGroupMembers(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_OTHER);

	const auto res = Hk::Player::GetGroupMembers(player);
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print(std::format("groupsize={}", res.value().size()));
	for (auto& m : res.value())
		Print(std::format("id={} charname={}", m.client, wstos(m.character)));
	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdSaveChar(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_OTHER);

	if (const auto res = Hk::Player::SaveChar(player); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdGetReservedSlot(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK(RIGHT_SETTINGS);

	const auto res = Hk::Player::GetReservedSlot(player); 
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print(std::format("reservedslot={}\nOK\n", res.value() ? "yes" : "no"));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdSetReservedSlot(const std::variant<GameClientID, std::wstring>& player, int reservedSlot)
{
	RIGHT_CHECK(RIGHT_SETTINGS);

	if (const auto res = Hk::Player::SetReservedSlot(player, reservedSlot ? true : false); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdSetAdmin(const std::variant<GameClientID, std::wstring>& player, const std::wstring& playerRights)
{
	RIGHT_CHECK_SUPERADMIN();

	if (const auto res = Hk::Admin::SetAdmin(player, playerRights); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdGetAdmin(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK_SUPERADMIN();

	const auto res = Hk::Admin::GetAdmin(player);
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print(std::format("rights={}\nOK\n", wstos(res.value())));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdDelAdmin(const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK_SUPERADMIN();

	if (const auto res = Hk::Admin::DelAdmin(player); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdLoadPlugins()
{
	RIGHT_CHECK(RIGHT_PLUGINS);

	PluginManager::i()->loadAll(false, this);
	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdLoadPlugin(const std::wstring& wscPlugin)
{
	RIGHT_CHECK(RIGHT_PLUGINS);

	PluginManager::i()->load(wscPlugin, this, false);
	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdReloadPlugin(const std::wstring& wscPlugin)
{
	RIGHT_CHECK(RIGHT_PLUGINS);

	const auto unloadedPlugin = PluginManager::i()->unload(wstos(wscPlugin));
	if (unloadedPlugin.has_error())
	{
		PrintError(unloadedPlugin.error());
		return;
	}

	PluginManager::i()->load(unloadedPlugin.value(), this, false);
	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdListPlugins()
{
	RIGHT_CHECK(RIGHT_PLUGINS);

	for (const auto& data : PluginManager::ir())
		Print(std::format("{} ({}) - {}", data->name, data->shortName, !data->paused ? "running" : "paused"));

	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::CmdUnloadPlugin(const std::wstring& wscPlugin)
{
	RIGHT_CHECK(RIGHT_PLUGINS);

	if (const auto res = PluginManager::i()->unload(wstos(wscPlugin)); res.has_error())
	{
		PrintError(res.error());
		return;
	}

	Print("OK");
}

void CCmds::CmdShutdown()
{
	RIGHT_CHECK_SUPERADMIN();

	Print("Shutting down Server");

	// Kick everyone first and force a save
	// Decomp port: by client id, since a kick empties the player's slot at once.
	for (uint number = DecompApi::Server().NextPlayer(0); number; number = DecompApi::Server().NextPlayer(number))
	{
		ClientId client = (GameClientID)number;
		Hk::Player::SaveChar(client);
		Hk::Player::Kick(client);
	}

	PostMessageA(GetFLServerHwnd(), WM_CLOSE, 0, 0);
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** Chase a player. Only works in system as you'd need a client hook to do across system */
void CCmds::CmdChase(std::wstring adminName, const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK_SUPERADMIN();

	const auto admin = Hk::Admin::GetPlayerInfo(adminName, false);

	if (admin.has_error())
	{
		PrintError(admin.error());
		return;
	}

	const auto target = Hk::Admin::GetPlayerInfo(player, false);
	if (target.has_error() || target.value().ship == NO_OBJECT_ID)
	{
		Print("ERR Player not found or not in space.");
		return;
	}

	if (target.value().iSystem != admin.value().iSystem)
	{
		Print("ERR Player must be in the same system as you.");
		return;
	}

	Vector pos;
	Matrix ornt;
	pub::SpaceObj::GetLocation(target.value().ship, pos, ornt);
	pos.y += 100;

	Hk::Player::RelocateClient(admin.value().client, pos, ornt);

	return;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** Beam admin to a base. Works across systems but needs improvement of the path
 * selection algorithm */
void CCmds::CmdBeam(const std::variant<GameClientID, std::wstring>& player, const std::wstring& targetBaseName)
{
	RIGHT_CHECK(RIGHT_BEAMKILL);

	try
	{
		if (Trim(targetBaseName).empty())
		{
			PrintError(Error::InvalidBaseName);
			return;
		}

		const auto base = Hk::Solar::GetBaseByWildcard(targetBaseName);
		if (base.has_error())
		{
			PrintError(base.error());
			return;
		}

		const auto res = Hk::Player::Beam(player, base.value()->GetID());
		if (res.has_error())
		{
			PrintError(res.error());
		}
	}
	catch (...)
	{ // exeption, kick player
		Hk::Player::Kick(player);
		Print("ERR exception occured, player kicked");
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** Pull a player to you. Only works in system as you'd need a client hook to move their system **/
void CCmds::CmdPull(std::wstring adminName, const std::variant<GameClientID, std::wstring>& player)
{
	RIGHT_CHECK_SUPERADMIN();

	if (const auto res = Hk::Admin::GetPlayerInfo(adminName, false);
		res.has_error())
	{
		PrintError(res.error());
		return;
	}

	const auto target = Hk::Admin::GetPlayerInfo(player, false);
	if (target.has_error() || target.value().ship == NO_OBJECT_ID)
	{
		Print("ERR Player not found or not in space");
		return;
	}

	Vector pos;
	Matrix ornt;
	pub::SpaceObj::GetLocation(target.value().ship, pos, ornt);
	pos.y += 400;

	Print(std::format("Jump to system={} x={:.2f} y={:.2f} z={:.2f}", wstos(target.value().wscSystem), pos.x, pos.y, pos.z));
	return;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** Move to location */
void CCmds::CmdMove(std::wstring adminName, float x, float y, float z)
{
	RIGHT_CHECK_SUPERADMIN();

	const auto res = Hk::Admin::GetPlayerInfo(adminName, false);
	if (res.has_error())
	{
		PrintError(res.error());
		return;
	}

	if (res.value().ship == NO_OBJECT_ID)
	{
		PrintError(Error::PlayerNotInSpace);
		return;
	}

	Vector pos;
	Matrix rot;
	pub::SpaceObj::GetLocation(res.value().ship, pos, rot);
	pos.x = x;
	pos.y = y;
	pos.z = z;
	Print(std::format("Moving to {:.2f} {:.2f} {:.2f}", pos.x, pos.y, pos.z));
	Hk::Player::RelocateClient(res.value().client, pos, rot);
	return;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** Decomp port: reads FLHook.json again. The documentation of the right "settings" names this command. */
void CCmds::CmdRehash()
{
	RIGHT_CHECK(RIGHT_SETTINGS);

	LoadSettings();
	HookRehashed();
	CallPluginsAfter(HookedCall::FLHook__LoadSettings);
	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

// Decomp port: the list of the command help.
namespace
{
	struct AdminCommand
	{
		CCMDS_RIGHTS right;
		std::string_view usage;
		std::string_view description;
		bool inGameOnly = false; // needs the character of the admin
	};

	// The commands of ExecuteCommandString, by right.
	constexpr AdminCommand ADMIN_COMMANDS[] = {
		{RIGHT_OTHER, "getplayers", "Lists the players with client id, address, ping, base and system."},
		{RIGHT_OTHER, "getplayerinfo <player>", "The same for one player."},
		{RIGHT_OTHER, "xgetplayers", "Like getplayers, in another layout."},
		{RIGHT_OTHER, "xgetplayerinfo <player>", "Like getplayerinfo, in another layout."},
		{RIGHT_OTHER, "getplayerids", "Lists the names and client ids of the players."},
		{RIGHT_OTHER, "getclientid <player>", "Shows the client id of a player."},
		{RIGHT_OTHER, "isonserver <player>", "Shows whether the account of a character is logged in."},
		{RIGHT_OTHER, "getgroupmembers <player>", "Lists the group of a player."},
		{RIGHT_OTHER, "getaccountdirname <player>", "Shows the account folder of a character."},
		{RIGHT_OTHER, "getcharfilename <player>", "Shows the file name of a character."},
		{RIGHT_OTHER, "savechar <player>", "Saves the character of a player."},
		{RIGHT_OTHER, "moneyfixlist", "Lists the client ids of players with a pending money correction."},
		{RIGHT_OTHER, "serverinfo", "Shows server load, NPC spawning and uptime."},
		{RIGHT_MSG, "msg <player> <text>", "Sends a message to a player."},
		{RIGHT_MSG, "msgs <system> <text>", "Sends a message to a system."},
		{RIGHT_MSG, "msgu <text>", "Sends a message to all players."},
		{RIGHT_MSG, "fmsg <player> <xml>", "Like msg, with formatted text."},
		{RIGHT_MSG, "fmsgs <system> <xml>", "Like msgs, with formatted text."},
		{RIGHT_MSG, "fmsgu <xml>", "Like msgu, with formatted text."},
		{RIGHT_KICKBAN, "kick <player> [reason]", "Kicks a player."},
		{RIGHT_KICKBAN, "ban <player>", "Bans the account of a player."},
		{RIGHT_KICKBAN, "tempban <player> <minutes>", "Bans the account of a player for some time."},
		{RIGHT_KICKBAN, "unban <player>", "Ends the ban of an account."},
		{RIGHT_BEAMKILL, "beam <player> <base>", "Moves a player to a base."},
		{RIGHT_BEAMKILL, "kill <player>", "Destroys the ship of a player."},
		{RIGHT_CASH, "getcash <player>", "Shows the money of a character."},
		{RIGHT_CASH, "setcash <player> <amount>", "Sets the money of a character."},
		{RIGHT_CASH, "addcash <player> <amount>", "Adds money to a character."},
		{RIGHT_REPUTATION, "getrep <player> <faction>", "Shows the reputation of a player with a faction."},
		{RIGHT_REPUTATION, "setrep <player> <faction> <value>", "Sets the reputation of a player with a faction, -1 to 1."},
		{RIGHT_REPUTATION, "resetrep <player>", "Sets the reputations of a player to those of a new character."},
		{RIGHT_CARGO, "enumcargo <player>", "Lists the cargo of a player with its ids."},
		{RIGHT_CARGO, "addcargo <player> <good> <count> [1]", "Adds cargo, with 1 as mission cargo."},
		{RIGHT_CARGO, "removecargo <player> <id> <count>", "Removes cargo by its id."},
		{RIGHT_CHARACTERS, "rename <player> <name>", "Renames a character."},
		{RIGHT_CHARACTERS, "deletechar <player>", "Deletes a character."},
		{RIGHT_CHARACTERS, "readcharfile <player>", "Shows the character file."},
		{RIGHT_CHARACTERS, "writecharfile <player> <text>", "Writes the character file of a player in the game; \\n in the text starts a new line."},
		{RIGHT_SETTINGS, "rehash", "Reads FLHook.json again."},
		{RIGHT_SETTINGS, "getreservedslot <player>", "Shows whether an account may use the reserved slots."},
		{RIGHT_SETTINGS, "setreservedslot <player> <0|1>", "Lets an account use the reserved slots of a full server."},
		{RIGHT_PLUGINS, "listplugins", "Lists the loaded plugins with their short names."},
		{RIGHT_PLUGINS, "loadplugins", "Loads all plugins of the folder plugins."},
		{RIGHT_PLUGINS, "loadplugin <file>", "Loads a plugin."},
		{RIGHT_PLUGINS, "reloadplugin <short name>", "Unloads a plugin and loads it again."},
		{RIGHT_PLUGINS, "unloadplugin <short name>", "Unloads a plugin."},
		{RIGHT_SUPERADMIN, "getadmin <player>", "Shows the admin rights of an account."},
		{RIGHT_SUPERADMIN, "setadmin <player> <rights>", "Sets the admin rights of an account."},
		{RIGHT_SUPERADMIN, "deladmin <player>", "Removes the admin rights of an account."},
		{RIGHT_SUPERADMIN, "shutdown", "Saves and kicks all players and closes the server."},
		{RIGHT_SUPERADMIN, "chase <player>", "Moves your ship to a player in the same system.", true},
		{RIGHT_SUPERADMIN, "move <x> <y> <z>", "Moves your ship to a position in its system.", true},
		{RIGHT_SUPERADMIN, "pull <player>", "Shows a position near the ship of a player.", true},
	};
} // namespace

/** Lists the commands the admin has the right for, then those of the plugins. */
void CCmds::CmdHelp()
{
	for (const auto& command : ADMIN_COMMANDS)
	{
		const bool allowed = (command.right & ~rights) == 0;
		if (allowed && (!command.inGameOnly || IsPlayer()))
			Print(std::format("{} - {}", command.usage, command.description));
	}

	CallPluginsAfter(HookedCall::FLHook__AdminCommand__Help, this);

	Print("Commands with <player> also take a client id after $ (kick$ 3) or a part of the name after & (kick& tre).");
	if (IsPlayer())
		Print("With ! they are for yourself (savechar!), with ? for your target (kick?).");
	Print("OK");
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

std::wstring CCmds::ArgCharname(uint iArg)
{
	std::wstring wscArg = GetParam(wscCurCmdString, ' ', iArg);

	if (iArg == 1)
	{
		if (bId)
			return wscArg.replace(0, 0, L"id ");
		else if (bShortCut)
			return wscArg.replace(0, 0, L"sc ");
		else if (bSelf)
			return this->GetAdminName();
		else if (bTarget)
		{
			const auto target = Hk::Player::GetTarget(this->GetAdminName());
			if (target.has_error() || target.value() == NO_OBJECT_ID)
				return L"";
			auto targetId = Hk::Client::GetClientIdByShip(target.value());
			if (targetId.has_error())
				return L"";
			return L"id " + std::to_wstring((uint)targetId.value());
		}
	}

	{
		if (wscArg == L">s")
			return this->GetAdminName();
		else if (wscArg.find(L">i") == 0)
			return L"id " + wscArg.substr(2);
		else if (wscArg == L">t")
		{
			const auto target = Hk::Player::GetTarget(this->GetAdminName());
			if (target.has_error() || target.value() == NO_OBJECT_ID)
				return L"";
			auto targetId = Hk::Client::GetClientIdByShip(target.value());
			if (targetId.has_error())
				return L"";
			return L"id " + std::to_wstring((uint)targetId.value());
		}
		else
			return wscArg;
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

int CCmds::ArgInt(uint iArg)
{
	std::wstring wscArg = GetParam(wscCurCmdString, ' ', iArg);

	return ToInt(wscArg);
}

uint CCmds::ArgUInt(uint iArg)
{
	std::wstring wscArg = GetParam(wscCurCmdString, ' ', iArg);

	return ToUInt(wscArg);
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

float CCmds::ArgFloat(uint iArg)
{
	std::wstring wscArg = GetParam(wscCurCmdString, ' ', iArg);
	return ToFloat(wscArg);
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

std::wstring CCmds::ArgStr(uint iArg)
{
	std::wstring wscArg = GetParam(wscCurCmdString, ' ', iArg);

	return wscArg;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

std::wstring CCmds::ArgStrToEnd(uint iArg)
{
	for (uint i = 0, iCurArg = 0; (i < wscCurCmdString.length()); i++)
	{
		if (wscCurCmdString[i] == ' ')
		{
			iCurArg++;

			if (iCurArg == iArg)
				return wscCurCmdString.substr(i + 1);

			while (((i + 1) < wscCurCmdString.length()) && (wscCurCmdString[i + 1] == ' '))
				i++; // skip "whitechar"
		}
	}

	return L"";
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::ExecuteCommandString(const std::wstring& wscCmdStr)
{
	// check if command was sent by a socket connection
	bool bSocket = false;
	std::wstring wscAdminName = GetAdminName();

	if (wscAdminName.find(L"Socket connection") == 0)
	{
		bSocket = true;
	}

	try
	{
		if (bSocket)
			AddLog(LogType::SocketCmds, LogLevel::Info, std::format("{}: {}", wstos(wscAdminName).c_str(), wstos(wscCmdStr).c_str()));

		AddLog(LogType::AdminCmds, LogLevel::Info, std::format("{}: {}", wstos(wscAdminName).c_str(), wstos(wscCmdStr).c_str()));

		bId = false;
		bShortCut = false;
		bSelf = false;
		bTarget = false;
		wscCurCmdString = wscCmdStr;

		std::wstring wscCmd = ToLower(GetParam(wscCmdStr, ' ', 0));
		if (wscCmd.length() == 0)
		{
			Print("ERR unknown command");
			return;
		}

		size_t wscCmd_pos = ToLower(wscCmdStr).find(wscCmd);

		if (wscCmd[wscCmd.length() - 1] == '$')
		{
			bId = true;
			wscCmd.erase(wscCmd.length() - 1, 1);
		}
		else if (wscCmd[wscCmd.length() - 1] == '&')
		{
			bShortCut = true;
			wscCmd.erase(wscCmd.length() - 1, 1);
		}
		else if (wscCmd[wscCmd.length() - 1] == '!')
		{
			bSelf = true;
			wscCurCmdString.insert(wscCmd_pos + wscCmd.length() - 1, L" ");
			wscCmd.erase(wscCmd.length() - 1, 1);
		}
		else if (wscCmd[wscCmd.length() - 1] == '?')
		{
			bTarget = true;
			wscCurCmdString.insert(wscCmd_pos + wscCmd.length() - 1, L" ");
			wscCmd.erase(wscCmd.length() - 1, 1);
		}

		if (const bool plugins = CallPluginsBefore(HookedCall::FLHook__AdminCommand__Process, this, wscCmd); !plugins)
		{
			if (wscCmd == L"getcash")
			{
				CmdGetCash(ArgCharname(1));
			}
			else if (wscCmd == L"setcash")
			{
				CmdSetCash(ArgCharname(1), ArgUInt(2));
			}
			else if (wscCmd == L"addcash")
			{
				CmdAddCash(ArgCharname(1), ArgUInt(2));
			}
			else if (wscCmd == L"kick")
			{
				CmdKick(ArgCharname(1), ArgStrToEnd(2));
			}
			else if (wscCmd == L"ban")
			{
				CmdBan(ArgCharname(1));
			}
			else if (wscCmd == L"tempban")
			{
				CmdTempBan(ArgCharname(1), ArgUInt(2));
			}
			else if (wscCmd == L"unban")
			{
				CmdUnban(ArgCharname(1));
			}
			else if (wscCmd == L"getclientid")
			{
				CmdGetClientID(ArgCharname(1));
			}
			else if (wscCmd == L"beam")
			{
				CmdBeam(ArgCharname(1), ArgStrToEnd(2));
			}
			else if (wscCmd == L"kill")
			{
				CmdKill(ArgCharname(1));
			}
			else if (wscCmd == L"resetrep")
			{
				CmdResetRep(ArgCharname(1));
			}
			else if (wscCmd == L"setrep")
			{
				CmdSetRep(ArgCharname(1), ArgStr(2), ArgFloat(3));
			}
			else if (wscCmd == L"getrep")
			{
				CmdGetRep(ArgCharname(1), ArgStr(2));
			}
			else if (wscCmd == L"msg")
			{
				CmdMsg(ArgCharname(1), ArgStrToEnd(2));
			}
			else if (wscCmd == L"msgs")
			{
				CmdMsgS(ArgCharname(1), ArgStrToEnd(2));
			}
			else if (wscCmd == L"msgu")
			{
				CmdMsgU(ArgStrToEnd(1));
			}
			else if (wscCmd == L"fmsg")
			{
				CmdFMsg(ArgCharname(1), ArgStrToEnd(2));
			}
			else if (wscCmd == L"fmsgs")
			{
				CmdFMsgS(ArgCharname(1), ArgStrToEnd(2));
			}
			else if (wscCmd == L"fmsgu")
			{
				CmdFMsgU(ArgStrToEnd(1));
			}
			else if (wscCmd == L"enumcargo")
			{
				CmdEnumCargo(ArgCharname(1));
			}
			else if (wscCmd == L"removecargo")
			{
				CmdRemoveCargo(ArgCharname(1), static_cast<ushort>(ArgInt(2)), ArgInt(3));
			}
			else if (wscCmd == L"addcargo")
			{
				CmdAddCargo(ArgCharname(1), ArgStr(2), ArgInt(3), ArgInt(4));
			}
			else if (wscCmd == L"rename")
			{
				CmdRename(ArgCharname(1), ArgStr(2));
			}
			else if (wscCmd == L"deletechar")
			{
				CmdDeleteChar(ArgCharname(1));
			}
			else if (wscCmd == L"readcharfile")
			{
				CmdReadCharFile(ArgCharname(1));
			}
			else if (wscCmd == L"writecharfile")
			{
				CmdWriteCharFile(ArgCharname(1), ArgStrToEnd(2));
			}
			else if (wscCmd == L"getplayerinfo")
			{
				CmdGetPlayerInfo(ArgCharname(1));
			}
			else if (wscCmd == L"getplayers")
			{
				CmdGetPlayers();
			}
			else if (wscCmd == L"xgetplayerinfo")
			{
				CmdXGetPlayerInfo(ArgCharname(1));
			}
			else if (wscCmd == L"xgetplayers")
			{
				CmdXGetPlayers();
			}
			else if (wscCmd == L"getplayerids")
			{
				CmdGetPlayerIds();
			}
			else if (wscCmd == L"getaccountdirname")
			{
				CmdGetAccountDirName(ArgCharname(1));
			}
			else if (wscCmd == L"getcharfilename")
			{
				CmdGetCharFileName(ArgCharname(1));
			}
			else if (wscCmd == L"savechar")
			{
				CmdSaveChar(ArgCharname(1));
			}
			else if (wscCmd == L"isonserver")
			{
				CmdIsOnServer(ArgCharname(1));
			}
			else if (wscCmd == L"moneyfixlist")
			{
				CmdMoneyFixList();
			}
			else if (wscCmd == L"serverinfo")
			{
				CmdServerInfo();
			}
			else if (wscCmd == L"getgroupmembers")
			{
				CmdGetGroupMembers(ArgCharname(1));
			}
			else if (wscCmd == L"getreservedslot")
			{
				CmdGetReservedSlot(ArgCharname(1));
			}
			else if (wscCmd == L"setreservedslot")
			{
				CmdSetReservedSlot(ArgCharname(1), ArgInt(2));
			}
			else if (wscCmd == L"setadmin")
			{
				CmdSetAdmin(ArgCharname(1), ArgStrToEnd(2));
			}
			else if (wscCmd == L"getadmin")
			{
				CmdGetAdmin(ArgCharname(1));
			}
			else if (wscCmd == L"deladmin")
			{
				CmdDelAdmin(ArgCharname(1));
			}
			else if (wscCmd == L"unloadplugin")
			{
				CmdUnloadPlugin(ArgStrToEnd(1));
			}
			else if (wscCmd == L"loadplugins")
			{
				CmdLoadPlugins();
			}
			else if (wscCmd == L"reloadplugin")
			{
				CmdReloadPlugin(ArgStrToEnd(1));
			}
			else if (wscCmd == L"loadplugin")
			{
				CmdLoadPlugin(ArgStrToEnd(1));
			}
			else if (wscCmd == L"shutdown")
			{
				CmdShutdown();
			}
			else if (wscCmd == L"listplugins")
			{
				CmdListPlugins();
			}
			else if (wscCmd == L"rehash")
			{
				CmdRehash();
			}
			else if (wscCmd == L"help")
			{
				CmdHelp();
			}
			else if (wscCmd == L"move")
			{
				CmdMove(wscAdminName, ArgFloat(1), ArgFloat(2), ArgFloat(3));
			}
			else if (wscCmd == L"chase")
			{
				CmdChase(wscAdminName, ArgCharname(1));
			}
			else if (wscCmd == L"beam")
			{
				CmdBeam(ArgCharname(1), ArgStrToEnd(2));
			}
			else if (wscCmd == L"pull")
			{
				CmdPull(wscAdminName, ArgCharname(1));
			}
			else
			{
				Print("ERR unknown command");
			}
		}
		if (bSocket)
		{
			AddLog(LogType::SocketCmds, LogLevel::Info, "finished");
		}
		else
		{
			AddLog(LogType::AdminCmds, LogLevel::Info, "finished");
		}
	}
	catch (...)
	{
		if (bSocket)
			AddLog(LogType::SocketCmds, LogLevel::Info, "exception");
		AddLog(LogType::AdminCmds, LogLevel::Info, "exception");
		Print("ERR exception occured");
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::SetRightsByString(const std::string& scRights)
{
	rights = RIGHT_NOTHING;
	std::string scRightStr = ToLower(scRights);
	if (scRightStr.find("superadmin") != -1)
		rights |= RIGHT_SUPERADMIN;
	if (scRightStr.find("cash") != -1)
		rights |= RIGHT_CASH;
	if (scRightStr.find("kickban") != -1)
		rights |= RIGHT_KICKBAN;
	if (scRightStr.find("beamkill") != -1)
		rights |= RIGHT_BEAMKILL;
	if (scRightStr.find("msg") != -1)
		rights |= RIGHT_MSG;
	if (scRightStr.find("other") != -1)
		rights |= RIGHT_OTHER;
	if (scRightStr.find("cargo") != -1)
		rights |= RIGHT_CARGO;
	if (scRightStr.find("characters") != -1)
		rights |= RIGHT_CHARACTERS;
	if (scRightStr.find("settings") != -1)
		rights |= RIGHT_SETTINGS;
	if (scRightStr.find("reputation") != -1)
		rights |= RIGHT_REPUTATION;
	if (scRightStr.find("plugins") != -1)
		rights |= RIGHT_PLUGINS;
	if (scRightStr.find("eventmode") != -1)
		rights |= RIGHT_EVENTMODE;
	if (scRightStr.find("special1") != -1)
		rights |= RIGHT_SPECIAL1;
	if (scRightStr.find("special2") != -1)
		rights |= RIGHT_SPECIAL2;
	if (scRightStr.find("special3") != -1)
		rights |= RIGHT_SPECIAL3;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::PrintError(Error err)
{
	Print(std::format("ERR: {}", wstos(Hk::Err::ErrGetText(err))));
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////

void CCmds::Print(const std::string& text)
{
	DoPrint(text);
}
