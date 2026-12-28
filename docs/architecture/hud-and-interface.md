---
title: "Interface framework: windows, controls, input and menu pages"
summary: The window tree of the client, the path of mouse and keyboard input to a control, the reports of a control to its owner, menu pages and NeuroNet windows, coordinates on wide screens, and the files that define meshes, icons, fonts and texts.
cover: media/hud-and-interface/cover.svg
schematic: media/hud-and-interface/schematic.svg
tags: [Architecture, Modding]
audience:
  - contributors
  - modders
symbols:
  - CWin3D
  - CWinControl
  - Win3DUpdateAll
  - Win3DDrawAll
  - WinFactoryCreate
  - HUDDispatchCommand
  - CNNButtonControl
  - CNNMainButton
  - CNavBar
  - CNNRepair
  - CPageServerSelect
  - CUIScroll
depends_on: []
pipeline_test: false
---

## Scope

This guide documents the classes and files that all parts of the client interface share: the menus, the screens of a base, the NeuroNet and the panels in space. The [flight HUD guide](#/guide/flight-hud) covers the elements of `hud.ini` and their data.

| Part | Code | Section |
|---|---|---|
| Window tree, drawing, mouse and key routing | [[src/Freelancer/Client/Interface/Win3D.cpp]] | [Window tree](#/guide/hud-and-interface?section=window-tree), [Mouse input](#/guide/hud-and-interface?section=mouse-input) |
| Commands and key map | [[src/Freelancer/Client/Interface/EventHandler.cpp]], [[src/Freelancer/Client/Interface/KeyMap.cpp]] | [Keys and commands](#/guide/hud-and-interface?section=keys-and-commands) |
| Buttons, texts, bars, lists | [[src/Freelancer/Client/Interface/WinControl.cpp]], `Interface/Controls`, `Interface/UIPage` | [Reports to the owner](#/guide/hud-and-interface?section=reports-to-the-owner), [Lists](#/guide/hud-and-interface?section=lists-and-scroll-bars) |
| Menu pages | `Interface/Pages`, `DATA\INTERFACE\INTRO\PAGE_*.page` | [Kinds of windows](#/guide/hud-and-interface?section=kinds-of-windows) |
| NeuroNet windows | `src/Freelancer/Client/NeuroNet` | [Kinds of windows](#/guide/hud-and-interface?section=kinds-of-windows), [Example](#/guide/hud-and-interface?section=example-a-click-on-repair) |
| Meshes, icons, fonts, texts | `DATA\INTERFACE`, `DATA\FONTS`, the resource DLLs | [Appearance](#/guide/hud-and-interface?section=meshes-and-icons) |

The keys of the INI files are in [client configuration](../ini/client-ui-config.md) and [window definitions](../ini/client-ui-config-windows.md).

## Window tree

[[CWin3D]] is the base class of every window. A window has a parent, a list of children, a name, a position in the space of the interface camera and four flags: active, visible, pickable and unregistered. A window without a parent is a **root window**. A second list, the registry, contains all windows of the tree.

[[CWinControl]] derives from [[CWin3D]] and adds a mesh, an offset from the parent, half extents for the mouse and a tool tip. Buttons, texts and NeuroNet windows derive from it. The [class tree](#/tree/interface-controls) lists them.

:::media media/hud-and-interface/repair_controls.png
caption: The equipment room of a base. Yellow, three root windows. Cyan, some of the child controls of NN_Repair, with their names in the code.
alt: The repair window with frames round its check box, icon, text area, price, scroll bar, total cost and buttons, and frames round the navigation bar and the NeuroNet bar.
symbols: [CNNRepair::Create, CNavBar, CNNMainButton]
recipe: tools/harnesses/fl_probe/scenarios/scene_repair_window.ini
:::

### Creation and deletion

Each window class that is created by name has a global [[CWinfactory]] object with a class name of at most 31 characters. [[WinFactoryCreate]] looks up the class name with case, creates the object, stores the window name and calls `Create`. It returns null when the class is unknown or `Create` returns false. The `Create` of a window creates its children. [[CWin3D::Create]] adds the window to its parent and to the registry and makes it active and visible.

A window is deleted by the code that created it, or it deletes itself when it closes.

| Function | Effect |
|---|---|
| [[CWin3D::HideAndDeactivate]] | The window stays in the tree. It is not drawn, not hit by the mouse and receives `UpdateInactive` instead of `Update`. |
| [[CWin3D::Destroy]] | Hides the window and its children and takes them out of the tree, the registry, the mouse capture and the key focus. The objects stay in memory. |
| [[CWinControl::Destroy]] | The same, and deletes the children. |
| [[CWin3D::DeleteTree]] | Destroys and deletes the window and everything below it. |

### Update and drawing order

[[TickClientFrame]] calls [[Win3DUpdateAll]] once per frame, before the local server and the active client state. It finds the window under the cursor and updates the root windows. A window updates its own children in `Update`. While a modal dialog is open, only that dialog is updated.

[[Win3DDrawAll]] draws the root windows after the 3D scene. The sort keys are, in this order:

1. `DrawLayer` 0: first, in the order of creation.
2. `DrawSubLayer`, from 0 to 7. Only root windows use it.
3. `DrawLayer`, ascending. The NeuroNet uses 99 (`NN_LAYER_BACKGROUND`) to 110 (`NN_LAYER_DIALOG`).
4. The z coordinate, farthest first.

[[CWin3D::DrawChildren]] sorts children by `DrawLayer` and z. The icons of the button montage and the texts of [[CNNTextControl]] are collected and drawn after the windows. A mesh of a later window therefore does not cover them. A window that has to cover texts calls [[Win3DFlushBeforeOverlayDraw]] first.

> **Original bug, fixed in the decomp:** [CA-024](../retail_bugs_fixed.md#ca-024)
>
> The array for sorting has 1024 entries and no limit check. More visible windows under one parent write behind its end and can crash the client.

## Mouse input

```mermaid
flowchart TD
  Poll["MouseFrameUpdate reads the mouse"] --> Queue["MouseDispatchEvents"]
  Queue --> Post["HUDDispatchCommand USER_MOVE, USER_BUTTON0, USER_WHEEL"]
  Post --> Pick["Win3DPick finds the window under the cursor"]
  Pick --> Event["MouseEvent of the control"]
  Event -->|"false"| Parent["MouseEvent of the parent"]
  Event -->|"click"| Notify["TellParent WIN_NOTIFY_CLICK"]
  Event -->|"button with a command"| Command["HUDPostCommand"]
  Notify --> Owner["OnControlNotify of the owner"]
  Command --> Handler["OnEvent of a CEventHandler"]
  Keys["KeyMapRouteInputMessage"] -->|"key not taken by a window"| Handler
  %% anchor Poll -> MouseFrameUpdate
  %% anchor Queue -> MouseDispatchEvents
  %% anchor Post -> HUDDispatchCommand
  %% anchor Pick -> Win3DPick
  %% anchor Event -> CNNButtonControl::MouseEvent
  %% anchor Parent -> CWin3D::MouseEvent
  %% anchor Notify -> CWinControl::TellParent
  %% anchor Command -> HUDPostCommand
  %% anchor Owner -> CWinControl::OnControlNotify
  %% anchor Handler -> CEventHandler::OnEvent
  %% anchor Keys -> KeyMapRouteInputMessage
```

[[MouseFrameUpdate]] reads DirectInput while a frame is drawn and queues the changes. [[MouseDispatchEvents]] sends them as commands before the next frame.

### Window under the cursor

[[Win3DPick]] sends a ray from the interface camera through the cursor and tests every window that is active, pickable and visible, including all its parents. [[CWinControl::HitTest]] tests the ray against the box of `HalfExtents` around the control. Of several hits, the window with the highest rank wins. The rank is the `HitPriority` of the window or, if that is 0, its depth in the tree, so a child is hit before its parent. At equal rank the nearer window wins.

### Movement, click and wheel

| Input | Call | Who ends the search |
|---|---|---|
| Movement | `MouseLeave` of the old window, `MouseEnter` and `MouseOver` of the new one | The picked window only |
| Button | `MouseEvent` of the picked window | The first `MouseEvent` that returns true. [[CWin3D::MouseEvent]] asks the parent. [[CWinControl::MouseEvent]] returns the result of its own hit test, so the area of a window also stops clicks that no button takes. |
| Wheel | `MouseWheelEvent` of the picked window, then the scroll bar beside it or beside one of its parents | The first list found. Decomp only: [[Win3DWheelUnderMouse]] moves it two lines per notch. |

An input that no window takes goes to the key map. A left press that is still not taken starts mouse flight in space ([[NNMainButtonOnUnclaimedMouse]]). `[Hud] other_buttons_through_windows` in [decomp_extended.ini](../ini/decomp_extended.md) sends all buttons except the left one past the windows.

### Mouse capture

A pressed button calls [[CWin3D::PushCapture]]. While a window has the capture, the window under the cursor is searched only within it, and a button event goes to that window first and then to the captured one. [[CNNButtonControl::MouseEvent]] releases the capture when the mouse button goes up and clicks only if the cursor is still over the button. Dialogs such as [[CNNConfirm]] keep the capture until they close, so the windows behind them get no input.

> **Original bug, fixed in the decomp:** [CB-250](../retail_bugs_fixed.md#cb-250)
>
> A drag of a column edge in the server list captures the mouse. When the button is released outside the game window, the capture is not removed and is pushed again with the next press. The buttons of the page then stop working, and a right click can hang the game.

## Keys and commands

A **command** is a number of the `USER_*` list, for example `USER_NAV_MAP`. A [[CEventHandler]] registers for commands with `RegisterEvent` and receives them in `OnEvent`. [[HUDDispatchCommand]] calls the handlers of a command, the newest first, until one returns true. Mouse and keyboard input use the same function: `USER_MOVE`, `USER_WHEEL`, `USER_BUTTON0` to `USER_BUTTON7`, `USER_KEY` and `USER_CHAR` are commands too, and the window manager is one of their handlers.

A key press goes through these steps in [[KeyMapRouteInputMessage]]:

1. `USER_KEY` to the windows. [[Win3DDispatchKey]] calls `KeyEvent` of the window with the key focus. Without a focus it asks all windows until one returns true.
2. `[Hud] hide_key`, if it is set (decomp only).
3. The key bindings of the active groups, the newest group first. A binding with the same key and state sends its command.

`interface\KeyMap.ini` connects keys and commands:

- A `[KeyCmd]` section has a command as `nickname`, its name and description as string IDs, the key state and the default keys. `USER_NAV_MAP` has key 117 (F6).
- A `[KeyMap]` section is a group of commands. `IDR_ALWAYS_PRESENT` is active from the start, `IDR_SPACE` in space and `IDR_COCKPIT` with the HUD camera.
- `UserKeyMap.ini` in the user folder contains the keys that the player has set in the options and replaces the bindings of the game file.

[Key map](../ini/client-ui-config.md#1-key-map) lists the keys and all command names. A new command needs a number in the code. A new key for an existing command needs only the file.

The Esc key sends `USER_CANCEL`. If no handler takes it, the last handler that called `PushCancelHandler` gets `USER_STACKABLE_CANCEL`. The NeuroNet bar, the job board, the news, the repair window and the ship dealer call `PushCancelHandler` when they open and close on that command, so Esc closes the window that was opened last. A text field and some dialogs limit keyboard commands to one handler with [[HUDPushInputFocus]].

## Reports to the owner

A control does not know what its click means. It reports the click in one of three ways.

| Way | Used by | Receiver |
|---|---|---|
| [[CWinControl::TellParent]] with a `WIN_NOTIFY_*` event and a value | Controls of the NeuroNet, the HUD panels and the navigation bar | [[CWinControl::OnControlNotify]] of the parent. It compares the `sender` pointer with its members. |
| `ProcessMessage` with a `WIN_MSG_*` number and a value | Widgets of the menu pages, dialogs | [[CWin3D::ProcessMessage]] of the parent. For `WIN_MSG_COMMAND` the value is the command number of the button. |
| [[HUDPostCommand]] with a command | Buttons with a command ID, for example the NeuroNet bar and the manoeuvre buttons | The registered [[CEventHandler]], as for a key |

:::excerpt CNNButtonControl::Activate
caption: A button with a command posts it like a key. A button without one reports the click to its parent.
:::

| Event | Meaning | Value |
|---|---|---|
| `WIN_NOTIFY_PRESS`, `WIN_NOTIFY_CLICK`, `WIN_NOTIFY_DOUBLE_CLICK` | Left button went down, click, double click | none |
| `WIN_NOTIFY_HIGHLIGHT`, `WIN_NOTIFY_UNHIGHLIGHT` | The mouse came over the control, or left it | none |
| `WIN_NOTIFY_TOGGLED` | A toggle button changed | Non-zero for the second state |
| `WIN_NOTIFY_SCROLL_VALUE` | A scroll bar moved | The new value |
| `WIN_NOTIFY_EDIT_CHANGED` | A text field changed | The text |
| `WIN_NOTIFY_TOOL_TIP` | A tool tip is about to be shown | A return value other than 0 suppresses it |

The owner changes a control through functions such as [[CWinControl::SetText]], [[CWinControl::SetTextIDs]], [[CWinControl::Show]], [[CWinControl::Hide]] and [[CWinControl::Enable]].

## Kinds of windows

| | Menu page | Base screen and NeuroNet window | HUD panel |
|---|---|---|---|
| Base class | `UIPage::CMasterWin` | [[CWinControl]] | [[CHUDItem]] and mostly [[CWinControl]] |
| Layout | Text file `PAGE_*.page`, or code for the main menu | Code in `Create`. The navigation bar also reads `navbar.ini`. | Code, with some keys in `hud.ini` |
| Created by | [[MenuNavState::EnterState]] | [[CNNMainButton]] and [[CNavBar]] on demand | [[LoadHUDElementsFromINI]] when the player enters space |
| Exists | While the menu state is active | From opening to closing. The window of the bar itself: in space and on bases | From entering space to leaving it |
| Drawn by | [[Win3DDrawAll]] | [[Win3DDrawAll]] | [[Win3DDrawAll]] or [[HUDElementListRender]] ([order](#/guide/flight-hud?section=two-ways-of-drawing)) |

### Menu pages

The client state of the menus contains a [[MenuNavState]]. [[MenuNavState::EnterState]] loads the page file, creates the page and keeps it as the active page. [[MenuNavState::PollState]] reads the `Result` of the page in each frame and enters the next state. If a page file cannot be loaded, the game returns to the main menu. [[CTypeSelect]], the main menu, creates its buttons in code and has no page file.

> **Original bug, fixed in the decomp:** [CB-315](../retail_bugs_fixed.md#cb-315)
>
> [[MenuNavState::ReturnFromGame]] keeps its state when the server does not answer. The menu then has no page, and only closing the game helps.

Each line of a page file is one widget: type, name, left, top, width, height and the values of the type. The type is the class name of a factory. Lines that start with `#` or a space are ignored. The code finds a widget by its name, so a renamed or removed widget is missing for the code: [[UIPage::CMasterWin::FindWidget]] writes an error to the log. A line that cannot be read makes the whole page fail.

| Type | Content |
|---|---|
| `UIStaticText`, `UIRichTextWin` | Text |
| `UITextMsgButton` | Button with a mesh, a caption and a command number |
| `UITextEdit` | Text field |
| `UIListBox`, `UITable`, `UIFastTable`, `UIScroll` | Lists and scroll bars |
| `UIWinObject`, `UIWinDeform`, `UIShipViewControl` | Mesh, character, ship |
| `UICycle` | Two arrows to go through values |

`[Developer] menu_layout_frames` draws the bounds of the widgets ([menu layout frames](#/guide/dormant-features?section=menu-layout-frames-menu-layout-frames)).

### NeuroNet windows

[[NNSystemInit]] creates [[CNNMainButton]], the bar at the top right, on entering a base or space. The table `PANELS` in [[src/Freelancer/Client/NeuroNet/NNMainButton.cpp]] has one row per panel: command, class name of the window, icon, tool tip, background and positions. A click on an icon posts the command, for example `USER_NAV_MAP`, as F6 does. [[CNNMainButton::OnEvent]] opens the panel in three steps:

1. [[CNNMainButton::OpenPanel]] slides the icon to the middle.
2. [[CNNMainButton::OnMoveFinished]] scales the background up.
3. [[CNNMainButton::OnScaleFinished]] creates the window with [[WinFactoryCreate]], or shows it if it still exists.

Only one panel is open at a time. On a base, [[CNavBar]] opens the dealers, the repair window, the news and the mission board with the same two animations, and [[CNNMainButton::OpenPanel]] first closes the window of the base.

### Dialogs

[[CModalDialog]] is the base class of the dialogs in the middle of the screen, for example the game menu [[CNNPause]], the question [[CNNConfirm]] and the load and save window [[CNNLoadSave]]. A dialog is drawn over the other windows. `PauseGame` shows the mouse cursor and stops the game in single player, `ResumeGame` undoes both. The function `OpenDialog` creates a dialog by its class name and gives it the mouse capture. It returns null while a dialog of the same class is open.

## Coordinates and wide screens

The interface camera is at the origin and looks along negative z with half a horizontal angle of 27.216 degrees at 4:3. Positions of controls are points in this space. At `z = -1` the screen is 0.771 units high and, at 4:3, 1.029 units wide. The same mesh at `z = -1.1` appears 9 percent smaller.

A child is placed at the position of its parent plus its own offset ([[CWinControl::SetPosition]]). [[CNNRepair]] has the position `{0, 0, -1.1}`, and its Repair button the offset `{0, -0.204, 0}`. At 1600 × 900 the button is therefore 216 pixels below the centre.

Page files use another unit. [[UIPage::CMasterWin::Create]] sets one unit to the height of the screen, with the origin in the centre and y upwards. `left` and `top` are the upper left corner of the widget. A 4:3 screen reaches from -0.667 to 0.667 in x, every screen from -0.5 to 0.5 in y.

The original has only 4:3 modes. In the decomp the vertical angle stays the same on every aspect ratio, so the interface scales with the height and a wide screen has free space at both sides. [[WidescreenHUDShiftPixelsFor]] moves some root windows by this space to the left or right edge: the NeuroNet bar, the status, target and contact panels, the column of the main menu and the chat. The positions in the code stay those of the 4:3 layout. While such a window is drawn, updated or tested for the mouse, [[WidescreenHUDShiftScope]] shifts the camera. A new window stays in the middle unless [[src/Freelancer/Client/Space/HUD/WidescreenHUDShiftScope.cpp]] names it. [Widescreen](../deviations.md#widescreen) lists the differences for players.

> **Original bug, fixed in the decomp:** [CB-070](../retail_bugs_fixed.md#cb-070)
>
> The clickable strip of a main menu entry has a height that grows faster than the screen. At a screen height of 1,440 pixels neighbouring strips overlap.

## Meshes and icons

The code or a page file names the mesh of a control by a path below `DATA`, for example `interface\NeuroNet\icons\NN_Map.3db`. [[CWinControl::SetMesh]] loads it. A path has at most 255 characters.

Most small icons are not drawn as meshes. `interface\ButtonMontage.ini` lists mesh paths with a tile number of a shared texture. [[CNNButtonControl::Init]] looks up its mesh path in this list, and if it finds one, draws the tile. A mod that replaces such a `.3db` file sees no change: it has to change the texture of the montage or remove the line ([ButtonMontage.ini](../ini/client-ui-config-windows.md#54-interfacebuttonmontageini-montage)).

A button colours its icon by its state: grey when disabled, yellow when selected or pressed, pulsing under the mouse and cyan otherwise. `[Interface] button_selected_colour` in `decomp_extended.ini` changes the yellow.

## Texts and fonts

### Resource strings

Most texts are resources in DLLs. A string ID contains the index of the DLL in the upper 16 bits and the number of the resource in the lower 16 bits. Index 0 is `resources.dll`. The `DLL` lines of `[Resources]` in `freelancer.ini` follow in their order, from 1. A mod adds its texts in a new DLL at the end of the list. A line inserted before the others changes the IDs of all following DLLs.

[[CNNTextControl]] shows `IDS?` for a missing string and nothing for ID 0.

### Two text systems

| | Text control | Rich text |
|---|---|---|
| Classes | [[CNNTextControl]], [[CNNEditControl]] | [[CRichTextWin]], [[CUIFastTable]], [[CUITextMsgButton]] and others below [[CBaseRichTextWin]] |
| Used for | Labels, prices, HUD numbers, titles | Infocards, chat, news, tables and buttons of the menu pages |
| Font | A `nickname` of `fonts.ini`, for example `ButtonText` or `ItemName` | A style or font number of `rich_fonts.ini` |
| Size | `fixed_height`, a fraction of the screen height | Pixels at a screen height of 768, scaled with the height |
| Format | One font and colour per control | Font, colour and position per part of the text |

[Fonts](../ini/client-ui-config.md#5-fonts) lists the keys of both files.

### Infocards and their XML

An infocard is a rich text. The `ids_info` of an object, item or base is the ID of an HTML resource that contains XML. [[LoadIDsIntoRdl]] reads it into a [[RenderDisplayList]]. If there is no HTML resource with the number, it reads the string table. A text that is not valid XML is shown as plain text with its line breaks.

| Tag | Effect |
|---|---|
| `RDL` | Outer tag |
| `TEXT` | The text. Characters outside `TEXT` are ignored. |
| `PARA` | End of a paragraph |
| `TRA` | Font number, colour, bold, italic, underline from here on |
| `JUST` | `loc`: left, centre or right |
| `POS` | Horizontal and vertical position |
| `STYLE` | A style of `rich_fonts.ini` |
| `PUSH`, `POP` | Save and restore the format |

An unknown tag has no effect. The infocard window ([[CNNHelp]]) adds the goods of a base to the card. `interface\InfocardMap.ini` connects the ID of the first card with further IDs ([InfocardMap.ini](../ini/client-ui-config-windows.md#52-interfaceinfocardmapini-infocardmaptable)).

## Lists and scroll bars

A NeuroNet list has a fixed number of row controls and a vector of entries. The row controls never move. The window keeps the index of the first visible entry and fills the rows again when it changes. [[CNNRepair]] has nine rows:

:::excerpt CNNRepair::RefreshRows
caption: Row r shows entry m_ScrollOffset + r. Rows after the last entry are cleared and disabled.
:::

The value of a [[CUIScroll]] is the index of the first visible entry. The owner sets the range and the bar reports each change:

- [[CWinControl::SetScrollRange]] gets 0 and the index of the last entry. The page size is the number of rows. The bar is hidden while all entries fit.
- The arrows move by one step. While an arrow is held, it repeats after 0.3 s, 60 times per second. The track moves by a page.
- The bar reports with `WIN_NOTIFY_SCROLL_VALUE` and with `WIN_MSG_SCROLL`, so NeuroNet windows and menu pages can both use it.

> **Original bug, fixed in the decomp:** [CB-277](../retail_bugs_fixed.md#cb-277)
>
> The repair window keeps its first visible entry when the list becomes shorter. After scrolling down and repairing some of more than nine parts, the list can be empty although other parts are damaged.

> **Original bug, fixed in the decomp:** [CB-349](../retail_bugs_fixed.md#cb-349)
>
> A held arrow moves the list by one step per frame, so its speed depends on the frame rate.

The menu pages use [[CUIListBox]] for one column of text and [[CUIFastTable]] for several columns. A [[CUIFastTable]] draws all its cells into one image and has no control per row.

## Example: a click on Repair

The steps from the click in the equipment room to the repaired ship. The window has a damaged item in its list.

1. **Opening.** The click on the repair icon reaches [[CNavBar::OnControlNotify]] as `WIN_NOTIFY_CLICK`. After the two animations, [[CNavBar::OnScaleFinished]] creates the class `NN_Repair` and places it at `{0, 0, -1.1}`.
2. **Controls.** [[CNNRepair::Create]] creates the background, the buttons, nine rows and the scroll bar and stores the pointers.
3. **Click.** The mouse button goes down over the Repair button. [[Win3DPick]] returns `RepairOkButton`, a child of the window. [[CWireButtonControl::MouseEvent]] captures the mouse. On the release it calls `Activate`, which reports `WIN_NOTIFY_CLICK`, because the button has no command.
4. **Owner.** [[CNNRepair::OnControlNotify]] calls [[CNNRepair::OnClick]], which compares the sender.
5. **Effect.** [[CNNRepair::DoRepair]] returns if the credits are too low. Otherwise it sends the server the cost and the new state of the hull, the ship parts and the equipment.
6. **Answer.** The server stores each value and sends it back. The client replaces its lists and gives them a new revision number. [[CNNRepair::Update]] compares the numbers and the hull state in each frame and fills the list again after a change.

> **Original bug, fixed in the decomp:** [CB-282](../retail_bugs_fixed.md#cb-282)
>
> The inventory compares revision numbers in the same way. When the ship is hit while it is open, the list gets new items, but **Jettison** and **Trade Routes** still use the item that was selected before the hit. They can act on another item or do nothing.

:::excerpt CNNRepair::OnClick
from: if \(sender == m_OkButton\)
to: NNVoiceEnqueue
caption: The owner recognises the button by its pointer.
:::

The window changes nothing on the ship itself. It only sends requests, as every window that affects the game does ([authority](#/guide/netcode-authority)).

## Adding a button

### On a menu page

A page file can have a further button for an existing command without a change in the code. This line in `PAGE_ServerSelect.page` adds a second button that reloads the server list, between Refresh List and Connect:

```text
UITextMsgButton Reload .2878 -.3066 .3125 .0651 "Reload" 1003 "<default>" 0
```

The values are name, left, top, width, height, caption, command, mesh and string ID of the caption. `<default>` is the standard button mesh. With a string ID of 0 the quoted caption is shown. The command 1003 is `SERVER_CMD_REFRESH`.

A button with a new function needs three changes:

1. A number in the enumeration of the page, here `ServerSelectCommand` in [[src/Freelancer/Client/Interface/Pages/PageServerSelect.h]].
2. A branch in [[CPageServerSelect::ProcessMessage]] under `WIN_MSG_COMMAND`.
3. The line in the page file.

:::excerpt CPageServerSelect::ProcessMessage
from: if \(msg == WIN_MSG_COMMAND\)
to: BeginLeave\(SERVER_SELECT_LEAVE_BACK\);
caption: The value of the message is the command number of the page file.
:::

### In a NeuroNet window

The layout is code, so all changes are in the class of the window:

1. A member for the pointer.
2. A call in `Create`, for example `CreateButtonControl` for a button with an icon or `CreateWireButtonControl` for a frame with a text control on top. The name has at most 31 characters. The parent deletes the control.
3. A branch in the click handler of the window that compares `sender` with the member.
4. A string ID for the tool tip.

A button that does the same as a key passes the command in place of `NO_COMMAND`. It then needs no branch in the window.
