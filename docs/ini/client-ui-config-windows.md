# Client configuration: window definitions, HUD and UI lookup tables

This page documents the window definition format of the base navigation bar (`navbar.ini`), the in-flight HUD file (`hud.ini`) and the lookup tables for rollover help, infocards, map discoveries and button icons. See [client configuration](client-ui-config.md) for input, display, fonts, cursors, cameras and startup, and [shape databases](client-audio-misc.md#5-shape-databases-texture-and-shape) for texture regions. The guides describe the code that uses these files: [interface framework](../architecture/hud-and-interface.md) and [flight HUD](../architecture/flight-hud.md).

## File locations and loading order

A **flag** is a number: any non-zero value is on, and `0` or an empty field is off. A word such as `true` reads as `0`, so it turns the flag off. A **vector** takes three numbers in `x, y, z` order.

Paths are relative to the [Data directory](parsers.md#file-path-resolution) (default `..\Data`) unless stated otherwise.

| File | Located by | Read by | Section |
|---|---|---|---|
| `interface\baseside\navbar.ini` | fixed name, relative to Data | `CNavBar::Create` -> `CWinControl::LoadINI` | 1, 2, 3 |
| `hud.ini` | `[Data] HUD = ...` in `Freelancer.ini` | `LoadHUDElementsFromINI` | 4 |
| `interface\Rollover.ini` | fixed name | `CNNRolloverControl::LoadRolloverTable` | 5.1 |
| `interface\InfocardMap.ini` | fixed name | `InfocardMap::Load` | 5.2 |
| `interface\KnowledgeMap.ini` | fixed name | `KnowledgeMap::Load` | 5.3 |
| `interface\ButtonMontage.ini` | fixed name | `LoadButtonMontage` | 5.4 |

The scripts of the same windows (`PAGE_*` text files, character and base screens) are not INI files ([menu pages](../architecture/hud-and-interface.md#menu-pages)).

---

## 1. Window definition format (`CWinControl::LoadINI`)

The [navigation bar](../../src/Freelancer/Client/GameFlow/NavBar.cpp) loads `interface\baseside\navbar.ini` with the generic [window loader](../../src/Freelancer/Client/Interface/WinControl.cpp).

Layout of a definition file:

```ini
[BaseFrame]            ; the window itself
mesh   = interface\hud\example_frame.cmp
offset = 0.0, 0.1, -0.5

[SomeChild]            ; any other section creates one child control
class_name = ButtonControl
mesh   = interface\hud\example_button.3db
offset = 0.1, 0.0, 0.0
tooltip = 1234
```

* `[BaseFrame]` configures the parent window. Loading stops without a message if the file or this section is missing.
* After `[BaseFrame]`, each section can create one child control. The section name becomes the child's name, truncated to 31 characters.
* The loader skips the keys before the first `class_name` of a section, so `class_name` must come first. It selects a registered factory, and the created control parses the remaining lines (section 2).
* Class names are **case-sensitive**. A section with an unknown or missing `class_name` creates no child. The loader skips the separate `[NavBar]` section (section 3).

Registered `class_name` values: `BlockingDialog`, `ButtonControl`, `CargoBarControl`, `ChatControl`, `ChatTextInputDisplay`, `EditControl`, `MissionLogMoveFromNNWindow`, `MissionLogMoveToNNWindow`, `MissionObjectiveWindow`, `MsgWin`, `NN_ArrivalText`, `NN_CommodityByBase`, `NN_Confirm`, `NN_Dealer`, `NN_Error`, `NN_Exit`, `NN_GroupControl`, `NN_Help`, `NN_Inventory`, `NN_LoadSave`, `NN_MainButton`, `NN_MissionVendor`, `NN_NetworkOperation`, `NN_News`, `NN_OfferDialog`, `NN_Pause`, `NN_PlayerInfo`, `NN_Preferences`, `NN_Prompt`, `NN_Repair`, `NN_Scanner`, `NN_ShipTrader`, `NN_Trade`, `NavBar`, `NeuroNetMissionMessage`, `NeuroNetNavMap`, `NeuroNetStoryStar`, `RichTextButtonControl`, `RichTextEditWin`, `RichTextWin`, `RichTextWireButtonControl`, `Rollover`, `ScrollControl`, `ServerFilterDialog`, `ShipViewControl`, `StaticControl`, `TextControl`, `ToggleButtonControl`, `ToolTip`, `UICycle`, `UIFastTable`, `UIListBox`, `UIRichTextWin`, `UIScroll`, `UIScrollTable`, `UIShipViewControl`, `UIStaticText`, `UITable`, `UITextEdit`, `UITextMsgButton`, `UIWinDeform`, `UIWinObject`, `WinControl`, `WireButtonControl`, `WireStaticControl` (`CWinfactory<T>` in [WinFactory.h](../../src/Freelancer/Client/Interface/WinFactory.h)).

Only the classes in section 2 read additional keys. Other classes build their contents in code and ignore the rest of the section.

### 1.1 `[BaseFrame]` keys

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `mesh` | string | none | 3D model (`.3db`/`.cmp`) of the window frame. |
| `offset` | vector | `0, 0, 0` | Position of the window relative to its parent. |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the mouse hit box. |
| `no_z_enable` | flag | off | Not used in `[BaseFrame]`. |
| `mouse_offset` | vector | - | Set in the original's file, not read. |
| `z_order` | number -> unsigned | Win3D default (unchanged) | Draw layer. Not validated. |
| `tooltip` | number -> int | `0` | String-resource id of the hover tooltip; `0` = none. |
| `behavior`, `subcontrol`, `class_name` | - | - | No effect in `[BaseFrame]`: `behavior` and `subcontrol` are recognised and skipped, `class_name` is not tested there. |

---

## 2. Control sections

Each control reads the keys after `class_name = <Class>` until the end of its section. Set `hardpoint = <name>` to attach the control to a hardpoint on the **parent's** mesh. The control follows that hardpoint as it moves. The attachment uses the identity transform if the parent is not a window control or the hardpoint is missing.

### 2.1 `ButtonControl`, `ToggleButtonControl`, `RichTextButtonControl`

All three use the same parser ([NNButtonControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp)); `ToggleButtonControl` additionally uses `mesh2` as its second (toggled) model.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `mesh` | string | none | Button model. The same string (case-insensitive) is the key into `ButtonMontage.ini` (section 5.4): if a tile of that name exists the button is drawn from the icon montage. |
| `mesh2` | string | empty | Second model (used by `ToggleButtonControl`). |
| `button_sound` | string | none | Name of a UI sound slot played by the button; an empty value is ignored; not validated. |
| `event` | string | none | Game command of the button. Recognised values (case-insensitive): `tractor`, `next`, `prev`, `next_subtarget`, `prev_subtarget`. Other values give the button no command and no tooltip. A recognised value also sets the tooltip. |
| `offset` | vector | `0, 0, 0` | Position relative to the parent (or hardpoint). |
| `hardpoint` | string | none | See above. |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the click box. |
| `no_mesh_render` | flag | off | Do not draw the model (the montage icon or code draws instead). |
| `action_button` | flag | off | A selected button (or one lit while pressed) draws its body in `[Interface] action_button_selected_colour` of [decomp_extended.ini](decomp_extended.md) instead of `button_selected_colour`. |
| `no_color_change` | flag | off | Draws the button body white in every state; the glow keeps its state colours. |
| `no_z_enable` | flag | off | Not used. |
| `tooltip` | number -> int | `0` | String-resource id of the tooltip. |
| `tooltip2` | number -> int | `0` | Second tooltip id (alternate state). |

### 2.2 `StaticControl`

[NNStaticControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp). A (possibly rotating) model with no interaction.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `mesh` | string | none | Model. |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the hit box. |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. |
| `hardpoint` | string | none | See above. |
| `no_z_enable` | flag | off | Despite the name, draws the model with the depth test on (off when not set) and tints the wireframe instead of outlining it. |
| `zclear` | flag | off | Together with `no_z_enable`, draws the model with depth function "always" and depth writes on; without `no_z_enable` no effect. |
| `no_mesh_render` | flag | off | Do not draw the solid model. |
| `no_wire_render` | flag | off | Do not draw the wireframe. |
| `no_coloring` | flag | off | Do not apply the HUD colour tint. |
| `render_to_window` | flag | off | Render the model into the window's own viewport. |
| `no_clear_render` | flag | on | Not used. |
| `force_radius` | number | `0` | When non-zero, the model is drawn scaled by `force_radius / model radius`. |
| `rotation_speed` | number | `0` | Yaw change in **radians** per second while `enable_rotation` is set; `0` turns the rotation update off. |
| `enable_rotation` | flag | off | When set (and `rotation_speed` is non-zero), the yaw advances by `rotation_speed` times the frame time; when not set, the model returns to `starting_yaw_pitch_roll`. |
| `starting_yaw_pitch_roll` | number ×3 | `0, 0, 0` | Initial orientation: yaw, pitch, roll in **radians**. |

### 2.3 `TextControl` and `EditControl`

[NNTextControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp). `EditControl` inherits the same parser (no override).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `font` | string | system default | Font nickname from the `fonts` file ([client-ui-config.md](client-ui-config.md#51-fonts-file-truetype)); an unknown nickname leaves the current font. |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. |
| `hardpoint` | string | none | See above. |
| `width` | number | `0` | Text box width. |
| `height` | number | `0` | Text box height. |
| `font_scale` | - | - | Not used. |
| `stringID` | number -> int | none | String-resource id of the displayed text. Write it after `font`, `offset` and `width`, which set its layout. |
| `justification` | number -> int | `0` | Horizontal alignment: `1` = centre, `2` = right, anything else = left. |
| `tooltip` | number -> int | `0` | Tooltip string-resource id; a non-zero value also makes the text box hoverable. |

### 2.4 `ScrollControl`

[ScrollControl.cpp](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp). A scroll bar made of four parts (*back*, *next button*, *prev button*, *thumb*). Each part has the same group of keys with a prefix: `back_`, `nextb_`, `prevb_`, `thumb_`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `back_mesh`, `nextb_mesh`, `prevb_mesh`, `thumb_mesh` | string | none | Model of the part. |
| `back_offset`, `nextb_offset`, `prevb_offset` | vector | `0, 0, 0` | Part position relative to its hardpoint. |
| `thumb_offset0`, `thumb_offset1` | vector | `0, 0, 0` | Thumb position at the start and end of the track. |
| `back_hp`, `nextb_hp`, `prevb_hp`, `thumb_hp0`, `thumb_hp1` | string | identity | Parent hardpoint where this part attaches. |
| `back_mouse`, `nextb_mouse`, `prevb_mouse`, `thumb_mouse` | vector | `0, 0, 0` | Half-extents of the part's click box. |
| `back_no_mesh_render`, `nextb_no_mesh_render`, `prevb_no_mesh_render`, `thumb_no_mesh_render` | flag | off | Do not draw the part's model. |
| `min_range` | number -> int | `0` | Lowest value. |
| `max_range` | number -> int | `0` | Highest value. |
| `page_size` | number -> int | `1` | Value step for a page click. |
| `slider_behavior` | flag | off | A click on the back plate starts a thumb drag at the cursor instead of paging, and the mouse wheel does not scroll. |
| `no_z_enable` | flag | off | Not used. |

### 2.5 `CargoBarControl`

[Cargo capacity bar](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp)

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `mesh` | string | none | Model. |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. |
| `hardpoint` | string | none | See above. |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the hover box. |
| `horizontal` | flag | off | Bar fills horizontally instead of vertically. |
| `tooltip` | flag | off | Enable the hover tooltip. |
| `tooltip2` | number -> int | `0` | Tooltip string-resource id; also turns the tooltip on. |
| `color` | number ×4 | `0, 0, 0, 0` | R, G, B, A of the bar, each **`0 ... 255`** (truncated to a byte; not scaled). |
| `color_highlight` | number ×4 | `255, 255, 0, 255` | R, G, B, A of the highlighted (used) part, each `0 ... 255`. |

### 2.6 `ShipViewControl`

[Rotating ship preview](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp)

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `rot_speed` | vector | `0, 0, 0` | Rotation speed in degrees per second: yaw, pitch, roll. |
| `offset` | vector | `0, 0, 0` | View offset. |
| `object_ypr` | vector | `0, 0, 0` | Initial yaw, pitch, roll of the ship in degrees. |
| `viewSize` | vector | `0, 0, 0` | Size of the preview area. |
| `hardpoint` | string | none | See above. |
| `show_rect`, `show_wireframe` | flag | - | Not used. |
| `rect_color`, `wire_color` | number ×4 | - | Not used. |

---

## 3. `[NavBar]` (in `navbar.ini`)

After [loading the window](../../src/Freelancer/Client/GameFlow/NavBar.cpp), the client reads each entry in `[NavBar]` as `hotspot name = mesh path`. Use the room object's name as the key and its navigation button model as the value. Keep the path under 128 bytes, including any directory names.

If a hotspot has no entry, the client uses `interface\baseside\unknown.3db` for that button until the game exits.

---

## 4. `hud.ini`

Located by `[Data] HUD = <path>` in `Freelancer.ini` (the path is stored at startup and the file is read when the player enters space; [CockpitLoad.cpp](../../src/Freelancer/Client/Space/CockpitLoad.cpp), [HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp)). A missing file logs `hud file not found`. Sections other than `[HUD]` each create one HUD element; the section name selects the element type (case-insensitive).

### 4.1 `[HUD]`

Read by `ReadHUDSection` in [HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `shapes` | string | none | Shape database (`[Texture]`/`[Shape]` file, see [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)) holding the HUD textures, relative to Data. |
| `static_txm` | string | none | Texture used for the HUD static/noise overlay. |
| `static_blend` | number -> int | `2` | Blend mode of the static overlay (source factor / destination factor): `1` = source alpha / inverse source alpha, `2` = source alpha / one, `3` = source colour / inverse source alpha, `4` = source colour / one, `5` = one / inverse source alpha, `6` = one / one at half brightness, `7` = no blending. |

### 4.2 Element sections

| Section | Element | Keys read |
|---|---|---|
| `[Button]` | HUD button | `action`, `object`, `object_pos`, `tool_tip_id` (4.3) |
| `[Receiver]` | comm receiver / chat portrait | 4.4 |
| `[Maneuvers]` | maneuver button bar | `maneuver` (4.5) |
| `[Steer]` | steering arrow | `radius`, `range` (4.6) |
| `[ContactList]`, `[CruiseProgress]`, `[DamageIndicator]`, `[Core]`, `[Status]`, `[Target]`, `[Targetable_Objects]`, `[Waypoint]` | the corresponding HUD elements | **no keys are read**; the section only has to exist for the element to be created |

If several sections of the same name exist, one element is created for each. An element whose `Init` fails is discarded. `[Waypoint]`, `[Status]`, `[Target]` and `[Targetable_Objects]` are created even when the file leaves them out; an error in the log names the section.

### 4.3 `[Button]`

[HUDButton.cpp](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `action` | string | empty | Command triggered by the button. Exact words (case-sensitive): `radio`, `status`, `zoom`, `navmap`, `toggle_manuevers` (sic, spelled as in the code). Any other value logs `unknown HUD_Button action` and the button has no command. |
| `object` | string | none | Button model. |
| `object_pos` | vector | `0, 0, -5` | Button position. |
| `tool_tip_id` | number -> int | `0` | Tooltip string-resource id. |

### 4.4 `[Receiver]`

[HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp). The comm window keys (`corner` ... `static`) apply to the **first** comm channel's window only.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `corner` | string | none | Model of the comm-window corner frame; tinted with the HUD colour. |
| `btn_pos` | vector | `0, 0, -2` | Position of the comm button. |
| `win_pos` | vector | - | No effect. The window position is fixed. |
| `win_size` | number, number | `0.2, 0.2` | Window width and height. |
| `fly_time` | number | none | No effect. The window opens and closes at once. |
| `static` | flag | on | Show the static/noise overlay on the portrait. |
| `speaker_offset` | - | - | Obsolete: logs a warning that names the two keys below; the value is not read. |
| `male_speaker_offset` | vector | `0, 0, 0` | Position of a male speaker's head model. |
| `female_speaker_offset` | vector | `0, 0, 0` | Position of a female speaker's head model. |
| `speaker_rotate` | number ×3 | zero rotation | Euler angles of the speaker model in degrees, about the x, y and z axis. |
| `video_fovx` | number | camera default | **Half** horizontal field of view, in degrees, of the speaker-portrait camera (`fovx` in `cameras.ini` is the *full* angle). |
| `backdrop` | string | none | Texture drawn behind the speaker. |
| `object`, `action`, `shut`, `open`, `delay`, `tool_tip_id` | - | - | Set in the original's file, not read. |

### 4.5 `[Maneuvers]`

[HUD_Maneuvers.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp). One `maneuver` line per button, in order. The bar has four buttons: further lines are ignored, and missing lines give buttons without a function and a warning in the log.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `maneuver` | **repeated**; 5 positional parameters | none | `maneuver = <name>, <tooltip ids>, <ids2>, <mesh>, <gray mesh>`: `name`: behaviour name (resolved to a behaviour id by `BehaviorTypes::GetBehaviorID`; names `Dock`, `Goto`, `Formation`, `FreeFlight` (case-insensitive) additionally bind the button to a fixed command, others have no command); `tooltip ids`: string-resource id (number); `ids2`: not used; `mesh`: model of the enabled button; `gray mesh`: model of the disabled button. Both mesh strings are also looked up (case-insensitive) in `ButtonMontage.ini` (section 5.4). Not validated. |

### 4.6 `[Steer]`

[HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `radius` | number | `40` | Dead zone of the steering arrow: the arrow length is `0` while the cursor is within `radius` (same units as `range`) of the screen centre. |
| `range` | number | `200` | Steering-arrow scale: the arrow length is the cursor distance from the screen centre divided by `range * width / 800` pixels (`width`: the 4:3-equivalent surface width). Mouse steering does not read it. |
| `color`, `size` | - | - | Set in the original's file, not read. |

---

## 5. Lookup tables

Each of the first three files contains a single section with repeated `map` keys. `ButtonMontage.ini` (5.4) uses page and texture settings with mesh paths as keys. A missing file leaves its table empty.

### 5.1 `interface\Rollover.ini`: `[RolloverTable]`

Maps a hover tooltip's string id to the id of the longer "rollover" help text ([NNRolloverControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNRolloverControl.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `map` | **repeated**; `a, b` | none | `a` = string id of the tooltip being shown (the hovered control's `tooltip` value), `b` = string id of the rollover text shown instead. Both are converted to integers. A repeated `a` keeps its **first** line. |

### 5.2 `interface\InfocardMap.ini`: `[InfocardMapTable]`

Extends object infocards ([InfocardMap.cpp](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.cpp), semantics in [InfocardMap.h](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.h)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `map` | **repeated**; `key, extra [, a, b, c]` | none | `key` = the object's `ids_info`; `extra` = a second string id appended to that object's infocard; `a`, `b`, `c` = switches (default `1`) for the equipment list, the commodity lists and the ships-for-sale list shown in the card. All values are converted to integers. A repeated `key` keeps its **first** line. Not validated. |

### 5.3 `interface\KnowledgeMap.ini`: `[KnowledgeMapTable]`

When the player reads the text identified by `key`, [the client](../../src/Freelancer/Client/NeuroNet/Missions/KnowledgeMap.cpp) marks every listed object as discovered.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `map` | **repeated**; `key, nickname, flags` | none | `key` = string id of the text (integer); `nickname` = object nickname (hashed with `CreateID`); `flags` = visit flags byte (low 8 bits of the integer). If `flags & 0x40` the nickname is interpreted as a **faction** nickname and resolved with `Reputation::GetID`. Several lines with the same `key` are all kept (newest first). |

### 5.4 `interface\ButtonMontage.ini`: `[Montage]`

Describes the icon atlas that button models are drawn from ([ButtonMontage.cpp](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp)). The atlas textures are the shapes `Montage32`, `Montage64`, `HUD_targetingelement` and `HUD_talkelement` of the shape database `Interface\ButtonTextures.ini` ([client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)), looked up by name.

Within each `[Montage]` section the keys are processed in order:

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `size` | int | `0` | Tile edge in pixels of the 256-pixel atlas page; tiles per row = `256 / size` (4 if `size <= 0`). Resets the tile cursor to the page origin. Selects the shape: `32` -> `Montage32`, `64` -> `Montage64`. With another size the icons are not drawn, unless `texture` is `2` or `3`. |
| `texture` | int | `0` | Atlas selector: `2` -> `HUD_targetingelement`, `3` -> `HUD_talkelement` (tile step fixed at `0.5`); any other value picks the shape by `size`. |
| `num_pages` | int | - | Not used. |
| *any other key* | `<anything> [, scale]` | - | The **key name is a tile name**: it is matched (case-insensitively) against the button's `mesh` string (or a maneuver's mesh strings). Tiles are assigned to atlas cells in file order, left to right then top to bottom (a page wraps back to the start after the last row). The first tile of a name counts. The first parameter is not used; the optional second parameter is the icon scale. With `0`, the default, the icon takes the size of the button's model. |
