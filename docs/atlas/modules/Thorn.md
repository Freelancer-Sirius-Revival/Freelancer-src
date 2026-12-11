---
module: Thorn
subjects: [missions-and-story, rendering]
---
The cut-scene engine: it loads `.thn` scripts through its Lua 3.2 interpreter into scenes of entities and events, plays them with spline paths and curves, and saves them again. The game uses it for the scenes of bases and story cut scenes.

## Entry points
- [[ThornScene]]: a scene: entities, events and the per-frame tick.
- [[CScriptEngine]]: the script engine object.
- [[src/Engine/Thorn/ThornLuaLoadParser.cpp]]: loading a `.thn` script through Lua.
