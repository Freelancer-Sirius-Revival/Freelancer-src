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
| `mesh` | string | none | 3D model of the window frame (`.3db` or `.cmp`). |
| `offset` | vector | `0, 0, 0` | Window position relative to its parent. |
| `mouse_size` | vector | `0, 0, 0` | Half size of the area that reacts to the mouse. |
| `no_z_enable` | flag | off | Not used in `[BaseFrame]`. |
| `mouse_offset` | vector | - | Set in the original's file, not read. |
| `z_order` | number -> unsigned | Win3D default (unchanged) | Drawing layer. Value is not checked. |
| `tooltip` | number -> int | `0` | String-resource id of the tooltip. `0`: no tooltip. |
| `behavior`, `subcontrol`, `class_name` | - | - | No effect in `[BaseFrame]`. |

---

## 2. Control sections

Each control reads the keys after `class_name = <Class>` until the end of its section. Set `hardpoint = <name>` to attach the control to a hardpoint on the **parent's** mesh. The control follows that hardpoint as it moves. The attachment uses the identity transform if the parent is not a window control or the hardpoint is missing.

### 2.1 `ButtonControl`, `ToggleButtonControl`, `RichTextButtonControl`

All three use the same parser ([NNButtonControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp)); `ToggleButtonControl` additionally uses `mesh2` as its second (toggled) model.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `mesh` | string | none | Button model. If `ButtonMontage.ini` (section 5.4) has an icon with this name (case-insensitive), the button shows that icon. |
| `mesh2` | string | empty | Model of the button in its second state. Only `ToggleButtonControl` uses it. |
| `button_sound` | string | none | Name of the UI sound that the button plays. An empty value is ignored. Value is not checked. |
| `event` | string | none | Game command of the button: `tractor`, `next`, `prev`, `next_subtarget` or `prev_subtarget` (case-insensitive). It also sets the tooltip. With any other value the button has neither command nor tooltip. |
| `offset` | vector | `0, 0, 0` | Position relative to the parent window or hardpoint. |
| `hardpoint` | string | none | Hardpoint of the parent's model to which the button is attached. Button moves with it. |
| `mouse_size` | vector | `0, 0, 0` | Half size of the area that reacts to clicks. |
| `no_mesh_render` | flag | off | On: button model is not drawn. Icon, or code of the game, draws the button instead. |
| `action_button` | flag | off | On: selected or pressed button has the colour `[Interface] action_button_selected_colour` of [decomp_extended.ini](decomp_extended.md) instead of `button_selected_colour`. |
| `no_color_change` | flag | off | On: button is white in every state. Its glow still changes colour. |
| `no_z_enable` | flag | off | Not used. |
| `tooltip` | number -> int | `0` | String-resource id of the tooltip. |
| `tooltip2` | number -> int | `0` | String-resource id of the tooltip in the second state. |

### 2.2 `StaticControl`

[NNStaticControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp). A (possibly rotating) model with no interaction.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `mesh` | string | none | Model. |
| `mouse_size` | vector | `0, 0, 0` | Half size of the area that reacts to the mouse. |
| `offset` | vector | `0, 0, 0` | Position relative to the parent window. |
| `hardpoint` | string | none | Hardpoint of the parent's model to which this model is attached. It moves with the hardpoint. |
| `no_z_enable` | flag | off | On: nearer objects can cover the model, and its wireframe is tinted. Off: model is drawn over everything that was drawn before it, and its wireframe is an outline. Name of the key says the opposite. |
| `zclear` | flag | off | On, together with `no_z_enable`: model is drawn over everything that is already on screen, and can still cover what is drawn later. Without `no_z_enable` it has no effect. |
| `no_mesh_render` | flag | off | On: solid model is not drawn. |
| `no_wire_render` | flag | off | On: wireframe is not drawn. |
| `no_coloring` | flag | off | On: model has its own colours, not the HUD colour. |
| `render_to_window` | flag | off | On: model is drawn with its own camera inside the rectangle that `mouse_size` sets. |
| `no_clear_render` | flag | on | Not used. |
| `force_radius` | number | `0` | Model is scaled to this radius. `0`: it has its own size. |
| `rotation_speed` | number | `0` | Model rotates about its vertical axis at this speed, in **radians** per second, while `enable_rotation` is on. `0`: it does not rotate. |
| `enable_rotation` | flag | off | On: model rotates at `rotation_speed`. Off: it returns to `starting_yaw_pitch_roll`. |
| `starting_yaw_pitch_roll` | number ×3 | `0, 0, 0` | Rotation at start: yaw, pitch and roll in **radians**. |

