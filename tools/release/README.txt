Freelancer Decomp 1.2.1

Freelancer Decomp is the client, dedicated server and engine of Freelancer, rebuilt in C++.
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
   matching files and keep the other files in place. If a mod has changed EXE\freelancer.ini,
   for example with DLL lines under [Resources], add its lines to the new file.
3. Start EXE\freelancer.exe to play or EXE\FLServer.exe to host a dedicated server.
   The game shows DECOMP 1.2.1 in the main menu.

To switch back, start the original installation or restore your EXE.original backup.

Compatibility
- Saved games and characters of the original Freelancer 1.1 work.
- The game can join servers of the original, and the original game can join the servers
  of the decomp.
- Mods that change INI files, models, textures and sounds work.
- Mods that patch the original programs or add DLLs to them do not work. This includes
  FLHook plugins compiled for the original server.

Settings
EXE\decomp_extended.ini lists each setting with its default. To change one, remove the ; in
front of it and set the value. A mod can have its own DATA\decomp_extended.ini; a value in
EXE\decomp_extended.ini takes precedence. Restart the game after a change.

Single player console
The chat line (Enter) is a console in single player. Type help for the list of commands.

Dedicated server
FLServer loads FLHook, which opens a second window. Type help there for the list of admin
commands. The settings of FLHook are in EXE\FLHook.json, which the first start writes.
EXE\listserver.exe is an optional list server (docs\listserver.md).

To turn the console or FLHook off, write an empty "game =" or "server =" in the section
[Plugins] of EXE\decomp_extended.ini.

Documents in this archive
RELEASE_NOTES.md             Changes since 1.2
docs\deviations.md           Differences from the original and the settings that undo them
docs\hd_edition.md           Features of Freelancer: HD Edition
docs\retail_bugs_fixed.md    Fixed bugs of the original
docs\retail_bugs_kept.md     Bugs kept for compatibility
docs\crash_offsets.md        Known crash addresses of the original
docs\ini\decomp_extended.md  All settings of decomp_extended.ini
docs\developer_switches.md   Switches of the [Developer] section
docs\security.md             Checks of the dedicated server
docs\listserver.md           Setup of the list server
docs\plugins.md              The plugin interface
plugins\flhook\README.md     FLHook, its commands and settings
CREDITS.md, LICENSE          Acknowledgements and licence
LICENSES                     Licences of third-party code

The source code, all documentation and the Code Explorer are online:
https://github.com/chaosgrid/Freelancer-Decomp
https://chaosgrid.github.io/Freelancer-Decomp
