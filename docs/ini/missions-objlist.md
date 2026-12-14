# `[ObjList]` directives (NPC objectives)

An `[ObjList]` names a sequence of orders for an NPC ship. The ship executes the directives in file order. Assign the list with `init_objectives` in `[MsnShip]` or with `Act_GiveObjList`, `Act_SpawnShip` or `Act_SpawnShipRel`. If the player saves mid-sequence, the game records the orders in `[MObjective]`.

## File location / how it is found

`LoadObjList` reads both `[ObjList]` in [mission scripts](missions.md#file-location--how-it-is-found) and `[MObjective]` in [saved games](missions-saves.md) ([MissionObjList.cpp:207](../../src/Game/Content/Missions/MissionObjList.cpp#L207)). Each key names a directive. Its `Parse` function reads the arguments by position. The loader matches keys in table order, ignoring case ([MissionObjList.cpp:177](../../src/Game/Content/Missions/MissionObjList.cpp#L177)). It silently skips unknown keys.

Every directive keeps the **entire source line** (up to 255 characters) so that it can be saved again verbatim.

## Section keys

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `nickname` | 0: list name | id | `CreateID("")` | The id by which `init_objectives`, `Act_GiveObjList` etc. refer to the list. A duplicate id keeps the first list. | [L213](../../src/Game/Content/Missions/MissionObjList.cpp#L213) |
| `system` | - | - | - | Recognised and ignored. | [L218](../../src/Game/Content/Missions/MissionObjList.cpp#L218) |
| *directive keys* | see below | | | Appended to the list in file order. | [L221](../../src/Game/Content/Missions/MissionObjList.cpp#L221) |

## Conventions

* The game looks up targets (ships, solars, labels and `Player`) **when the ship starts the directive**, in that ship's current system. If it cannot find the target, the ship silently skips to the next directive.
* `goto_no_cruise` forbids cruise and `goto_cruise` forces it. `goto` and unrecognised values leave both flags clear.
* `get_value_int` truncates decimal fractions like `atoi`. Check the integer fields in `GotoVec`, `Guide`, `GuideShip`, `Follow`, `Trail`, `Dock` and the sphere forms of `StayInRange` and `StayOutOfRange` before entering fractional coordinates or ranges.
* Field names come from the operation records in `include/Common/DirectiveOps.h` (`CDirectiveGotoOp`, `CDirectiveDockOp`, `CDirectiveGuideOp`, etc.). Unknown fields use `Field_` and the hexadecimal offset, as in `Field_AC`. Defaults come from the constructors in [include/Common/PubAI.h](../../src/include/Common/PubAI.h). Goto operations check `ArrivalRange >= 0` and `TetherFarRange >= TetherNearRange`.
* `SetPriority` applies to subsequent directives. Until then the ship uses its default priority.

### Guide warnings and mission failure

A player who falls behind a guide and stays outside the tether can fail the mission in about two minutes. When an NPC starts `GotoShip`, `GotoSpline`, `GotoVec`, `Follow`, `Guide` or `GuideShip`, the game mutes the NPC for 10 seconds and sets its warning counter to five. This excludes ships created by the space populator and NPCs already muted.

When the ship the NPC leads or tethers to (usually `Player`) falls behind or strays, the NPC repeats a warning every 30 seconds. Each completed line reduces the counter by one (`bc_exit_far_teth`, `bc_goto_neg`, `bc_follow_neg`, `bc_follow_flat`, `bc_follow_pos_app_off`). A tether or lead event that mutes the NPC again resets the counter. Warnings stop when the directive ends or changes, or if the NPC is in combat when a warning is due.

At zero the mission fails. [ContentNpcShip.cpp:691](../../src/Game/Content/NPCs/ContentNpcShip.cpp#L691) chooses the message from the NPC's **first directive**.

* Failure text ID 1 selects text 21602, "You failed to follow your guide.  Mission failed." Other IDs refer directly to the corresponding text.
* The default is 1 if the NPC has no directive, its first directive is outside the six listed above, or the directive is `Follow`, which has no failure text field.
* `Guide` and `GuideShip` report their type as `GotoVec`. The game interprets the bits of the float `TetherFarRange` (value 12 or 10 respectively) as the text ID and ignores the configured failure text.

## Directives

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|---|
| `Avoidance` | 0: flag | str | `false` | Switches obstacle avoidance. The compare is `stricmp(value, "true")`: only the word `true` enables it, every other string (including `1`) disables it. Also applied to the ship's formation mates. | [L259](../../src/Game/Content/Missions/MissionObjList.cpp#L259) |
| `BreakFormation` | none | - | - | Removes the ship from its formation. | [L1226](../../src/Game/Content/Missions/MissionObjList.cpp#L1226) |
| `CancelObjective` | none | - | - | Cancels the ship's current directives (or leaves its formation). | [L1241](../../src/Game/Content/Missions/MissionObjList.cpp#L1241) |
| `Delay` | 0: seconds | float | 0.0 | Wait for that many seconds. | [L290](../../src/Game/Content/Missions/MissionObjList.cpp#L290) |
| `Idle` | none | - | - | Submits an idle directive (the ship does nothing until it is cancelled). | [L309](../../src/Game/Content/Missions/MissionObjList.cpp#L309) |
| `Dock` | 0: dock object nickname<br>1: second nickname or `NONE` (optional)<br>2: object name (optional)<br>3,4: ints (optional with 2) | nick<br>nick<br>str (47)<br>int, int | 0<br>0<br>empty | Dock with the object. Value 1 and later are read only while the previous value is present; `NONE` gives 0. The two numbers go to `TetherNearRange`/`TetherFarRange` of the dock op. If value 2 names an object it must resolve at execution time or the directive is skipped. | [L1286](../../src/Game/Content/Missions/MissionObjList.cpp#L1286) |
| `InstantTradelane` | 0: lane ring nickname<br>1: adjacent ring nickname (optional) | nick<br>nick | 0<br>0 | Skips the docking approach and acceleration. The adjacent ring determines travel direction. | [L1328](../../src/Game/Content/Missions/MissionObjList.cpp#L1328) |
| `Launch` | 0: launch object nickname<br>1: int<br>2: berth kind | nick<br>int<br>str | 0<br>0<br>0 | Launch from a dock. Kind (stricmp): `NONE` 0, `BERTH` 1, `PAD` 2, `MOOR_SMALL` 3, `MOOR_MEDIUM` 4, `MOOR_LARGE` 5, `RING` 6, `JUMP_GATE` 7; other words keep 0. If the object is unset (0) or value 1 is -1 the engine picks a free docking spot for the ship. | [L1376](../../src/Game/Content/Missions/MissionObjList.cpp#L1376) |
| `Follow` | 0: target name<br>1: distance<br>2,3,4: offset x,y,z (optional)<br>5: int (optional) | str (47)<br>int<br>int<br>int | empty<br>150.0<br>0,0,0<br>400.0 | Follow the target at a distance. A distance of exactly -1 becomes 2500.0. Values 3 and 4 are read whenever value 2 is present. | [L617](../../src/Game/Content/Missions/MissionObjList.cpp#L617) |
| `Trail` | 0: target name<br>1: distance | str (47)<br>int | empty | Trail behind the target at the distance. | [L571](../../src/Game/Content/Missions/MissionObjList.cpp#L571) |
| `GotoShip` | 0: kind (str)<br>1: target ship name (str, 47)<br>2: range -> `ArrivalRange` (float)<br>3: flag -> `FlyThrough` (str, `true` only)<br>4: int -> `MaxSpeed` (optional)<br>5: object name (optional, str 47)<br>6,7: ints -> `TetherNearRange`, `TetherFarRange` (with 5)<br>8: float -> `TetherCruiseRatio` (optional, with 5)<br>9: failure text id (optional, with 5; default 1) | mixed | op defaults: `ArrivalRange` 500.0, `MaxSpeed` -1.0, `TetherNearRange` 200.0, `TetherFarRange` 500.0 | Fly to a ship. Value 3 is compared with `stricmp(.., "true")`, so only the word `true` sets the flag. Value 5 (when present) names an object that must resolve at execution time. Values 6.. are read only when value 5 is non-empty. | [L386](../../src/Game/Content/Missions/MissionObjList.cpp#L386) |
| `GotoSpline` | 0: kind (str)<br>1..12: four 3D control points, x,y,z each (float)<br>13: range -> `ArrivalRange` (float)<br>14: flag -> `FlyThrough` (bool)<br>15: int -> `MaxSpeed` (optional)<br>16: object name (optional, str 47)<br>17,18: ints -> `TetherNearRange`, `TetherFarRange` (with 16)<br>19: float (optional, with 16)<br>20: failure text id (optional, with 16; default 1) | mixed | op defaults as `GotoShip` | Fly along a spline through the control points. Storage order inside the op is values 4-6, 7-9, 1-3, 10-12 (`SplineP1` ... `SplineP3`), mirroring retail. | [L436](../../src/Game/Content/Missions/MissionObjList.cpp#L436) |
| `GotoVec` | 0: kind (str)<br>1,2,3: x,y,z (**int**)<br>4: range -> `ArrivalRange` (int)<br>5: flag -> `FlyThrough` (bool)<br>6: int -> `MaxSpeed` (optional)<br>7: object name (optional, str 47)<br>8,9: ints -> `TetherNearRange`, `TetherFarRange` (with 7)<br>10: float (optional, with 7)<br>11: failure text id (optional, with 7; default 1) | mixed | op defaults as `GotoShip` | Fly to a point (integer coordinates). If value 7 names an object it is resolved at execution (failure skips the directive). | [L489](../../src/Game/Content/Missions/MissionObjList.cpp#L489) |
| `Guide` | 0: target name (str 47)<br>1,2,3: follow offset x,y,z (int)<br>4: kind (str)<br>5,6,7: destination x,y,z (int)<br>8: range (int)<br>9: flag (bool)<br>10: int<br>11,12: ints<br>13: bool (opt.) -> `StartFollowing`<br>14: int (opt.) -> `Field_AC`<br>15..18: floats (opt.) -> `SampleInterval`, `ProgressHighThreshold`, `ProgressLowThreshold`, `CourseAngleThreshold`<br>19: failure text id (opt.; default 1, never used) | mixed | `StartFollowing` 1, `Field_AC` 3, `SampleInterval` 10.0, `ProgressHighThreshold` 10.0, `ProgressLowThreshold` -10.0, `CourseAngleThreshold` 0.3927 (pi/8) | Follow the named target at the offset while flying to a destination point (a combined follow + goto op). Values 13..18 are each applied only when non-empty. The target must resolve at execution time. | [L673](../../src/Game/Content/Missions/MissionObjList.cpp#L673) |
| `GuideShip` | 0: target name (str 47)<br>1,2,3: follow offset (int)<br>4: kind (str)<br>5: destination object name (str 47)<br>6: range (int)<br>7: flag (bool)<br>8: int<br>9,10: ints<br>11: bool (opt.)<br>12: int (opt.)<br>13..16: floats (opt.)<br>17: failure text id (opt.; default 1, never used) | mixed | as `Guide` | As `Guide`, but the destination is another object. Both the target and the destination must resolve at execution time (an empty name resolves to nothing) or the directive is skipped. | [L772](../../src/Game/Content/Missions/MissionObjList.cpp#L772) |
| `Face` | 0: `OBJECT` or `POINT`<br>`OBJECT`: 1: target name (str 47), 2: bool (opt.)<br>`POINT`: 1,2,3: x,y,z (float), 4: bool (opt.) | str | mode unset | Turn to face an object or a point. A value 0 other than `OBJECT`/`POINT` leaves the mode unset and the rest of the line is ignored. The optional bool sets `KillEngine` of the face op. | [L841](../../src/Game/Content/Missions/MissionObjList.cpp#L841) |
| `MakeNewFormation` | 0: formation nickname<br>1...: member names or `ADD_FOLLOWERS` | id<br>str (47) | none | Forms this ship and the named ships into the formation from `formations.ini`. `ADD_FOLLOWERS` (case-insensitive) sets a flag; every other word, including `Player`, is a member name. If the formation id is unknown the line is ignored. | [L1113](../../src/Game/Content/Missions/MissionObjList.cpp#L1113) |
| `FollowPlayer` | 0: formation nickname<br>1...: ship names | id<br>str (47) | none | Orders each named ship to follow this ship at the offset between its formation slot and the leader's slot (follow distance 1000.0). Up to *slot count + 1* values are read (empty ones skipped); an unknown formation or one without slots makes the line a no-op. | [L1200](../../src/Game/Content/Missions/MissionObjList.cpp#L1200) |
| `SetPriority` | 0: priority | str | unchanged | `NORMAL` -> 1, `ALWAYS_EXECUTE` -> 0; other words keep the previous value. | [L928](../../src/Game/Content/Missions/MissionObjList.cpp#L928) |
| `SetLifeTime` | 0: seconds | int | 0 | Sets the lifetime of the ship and its formation mates. | [L908](../../src/Game/Content/Missions/MissionObjList.cpp#L908) |
| `StayInRange` | `x,y,z,radius [,bool]` **or** `name,radius [,bool]` **or** box form | float/int | see text | Keep the ship inside a sphere/box (see below). | [L1033](../../src/Game/Content/Missions/MissionObjList.cpp#L1033) |
| `StayOutOfRange` | same as `StayInRange` | | | Keep the ship outside the sphere/box. | [L1066](../../src/Game/Content/Missions/MissionObjList.cpp#L1066) |
| `WaitForPlayerManeuver` | 0: behavior name | str (max 31 chars) | empty | The directive finishes when the player runs the formation behavior in this ship's formation. The parser stores the name without validating it. Keep it to 31 bytes because `strcpy` copies it into a 32-byte buffer without checking the length. | [L1452](../../src/Game/Content/Missions/MissionObjList.cpp#L1452) |

### Zone directives (`StayInRange` / `StayOutOfRange`)

Use `StayInRange = x, y, z, radius` for a fixed sphere or `StayInRange = object_name, radius` to centre it on an object. The object name must resolve when the directive starts. `StayOutOfRange` accepts the same forms.

Both directives call `ParseZone` ([MissionObjList.cpp:984](../../src/Game/Content/Missions/MissionObjList.cpp#L984)). The parser starts at index `i = 0`. A box also triggers the sphere parser because the second check always tests the original value 3.

1. If value 5 exists, the parser reads the box minimum from values 0..2 and the maximum from 3..5 as floats. It sets `i = 6`.
2. If value 3 exists, the parser reads three integer centre coordinates starting at `i` and an integer radius at `i+3`, then advances four places. Otherwise it reads an object name (47 characters) and an integer radius, then advances two places.
3. If the next value exists and `get_value_bool` returns false, the parser sets the invert mode to 2. Otherwise the mode stays at 0 for `StayInRange` or 1 for `StayOutOfRange`.

### Not readable from the INI

`CObjListTractorBeam` (directive type 0x19) and the type numbers 0x17/0x18 have no INI key. Only the engine creates the tractor-beam directive.
