// fl_probe_flhook_stats.dll: an FLHook plugin of the probe's tests (scenario
// mp_flhook_sound_stats.ini). It writes every new content of EXPORTS/stats.json, the file of FLHook's
// plugin stats, as one line "stats file: <content>" to the log.
//
// The runner builds it with FLHook's settings (build_test_plugin, chosen by the include of
// FLHook.hpp). The DLL links FLHook, so FLHook's licence (plugins/flhook/LICENSE) applies to it.

#include <FLHook.hpp>
#include <plugin.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#pragma comment(lib, "flhook_server.lib")
#pragma comment(lib, "Server.lib")
#pragma comment(lib, "Common.lib")

namespace
{
	const char* const STATS_FILE = "EXPORTS/stats.json";

	ReturnCode s_ReturnCode = ReturnCode::Default;

	void Watch()
	{
		static bool s_First = true;
		static std::string s_Last;
		if (s_First)
		{
			// The file of an earlier run.
			s_First = false;
			std::error_code ignored;
			std::filesystem::remove(STATS_FILE, ignored);
			return;
		}

		std::ifstream file(STATS_FILE);
		std::stringstream content;
		content << file.rdbuf();
		if (content.str().empty() || content.str() == s_Last)
			return;
		s_Last = content.str();
		Console::ConPrint("stats file: " + s_Last);
	}

	const std::vector<Timer> s_Timers = {{Watch, 1}};
} // namespace

DefaultDllMain();

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Stats file test");
	pi->shortName("fl_probe_flhook_stats");
	pi->mayUnload(true);
	pi->timers(&s_Timers);
	pi->returnCode(&s_ReturnCode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
}
