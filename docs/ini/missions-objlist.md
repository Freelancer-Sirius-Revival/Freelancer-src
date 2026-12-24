# `[ObjList]` directives (NPC objectives)

An `[ObjList]` is a named list of directives that an NPC ship runs in file order. Assign the list with `init_objectives` in `[MsnShip]` or with `Act_GiveObjList`, `Act_SpawnShip` or `Act_SpawnShipRel`. A save writes the ship's pending directives to `[MObjective]`.

## File locations and loading order

`LoadObjList` reads both `[ObjList]` in [mission scripts](missions.md#file-locations-and-loading-order) and `[MObjective]` in [saved games](missions-saves.md) ([MissionObjList.cpp](../../src/Game/Content/Missions/MissionObjList.cpp)). Each key names a directive. Its `Parse` function reads the arguments by position. The loader matches keys in table order, ignoring case. It skips unknown keys without a message.

Every directive keeps the **entire source line** (up to 255 characters) so that it can be saved again verbatim.

## Section keys

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: list name | id | `CreateID("")` | The id by which `init_objectives`, `Act_GiveObjList` etc. refer to the list. A duplicate id keeps the first list. |
| `system` | - | - | - | Recognised and ignored. |
| *directive keys* | see below | | | Appended to the list in file order. |

## Conventions

* The game looks up targets (ships, solars, labels and `Player`) **when the ship starts the directive**, in that ship's current system. If it cannot find the target, the ship continues with the next directive.
* `goto_no_cruise` forbids cruise and `goto_cruise` forces it. `goto` and unrecognised values leave both flags clear.
* `GetValueInt` truncates decimal fractions like `atoi`. Check the integer fields in `GotoVec`, `Guide`, `GuideShip`, `Follow`, `Trail`, `Dock` and the sphere forms of `StayInRange` and `StayOutOfRange` before entering fractional coordinates or ranges.
* See [directive fields](../../src/include/Common/DirectiveOps.h) and [constructor defaults](../../src/include/Common/PubAI.h). Goto operations require `ArrivalRange >= 0` and `TetherFarRange >= TetherNearRange`.
* `SetPriority` applies to subsequent directives. Until then the ship uses its default priority.

### Guide warnings and mission failure

A player who falls behind a guide and stays outside the tether can fail the mission in about two minutes. When an NPC starts `GotoShip`, `GotoSpline`, `GotoVec`, `Follow`, `Guide` or `GuideShip`, the game mutes the NPC for 10 seconds and sets its warning counter to five. This excludes ships created by the space populator and NPCs already muted.

When the ship the NPC leads or tethers to (usually `Player`) falls behind or strays, the NPC repeats a warning every 30 seconds. Each completed line reduces the counter by one (`bc_exit_far_teth`, `bc_goto_neg`, `bc_follow_neg`, `bc_follow_flat`, `bc_follow_pos_app_off`). A tether or lead event that mutes the NPC again resets the counter. Warnings stop when the directive ends or changes, or if the NPC is in combat when a warning is due.

At zero the mission fails. [ContentNpcShip.cpp](../../src/Game/Content/NPCs/ContentNpcShip.cpp) chooses the message from the NPC's **first directive**.

* Failure text ID 1 selects text 21602, "You failed to follow your guide.  Mission failed." Other IDs refer directly to the corresponding text.
* The default is 1 if the NPC has no directive, its first directive is outside the six listed above, or the directive is `Follow`, which has no failure text field.
* `Guide` and `GuideShip` report their type as `GotoVec`. The game interprets the bits of the float `TetherFarRange` (value 12 or 10 respectively) as the text ID and ignores the configured failure text.

## Directives

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `Avoidance` | 0: flag | str | `false` | Switches obstacle avoidance. The compare is `stricmp(value, "true")`: only the word `true` enables it, every other string (including `1`) disables it. Also applied to the ship's formation mates. |
| `BreakFormation` | none | - | - | Removes the ship from its formation. |
| `CancelObjective` | none | - | - | Cancels the ship's current directives (or leaves its formation). |
| `Delay` | 0: seconds | float | 0.0 | Wait for that many seconds. |
| `Idle` | none | - | - | Submits an idle directive (the ship does nothing until it is cancelled). |
| `Dock` | 0: dock object nickname<br>1: second nickname or `NONE` (optional)<br>2: object name (optional)<br>3,4: ints (optional with 2) | nick<br>nick<br>str (47)<br>int, int | 0<br>0<br>empty | Dock with the object. Value 1 and later are read only while the previous value is present; `NONE` gives 0. The two numbers go to `TetherNearRange`/`TetherFarRange` of the dock op. If value 2 names an object it must resolve at execution time or the directive is skipped. |
| `InstantTradelane` | 0: lane ring nickname<br>1: adjacent ring nickname (optional) | nick<br>nick | 0<br>0 | Skips the docking approach and acceleration. The adjacent ring determines travel direction. |
| `Launch` | 0: launch object nickname<br>1: int<br>2: berth kind | nick<br>int<br>str | 0<br>0<br>0 | Launch from a dock. Kind (stricmp): `NONE` 0, `BERTH` 1, `PAD` 2, `MOOR_SMALL` 3, `MOOR_MEDIUM` 4, `MOOR_LARGE` 5, `RING` 6, `JUMP_GATE` 7; other words keep 0. If the object is unset (0) or value 1 is -1 the engine picks a free docking spot for the ship. |
| `Follow` | 0: target name<br>1: distance<br>2,3,4: offset x,y,z (optional)<br>5: int (optional) | str (47)<br>int<br>int<br>int | empty<br>150.0<br>0,0,0<br>400.0 | Follow the target at a distance. Value 5 is the distance in metres within which the ship can fight and evade. It takes effect only with `[Fixes] follow_engage_range`; otherwise the distance is 400. A distance of exactly -1 becomes 2500.0. Values 3 and 4 are read whenever value 2 is present. |
| `Trail` | 0: target name<br>1: distance | str (47)<br>int | empty | Trail behind the target at the distance. |
| `GotoShip` | 0: kind (str)<br>1: target ship name (str, 47)<br>2: range -> `ArrivalRange` (float)<br>3: flag -> `FlyThrough` (str, `true` only)<br>4: int -> `MaxSpeed` (optional)<br>5: object name (optional, str 47)<br>6,7: ints -> `TetherNearRange`, `TetherFarRange` (with 5)<br>8: float -> `TetherCruiseRatio` (optional, with 5)<br>9: failure text id (optional, with 5; default 1) | mixed | op defaults: `ArrivalRange` 500.0, `MaxSpeed` -1.0, `TetherNearRange` 200.0, `TetherFarRange` 500.0 | Fly to a ship. Value 3 is compared with `stricmp(.., "true")`, so only the word `true` sets the flag. Value 5 (when present) names an object that must resolve at execution time. Values 6.. are read only when value 5 is non-empty. |
| `GotoSpline` | 0: kind (str)<br>1..12: four 3D control points, x,y,z each (float)<br>13: range -> `ArrivalRange` (float)<br>14: flag -> `FlyThrough` (bool)<br>15: int -> `MaxSpeed` (optional)<br>16: object name (optional, str 47)<br>17,18: ints -> `TetherNearRange`, `TetherFarRange` (with 16)<br>19: float (optional, with 16)<br>20: failure text id (optional, with 16; default 1) | mixed | op defaults as `GotoShip` | Fly along a spline through the control points. Storage order inside the op is values 4–6, 7–9, 1–3, 10–12 (`SplineP1` ... `SplineP3`), as in the original. |
| `GotoVec` | 0: kind (str)<br>1,2,3: x,y,z (**int**)<br>4: range -> `ArrivalRange` (int)<br>5: flag -> `FlyThrough` (bool)<br>6: int -> `MaxSpeed` (optional)<br>7: object name (optional, str 47)<br>8,9: ints -> `TetherNearRange`, `TetherFarRange` (with 7)<br>10: float (optional, with 7)<br>11: failure text id (optional, with 7; default 1) | mixed | op defaults as `GotoShip` | Fly to a point (integer coordinates). If value 7 names an object it is resolved at execution (failure skips the directive). |
| `Guide` | 0: target name (str 47)<br>1,2,3: follow offset x,y,z (int)<br>4: kind (str)<br>5,6,7: destination x,y,z (int)<br>8: range (int)<br>9: fly through (bool)<br>10: maximum speed (int)<br>11,12: near and far tether ranges (int)<br>13: bool (opt.) -> `StartFollowing`<br>14: int (opt.), not used<br>15..18: floats (opt.) -> `SampleInterval`, `ProgressHighThreshold`, `ProgressLowThreshold`, `CourseAngleThreshold`<br>19: failure text id (opt.; default 1, never used) | mixed | `StartFollowing` 1, `SampleInterval` 10.0, `ProgressHighThreshold` 10.0, `ProgressLowThreshold` -10.0, `CourseAngleThreshold` 0.3927 (pi/8) | Follow the named target at the offset while flying to a destination point (a combined follow + goto op). Values 13..18 are each applied only when non-empty. The target must resolve at execution time. |
| `GuideShip` | 0: target name (str 47)<br>1,2,3: follow offset (int)<br>4: kind (str)<br>5: destination object name (str 47)<br>6: range (int)<br>7: fly through (bool)<br>8: maximum speed (int)<br>9,10: near and far tether ranges (int)<br>11..16: same optional fields as 13..18 of `Guide`<br>17: failure text id (opt.; default 1, never used) | mixed | as `Guide` | As `Guide`, but the destination is another object. Both the target and the destination must resolve at execution time (an empty name resolves to nothing) or the directive is skipped. |
| `Face` | 0: `OBJECT` or `POINT`<br>`OBJECT`: 1: target name (str 47), 2: bool (opt.)<br>`POINT`: 1,2,3: x,y,z (float), 4: bool (opt.) | str | mode unset | Turn to face an object or a point. A value 0 other than `OBJECT`/`POINT` leaves the mode unset and the rest of the line is ignored. The optional bool sets `KillEngine` of the face op. |
| `MakeNewFormation` | 0: formation nickname<br>1...: member names or `ADD_FOLLOWERS` | id<br>str (47) | none | Forms this ship and the named ships into the formation from `formations.ini`. `ADD_FOLLOWERS` (case-insensitive) sets a flag; every other word, including `Player`, is a member name. If the formation id is unknown the line is ignored. |
| `FollowPlayer` | 0: formation nickname<br>1...: ship names | id<br>str (47) | none | Orders each named ship to follow this ship at the offset between its formation slot and the leader's slot (follow distance 1000.0). Up to *slot count + 1* values are read (empty ones skipped); a line with an unknown formation or one without slots has no effect. |
| `SetPriority` | 0: priority | str | unchanged | `NORMAL` -> 1, `ALWAYS_EXECUTE` -> 0; other words keep the previous value. |
| `SetLifeTime` | 0: seconds | int | 0 | Sets the lifetime of the ship and its formation mates. |
| `StayInRange` | `x,y,z,radius [,bool]` **or** `name,radius [,bool]` **or** box form | float/int | see text | Keep the ship inside a sphere/box (see below). |
| `StayOutOfRange` | same as `StayInRange` | | | Keep the ship outside the sphere/box. |
| `WaitForPlayerManeuver` | 0: behaviour name | str (max 31 chars) | empty | The directive finishes when the player runs the formation behaviour in this ship's formation. The parser stores the name without validating it. Keep it to 31 bytes because `strcpy` copies it into a 32-byte buffer without checking the length. |

### Zone directives (`StayInRange` / `StayOutOfRange`)

Use `StayInRange = x, y, z, radius` for a fixed sphere or `StayInRange = object_name, radius` to centre it on an object. The object name must resolve when the directive starts. `StayOutOfRange` accepts the same forms.

Both directives call `ParseZone` ([MissionObjList.cpp](../../src/Game/Content/Missions/MissionObjList.cpp)). The parser starts at index `i = 0`. A box also triggers the sphere parser because the second check always tests the original value 3.

1. If value 5 exists, the parser reads the box minimum from values 0..2 and the maximum from 3..5 as floats. It sets `i = 6`.
2. If value 3 exists, the parser reads three integer centre coordinates starting at `i` and an integer radius at `i+3`, then advances four places. Otherwise it reads an object name (47 characters) and an integer radius, then advances two places.
3. If the next value exists and `GetValueBool` returns false, the parser sets the invert mode to 2. Otherwise the mode stays at 0 for `StayInRange` or 1 for `StayOutOfRange`.

### Not readable from the INI

`CObjListTractorBeam` (directive type 0x19) and the type numbers 0x17/0x18 have no INI key. `CCargoScanRoute::AddTractorBeamDirective` (patrol guides) creates the tractor-beam directive.