### 2.3 `TextControl` and `EditControl`

[NNTextControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp). `EditControl` inherits the same parser (no override).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `font` | string | system default | Font nickname from the `fonts` file ([client-ui-config.md](client-ui-config.md#51-fonts-file-truetype)). Unknown nickname does not change the font. |
| `offset` | vector | `0, 0, 0` | Position relative to the parent window. |
| `hardpoint` | string | none | Hardpoint of the parent's model to which the text is attached. Text moves with it. |
| `width` | number | `0` | Text box width. |
| `height` | number | `0` | Text box height. |
| `font_scale` | - | - | Not used. |
| `stringID` | number -> int | none | String-resource id of the text. Write it after `font`, `offset` and `width`, because they set its layout. |
| `justification` | number -> int | `0` | Horizontal alignment: `1` = centre, `2` = right, anything else = left. |
| `tooltip` | number -> int | `0` | String-resource id of the tooltip. `0`: text does not react to the mouse. |

### 2.4 `ScrollControl`

[ScrollControl.cpp](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp). A scroll bar made of four parts (*back*, *next button*, *prev button*, *thumb*). Each part has the same group of keys with a prefix: `back_`, `nextb_`, `prevb_`, `thumb_`.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `back_mesh`, `nextb_mesh`, `prevb_mesh`, `thumb_mesh` | string | none | Model of this part. |
| `back_offset`, `nextb_offset`, `prevb_offset` | vector | `0, 0, 0` | Position of the part relative to its hardpoint. |
| `thumb_offset0`, `thumb_offset1` | vector | `0, 0, 0` | Thumb position at start and end of the track. |
| `back_hp`, `nextb_hp`, `prevb_hp`, `thumb_hp0`, `thumb_hp1` | string | identity | Hardpoint of the parent's model to which this part is attached. |
| `back_mouse`, `nextb_mouse`, `prevb_mouse`, `thumb_mouse` | vector | `0, 0, 0` | Half size of the area of this part that reacts to clicks. |
| `back_no_mesh_render`, `nextb_no_mesh_render`, `prevb_no_mesh_render`, `thumb_no_mesh_render` | flag | off | On: model of this part is not drawn. |
| `min_range` | number -> int | `0` | Lowest value. |
| `max_range` | number -> int | `0` | Highest value. |
| `page_size` | number -> int | `1` | Value change for one click beside the thumb. |
| `slider_behavior` | flag | off | On: thumb jumps to a click beside it and follows the mouse. Mouse wheel does not scroll. Off: such a click scrolls by `page_size`. |
| `no_z_enable` | flag | off | Not used. |

### 2.5 `CargoBarControl`

[Cargo capacity bar](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp)

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `mesh` | string | none | Model. |
| `offset` | vector | `0, 0, 0` | Position relative to the parent window. |
| `hardpoint` | string | none | Hardpoint of the parent's model to which the bar is attached. Bar moves with it. |
| `mouse_size` | vector | `0, 0, 0` | Half size of the area that shows the tooltip. |
| `horizontal` | flag | off | On: bar fills horizontally. Off: vertically. |
| `tooltip` | flag | off | On: bar has a tooltip. |
| `tooltip2` | number -> int | `0` | String-resource id of the tooltip. It also switches the tooltip on. |
| `color` | number ×4 | `0, 0, 0, 0` | Colour of the bar: R, G, B, A, each **`0 ... 255`**. Values are not scaled, a fraction is cut off. |
| `color_highlight` | number ×4 | `255, 255, 0, 255` | Colour of the used part of the bar: R, G, B, A, each `0 ... 255`. |

### 2.6 `ShipViewControl`

[Rotating ship preview](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp)

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `rot_speed` | vector | `0, 0, 0` | Rotation speed in degrees per second: yaw, pitch, roll. |
| `offset` | vector | `0, 0, 0` | Position of the preview relative to its hardpoint. |
| `object_ypr` | vector | `0, 0, 0` | Rotation of the ship at start: yaw, pitch and roll in degrees. |
| `viewSize` | vector | `0, 0, 0` | Size of the preview area. |
| `hardpoint` | string | none | Hardpoint of the parent's model to which the preview is attached. It moves with the hardpoint. |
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
| `shapes` | string | none | Shape database with HUD textures (`[Texture]`/`[Shape]` file, see [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)), relative to Data. |
| `static_txm` | string | none | Texture of the static (noise) over the HUD. |
| `static_blend` | number -> int | `2` | Blend mode of static (source factor / destination factor): `1` = source alpha / inverse source alpha, `2` = source alpha / one, `3` = source colour / inverse source alpha, `4` = source colour / one, `5` = one / inverse source alpha, `6` = one / one at half brightness, `7` = no blending. |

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
| `action` | string | empty | Command of this button. Exact words (case-sensitive): `radio`, `status`, `zoom`, `navmap`, `toggle_manuevers` (spelled like this). Any other value logs `unknown HUD_Button action`, and the button has no command. |
| `object` | string | none | Button model. |
| `object_pos` | vector | `0, 0, -5` | Button position. |
| `tool_tip_id` | number -> int | `0` | Tooltip string-resource id. |

### 4.4 `[Receiver]`

[HUDComm.cpp](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp). The comm window keys (`corner` ... `static`) apply to the **first** comm channel's window only.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `corner` | string | none | Model of the comm window's corner frame. It has the HUD colour. |
| `btn_pos` | vector | `0, 0, -2` | Position of the comm button. |
| `win_pos` | vector | - | No effect, because the window position is fixed. |
| `win_size` | number, number | `0.2, 0.2` | Window width and height. |
| `fly_time` | number | none | No effect, because the window opens and closes at once. |
| `static` | flag | on | Comm window shows static over the portrait. `0`: no static. |
| `speaker_offset` | - | - | Obsolete and not read. It logs a warning that names the two keys below. |
| `male_speaker_offset` | vector | `0, 0, 0` | Position of a male speaker's head model. |
| `female_speaker_offset` | vector | `0, 0, 0` | Position of a female speaker's head model. |
| `speaker_rotate` | number ×3 | zero rotation | Rotation of the speaker model in degrees about the x, y and z axis (Euler angles). |
| `video_fovx` | number | camera default | **Half** horizontal field of view of the portrait camera, in degrees (`fovx` in `cameras.ini` is the *full* angle). |
| `backdrop` | string | none | Texture behind the speaker. |
| `object`, `action`, `shut`, `open`, `delay`, `tool_tip_id` | - | - | Set in the original's file, not read. |

### 4.5 `[Maneuvers]`

[HUD_Maneuvers.cpp](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp). One `maneuver` line per button, in order. The bar has four buttons: further lines are ignored, and missing lines give buttons without a function and a warning in the log.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `maneuver` | **repeated**; 5 positional parameters | none | Adds one maneuver button: `maneuver = <name>, <tooltip ids>, <ids2>, <mesh>, <gray mesh>`. `name`: `Dock`, `Goto`, `Formation` or `FreeFlight` (case-insensitive). With another behaviour name the button has no command. `tooltip ids`: string-resource id of the tooltip. `ids2`: not used. `mesh`: model of the enabled button. `gray mesh`: model of the disabled button. If `ButtonMontage.ini` (section 5.4) has an icon for one of these models, the icon is used. Values are not checked. |

### 4.6 `[Steer]`

[HUD.cpp](../../src/Freelancer/Client/Space/HUD/HUD.cpp).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `radius` | number | `40` | Dead zone: no steering arrows while the cursor is within this distance of the screen centre. Unit is that of `range`. |
| `range` | number | `200` | Scale of the row of steering arrows between the screen centre and the cursor. A higher value makes the row shorter. Unit is one pixel on a 4:3 screen that is 800 pixels wide. It does not affect mouse steering. |
| `color`, `size` | - | - | Set in the original's file, not read. |

---

## 5. Lookup tables

Each of the first three files contains a single section with repeated `map` keys. `ButtonMontage.ini` (5.4) uses page and texture settings with mesh paths as keys. A missing file leaves its table empty.

### 5.1 `interface\Rollover.ini`: `[RolloverTable]`

Maps a hover tooltip's string id to the id of the longer "rollover" help text ([NNRolloverControl.cpp](../../src/Freelancer/Client/Interface/Controls/NNRolloverControl.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `map` | **repeated**; `a, b` | none | Longer help text for a tooltip: `a` = string id of the tooltip, `b` = string id of the rollover text shown instead. Both are converted to integers. If an `a` occurs twice, the **first** line counts. |

### 5.2 `interface\InfocardMap.ini`: `[InfocardMapTable]`

Extends object infocards ([InfocardMap.cpp](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.cpp), semantics in [InfocardMap.h](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.h)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `map` | **repeated**; `key, extra [, a, b, c]` | none | Adds a second text to the infocard of an object and selects its lists. `key`: `ids_info` of the object. `extra`: string id of the second text. `a`, `b`, `c`: `0` hides the equipment list, the commodity lists or the list of ships for sale (default `1`). All values are converted to integers and not checked. If a `key` occurs twice, the **first** line counts. |

### 5.3 `interface\KnowledgeMap.ini`: `[KnowledgeMapTable]`

When the player reads the text identified by `key`, [the client](../../src/Freelancer/Client/NeuroNet/Missions/KnowledgeMap.cpp) marks every listed object as discovered.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `map` | **repeated**; `key, nickname, flags` | none | Object that the player discovers by reading a text. `key`: string id of the text. `nickname`: object. `flags`: visit flags (0 to 255) that the object gets. If `flags` contains `0x40`, `nickname` is a **faction** instead. Several lines with the same `key` all count. |

### 5.4 `interface\ButtonMontage.ini`: `[Montage]`

Describes the icon atlas that button models are drawn from ([ButtonMontage.cpp](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp)). The atlas textures are the shapes `Montage32`, `Montage64`, `HUD_targetingelement` and `HUD_talkelement` of the shape database `Interface\ButtonTextures.ini` ([client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)), looked up by name.

Within each `[Montage]` section the keys are processed in order:

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `size` | int | `0` | Size of one icon in pixels. `32` selects shape `Montage32`, `64` selects `Montage64`. With another size the icons are not drawn, unless `texture` is `2` or `3`. Atlas page is 256 pixels wide, so a row has `256 / size` icons (4 if `size` is 0 or less). After this key the next icon is again the first one of the page. |
| `texture` | int | `0` | Atlas that contains the icons: `2` = `HUD_targetingelement`, `3` = `HUD_talkelement`. Both have two icons in a row. With any other value `size` selects the atlas. |
| `num_pages` | int | - | Not used. |
| *any other key* | `<anything> [, scale]` | - | Adds one icon. The **key name** is the `mesh` of the button or maneuver that gets this icon (case-insensitive). Icons are assigned in file order, from left to right and then top to bottom. After the last row they start again at the top of the page. If a name occurs twice, the first line counts. The first parameter is not used. The second parameter is the icon scale. `0`, the default: icon has the size of the button's model. |
