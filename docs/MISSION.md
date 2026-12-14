# Mission

Freelancer Decomp reconstructs the client, dedicated server and engine in readable C++.
Developers can build, inspect and modify the game with current tools.

The project preserves Freelancer 1.1 gameplay values, economy, AI and physics by default.
Clients and servers must agree on simulation values and exchange the same packet formats.
The decomp also preserves the save format, so players can keep their existing saves.

For readability, the implementation can differ in source structure, memory layout and exported
names. The [comparison with the original](deviations.md) covers bug fixes, Windows support,
features from Freelancer: HD Edition, server checks and changes to default settings.
