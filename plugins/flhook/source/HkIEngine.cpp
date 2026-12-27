#include "Global.hpp"

/**************************************************************************************************************
// misc flserver engine function hooks
**************************************************************************************************************/

void IEngineHook::DockCall_Before(const DecompServerDockArgs& args)
{
	//	dockPortIndex == -1, response -> 2 --> Dock Denied!
	//	dockPortIndex == -1, response -> 3 --> Dock in Use
	//	dockPortIndex != -1, response -> 4 --> Dock ok, proceed (dockPortIndex starts from 0 for docking point 1)
	//	dockPortIndex == -1, response -> 5 --> now DOCK!
	ShipId shipId = (WorldObjectID)args.ShipID;
	const WorldObjectID spaceId = (WorldObjectID)args.TargetID;
	const int dockPortIndex = args.DockPort;
	const auto response = static_cast<DOCK_HOST_RESPONSE>(args.Response);

	CallPluginsBefore(HookedCall::IEngine__DockCall, shipId, spaceId, dockPortIndex, response);

	TRY_HOOK
	{
		// Print out a message when a player ship docks.
		if (FLHookConfig::c()->messages.dockingMessages && response == PROCEED_DOCK)
		{
			const auto client = Hk::Client::GetClientIdByShip(shipId);
			if (client.has_value())
			{
				std::wstring wscMsg = L"Traffic control alert: %player has requested to dock";
				wscMsg = ReplaceStr(wscMsg, L"%player", ToWCharSafe(Players.GetActiveCharacterName(client.value())));
				PrintLocalUserCmdText(client.value(), wscMsg, 15000);
			}
		}
	}
	CATCH_HOOK({})
}

void IEngineHook::DockCall_After(const DecompServerDockArgs& args)
{
	ShipId shipId = (WorldObjectID)args.ShipID;
	const WorldObjectID spaceId = (WorldObjectID)args.TargetID;
	const int dockPortIndex = args.DockPort;
	const auto response = static_cast<DOCK_HOST_RESPONSE>(args.Response);

	CallPluginsAfter(HookedCall::IEngine__DockCall, shipId, spaceId, dockPortIndex, response);
}
