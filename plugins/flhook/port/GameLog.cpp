#include "Global.hpp"
#include "GameLog.hpp"
#include "DACOM/DACOM.h"
#include "DACOM/FdumpSeverity.h"

namespace
{
	void(__cdecl* s_serverLog)(int flags, const char* format, ...) = nullptr;

	void __cdecl LogLine(int flags, const char* format, ...)
	{
		char line[FDUMP_TEXT_SIZE];
		va_list args;
		va_start(args, format);
		vsnprintf(line, sizeof(line), format, args);
		va_end(args);

		s_serverLog(flags, "%s", line);

		const bool error = flags == FDUMP_ERROR || flags == FDUMP_FATAL;
		if (!error && flags != FDUMP_WARNING)
		{
			return;
		}
		// Without the source file and line in front.
		const char* text = strstr(line, "*** ");
		Console::ConGame(text != nullptr ? text : line, error);
	}
} // namespace

void GameLog::ShowInConsole()
{
	s_serverLog = g_Fdump;
	g_Fdump = LogLine;
}

void GameLog::Stop()
{
	if (g_Fdump == LogLine)
	{
		g_Fdump = s_serverLog;
	}
}
