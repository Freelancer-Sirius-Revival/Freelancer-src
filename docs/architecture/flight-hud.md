---
title: "Flight HUD: elements, drawing and data"
summary: The elements that hud.ini creates in space, their lifetime, the two points of the frame where they are drawn, the source and refresh interval of their data, and the path from a manoeuvre button to the autopilot of the ship.
cover: media/flight-hud/cover.svg
schematic: media/flight-hud/schematic.svg
tags: [Architecture, Ships, Modding]
audience:
  - contributors
  - modders
symbols:
  - CHUDItem
  - LoadHUDElementsFromINI
  - HUDElementListRender
  - HUDIsMousePickBlocked
  - CHUD_Core::Draw
  - CHUDTargetableObjects::Render
  - CHUD_ContactList::RebuildContacts
  - CHUD_Maneuvers::RequestManeuver
depends_on: []
pipeline_test: false
---

## Scope

This guide documents the panels, markers and gauges that the client shows while the player is in space. The code is in `src/Freelancer/Client/Space/HUD`. The NeuroNet bar and its panels, mouse input and the key map also exist on bases and are part of the [interface framework](#/guide/hud-and-interface).

| Part | Code | Section |
|---|---|---|
| List of elements, factories, `hud.ini` | [[src/Freelancer/Client/Space/HUD/HUD.cpp]] | [Elements](#/guide/flight-hud?section=elements-of-hud-ini), [Lifetime](#/guide/flight-hud?section=lifetime) |
| Drawing | [[CHUDCamera::DrawScene]], [[Win3DDrawAll]] | [Two ways of drawing](#/guide/flight-hud?section=two-ways-of-drawing) |
| Data | The classes of the elements | [Data](#/guide/flight-hud?section=data-of-the-elements) |
| Conditions for input and drawing | [[HUDIsMousePickBlocked]] | [Hidden and blocked HUD](#/guide/flight-hud?section=hidden-and-blocked-hud) |
| Manoeuvre buttons | [[CHUD_Maneuvers]] | [Example](#/guide/flight-hud?section=example-the-goto-button) |

## Elements of hud.ini

[[LoadHUDElementsFromINI]] creates one element for each section of `DATA\INTERFACE\hud.ini` after `[HUD]`. Each class has a global factory object [[CHudfactory]] with the name of its section. The elements form a list in the order of the file.

:::media media/flight-hud/hud_panels.png
caption: The HUD near Planet Manhattan. Yellow, the root windows, with the frame of HUD_ContactList round its filter buttons and that of NN_MainButton round the NeuroNet bar, which is not a HUD element. Cyan, two child controls. The bracket and the name in the middle are drawn by CHUDTargetableObjects.
alt: Frames with window names round the manoeuvre bar, NeuroNet bar, target panel, contact list filters, gauges and status panel.
symbols: [CHUD_Maneuvers, CHUDTarget, CHUD_ContactList, CHUD_Core, CHUD_Status]
recipe: tools/harnesses/fl_probe/scenarios/scene_flight_hud.ini
:::

| Section | Class | Shows |
|---|---|---|
| `[Receiver]` | [[CHUD_Receiver]] | Window and portrait of a radio message |
| `[Waypoint]` | [[CHUD_Waypoint]] | The marker in space of the present waypoint |
| `[Status]` | [[CHUD_Status]] | Player's ship, weapon list, repair kits and shield batteries |
| `[Target]` | [[CHUDTarget]] | The target and its parts, buttons to hail, trade and scan |
| `[Core]` | [[CHUD_Core]] | Power, shield and hull bars, speed and thruster charge |
| `[ContactList]` | [[CHUD_ContactList]] | List of objects near the ship, in the frame of the target panel |
| `[Maneuvers]` | [[CHUD_Maneuvers]] | Manoeuvre bar and cruise button |
| `[Steer]` | [[CHUD_Steer]] | Arrow from the screen centre during mouse flight |
| `[Targetable_Objects]` | [[CHUDTargetableObjects]] | Brackets, target reticle, lead markers, alerts, mouse cursor |
| `[DamageIndicator]` | [[CHUD_DamageIndicator]] | Arrows on the side of a hit |
| `[CruiseProgress]` | [[CHUD_CruiseProgress]] | Charge of the cruise engine |

Only `[Receiver]`, `[Maneuvers]`, `[Steer]` and `[Button]`, which adds a button of its own, read keys ([hud.ini](../ini/client-ui-config-windows.md#4-hudini)). Positions, sizes and meshes of the other elements are constants in the code. A section that is removed from the file removes its element. `[Waypoint]`, `[Status]`, `[Target]` and `[Targetable_Objects]` are needed by other code, so the decomp creates them anyway and writes an error to the log.

> **Original bug, fixed in the decomp:** [CB-023](../retail_bugs_fixed.md#cb-023)
>
> The manoeuvre bar has four buttons, but the game reads every `maneuver` line. With more than four lines it reads past the buttons.

## Lifetime

1. `CSpaceApp::Init` creates the NeuroNet bar, then the player's ship, then calls [[LoadPlayerCockpit]]. This function loads the cockpit of the ship and the elements of `hud.ini`.
2. [[CHUDCamera::Attach]] passes the ship to every element through [[CHUDItem::SetTarget]]. The elements keep a watcher that becomes empty when the ship is deleted.
3. [[HUDElementListShutdown]] deletes all elements when the player leaves space. Docking and launching therefore create the HUD again, and a panel cannot keep a value in its members. [[CHUDTarget]] and [[CHUD_Status]] store in the game session whether they are open.

In these classes `m_Target` is the player's own ship. The object that the player has selected is the target of the [[CShip]].

## Two ways of drawing

```mermaid
flowchart TD
  Frame["CSpaceApp::DrawSpaceFrame"] --> Camera["DrawScene of the active camera"]
  Camera --> Scene["3D scene"]
  Scene --> List["HUDElementListRender"]
  List --> Render["Render: waypoint, steering arrow, brackets, cursor"]
  Frame --> Windows["Win3DDrawAll"]
  Windows --> Draw["Draw: gauges, target, status, contact list, manoeuvres"]
  Draw --> Text["icons, then texts"]
  %% anchor Frame -> CSpaceApp::DrawSpaceFrame
  %% anchor Camera -> CHUDCamera::DrawScene
  %% anchor List -> HUDElementListRender
  %% anchor Render -> CHUDTargetableObjects::Render
  %% anchor Windows -> Win3DDrawAll
  %% anchor Draw -> CHUD_Core::Draw
  %% anchor Text -> UIOverlayPrepPipeline
```

[[HUDElementListRender]] calls `Render` of each element in the order of `hud.ini`. Four classes override it:

| Class | Work in `Render` |
|---|---|
| [[CHUDTargetableObjects]] | Draws all markers over the 3D scene |
| [[CHUD_Steer]] | Draws the steering arrow |
| [[CHUD_Waypoint]] | Moves and turns the waypoint marker and goes on to the next waypoint |
| [[CHUD_ContactList]] | Shows or hides its window, depending on the mode of the target panel. The list itself is drawn in `Draw`. |

All elements except [[CHUD_Steer]] are also root windows of the interface. Those with a `Draw` function are drawn by [[Win3DDrawAll]] after the list, sorted by layer and depth. The order of the sections in `hud.ini` has no effect on them.

The whole frame is in the [draw order guide](#/guide/frame-draw-order).

## Data of the elements

The panels, gauges and markers read the objects of the client themselves. Events are passed to two elements: a hit to [[CHUD_DamageIndicator]] and a radio message to [[CHUD_Receiver]].

A hit lights the arrow that is nearest to its source, seen along the nose of the ship. A shot or an explosion from behind also lights all four arrows, and one from the front lights none.

> **Original bug, fixed in the decomp:** [CB-348](../retail_bugs_fixed.md#cb-348)
>
> The areas of the four arrows are turned by 22.5 degrees. A hit from the right and 30 degrees above lights the arrow at the top.

| Shown | Source | Refresh |
|---|---|---|
| Power, shield, hull, speed, thruster | The [[CShip]] of the player, in [[CHUD_Core::Draw]] | Every frame. The text of a number is built only when the number changes. |
| Brackets and lead markers | The scan list of the ship's scanner and a ray through the cursor, in [[CHUDTargetableObjects::Render]] | Every frame |
| Target panel | The target of the player's ship, in [[CHUDTarget::Update]] | Target every frame, name and labels every second |
| View of the player's ship | The player's ship, in [[CHUD_Status::DrawViewObject]] | Every frame |
| Contact list | The objects of the client in range, in [[CHUD_ContactList::RebuildContacts]] | `[ContactList] rebuild_interval`: 1.5 seconds, 3 in the original. At once after a change of the filter or when an object is gone. The visible rows every frame. |
| Counts, weapon list, loot button | The equipment list of the player, in [[CHUD_Status::RefreshCountsAndRows]] | `[StatusPanel] refresh_interval`: 0.1 seconds |
| State of the manoeuvre buttons | The behaviour interface of the ship, in [[CHUD_Maneuvers::UpdateButtons]] | Every frame |

A ship without a scanner has no brackets, because its scan list is empty. The contact list still works: it takes objects from the client's object database and uses the scanner only for the range. Without a scanner the range is `[Hud] default_radar_range`, 2,500 m.

:::excerpt CHUD_Core::Draw
from: float powerRatio = 0.0f;
to: DrawBars\(POWER_GAUGE_DESIGN_Y
caption: The power bar is computed from the ship in the frame that shows it.
:::

A click in the contact list, on a bracket or on a part in the target panel calls [[SpaceSendSetTarget]]. It sets the target of the player's ship. The panels read the target from the ship in the next frame.

## Hidden and blocked HUD

[[HUDIsMousePickBlocked]] returns true while the HUD takes no input: a window that holds the screen is open (for example the options or a mission offer), the ship jumps, the mouse cursor is not drawn, the game is paused, the player changes between base and space, or the player in space has no ship. The elements test it before they react to commands and to the mouse.

| Cause | Effect |
|---|---|
| Cutscene bars visible | Panels are not drawn, except the arrows of [[CHUD_DamageIndicator]]. [[CHUD_Maneuvers::OnEvent]] ignores its commands. |
| Cursor hidden by a script | Panels are not drawn and [[HUDIsMousePickBlocked]] is true. |
| `[Hud] hide_key` pressed once | The panels and markers are not drawn. Keys still work. |
| `[Hud] hide_key` pressed twice | The cursor is hidden too. |
| `autohide_maneuver_bar` in `PerfOptions.ini` | [[CHUD_Maneuvers::Draw]] draws the bar only while the mouse is over it or its tab. |

> **Original bug, fixed in the decomp:** [CB-167](../retail_bugs_fixed.md#cb-167)
>
> The manoeuvre bar is hidden during the launch and does not update its buttons. In the first frames after the launch it shows wrong buttons.

## Example: the Goto button

`maneuver = Goto, 3051, 3101, interface\HUD\MNVR_goto.3db, interface\HUD\MNVR_goto_gray.3db` in `[Maneuvers]` creates the button.

1. The constructor of [[CHUD_Maneuvers]] looks up `Goto` twice: as a behaviour of the ship and in a table of commands, which gives `USER_MANEUVER_GOTO`. The button gets this command.
2. A click calls [[CNNButtonControl::Activate]], which posts the command. The Goto key sends the same command from the key map.
3. [[CHUD_Maneuvers::OnEvent]] returns if the HUD is blocked or the player has no ship. Otherwise it searches the manoeuvre with this command.
4. [[CHUD_Maneuvers::ActivateManeuver]] asks the ship whether the behaviour is possible, queues the voice message and calls [[CHUD_Maneuvers::RequestManeuver]].
5. [[CHUD_Maneuvers::RequestManeuver]] fills a goto directive with the target of the ship, or with a point ahead of it when there is no target. `SetCurrentDirective` gives it to the autopilot. With a target it also tells the server the manoeuvre.
6. In the next frame [[CHUD_Maneuvers::UpdateButtons]] sees the current behaviour of the ship and lights the button.

:::excerpt CHUD_Maneuvers::ActivateManeuver
from: if \(behavior->ExternalPlayerEvaluate\(id\) != EVAL_UNAVAILABLE\)
to: RequestManeuver\(maneuver->BehaviorID, false\);
caption: The behaviour is checked, then announced and requested.
:::

A `maneuver` line with another behaviour name has no command. Its button reports the click to [[CHUD_Maneuvers::OnControlNotify]], which calls [[CHUD_Maneuvers::ActivateManeuver]] directly, and no key is connected with it.

## Wide screens

The positions in the code are those of a 4:3 screen. On a wider screen, `HUD_Status` and the NeuroNet bar move to the right edge, and `HUD_Target`, `HUD_ContactList`, the radio window and the arrival text to the left edge. The gauges, the manoeuvre bar and the markers stay in place. [Coordinates and wide screens](#/guide/hud-and-interface?section=coordinates-and-wide-screens) describes the method.

[[CHUD_Core]] computes its bars in pixels, without the interface camera. It uses the width of a 4:3 screen of the same height for them. An element that computes with `g_RenderSurfaceWidth` itself needs the same correction ([[WidescreenEquivalentSurfaceWidth]]).

## Adding an element

1. A class that derives from [[CHUDItem]] and, for a panel, from [[CWinControl]]. Its constructor receives the [[INIReader]] at its section and reads the keys.
2. For a panel, a call of `Create(nullptr, nullptr)` in the constructor. The window becomes a root window and [[Win3DDrawAll]] draws it.
3. A global [[CHudfactory]] object with the name of the section.
4. The section in `hud.ini`. A name without a factory writes a warning to the log and is skipped.

The tests at the start of [[CHUD_Core::Draw]] are needed in every new panel: the interface options, the cursor, the player's ship and the cutscene bars. A panel for a corner of the screen also needs an entry in `CornerShare` in [[src/Freelancer/Client/Space/HUD/WidescreenHUDShiftScope.cpp]].
