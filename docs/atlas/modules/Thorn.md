---
module: Thorn
subjects: [missions-and-story, rendering]
---
Thorn runs Lua 3.2 scripts (`.thn`) to create base scenes and story cutscenes. It loads and saves entities and events, then animates them along spline paths using timing curves.

## Entry points
- [[ThornScene]]: scene entities, events and frame updates.
- [[CScriptEngine]]: the script engine object.
- [[src/Engine/Thorn/ThornLuaLoadParser.cpp]]: loading a `.thn` script through Lua.
