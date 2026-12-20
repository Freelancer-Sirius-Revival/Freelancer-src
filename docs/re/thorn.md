# Thorn: `.thn` scripts, curves and paths

`Thorn.dll` is a DACOM component. It loads scene scripts (`.thn`: menu intros, rooms, cutscenes), stores the entities and events that they describe, and plays them back frame by frame. The embedded Lua 3.2 reads the script, and a native C++ scene holds the result. Thorn also provides parametric curves and spline paths. This page documents the components, the boundary between Lua and C++, the ownership of scene objects and the curve and path objects. The format itself is described in [thorn_thn_format.md](thorn_thn_format.md).

The implementation is in `src/Engine/Thorn/`. Function comments document original addresses and exact arithmetic. The public headers are `src/include/Thorn/Thorn.h` and `Controls.h`. See [intentional changes](../deviations.md), [fixed bugs](../retail_bugs_fixed.md), [preserved bugs](../retail_bugs_kept.md) and [cross-module interface rules](../cross_dll_protocol.md).

| Part | Files |
|------|-------|
| DACOM factories | `Thorn.cpp`, `ThornInternal.h` |
| Script engine and its facets | `ScriptEngine.cpp` |
| Lua/native boundary and descriptors | `ThornLuaLoadParser.cpp`, `lua32/` |
| Scene, entities, events, playback | `ThornScene.h`, `ThornScene.cpp` (scene, tick), `ThornEvent.h` (the event classes), `ThornEvent.cpp` (their descriptors), `ThornEventPlayback.cpp` (their playback), `ThornEventMath.cpp` (the math helpers of the event playback), `ThornEntity.h` and `ThornEntity.cpp` (the entity classes), `ThornLight.cpp` (light defaults and conversion), `ThornSceneSave.cpp` (saving), `ThornSceneHelpers.cpp` and `ThornSceneInternal.h` (helpers the three share) |
| Curves and paths | `ParamCurve.cpp`, `SplinePath.cpp`, `SplineQuaternion.cpp` (quaternion helpers of the paths), `SplineMath.h` |

## Components

Factories are registered when the DLL loads. The component name selects the factory, and `QueryInterface` selects the interface of an object that already exists. The display name of a curve cannot replace the component name in the `CLSID` of a script.

| Registration name | Object |
|-------------------|--------|
| `IScriptEngine` | Scene engine; facets `IGeoTransformControl` (scene coordinate system) and `IScriptControl` (playback) |
| `CatmullRomPCurve`, `ThornParamCurve`, `LinearPCurve`, `ThornLPCurve`, `SmoothPCurve`, `StepPCurve`, `RampUpPCurve`, `RampDownPCurve`, `BumpOutPCurve`, `BumpInPCurve`, `FreeFormPCurve` | Parametric curve, `IParamCurve` |
| `CV_CRSplinePath`, `CV_CROrientationSplinePath` | A single path object: `ICRSpline`, `IMotionPath`, `IPersistString` |

`LinearPCurve` is registered twice with the same priority: the plain linear evaluator and a Hermite-based variant. DACOM tries the factory registered last first, so `CreateInstance("LinearPCurve")` creates the Hermite-based variant.

The engine and spline factories support a controlling outer object and a separate inner unknown. The curve factories do not use the aggregation fields of the descriptor. All Thorn factories require the `0x14`-byte `AggregatedComponentDesc` (`DACOM.h`).

**Scene loading and playback**

- `Common` creates `IScriptEngine` through DACOM and gives it the file system (`src/Game/Common/Bases/ThornScript.cpp`).
- `RoomData` (`src/Game/Common/Bases/RoomData.cpp`) takes descriptors and properties from the engine to build a room, and then releases the engine.
- The client script object (`src/Freelancer/Client/GameFlow/Thorn/Script.cpp`, `ScriptSpawn.cpp`) holds the engine, creates external objects from descriptors, binds them to entities and passes the time.

## Lua 3.2 and loading

`src/Engine/Thorn/lua32/` contains Lua 3.2.2 (origin and local patches in `ORIGIN.txt`, licence in `COPYRIGHT`). `_VERSION` is `"Lua 3.2"`, and the bytecode format version is `0x32`. Replacing it with Lua 4 or 5 would change both the API and the format.

The base library, math and I/O are available to scripts. The string library is built for the I/O helper functions but is not available to scripts.

The text parser is the same file as in `luaprofile` (`lparser_stub.c` includes `LuaProfile/lua32/src/lparser.c`). Thorn maintains its own VM and Lua state. Loading `.thn` files bypasses both luaprofile's `ILua` and the INI parser (`IProfileParser`).

The boundary between Lua and C++:

