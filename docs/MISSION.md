# Mission

Freelancer Decomp reconstructs the client, dedicated server and engine in readable C++.
Developers can build, inspect and modify the game with current tools.

The decomp preserves the economy, AI, physics and packet formats of Freelancer 1.1, because
clients and servers must agree on them. Its other default settings are those of Freelancer: HD
Edition, and each has a setting that restores the original behaviour.
The decomp also preserves the save format, so players can keep their existing saves.

For readability, the implementation can differ in source structure, memory layout and exported
names. The [comparison with the original](deviations.md) covers Windows support and changes to
default settings. [Fixed bugs](retail_bugs_fixed.md), [features from Freelancer: HD Edition](hd_edition.md)
and [server checks](security.md) have their own pages.

## Features beyond the original

The decomp adds only features that existed for Freelancer before the decomp: the fixes and options
of [Freelancer: HD Edition](hd_edition.md), its single player console and its FLHook server
extension. The console and FLHook are [plugins](plugins.md) and on by default, as in HD Edition.

Changes to `src` for these two plugins are limited to the plugin interface, its hooks and the
settings that a plugin reads. Each such change is marked `Decomp-only` in a source comment and
described in the documentation.

No features beyond this parity and no further work on FLHook (`plugins/flhook`) are planned. New
server extensions belong in a framework that is better integrated into the open-source game, and
new features of the game are better made in `src` than as plugins.
