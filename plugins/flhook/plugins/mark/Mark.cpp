/**
 * @date Unknown
 * @author M0tah (Ported by Raikkonen)
 * @defgroup Mark Mark
 * @brief
 * A plugin that allows players to mark objects for themselves or group
 *
 * @paragraph cmds Player Commands
 * All commands are prefixed with '/' unless explicitly specified.
 * - mark - Mark the selected object.
 * - unmark - Unmark the selected object.
 * - unmarkall - Unmark all objects.
 * - groupmark - Mark an object for your group.
 * - groupunmark - Unmark an object for your group.
 * - ignoregroupmarks - Ignore any marks your group make.
 *
 * @paragraph adminCmds Admin Commands
 * There are no admin commands in this plugin.
 *
 * @paragraph configuration Configuration
 * @code
 * {
 *     "AutoMarkRadiusInM": 2000.0
 * }
 * @endcode
 *
 * @paragraph ipc IPC Interfaces Exposed
 * This plugin does not expose any functionality.
 *
 * @paragraph optional Optional Plugin Dependencies
 * This plugin has no dependencies.
 */

#include "Mark.h"

namespace Plugins::Mark
{
	std::unique_ptr<Global> global = std::make_unique<Global>();

	void LoadSettings()
	{
		auto config = Serializer::JsonToObject<Config>();

		global->Timers = {{TimerMarkDelay, 50, 0}, {TimerSpaceObjMark, 50, 0}};
		global->config = std::make_unique<Config>(config);
	}

	/** @ingroup Mark
	 * @brief Clear the mark settings for the specified client
	 */
	void ClearClientMark(ClientId client)
	{
		global->Mark[client].MarkEverything = false;
		global->Mark[client].MarkedObjects.clear();
		global->Mark[client].DelayedSystemMarkedObjects.clear();
		global->Mark[client].AutoMarkedObjects.clear();
		global->Mark[client].DelayedAutoMarkedObjects.clear();
	}

	/** @ingroup Mark
	 * @brief Marks the player's objects again after a jump or launch. Objects in other systems wait until the player is there; lost objects are dropped.
	 */
	void RestoreMarks(ClientId client, SystemId system)
	{
		auto& info = global->Mark[client];
		std::vector<WorldObjectID> objects = info.MarkedObjects;
		objects.insert(objects.end(), info.DelayedSystemMarkedObjects.begin(), info.DelayedSystemMarkedObjects.end());
		info.MarkedObjects.clear();
		info.DelayedSystemMarkedObjects.clear();

		for (const WorldObjectID object : objects)
		{
			const auto objectSystem = Hk::Solar::GetSystemBySpaceId(object);
			if (pub::SpaceObj::ExistsAndAlive(object) != 0 || objectSystem.has_error())
				continue;

			if (objectSystem.value() == system)
			{
				Hk::Player::MarkObj(client, object, 1);
				info.MarkedObjects.push_back(object);
			}
			else
			{
				info.DelayedSystemMarkedObjects.push_back(object);
			}
		}
	}

	/** @ingroup Mark
	 * @brief Hook on JumpInComplete. This marks objects in the new system (for example, a group member might have marked in when they were out of system).
	 */
	void JumpInComplete(StarSystemID& iSystemId, WorldObjectID& ship)
	{
		if (const auto client = Hk::Client::GetClientIdByShip(ship); client.has_value())
			RestoreMarks(client.value(), iSystemId);
	}

	/** @ingroup Mark
	 * @brief Hook on LaunchComplete. Sets all the objects in the system to be marked.
	 */
	void LaunchComplete([[maybe_unused]] const WorldObjectID& iDockObj, ShipId& ship)
	{
		const auto client = Hk::Client::GetClientIdByShip(ship);
		if (client.has_error())
			return;

		if (const auto system = Hk::Player::GetSystem(client.value()); system.has_value())
			RestoreMarks(client.value(), system.value());
	}

	/** @ingroup Mark
	 * @brief Hook on BaseEnter. Clear marked objects.
	 */
	void BaseEnter([[maybe_unused]] BaseId& iBaseId, ClientId& client)
	{
		global->Mark[client].AutoMarkedObjects.clear();
		global->Mark[client].DelayedAutoMarkedObjects.clear();
	}

