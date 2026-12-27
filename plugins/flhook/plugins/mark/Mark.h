#pragma once

#include <FLHook.hpp>
#include <plugin.h>

namespace Plugins::Mark
{
	typedef void (*_TimerFunc)();

	//! Structs
	struct MARK_INFO
	{
		bool MarkEverything;
		bool IgnoreGroupMark;
		float AutoMarkRadius;
		std::vector<WorldObjectID> MarkedObjects;
		std::vector<WorldObjectID> DelayedSystemMarkedObjects;
		std::vector<WorldObjectID> AutoMarkedObjects;
		std::vector<WorldObjectID> DelayedAutoMarkedObjects;
	};

	struct DELAY_MARK
	{
		WorldObjectID iObj;
		mstime time;
	};

	struct TIMER
	{
		_TimerFunc proc;
		mstime IntervalMS;
		mstime LastCall;
	};

	// Reflectable config
	struct Config final : Reflectable
	{
		std::string File() override { return "config/mark.json"; }

		//! Radius within which all targets get marked, if autoMark is enabled.
		float AutoMarkRadiusInM = 2000;
	};

	// Decomp port: the names of the settings in the character file.
	const std::wstring SettingAutoMark = L"mark.automark";
	const std::wstring SettingAutoMarkRadius = L"mark.automarkradius";
	const std::wstring SettingIgnoreGroupMarks = L"mark.ignoregroupmarks";

	// Functions
	char MarkObject(ClientId client, WorldObjectID iObject);
	void UnMarkAllObjects(ClientId client);
	char UnMarkObject(ClientId client, WorldObjectID iObject);

	void UserCmd_AutoMark(ClientId& client, const std::wstring& wscParam);
	void UserCmd_MarkObj(ClientId& client, const std::wstring& wscParam);
	void UserCmd_MarkObjGroup(ClientId& client, const std::wstring& wscParam);
	void UserCmd_SetIgnoreGroupMark(ClientId& client, const std::wstring& wscParam);
	void UserCmd_UnMarkObj(ClientId& client, const std::wstring& wscParam);
	void UserCmd_UnMarkObjGroup(ClientId& client, const std::wstring& wscParam);
	void UserCmd_UnMarkAllObj(ClientId& client, const std::wstring& wscParam);

	void TimerMarkDelay();
	void TimerSpaceObjMark();

	//! Global data for this plugin
	struct Global final
	{
		std::unique_ptr<Config> config = nullptr;

		// Other fields
		ReturnCode returncode = ReturnCode::Default;

		ClientArray<MARK_INFO> Mark;
		std::list<DELAY_MARK> DelayedMarks;
		std::list<TIMER> Timers;
	};

	extern std::unique_ptr<Global> global;

//! Macros
#define PRINT_ERROR()                                                        \
	{                                                                        \
		for (uint i = 0; (i < sizeof(wscError) / sizeof(std::wstring)); i++) \
			PrintUserCmdText(client, wscError[i]);                           \
		return;                                                              \
	}
} // namespace Plugins::Mark