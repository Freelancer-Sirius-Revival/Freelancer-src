---
module: dacom
subjects: [data-files-and-archetypes]
---
DACOM loads the libraries in `DACOM.INI`, registers component factories and supplies components to callers. It also provides the INI parser and diagnostic logging for engine DLLs.

## Entry points
- [[DACOM_Acquire]]: the entry that gives a caller the component manager.
- [[src/Engine/DACOM/DACOM.cpp]]: the component manager and the library loader.
- [[src/Engine/DACOM/INIParser.cpp]]: the engine's ini parser.