	/** @ingroup Mark
	 * @brief Hook on LoadUserCharSettings. Loads the character's settings from the character file.
	 */
	void LoadUserCharSettings(ClientId& client)
	{
		// Decomp port: the marks of the character played before are gone too.
		ClearClientMark(client);

		auto& info = global->Mark[client];
		info.MarkEverything = Hk::Ini::GetCharacterIniBool(client, SettingAutoMark);
		info.IgnoreGroupMark = Hk::Ini::GetCharacterIniBool(client, SettingIgnoreGroupMarks);
		const bool hasRadius = !Hk::Ini::GetCharacterIniString(client, SettingAutoMarkRadius).empty();
		info.AutoMarkRadius = hasRadius ? Hk::Ini::GetCharacterIniFloat(client, SettingAutoMarkRadius) : global->config->AutoMarkRadiusInM;
	}

	/** @ingroup Mark
	 * @brief Hook on Update. Calls timers.
	 */
	int Update()
	{
		static bool bFirstTime = true;
		if (bFirstTime)
		{
			bFirstTime = false;
			// check for logged in players and load their settings
			PlayerData* playerData = nullptr;
			while ((playerData = Players.TraverseActive(playerData)))
				LoadUserCharSettings(playerData->ClientID);
		}
		for (auto& timer : global->Timers)
		{
			if (Hk::Time::GetUnixMiliseconds() - timer.LastCall >= timer.IntervalMS)
			{
				timer.LastCall = Hk::Time::GetUnixMiliseconds();
				timer.proc();
			}
		}
		return 0;
	}

	/** @ingroup Mark
	 * @brief Hook on Disconnect. CallsClearClientMark.
	 */
	void DisConnect(ClientId& client, [[maybe_unused]] EFLConnection& p2)
	{
		ClearClientMark(client);
	}

	const std::vector commands = {{
	    CreateUserCommand(L"/mark", L"", UserCmd_MarkObj,
	        L"Makes the selected object appear in the important section of the contacts and have an arrow on the side of the screen, as well as have > and < "
	        L"on the sides of the selection box."),
	    CreateUserCommand(L"/m", L"", UserCmd_MarkObj, L"Shortcut for /mark."),
	    CreateUserCommand(L"/unmark", L"", UserCmd_UnMarkObj, L"Unmarks the selected object marked with the /mark (/m) command."),
	    CreateUserCommand(L"/um", L"", UserCmd_UnMarkObj, L"Shortcut from /unmark."),
	    CreateUserCommand(L"/unmarkall", L"", UserCmd_UnMarkAllObj, L"Unmarks all objects that have been marked."),
	    CreateUserCommand(L"/uma", L"", UserCmd_UnMarkAllObj, L"Shortcut for /unmarkall."),
	    CreateUserCommand(L"/groupmark", L"", UserCmd_MarkObjGroup, L"Marks selected object for the entire group."),
	    CreateUserCommand(L"/gm", L"", UserCmd_MarkObjGroup, L"Shortcut for /groupmark."),
	    CreateUserCommand(L"/groupunmark", L"", UserCmd_UnMarkObjGroup, L"Unmarks the selected object for the entire group."),
	    CreateUserCommand(L"/gum", L"", UserCmd_UnMarkObjGroup, L"Shortcut for /groupunmark."),
	    CreateUserCommand(L"/ignoregroupmarks", L"<on|off>", UserCmd_SetIgnoreGroupMark, L"Ignores marks from others in your group."),
	    CreateUserCommand(L"/automark", L"<on|off> [radius in KM]", UserCmd_AutoMark,
	        L"Automatically marks all ships in KM radius.Bots are marked automatically in the range specified whether on or off. If you want to completely "
	        L"disable automarking, set the radius to a number <= 0."),
	}};
} // namespace Plugins::Mark

using namespace Plugins::Mark;

// REFL_AUTO must be global namespace
REFL_AUTO(type(Config), field(AutoMarkRadiusInM))

DefaultDllMainSettings(LoadSettings);

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Mark plugin");
	pi->shortName("mark");
	pi->mayUnload(false);
	pi->commands(&commands);
	pi->returnCode(&global->returncode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
	pi->emplaceHook(HookedCall::FLHook__LoadSettings, &LoadSettings, HookStep::After);
	pi->emplaceHook(HookedCall::IServerImpl__JumpInComplete, &JumpInComplete);
	pi->emplaceHook(HookedCall::IServerImpl__LaunchComplete, &LaunchComplete);
	pi->emplaceHook(HookedCall::IServerImpl__BaseEnter, &BaseEnter);
	pi->emplaceHook(HookedCall::IServerImpl__Update, &Update);
	pi->emplaceHook(HookedCall::IServerImpl__DisConnect, &DisConnect);
	pi->emplaceHook(HookedCall::FLHook__LoadCharacterSettings, &LoadUserCharSettings, HookStep::After);
}