# DACOM: component loading and diagnostics

`dacom.dll` loads the engine libraries and creates components by name. `system.dll` creates the system components, such as the renderer and the sound. This page documents the registration and creation of components, the `SystemContainer` and the error output. [Engine configuration](../ini/engine-dacom.md) documents `DACOM.INI`, its grammar and the loading of the libraries, and [interface rules](../cross_dll_protocol.md) the calls between modules.

The sources are in `src/Engine/DACOM/` and `src/Engine/System/`, the interfaces in `src/include/DACOM/DACOM.h`. An interface is identified by a string, for example `IID_IProfileParser` (`IIDs.h`).

## Registering and creating a component

A library registers a factory for each component name in its `DllMain` (`RegisterComponentFactory` in `DacomComponentFactory.h`).

- `CreateInstance` finds the factories by the name in the descriptor. The name is not case-sensitive.
- The factories of one name are tried by priority, the highest first, and the last registered first if the priority is the same. The first success is the result.
- An error is that of the last factory. A name without a factory gives `GR_INTERFACE_UNSUPPORTED`.
- A factory checks the size of the descriptor. `ComponentDesc` has only the name. `AggregatedComponentDesc` also has the outer object and a value, and most engine components require it.

An aggregated component passes `QueryInterface`, `AddRef` and `Release` to its outer object. The base class is `CAggregatedComponent` (`AggregatedComponent.h`).

The INI parser is reached with `QueryInterface` on the component manager:

```cpp
IProfileParser* parser = nullptr;
DACOM_Acquire()->QueryInterface(IID_IProfileParser, (void**)&parser);
```

## SystemContainer

`DALib::Startup` creates one `SystemContainer`. It owns the components listed in [`[System]`](../ini/engine-dacom.md#5-system) of `DACOM.INI`.

`LoadSystemComponents` creates each component with the container as its outer object and logs the result. A component that cannot be created is skipped. Then `Initialize` calls `Initialize` of each component and removes one that fails.

`QueryInterface` on the container asks the components in the order of the file and returns the first match. The order in `[System]` therefore decides which component answers.

`Shutdown` only reaches components with the interface `ISystemComponent`. The components of the game do not have it. They are released with the container.

## Error output

All modules report errors through the function pointer `g_Fdump`, with a level, a format and arguments. `FdumpAt` adds the file and line.

| Level | Handler of DACOM |
|---|---|
| Fatal, error, warning | Debug output and a dialog. Abort ends the process, Retry breaks into the debugger, Ignore continues; after Ignore on a warning, no more dialogs appear for warnings |
| Other | Debug output |

`Common.dll` and the server replace the handler with their log. Always call through `g_Fdump`, because the pointer changes during startup.

## RegExp

The component `RegExp` is the regular expression library of Henry Spencer, with `\<`, `\>`, `\d`, `\s`, `\n`, `\r` and `\t`. It uses static data, so only one thread can use it at a time. The strings of the caller must stay valid while the object uses them.
