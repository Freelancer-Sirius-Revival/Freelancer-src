Freelancer Decomp 1.2

This archive contains the rebuilt game client, dedicated server and engine libraries.
You need an installed copy of Freelancer for the game data and original text resources.

Requirements
- Windows 11
- Microsoft Visual C++ Redistributable for x86
  https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist
- DirectPlay under Windows Features > Legacy Components for multiplayer

Installation
1. Copy your Freelancer folder, including DATA, EXE and DLLS, to a new location such as
   C:\Games\Freelancer Decomp. If you prefer to use the original installation, back up
   its EXE folder as EXE.original first.
2. Copy the contents of the archive's EXE folder into the game's EXE folder. Replace the
   matching files and keep the other files in place.
3. Start EXE\freelancer.exe to play or EXE\FLServer.exe to host a dedicated server.
   The game shows DECOMP 1.2 in the main menu.

To switch back, start the original installation or restore your EXE.original backup.

Settings
EXE\decomp_extended.ini lists each setting commented out at its default. If DATA and EXE
both set a value, the one in EXE takes precedence. The [Developer] section in
EXE\freelancer.ini is active. Uncomment only the switches you want and restart the game.

Plugins
In single player, a line typed into the chat is a command of the console; help lists them. The
dedicated server starts with FLHook, which has its own settings file EXE\FLHook.json.
plugins\flhook\README.md describes its commands and settings. Both can be turned off in
EXE\decomp_extended.ini, section [Plugins].

Documentation
The docs folder includes the settings reference, developer switches and lists of fixes.
See CREDITS.md and LICENSES for acknowledgements and licence terms.
The full documentation, Code Explorer and source files are available in the repository.
https://github.com/chaosgrid/Freelancer-Decomp
