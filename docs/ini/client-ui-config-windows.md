# Client configuration: window definitions, HUD and UI lookup tables

This page documents the window definition format of the base navigation bar (`navbar.ini`), the in-flight HUD file (`hud.ini`) and the lookup tables for rollover help, infocards, map discoveries and button icons. See [client configuration](client-ui-config.md) for input, display, fonts, cursors, cameras and startup, and [shape databases](client-audio-misc.md#5-shape-databases-texture-and-shape) for texture regions.

## File locations and loading order

[INIReader](parsers.md) ignores case in section and key names. A **flag** is a number: any non-zero value is on, and `0` or an empty field is off. A word such as `true` reads as `0`, so it turns the flag off. A **vector** takes three numbers in `x, y, z` order.

Paths are relative to the [Data directory](client-ui-config.md#file-locations-and-loading-order) (default `..\Data`) unless stated otherwise.

| File | Located by | Read by | Section |
|---|---|---|---|
| `interface\baseside\navbar.ini` | fixed name, relative to Data | `CNavBar::Create` -> `CWinControl::LoadINI` | 1, 2, 3 |
| `hud.ini` | `[Data] HUD = ...` in `Freelancer.ini` | `LoadHUDElementsFromINI` | 4 |
| `interface\Rollover.ini` | fixed name | `CNNRolloverControl::LoadRolloverTable` | 5.1 |
| `interface\InfocardMap.ini` | fixed name | `InfocardMap::Load` | 5.2 |
| `interface\KnowledgeMap.ini` | fixed name | `KnowledgeMap::Load` | 5.3 |
| `interface\ButtonMontage.ini` | fixed name | `LoadButtonMontage` | 5.4 |

The scripts that drive the same windows (`PAGE_*` text files, character and base screens) are not INI and are not covered here.

---

## 1. Window definition format (`CWinControl::LoadINI`)

The [navigation bar](../../src/Freelancer/Client/GameFlow/NavBar.cpp#L393) loads `interface\baseside\navbar.ini` with the generic [window loader](../../src/Freelancer/Client/Interface/WinControl.cpp#L298).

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

* `[BaseFrame]` configures the parent window. Loading stops silently if the file or this section is missing.
* After `[BaseFrame]`, each section can create one child control. The section name becomes the child's name, truncated to 31 characters.
* The loader skips the keys before the first `class_name` of a section, so `class_name` must come first. It selects a registered factory, and the created control parses the remaining lines (section 2).
* Class names are **case-sensitive**. An unknown or missing `class_name` silently skips child creation. The separate `[NavBar]` section (section 3) uses this behaviour.

Registered `class_name` values (`WINFACTORY` statics): `BlockingDialog`, `ButtonControl`, `CargoBarControl`, `ChatControl`, `ChatTextInputDisplay`, `EditControl`, `MissionLogMoveFromNNWindow`, `MissionLogMoveToNNWindow`, `MissionObjectiveWindow`, `MsgWin`, `NN_ArrivalText`, `NN_CommodityByBase`, `NN_Confirm`, `NN_Dealer`, `NN_Error`, `NN_Exit`, `NN_GroupControl`, `NN_Help`, `NN_Inventory`, `NN_LoadSave`, `NN_MainButton`, `NN_MissionVendor`, `NN_NetworkOperation`, `NN_News`, `NN_OfferDialog`, `NN_Pause`, `NN_PlayerInfo`, `NN_Preferences`, `NN_Prompt`, `NN_Repair`, `NN_Scanner`, `NN_ShipTrader`, `NN_Trade`, `NavBar`, `NeuroNetMissionMessage`, `NeuroNetNavMap`, `NeuroNetStoryStar`, `RichTextButtonControl`, `RichTextEditWin`, `RichTextWin`, `RichTextWireButtonControl`, `Rollover`, `ScrollControl`, `ServerFilterDialog`, `ShipViewControl`, `StaticControl`, `TextControl`, `ToggleButtonControl`, `ToolTip`, `UICycle`, `UIFastTable`, `UIListBox`, `UIRichTextWin`, `UIScroll`, `UIScrollTable`, `UIShipViewControl`, `UIStaticText`, `UITable`, `UITextEdit`, `UITextMsgButton`, `UIWinDeform`, `UIWinObject`, `WinControl`, `WireButtonControl`, `WireStaticControl` (each is a `WINFACTORY<T>` static, see [WinFactory.h](../../src/Freelancer/Client/Interface/WinFactory.h); the case-sensitive lookup is `WinFactoryCreate` in [WinFactory.cpp](../../src/Freelancer/Client/Interface/WinFactory.cpp#L74)).

Only the classes in section 2 read additional keys. Other classes build their contents in code and ignore the rest of the section.

### 1.1 `[BaseFrame]` keys

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | 3D model (`.3db`/`.cmp`) of the window frame. | [WinControl.cpp:308](../../src/Freelancer/Client/Interface/WinControl.cpp#L308) |
| `offset` | vector | `0, 0, 0` | Position of the window relative to its parent. | [WinControl.cpp:313](../../src/Freelancer/Client/Interface/WinControl.cpp#L313) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the mouse hit box. | [WinControl.cpp:331](../../src/Freelancer/Client/Interface/WinControl.cpp#L331) |
| `no_z_enable` | flag | off | Stored; no code reads it for a window frame (only `StaticControl` uses it, section 2.2). | [WinControl.cpp:339](../../src/Freelancer/Client/Interface/WinControl.cpp#L339) |
| `z_order` | number -> unsigned | Win3D default (unchanged) | Draw layer. Not validated. | [WinControl.cpp:344](../../src/Freelancer/Client/Interface/WinControl.cpp#L344) |
| `tooltip` | number -> int | `0` | String-resource id of the hover tooltip; `0` = none. | [WinControl.cpp:349](../../src/Freelancer/Client/Interface/WinControl.cpp#L349) |
| `behavior`, `subcontrol`, `class_name` | - | - | No effect in `[BaseFrame]`: `behavior` and `subcontrol` are recognised and skipped, `class_name` is not tested there. | [WinControl.cpp:306](../../src/Freelancer/Client/Interface/WinControl.cpp#L306), [WinControl.cpp:329](../../src/Freelancer/Client/Interface/WinControl.cpp#L329) |

---

## 2. Control sections

Each control reads the keys after `class_name = <Class>` until the end of its section, ignoring unknown keys. Set `hardpoint = <name>` to attach the control to a hardpoint on the **parent's** mesh. The control follows that hardpoint as it moves. The attachment uses the identity transform if the parent is not a window control or the hardpoint is missing.

### 2.1 `ButtonControl`, `ToggleButtonControl`, `RichTextButtonControl`

All three use the same parser ([NNButtonControl.cpp:323](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L323)); `ToggleButtonControl` additionally uses `mesh2` as its second (toggled) model.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | Button model. The same string (case-insensitive) is the key into `ButtonMontage.ini` (section 5.4): if a tile of that name exists the button is drawn from the icon montage. | [NNButtonControl.cpp:334](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L334), [NNButtonControl.cpp:439](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L439) |
| `mesh2` | string | empty | Second model (used by `ToggleButtonControl`). | [NNButtonControl.cpp:339](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L339) |
| `button_sound` | string | none | Name of a UI sound slot played by the button; an empty value is ignored; not validated. | [NNButtonControl.cpp:344](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L344) |
| `event` | string | none | Ties the button to a game command. Recognised values (case-insensitive): `tractor`, `next`, `prev`, `next_subtarget`, `prev_subtarget`. Other values give the button no command and no tooltip. A recognised value also sets the tooltip. | [NNButtonControl.cpp:353](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L353), [NNButtonControl.cpp:184](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L184) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent (or hardpoint). | [NNButtonControl.cpp:365](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L365) |
| `hardpoint` | string | none | See above. | [NNButtonControl.cpp:383](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L383) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the click box. | [NNButtonControl.cpp:398](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L398) |
| `no_mesh_render` | flag | off | Do not draw the model (the montage icon or code draws instead). | [NNButtonControl.cpp:406](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L406) |
| `action_button` | flag | off | A selected button (or one lit while pressed) draws its body in `[Interface] action_button_selected_colour` of [decomp_extended.ini](decomp_extended.md) instead of `button_selected_colour`. | [NNButtonControl.cpp:412](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L412), [NNButtonControl.cpp:582](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L582) |
| `no_color_change` | flag | off | Draws the button body white in every state; the glow keeps its state colours. | [NNButtonControl.cpp:418](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L418), [NNButtonControl.cpp:604](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L604) |
| `no_z_enable` | flag | off | Stored; no code reads it for a button. | [NNButtonControl.cpp:424](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L424) |
| `tooltip` | number -> int | `0` | String-resource id of the tooltip. | [NNButtonControl.cpp:429](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L429) |
| `tooltip2` | number -> int | `0` | Second tooltip id (alternate state). | [NNButtonControl.cpp:434](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L434) |

### 2.2 `StaticControl`

[NNStaticControl.cpp:217](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L217). A (possibly rotating) model with no interaction.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | Model. | [NNStaticControl.cpp:228](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L228) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the hit box. | [NNStaticControl.cpp:233](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L233) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. | [NNStaticControl.cpp:241](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L241) |
| `hardpoint` | string | none | See above. | [NNStaticControl.cpp:251](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L251) |
| `no_z_enable` | flag | off | Despite the name, draws the model with the depth test on (off when not set) and tints the wireframe instead of outlining it. | [NNStaticControl.cpp:269](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L269), [NNStaticControl.cpp:497](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L497) |
| `zclear` | flag | off | Together with `no_z_enable`, draws the model with depth function "always" and depth writes on; without `no_z_enable` no effect. | [NNStaticControl.cpp:274](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L274), [NNStaticControl.cpp:500](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L500) |
| `no_mesh_render` | flag | off | Do not draw the solid model. | [NNStaticControl.cpp:279](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L279) |
| `no_wire_render` | flag | off | Do not draw the wireframe. | [NNStaticControl.cpp:284](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L284) |
| `no_coloring` | flag | off | Do not apply the HUD colour tint. | [NNStaticControl.cpp:289](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L289) |
| `render_to_window` | flag | off | Render the model into the window's own viewport. | [NNStaticControl.cpp:294](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L294) |
| `no_clear_render` | flag | **on** | Stored; no code reads it. | [NNStaticControl.cpp:299](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L299) |
| `force_radius` | number | `0` | When non-zero, the model is drawn scaled by `force_radius / model radius`. | [NNStaticControl.cpp:304](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L304), [NNStaticControl.cpp:428](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L428) |
| `rotation_speed` | number | `0` | Yaw change per second while `enable_rotation` is set; `0` turns the rotation update off. | [NNStaticControl.cpp:309](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L309) |
| `enable_rotation` | flag | off | When set (and `rotation_speed` is non-zero), the yaw advances by `rotation_speed` times the frame time; when not set, the model returns to `starting_yaw_pitch_roll`. | [NNStaticControl.cpp:314](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L314), [NNStaticControl.cpp:339](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L339) |
| `starting_yaw_pitch_roll` | number ×3 | `0, 0, 0` | Initial orientation: yaw, pitch, roll (units as consumed by the rotation code; not validated). | [NNStaticControl.cpp:319](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L319) |

### 2.3 `TextControl` and `EditControl`

[NNTextControl.cpp:216](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L216). `EditControl` inherits the same parser (no override).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `font` | string | system default | Font nickname from the `fonts` file ([client-ui-config.md](client-ui-config.md#51-fonts-file-truetype)); an unknown nickname leaves the current font. | [NNTextControl.cpp:225](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L225) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. | [NNTextControl.cpp:232](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L232) |
| `hardpoint` | string | none | See above. | [NNTextControl.cpp:240](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L240) |
| `width` | number | `0` | Text box width. | [NNTextControl.cpp:257](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L257) |
| `height` | number | `0` | Text box height. | [NNTextControl.cpp:261](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L261) |
| `font_scale` | - | - | Recognised and skipped (no effect). | [NNTextControl.cpp:265](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L265) |
| `stringID` | number -> int | none | String-resource id of the displayed text. | [NNTextControl.cpp:269](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L269) |
| `justification` | number -> int | `0` | Horizontal alignment: `1` = centre, `2` = right, anything else = left. | [NNTextControl.cpp:273](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L273), [FontString.h](../../src/Freelancer/Client/Common/Fonts/FontString.h#L340) |
| `tooltip` | number -> int | `0` | Tooltip string-resource id; a non-zero value also makes the text box hoverable. | [NNTextControl.cpp:277](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L277) |

### 2.4 `ScrollControl`

[ScrollControl.cpp:591](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L591). A scroll bar made of four parts (*back*, *next button*, *prev button*, *thumb*). Each part has the same group of keys with a prefix: `back_`, `nextb_`, `prevb_`, `thumb_`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `back_mesh`, `nextb_mesh`, `prevb_mesh`, `thumb_mesh` | string | none | Model of the part. | [ScrollControl.cpp:603](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L603) |
| `back_offset`, `nextb_offset`, `prevb_offset` | vector | `0, 0, 0` | Part position relative to its hardpoint. | [ScrollControl.cpp:607](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L607) |
| `thumb_offset0`, `thumb_offset1` | vector | `0, 0, 0` | Thumb position at the start and end of the track. | [ScrollControl.cpp:680](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L680) |
| `back_hp`, `nextb_hp`, `prevb_hp`, `thumb_hp0`, `thumb_hp1` | string | identity | Parent hardpoint where this part attaches. | [ScrollControl.cpp:613](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L613) |
| `back_mouse`, `nextb_mouse`, `prevb_mouse`, `thumb_mouse` | vector | `0, 0, 0` | Half-extents of the part's click box. | [ScrollControl.cpp:620](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L620) |
| `back_no_mesh_render`, `nextb_no_mesh_render`, `prevb_no_mesh_render`, `thumb_no_mesh_render` | flag | off | Do not draw the part's model. | [ScrollControl.cpp:624](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L624) |
| `min_range` | number -> int | `0` | Lowest value. | [ScrollControl.cpp:712](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L712) |
| `max_range` | number -> int | `0` | Highest value. | [ScrollControl.cpp:716](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L716) |
| `page_size` | number -> int | `1` | Value step for a page click. | [ScrollControl.cpp:720](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L720) |
| `slider_behavior` | flag | off | A click on the back plate starts a thumb drag at the cursor instead of paging, and the mouse wheel does not scroll. | [ScrollControl.cpp:724](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L724), [ScrollControl.cpp:1145](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L1145) |
| `no_z_enable` | flag | off | Stored; no code reads it for a scroll bar. | [ScrollControl.cpp:728](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L728) |

### 2.5 `CargoBarControl`

[Cargo capacity bar](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L166)

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | Model. | [CargoBarControl.cpp:176](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L176) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. | [CargoBarControl.cpp:181](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L181) |
| `hardpoint` | string | none | See above. | [CargoBarControl.cpp:189](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L189) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the hover box. | [CargoBarControl.cpp:204](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L204) |
| `horizontal` | flag | off | Bar fills horizontally instead of vertically. | [CargoBarControl.cpp:212](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L212) |
| `tooltip` | flag | off | Enable the hover tooltip. | [CargoBarControl.cpp:217](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L217) |
| `tooltip2` | number -> int | `0` | Tooltip string-resource id; also turns the tooltip on. | [CargoBarControl.cpp:222](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L222) |
| `color` | number ×4 | `0, 0, 0, 0` | R, G, B, A of the bar, each **`0 ... 255`** (truncated to a byte; not scaled). | [CargoBarControl.cpp:228](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L228) |
| `color_highlight` | number ×4 | `255, 255, 0, 255` | R, G, B, A of the highlighted (used) part, each `0 ... 255`. | [CargoBarControl.cpp:242](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L242) |

### 2.6 `ShipViewControl`

[Rotating ship preview](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L407)

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `rot_speed` | vector | `0, 0, 0` | Rotation speed per axis. | [ShipViewControl.cpp:419](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L419) |
| `offset` | vector | `0, 0, 0` | View offset. | [ShipViewControl.cpp:426](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L426) |
| `object_ypr` | vector | identity orientation | Initial yaw, pitch, roll of the ship. Units as consumed by the orientation builder; not validated. | [ShipViewControl.cpp:433](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L433) |
| `viewSize` | vector | `0, 0, 0` | Size of the preview area. | [ShipViewControl.cpp:441](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L441) |
| `hardpoint` | string | none | See above. | [ShipViewControl.cpp:448](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L448) |
| `show_rect` | flag | off | Draw the frame rectangle. | [ShipViewControl.cpp:466](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L466) |
| `show_wireframe` | flag | off | Draw the wireframe overlay. | [ShipViewControl.cpp:471](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L471) |
| `rect_color` | number ×4 | HUD chrome colour | R, G, B, A, each **`0 ... 1`** (multiplied by 255 and truncated). | [ShipViewControl.cpp:476](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L476) |
| `wire_color` | number ×4 | HUD chrome colour | R, G, B, A, each `0 ... 1`. | [ShipViewControl.cpp:488](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L488) |

Use `0 ... 255` for `CargoBarControl` colours and `0 ... 1` for `ShipViewControl` colours.

---

## 3. `[NavBar]` (in `navbar.ini`)

After [loading the window](../../src/Freelancer/Client/GameFlow/NavBar.cpp#L393), the client reads [each entry in `[NavBar]`](../../src/Freelancer/Client/GameFlow/NavBar.cpp#L398) as `hotspot name = mesh path`. Use the room object's name as the key and its navigation button model as the value. Keep the path under 128 bytes, including any directory names.

If a hotspot has no entry, the client uses `interface\baseside\unknown.3db` for that button until the game exits.

---

## 4. `hud.ini`

Located by `[Data] HUD = <path>` in `Freelancer.ini` (the path is stored at startup and the file is read when the player enters space; [CockpitLoad.cpp:88](../../src/Freelancer/Client/Space/CockpitLoad.cpp#L88), [HUD.cpp:468](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L468)). A missing file logs `hud file not found`. Sections other than `[HUD]` each create one HUD element; the section name selects the element type (case-insensitive).

### 4.1 `[HUD]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shapes` | string | none | Shape database (`[Texture]`/`[Shape]` file, see [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)) holding the HUD textures, relative to Data. | [HUD.cpp:484](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L484) |
| `static_txm` | string | none | Texture used for the HUD static/noise overlay. | [HUD.cpp:488](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L488) |
| `static_blend` | number -> int | `2` | Blend mode id of the static overlay. Not validated. | [HUD.cpp:492](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L492) |

### 4.2 Element sections

| Section | Element | Keys read |
|---|---|---|
| `[Button]` | HUD button | `action`, `object`, `object_pos`, `tool_tip_id` (4.3) |
| `[Receiver]` | comm receiver / chat portrait | 4.4 |
| `[Maneuvers]` | maneuver button bar | `maneuver` (4.5) |
| `[Steer]` | steering arrow | `radius`, `range` (4.6) |
| `[ContactList]`, `[CruiseProgress]`, `[DamageIndicator]`, `[Core]`, `[Status]`, `[Target]`, `[Targetable_Objects]`, `[Waypoint]` | the corresponding HUD elements | **no keys are read**; the section only has to exist for the element to be created |

A section name that no element accepts logs `HUD - unknown INI entry` and is skipped. If several sections of the same name exist, one element is created for each. An element whose `Init` fails is discarded.

### 4.3 `[Button]`

[HUDButton.cpp:242](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L242).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `action` | string | empty | Command triggered by the button. Exact words (case-sensitive): `radio`, `status`, `zoom`, `navmap`, `toggle_manuevers` (sic, spelled as in the code). Any other value logs `unknown HUD_Button action` and the button has no command. | [HUDButton.cpp:254](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L254) |
| `object` | string | none | Button model. | [HUDButton.cpp:272](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L272) |
| `object_pos` | vector | `0, 0, -5` | Button position. | [HUDButton.cpp:276](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L276) |
| `tool_tip_id` | number -> int | `0` | Tooltip string-resource id. | [HUDButton.cpp:286](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L286) |

### 4.4 `[Receiver]`

[HUDComm.cpp:1541](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1541). The comm window keys (`corner` ... `static`) apply to the **first** comm channel's window only.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `corner` | string | none | Model of the comm-window corner frame; tinted with the HUD colour. | [HUDComm.cpp:716](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L716) |
| `btn_pos` | vector | `0, 0, -2` | Position of the comm button. | [HUDComm.cpp:726](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L726) |
| `win_pos` | vector | `0.3, 0.3, -1` | Window position. Parsed, but the first channel's window position is afterwards overwritten with a fixed `-1.068, 0.65, -2.392`, so the key has no effect there. | [HUDComm.cpp:735](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L735), [HUDComm.cpp:1633](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1633) |
| `win_size` | number, number | `0.2, 0.2` | Window width and height. | [HUDComm.cpp:743](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L743) |
| `fly_time` | number | `0.5` | Fly time of the window opening animation (stored as given; not validated). | [HUDComm.cpp:749](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L749) |
| `static` | flag | on | Show the static/noise overlay on the portrait. | [HUDComm.cpp:754](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L754) |
| `speaker_offset` | - | - | Obsolete: logs a warning that names the two keys below; the value is not read. | [HUDComm.cpp:1570](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1570) |
| `male_speaker_offset` | vector | `0, 0, 0` | Position of a male speaker's head model. | [HUDComm.cpp:1577](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1577) |
| `female_speaker_offset` | vector | `0, 0, 0` | Position of a female speaker's head model. | [HUDComm.cpp:1584](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1584) |
| `speaker_rotate` | number ×3 | zero rotation | Euler angles of the speaker model (units as consumed by `EulerMatrix`; not validated). | [HUDComm.cpp:1591](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1591) |
| `video_fovx` | number | camera default | **Half** horizontal field of view, in degrees, of the speaker-portrait camera (note: `fovx` in `cameras.ini` is the *full* angle). | [HUDComm.cpp:1600](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1600) |
| `backdrop` | string | none | Texture drawn behind the speaker. | [HUDComm.cpp:1604](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1604) |

### 4.5 `[Maneuvers]`

[HUD_Maneuvers.cpp:231](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp#L231). One `maneuver` line per button, in order.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `maneuver` | **repeated**; 5 positional parameters | none | `maneuver = <name>, <tooltip ids>, <ids2>, <mesh>, <gray mesh>`: `name`: behaviour name (resolved to a behaviour id by `BehaviorTypes::GetBehaviorID`; names `Dock`, `Goto`, `Formation`, `FreeFlight` (case-insensitive) additionally bind the button to a fixed command, others have no command); `tooltip ids`, `ids2`: string-resource ids (numbers); `mesh`: model of the enabled button; `gray mesh`: model of the disabled button. Both mesh strings are also looked up (case-insensitive) in `ButtonMontage.ini` (section 5.4). Not validated. | [HUD_Maneuvers.cpp:237](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp#L237), [HUD_Maneuvers.cpp:60](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp#L60) |

### 4.6 `[Steer]`

[HUD.cpp:577](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L577).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `radius` | number | `40` | Dead zone of the steering arrow: the arrow length is `0` while the cursor is within `radius` (same units as `range`) of the screen centre. | [HUD.cpp:595](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L595), [HUD.cpp:668](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L668) |
| `range` | number | `200` | Steering-arrow scale: the arrow length is the cursor distance from the screen centre divided by `range * width / 800` pixels (`width`: the 4:3-equivalent surface width). Mouse steering does not read it. | [HUD.cpp:597](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L597), [HUD.cpp:661](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L661) |

---

## 5. Lookup tables

Each of the first three files contains a single section with repeated `map` keys. `ButtonMontage.ini` (5.4) uses page and texture settings with mesh paths as keys. A missing file leaves its table empty.

### 5.1 `interface\Rollover.ini`: `[RolloverTable]`

Maps a hover tooltip's string id to the id of the longer "rollover" help text ([NNRolloverControl.cpp:128](../../src/Freelancer/Client/Interface/Controls/NNRolloverControl.cpp#L128)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `map` | **repeated**; `a, b` | none | `a` = string id of the tooltip being shown (the hovered control's `tooltip` value), `b` = string id of the rollover text shown instead. Both are converted to integers. A repeated `a` keeps its **first** line. | [NNRolloverControl.cpp:145](../../src/Freelancer/Client/Interface/Controls/NNRolloverControl.cpp#L145) |

### 5.2 `interface\InfocardMap.ini`: `[InfocardMapTable]`

Extends object infocards ([InfocardMap.cpp:13](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.cpp#L13), semantics in [InfocardMap.h](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.h)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `map` | **repeated**; `key, extra [, a, b, c]` | none | `key` = the object's `ids_info`; `extra` = a second string id appended to that object's infocard; `a`, `b`, `c` = switches (default `1`) for the equipment list, the commodity lists and the ships-for-sale list shown in the card. All values are converted to integers. A repeated `key` keeps its **first** line. Not validated. | [InfocardMap.cpp:30](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.cpp#L30) |

### 5.3 `interface\KnowledgeMap.ini`: `[KnowledgeMapTable]`

When the player reads the text identified by `key`, [the client](../../src/Freelancer/Client/NeuroNet/Missions/KnowledgeMap.cpp#L46) marks every listed object as discovered.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `map` | **repeated**; `key, nickname, flags` | none | `key` = string id of the text (integer); `nickname` = object nickname (hashed with `CreateID`); `flags` = visit flags byte (low 8 bits of the integer). If `flags & 0x40` the nickname is interpreted as a **faction** nickname and resolved with `Reputation::GetID`. Several lines with the same `key` are all kept (newest first). | [KnowledgeMap.cpp:63](../../src/Freelancer/Client/NeuroNet/Missions/KnowledgeMap.cpp#L63) |

### 5.4 `interface\ButtonMontage.ini`: `[Montage]`

Describes the icon atlas that button models are drawn from ([ButtonMontage.cpp:53](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L53)). The atlas textures are the shapes `Montage32`, `Montage64`, `HUD_targetingelement` and `HUD_talkelement` of the shape database `Interface\ButtonTextures.ini` ([client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)), looked up by name.

Within each `[Montage]` section the keys are processed in order:

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `size` | int | `0` | Tile edge in pixels of the 256-pixel atlas page; tiles per row = `256 / size` (4 if `size <= 0`). Resets the tile cursor to the page origin. Selects the shape: `32` -> `Montage32`, `64` -> `Montage64`. | [ButtonMontage.cpp:85](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L85) |
| `texture` | int | `0` | Atlas selector: `2` -> `HUD_targetingelement`, `3` -> `HUD_talkelement` (tile step fixed at `0.5`); any other value picks the shape by `size`. | [ButtonMontage.cpp:95](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L95) |
| `num_pages` | int | - | Read and discarded. | [ButtonMontage.cpp:99](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L99) |
| *any other key* | `<anything> [, scale]` | - | The **key name is a tile name**: it is matched (case-insensitively) against the button's `mesh` string (or a maneuver's mesh strings). Tiles are assigned to atlas cells in file order, left to right then top to bottom (a page wraps back to the start after the last row). The first parameter is ignored; the optional second parameter is the icon scale (default `0`). | [ButtonMontage.cpp:103](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L103) |

Because the tile name must equal a mesh path, `mesh = interface\...\example.3db` in a button section uses the montage tile named `interface\...\example.3db` when one exists.
