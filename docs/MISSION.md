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

The decomp adds features only to reach parity with what Freelancer development offered before
the decomp existed: the fixes and options of [Freelancer: HD Edition](hd_edition.md), its single
player console and its FLHook server extension. Both are [plugins](plugins.md). FLHook is in
`plugins/flhook`, off by default, and not all of it is ported yet. It exists only for this parity and is no
sign of further work on FLHook: new server extensions belong in a framework that is better integrated
into the open-source game.

Changes to `src` for this are kept to the minimum that parity needs: the plugin interface, the
hooks a plugin calls and the settings it reads. Each such change is marked `Decomp-only` in a
source comment, and the documentation describes it.

No features beyond this parity are planned. The plugin interface exists to carry this existing
work over, not as the way to extend the game: with the source available, a new feature is better
made in `src`.
