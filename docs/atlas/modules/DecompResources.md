---
module: DecompResources
subjects: [hud-and-interface]
---
DecompResources stores translated strings for decomp features in one string table per language. The programs look a text up by the id of its constant in `DecompStrings.h` and show the built-in English text when the DLL or the entry is missing. The original game's resource DLLs are not built: they come from the game installation.
