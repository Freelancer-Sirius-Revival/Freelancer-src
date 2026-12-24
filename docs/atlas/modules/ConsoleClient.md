---
module: ConsoleClient
subjects: [hud-and-interface]
---
ConsoleClient is the client part of the single player console, a plugin of the decomp in `plugins/console`. In single player every line typed into the chat is a command. The client part runs the commands of the game client (`client/ClientCommands.cpp`) and sends the others to ConsoleServer. In multiplayer the line is sent as chat. `common/ConsoleCommands.cpp` has the table of all commands.