- `.thn` is read through `IFileSystem` and executed as a Lua chunk. A first byte of ESC means bytecode. Otherwise the chunk is text.
- The chunk must produce an `entities` table. `events` may be missing. The duration comes from `duration`.
- After execution, the loader walks `entities`, then `events` through `foreach`. It creates native entities and finds their handles by the names in the events.
- Lua stores only the description of the input. C++ owns the scene, the event descriptors and the control of external objects.
- Native events and controllers perform playback. An ordinary step does not execute the Lua chunk again.
- Saving a scene writes Lua text from the native state. Bytecode is not compiled.
- **There is one shared VM per module.** It is not one per file or per `IScriptEngine`. The Lua 3.2 API works through a globally selected `lua_state`. The loader object selects the VM when it is created and restores the previous value when it is destroyed. The current engine, the COM context, the scene, the handle of the entity being processed and the table from names to handles are module state. They are borrowed, without `AddRef` or `Release`. A load is therefore not a transaction: a nested load from a tag method overwrites these values. Several threads cannot work on one VM at the same time.
- `lua_Object` is a handle of the C API and not a pointer. Temporary handles live between `lua_beginblock` and `lua_endblock`. A string from Lua belongs to the VM, so a long-lived copy must be made. Reading a table may invoke a tag method and the GC. VM errors go through `setjmp` and `longjmp`, and C++ destructors are not called on such a jump.
- Time is in seconds in `.thn`, and in integer milliseconds inside the scene and the schedule.
- Names from Lua are borrowed for the duration of the factory call. The factory copies them.

## Scene, events, ownership

`CScriptEngine` owns `ThornScene`: the entity registry and the master collection of events. Pending and active events hold borrowed references. Separate time nodes own the stop times. The order of active events takes the dependencies between entities into account.

A callback may change the scene during traversal. The selected node, its payload and the saved receiver therefore have different lifetimes. Looking up by key again after a callback does not replace reading the selected node.

Stop and restart keep the loaded scene. A full clear destroys events and entities. Pause, reset and loop are separate state transitions.

Each entity kind is its own class (`CThornCompoundEntity`, `CThornCameraEntity`, `CThornLightEntity`, `CThornSoundEntity`, `CThornSceneEntity`, `CThornMotionPathEntity`, `CThornPsysEntity`, `CThornMarkerEntity`), built by `CreateThornEntity` from the type at creation. The class stays when the public field `Snap.Type` changes as a descriptor is applied. The playback tests `Snap.Type` and then reaches the kind's properties through the class; an entity whose class does not match its `Snap.Type` gets nothing from such an event. Descriptor packets are initialised before the Lua fields are parsed (the content of the uninitialised heap in the original is not reproduced). Each event type is its own class as well (`CThornUserEvent`, `CThornPathEvent`, `CThornIKEvent` and so on; the eight property animations share `CThornPropertyAnimEvent`), built by `CreateThornEvent` from the descriptor's type. An event keeps its typed descriptor record as its state; `GetDesc` returns that record, and the loader fills a record of the same type on the stack and passes it to `AddEvent`. The USER field is passed to the context without interpretation.

### Entity binding

Binding connects an entity created by the script to a DACOM object supplied by the client.

- `ThornScene::Attach` finds the entity and requests the needed controls (`Controls.h`) through `QueryInterface`. Events read the stored QI references. The raw `EngineObj` does not replace them and gets no `AddRef` because of `Attach`.
- The entity's class chooses the set of controls.
- A repeated bind releases the previous reference immediately before the QI. The references belong to the entity. A bind may be partial: one control present and the others absent.
- `ATTACH_ENTITY` changes the link and the relative transform of entities that already exist. `CONNECT_HARDPOINTS` passes the names of two hardpoints through the compound control. These are different operations. `parent_hardpoint` belongs to CONNECT.
- `Detach` does the specific unbind. `Attach(null)` does not replace it.
- Unbinding and deleting an entity are different cleanup sequences. Unbinding CAMERA or MONITOR removes the mutual monitor links. Deletion separately owns the local nodes. The destructor is not a repeated `Detach`.
- The scene coordinate system is a live owner, and entities and events hold borrowed references to it. It differs from the geo control of an external object. The geo and script facets of `CScriptEngine` share one identity, and they are not interchangeable.

## Curves and paths

`CParamCurve` (`ParamCurve.cpp`) unifies the curve families. `CurveSpec` selects the evaluator and the rebuild policy:

- Catmull-Rom and linear interpolation have their own evaluators.
- Smooth, Step, Ramp, Bump and FreeForm use Hermite data.
- `ThornParamCurve` and `ThornLPCurve` change the rebuild policy and leave the polynomial as it is.

Curve data is in three places: the keys by signed ID (`m_Keys`), a copy of the keys sorted by time for evaluation (`m_SortedKeys`), and, for the Hermite curves, the knots built from the keys (`m_Knots`).

The calling event determines when the curve repeats. The public interface returns a `float`. Internally the decomp passes `ThornExtendedProgress` to preserve intermediate precision. This type is specific to the decomp.

`CSplinePath` (`SplinePath.cpp`) keeps its points, orientations, times and arc-length sample rows in one record of vectors (`SplineCore`); index 0 and the entries after the last real point are ghost points. Changing the points or the OPEN/CLOSED mode requires a consistent rebuild. `IMotionPath` reads the path, and `IPersistString` loads and saves its string form. Both are facets of the same owner.

The MOTION_PATH entity stores the saved persist descriptor and the runtime `IMotionPath` reference separately: they have different QI paths and different lifetimes.

## Known limits

- The `.thn` files of the shipped game (1,423 files in `DATA/SCRIPTS`) are bytecode (`ESC Lua 0x32`). The text path of the parser is tested by saving a scene and loading it again.
