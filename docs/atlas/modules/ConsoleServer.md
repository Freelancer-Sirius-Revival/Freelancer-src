---
module: ConsoleServer
subjects: [network-and-server]
---
ConsoleServer is the server part of the single player console, a plugin of the decomp in `plugins/console`. It runs in the single player server inside freelancer.exe, takes the commands that ConsoleClient sends as chat lines, runs them for the player and answers in the chat window. `server/ServerCommands.cpp` has the commands for money, cargo, reputation and saves, `server/MoveCommands.cpp` those that move the ship.
