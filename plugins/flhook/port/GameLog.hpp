#pragma once

// Shows the errors and warnings of the game, for example about a system file, in FLHook's console
// window too. The server writes them to its own console and log file only.
namespace GameLog
{
	void ShowInConsole();

	// Must be called before FLHook's DLL is unloaded.
	void Stop();
} // namespace GameLog
