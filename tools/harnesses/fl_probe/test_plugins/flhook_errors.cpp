// fl_probe_flhook_errors.dll: an FLHook plugin of the probe's tests (scenario
// mp_flhook_errors.ini). Its first timer throws an exception; the second one must still run. That
// one tests JSON files that cannot be read and FLHook's clock, writes one line
// "ET: <n> checks, <m> failed" to the log and one line "ET FAIL ..." per failed check.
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
	const char* const TEST_FILE = "config/fl_probe_errors.json";
	const char* const COPY_FILE = "config/fl_probe_errors.json.unreadable";
	const char* const BROKEN_TEXT = "{ \"name\": \"old\", }";

	ReturnCode s_ReturnCode = ReturnCode::Default;
	int s_Checks = 0;
	int s_Failed = 0;
	bool s_Thrown = false;

	void Check(const std::string& name, bool ok)
	{
		++s_Checks;
		if (ok)
			return;
		++s_Failed;
		Console::ConPrint("ET FAIL " + name);
	}

	std::string ReadText(const char* path)
	{
		std::ifstream file(path);
		std::stringstream content;
		content << file.rdbuf();
		return content.str();
	}

	void WriteText(const char* path, const std::string& text)
	{
		std::ofstream(path) << text;
	}
} // namespace

struct ErrorsTestFile final : Reflectable
{
	std::string File() override { return TEST_FILE; }

	std::wstring name = L"default";
};
REFL_AUTO(type(ErrorsTestFile), field(name));

namespace
{
	void Throw()
	{
		if (s_Thrown)
			return;
		s_Thrown = true;
		throw std::runtime_error("fl_probe timer");
	}

	void Test()
	{
		static bool s_Done = false;
		if (s_Done)
			return;
		s_Done = true;

		std::filesystem::create_directories("config");
		std::error_code ignored;
		std::filesystem::remove(COPY_FILE, ignored);
		WriteText(TEST_FILE, BROKEN_TEXT);

		auto file = Serializer::JsonToObject<ErrorsTestFile>();
		Check("defaults for a file that cannot be read", file.name == L"default");
		Check("the file stays", ReadText(TEST_FILE) == BROKEN_TEXT);
		Check("no copy before a save", !std::filesystem::exists(COPY_FILE));

		file.name = L"n\u00e4me \u0416";
		Serializer::SaveToJson(file);
		Check("the save keeps a copy", ReadText(COPY_FILE) == BROKEN_TEXT);
		Check("the save", Serializer::JsonToObject<ErrorsTestFile>().name == file.name);

		std::filesystem::remove(COPY_FILE, ignored);
		file.name = L"second";
		Serializer::SaveToJson(file);
		Check("no copy of a file that was read", !std::filesystem::exists(COPY_FILE));

		Check("the clock has 64 bits", Hk::Time::GetUnixMiliseconds() / 1000 + 1 - Hk::Time::GetUnixSeconds() <= 2);
		Check("the timer before this one has thrown", s_Thrown);
		Console::ConPrint(std::format("ET: {} checks, {} failed", s_Checks, s_Failed));
	}

	const std::vector<Timer> s_Timers = {{Throw, 1}, {Test, 1}};
} // namespace

DefaultDllMain();

extern "C" EXPORT void ExportPluginInfo(PluginInfo* pi)
{
	pi->name("Errors test");
	pi->shortName("fl_probe_flhook_errors");
	pi->mayUnload(true);
	pi->timers(&s_Timers);
	pi->returnCode(&s_ReturnCode);
	pi->versionMajor(PluginMajorVersion::VERSION_04);
	pi->versionMinor(PluginMinorVersion::VERSION_00);
}
