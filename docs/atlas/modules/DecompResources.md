---
module: DecompResources
subjects: [hud-and-interface]
---
DecompResources stores translated strings for decomp features in one table per language. The client and server look up each string by ID from `DecompStrings.h`. If the DLL or translation is missing, they use the built-in English text. The decomp uses the original resource DLLs of the game installation as shipped.
