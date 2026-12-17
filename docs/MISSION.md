# Mission

Freelancer Decomp reconstructs the client, dedicated server and engine in readable C++.
Developers can build, inspect and modify the game with current tools.

By default the decomp preserves the gameplay values, economy, AI, physics and packet formats of
Freelancer 1.1, because clients and servers must agree on them.
The decomp also preserves the save format, so players can keep their existing saves.

For readability, the implementation can differ in source structure, memory layout and exported
names. The [comparison with the original](deviations.md) covers Windows support and changes to
default settings. [Fixed bugs](retail_bugs_fixed.md), [features from Freelancer: HD Edition](hd_edition.md)
and [server checks](security.md) have their own pages.
