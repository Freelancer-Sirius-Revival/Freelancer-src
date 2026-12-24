# Thorn: scene scripts, curves and paths

`Thorn.dll` loads and plays scene scripts (`.thn`) for menus, rooms and cutscenes. It also provides the curves and paths that the scripts use. This page documents loading, the ownership of scene objects, the binding of entities to game objects and the curve names. The sources are in `src/Engine/Thorn/`, the interfaces in `src/include/Thorn/Thorn.h` and `Controls.h`.

[thorn_thn_format.md](thorn_thn_format.md) documents the format of the scripts and [Thorn scenes](../architecture/thorn-scenes.md) an example in space.

| User | Task |
|---|---|
| `src/Game/Common/Bases/ThornScript.cpp` | Creates `IScriptEngine` and loads a script |
| `src/Game/Common/Bases/RoomData.cpp` | Reads the entities of a room and releases the engine |
| `src/Freelancer/Client/GameFlow/Thorn` | Creates the objects of a scene, binds them to the entities and passes the time |

## Loading

A script is a Lua 3.2 program, as text or as compiled code (first byte 0x1B). All scripts of the game are compiled. `src/Engine/Thorn/lua32/` has Lua 3.2.2 with the patches listed in `ORIGIN.txt`. A newer Lua cannot read these files.

1. The program runs once. The base, mathematics and file functions of Lua are available, the string functions are not.
2. The loader reads the global tables `entities` and `events` and the number `duration`. Only `entities` is required.
3. It creates an entity or event in C++ for each entry. Events refer to entities by name.

Playing does not run Lua. Saving writes the scene as Lua text (`ThornSceneSave.cpp`).

Rules for the code between Lua and C++ (`ThornLuaLoadParser.cpp`):

- One Lua state serves all engines and threads, so only one script can be loaded at a time.
- A string from Lua belongs to Lua. Copy it if it is needed after the load.
- An error in Lua leaves the function with `longjmp`. Destructors in between do not run.
- Scripts use seconds, the scene uses integer milliseconds.

## Scene and events

`ThornScene` owns its entities and events. The lists of waiting and active events only refer to them.

- Each kind of entity and event is a class (`ThornEntity.h`, `ThornEvent.h`). The class does not change after creation.
- A callback can change the scene. Code that continues after a callback must not use a saved iterator.
- Stopping and restarting keep the scene. Clearing it destroys both.

### Entity binding

The caller creates the objects of a scene and binds each to its entity.

- `Attach` queries the object for the interfaces in `Controls.h` that the class of the entity uses. The entity holds a reference to each. An interface that the object does not have is left out, and events that need it do nothing.
- A second `Attach` replaces the first one. `Detach` unbinds the object. `Attach` with null is not a replacement for `Detach`.
- The event `ATTACH_ENTITY` connects two entities. `CONNECT_HARDPOINTS` connects two hardpoints of their objects.

### Adding an entity or event type

1. Add the type and its descriptor to `Thorn.h`.
2. Add the class and its case in `CreateThornEntity` or `CreateThornEvent`.
3. Add the reading of its fields in `ThornLuaLoadParser.cpp` and the writing in `ThornSceneSave.cpp`.

## Curves and paths

A script names a curve by its component name (`CLSID`):

| Name | Course |
|---|---|
| `CatmullRomPCurve`, `ThornParamCurve` | Smooth curve through all keys |
| `LinearPCurve`, `ThornLPCurve` | Straight lines between the keys |
| `SmoothPCurve` | Slow start and slow end between two keys |
| `StepPCurve` | The value of the last key until the next one |
| `RampUpPCurve` | Slow start and fast end between two keys |
| `RampDownPCurve` | Fast start and slow end |
| `BumpOutPCurve` | As `RampDownPCurve` where the value rises, as `RampUpPCurve` where it falls |
| `BumpInPCurve` | The reverse of `BumpOutPCurve` |
| `FreeFormPCurve` | Keys with their own tangents |

`LinearPCurve` is registered twice, and DACOM creates the variant registered last. `ThornParamCurve` and `ThornLPCurve` do not allow negative values.

`CV_CRSplinePath` is a path of positions, `CV_CROrientationSplinePath` one of positions and orientations. Both are Catmull-Rom splines. A path is stored in a script as a string (`IPersistString`).
