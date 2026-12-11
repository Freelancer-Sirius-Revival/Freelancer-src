---
module: dacom
subjects: [data-files-and-archetypes]
---
The root of the engine's component system: the component manager that loads the libraries listed in `DACOM.INI`, registers their factories and hands out components, the built-in ini parser of the engine DLLs and the diagnostic log handler.

## Entry points
- [[DACOM_Acquire]]: the entry that gives a caller the component manager.
- [[src/Engine/DACOM/DACOM.cpp]]: the component manager and the library loader.
- [[src/Engine/DACOM/INIParser.cpp]]: the engine's ini parser.
