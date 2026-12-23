#include "Mark.h"

namespace Plugins::Mark
{
	void UserCmd_MarkObj(ClientId& client, const std::wstring& wscParam)
	{
		auto target = Hk::Player::GetTarget(client);
		if (target.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(target.error()));
			return;
		}
		char err = MarkObject(client, target.value());
		switch (err)
		{
			case 0:
				PrintUserCmdText(client, L"OK");
				break;
			case 1:
				PrintUserCmdText(client, L"Error: You must have something targeted to mark it.");
				break;
			case 2:
				PrintUserCmdText(client, L"Error: You cannot mark cloaked ships.");
				break;
			case 3:
				PrintUserCmdText(client, L"Error: Object is already marked.");
				break;
		}
	}

	void UserCmd_UnMarkObj(ClientId& client, const std::wstring& wscParam)
	{
		auto target = Hk::Player::GetTarget(client);
		if (target.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(target.error()));
			return;
		}
		char err = UnMarkObject(client, target.value());
		switch (err)
		{
			case 0:
				PrintUserCmdText(client, L"OK");
				break;
			case 1:
				PrintUserCmdText(client, L"Error: You must have something targeted to unmark it.");
				break;
			case 2:
				PrintUserCmdText(client, L"Error: Object is not marked.");
				break;
		}
	}

	void UserCmd_UnMarkAllObj(ClientId& client, const std::wstring& wscParam)
	{
		UnMarkAllObjects(client);
	}

	void UserCmd_MarkObjGroup(ClientId& client, const std::wstring& wscParam)
	{
		auto target = Hk::Player::GetTarget(client);
		if (target.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(target.error()));
			return;
		}
		MarkObject(client, target.value());

		const auto lstMembers = Hk::Player::GetGroupMembers(client);

		if (lstMembers.has_error())
		{
			return;
		}

		for (const auto& [groupClient, _] : lstMembers.value())
		{
			if (global->Mark[groupClient].IgnoreGroupMark)
				continue;

			// Decomp port: the member's own ship, not the ship of the player who marks.
			if (const auto memberShip = Hk::Player::GetShip(groupClient); memberShip.has_value() && memberShip.value() == target.value())
				continue;

			MarkObject(groupClient, target.value());
		}
	}

	void UserCmd_UnMarkObjGroup(ClientId& client, const std::wstring& wscParam)
	{
		auto target = Hk::Player::GetTarget(client);
		if (target.has_error())
		{
			PrintUserCmdText(client, Hk::Err::ErrGetText(target.error()));
			return;
		}
		UnMarkObject(client, target.value());

		const auto lstMembers = Hk::Player::GetGroupMembers(client);
		if (lstMembers.has_error())
		{
			return;
		}

		for (const auto& [groupClient, _] : lstMembers.value())
		{
			UnMarkObject(groupClient, target.value());
		}
	}

	void UserCmd_SetIgnoreGroupMark(ClientId& client, const std::wstring& wscParam)
	{
		const std::wstring wscError[] = {
		    L"Error: Invalid parameters",
		    L"Usage: /ignoregroupmarks <on|off>",
		};

		const auto param = ViewToWString(wscParam);

		// Decomp port: both commands keep their settings in the character file.
		if (ToLower(param) == L"off")
		{
			global->Mark[client].IgnoreGroupMark = false;
			Hk::Ini::SetCharacterIni(client, SettingIgnoreGroupMarks, L"false");
			PrintUserCmdText(client, L"Accepting marks from the group");
		}
		else if (ToLower(param) == L"on")
		{
			global->Mark[client].IgnoreGroupMark = true;
			Hk::Ini::SetCharacterIni(client, SettingIgnoreGroupMarks, L"true");
			PrintUserCmdText(client, L"Ignoring marks from the group");
		}
		else
		{
			PRINT_ERROR();
		}
	}

	void UserCmd_AutoMark(ClientId& client, const std::wstring& wscParam)
	{
		if (global->config->AutoMarkRadiusInM <= 0.0f) // automarking disabled
		{
			PrintUserCmdText(client, L"Command disabled");
			return;
		}

		std::wstring wscError[] = {
		    L"Error: Invalid parameters",
		    L"Usage: /automark <on|off> [radius in KM]",
		};

		std::wstring wscEnabled = ToLower(GetParam(wscParam, ' ', 0));

		if (!wscParam.length() || (wscEnabled != L"on" && wscEnabled != L"off"))
		{
			PRINT_ERROR();
			return;
		}

		std::wstring wscRadius = GetParam(wscParam, ' ', 1);
		float fRadius = 0.0f;
		if (wscRadius.length())
		{
			fRadius = ToFloat(wscRadius);
		}

		auto& info = global->Mark[client];
		const bool enable = wscEnabled == L"on";
		if (wscRadius.length())
		{
			info.AutoMarkRadius = fRadius * 1000;
			Hk::Ini::SetCharacterIni(client, SettingAutoMarkRadius, std::to_wstring(info.AutoMarkRadius));
		}

		if (info.MarkEverything == enable)
		{
			if (wscRadius.length())
				PrintUserCmdText(client, std::format(L"Radius changed to {:.2f} KMs", fRadius));
			return;
		}

		info.MarkEverything = enable;
		Hk::Ini::SetCharacterIni(client, SettingAutoMark, enable ? L"true" : L"false");
		if (enable)
			PrintUserCmdText(client, std::format(L"Automarking turned on within a {:.2f} KM radius", info.AutoMarkRadius / 1000));
		else if (wscRadius.length())
			PrintUserCmdText(client, std::format(L"Automarking turned off; radius changed to {:.2f} KMs", info.AutoMarkRadius / 1000));
		else
			PrintUserCmdText(client, L"Automarking turned off");
	}
} // namespace Plugins::Mark
