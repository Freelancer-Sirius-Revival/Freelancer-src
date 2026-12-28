# Client: states, interface and HUD

`freelancer.exe` has the window, the input, the interface and the rendering of the game. This page documents the client states, how windows and HUD elements are created, how input reaches them and the widescreen mode.

| Topic | Page |
|---|---|
| Startup and shutdown | [Startup and module wiring](../architecture/startup-and-module-wiring.md#client-startup) |
| Order of work in a frame | [Game loop](../architecture/game-loop.md) |
| Drawing of space and rooms | [Frame draw order](../architecture/frame-draw-order.md) |
| Rooms, scenes, characters | [Base interiors](../architecture/base-interiors-and-characters.md), [Thorn scenes](../architecture/thorn-scenes.md) |
| Effects | [Alchemy effects](../architecture/alchemy-effects.md), [asteroid fields and nebulae](../architecture/asteroid-fields-and-nebulae.md) |
| Key map, options, fonts, cameras | [Client UI configuration](../ini/client-ui-config.md) |

## Client states

One client state is active at a time. Its class implements `IEnvironment` (`Core/IEnvironment.h`) and owns the interface and drawing of the state.

| State | Class |
|---|---|
| `CLIENT_STATE_MENU` | `CIntroFocus`, main menu and multiplayer pages |
| `CLIENT_STATE_BASE` | `CGF`, rooms of a base |
| `CLIENT_STATE_SPACE` | `CSpaceApp`, flight |
| `CLIENT_STATE_MISSION_BRIEFING` | `CMissionBriefing`, between a launch and space |

`Update` draws a frame and returns the next state. `EnterClientState` (`Core/ClientState.cpp`) changes it. `CLIENT_STATE_LOAD_GAME` logs in the queued character and enters the state in which it was saved. A queued load (`QueueLoadGameCharacter`) replaces the returned state.

## Windows

`CWin3D` (`Interface/Win3D.h`) is the base of all windows and controls. The windows form a tree that is updated, drawn and searched for the control under the mouse.

- `CWinControl` reads a window from its INI file ([window definitions](../ini/client-ui-config-windows.md)). The file names each control by its class.
- A global `CWinfactory<T>` object registers a class under a name of at most 31 characters. A new control needs a class and such an object.
- The windows of the game are in `NeuroNet`, the pages of the menu in `Interface/Pages`.

## HUD elements

[`hud.ini`](../ini/client-ui-config-windows.md#4-hudini) lists the HUD elements. For each section, `LoadHUDElementsFromINI` (`Space/HUD/HUD.cpp`) creates a `CHUDItem` with the factory registered under the name of the section.

To add an element:

1. Derive a class from `CHUDItem` and override `Init`, `Render` and, for commands, `HandleCommand`.
2. Add a global factory with the name of the section.
3. Add the section to `hud.ini`.

## Input

The key map turns a key or mouse button into a command (`UserCmd` in `Interface/EventHandler.h`). A new command needs a value there and a name at the same index of `KeyMapNicknames.inc`.

The handlers of a command are called in the reverse order of their registration. The first one that returns true consumes the command. Some handlers register in constructors of global objects, so the order of these constructors decides which one gets a click first. `GF.cpp` uses `#pragma init_seg(lib)` to register the hotspots of a room before the windows, so that a window gets the click. Check this order when you add a global handler for a mouse command.

## Fog

Code that draws in space sets the fog with `FogApplyColorAndRange`. It selects table fog or vertex fog by the device ability `DEVICE_ABILITY_FOG_W`. With vertex fog the fog factor is the alpha of the specular colour, so a vertex format with a specular colour of 0 is drawn completely in the fog colour. Additive effects use black fog.

## Widescreen

A camera stores the horizontal angle of a 4:3 picture. On a wider surface `WidescreenHorPlusScale` (`Core/Widescreen.h`) widens it, so the vertical angle stays and more is visible at the sides. A viewport that does not span the surface, such as the target view, is not changed.

Some rooms are built for the 4:3 picture only. `GameFlow/RoomWideViews.cpp` lists these views by set script and camera, with the largest scale that the set covers, or with a smaller distance of the near plane.

The interface keeps its 4:3 layout in the middle. `WidescreenHUDShiftScope` moves the windows in the corners of the HUD to the edges while they are drawn and tested for the mouse. Code that needs the width of the interface uses `WidescreenEquivalentSurfaceWidth`, not the width of the surface.

[Deviations](../deviations.md#widescreen) describes what a player sees.
