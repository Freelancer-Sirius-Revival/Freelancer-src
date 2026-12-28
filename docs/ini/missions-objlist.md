# `[ObjList]` directives (NPC objectives)

An `[ObjList]` is a named list of directives that an NPC ship runs in file order. Assign the list with `init_objectives` in `[MsnShip]` or with `Act_GiveObjList`, `Act_SpawnShip` or `Act_SpawnShipRel`. A save writes the ship's pending directives to `[MObjective]`.

## File locations and loading order

`LoadObjList` reads both `[ObjList]` in [mission scripts](missions.md#file-locations-and-loading-order) and `[MObjective]` in [saved games](missions-saves.md) ([MissionObjList.cpp](../../src/Game/Content/Missions/MissionObjList.cpp)). Each key names a directive. Its `Parse` function reads the arguments by position. The loader matches keys in table order, ignoring case. It skips unknown keys without a message.

**Keep every directive line within 255 characters.** A save stores the line and cuts off the rest.

## Section keys

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `nickname` | 0: list name | id | `CreateID("")` | Name of the list, used by `init_objectives`, `Act_GiveObjList` and other keys. Of two lists with the same name the first one counts. |
| `system` | - | - | - | No effect. |
| *directive keys* | see below | | | One order for the ship. Ship carries out all orders in the sequence of the file. |

## Conventions

* The game looks up a target **when the ship starts the directive**: `Player` (exact case), the nickname of an NPC ship in the ship's current system or the nickname of a space object. Labels are not searched. If it cannot find the target, the ship continues with the next directive.
* The *kind* of a goto or guide directive is `goto_cruise` (always cruise), `goto_no_cruise` (never cruise) or `goto`. Any other word means `goto`.
* An `int` value loses its fraction. Check the integer fields in `GotoVec`, `Guide`, `GuideShip`, `Follow`, `Trail`, `Dock` and the sphere forms of `StayInRange` and `StayOutOfRange` before entering fractional coordinates or ranges.
* Names such as `ArrivalRange` are the [directive fields](../../src/include/Common/DirectiveOps.h) with their [defaults](../../src/include/Common/PubAI.h). Goto directives require `ArrivalRange >= 0` and `TetherFarRange >= TetherNearRange`.
* `SetPriority` applies to subsequent directives. Until then the ship uses its default priority.

### Guide warnings and mission failure

A player who falls behind a guide and stays outside the tether can fail the mission in about two minutes. When an NPC starts `GotoShip`, `GotoSpline`, `GotoVec`, `Follow`, `Guide` or `GuideShip`, the game mutes the NPC for 10 seconds and sets its warning counter to five. This excludes ships created by the space populator and NPCs already muted.

When the ship the NPC leads or tethers to (usually `Player`) falls behind or strays, the NPC repeats a warning every 30 seconds. Each completed line reduces the counter by one (`bc_exit_far_teth`, `bc_goto_neg`, `bc_follow_neg`, `bc_follow_flat`, `bc_follow_pos_app_off`). A tether or lead event that mutes the NPC again resets the counter. Warnings stop when the directive ends or changes, or if the NPC is in combat when a warning is due.

At zero the mission fails. [ContentNpcShip.cpp](../../src/Game/Content/NPCs/ContentNpcShip.cpp) chooses the message from the NPC's **first directive**.

* Failure text ID 1 selects text 21602, "You failed to follow your guide.  Mission failed." Other IDs refer directly to the corresponding text.
* The default is 1 if the NPC has no directive, its first directive is outside the six listed above, or the directive is `Follow`, which has no failure text field.

## Directives

| Key / entry | Values (positional) | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `Avoidance` | 0: flag | str | `false` | `true`: ship and formation avoid obstacles. Any other word, also `1`: they do not avoid them. |
| `BreakFormation` | none | - | - | Ship leaves its formation. |
| `CancelObjective` | none | - | - | Ship in a formation: it leaves the formation. A ship without a formation: its orders are cancelled. |
| `Delay` | 0: seconds | float | 0.0 | Ship waits for this number of seconds. |
| `Idle` | none | - | - | Ship does nothing until this order is cancelled. |
| `Dock` | 0: dock object nickname<br>1: second nickname or `NONE` (optional)<br>2: object name (optional)<br>3,4: ints (optional with 2) | nick<br>nick<br>str (47)<br>int, int | 0<br>0<br>empty | Ship docks with an object. Value 1 is the next ring, or `NONE`. Value 2 is an object with which the ship stays together on the way. Values 3 and 4 are the near and far distance for this in metres. Each optional value needs the one before it. |
| `InstantTradelane` | 0: lane ring nickname<br>1: adjacent ring nickname (optional) | nick<br>nick | 0<br>0 | Ship is in the trade lane at once, without docking and acceleration. Value 1 is the neighbouring ring in the direction of travel. |
| `Launch` | 0: launch object nickname<br>1: dock port index<br>2: berth kind | nick<br>int<br>str | 0<br>0<br>0 | Ship launches from a dock. Kind of dock: `NONE`, `BERTH`, `PAD`, `MOOR_SMALL`, `MOOR_MEDIUM`, `MOOR_LARGE`, `RING` or `JUMP_GATE`. Any other word means `NONE`. If value 0 is missing or value 1 is -1, the game picks a free docking place. |
| `Follow` | 0: target name<br>1: distance<br>2,3,4: offset x,y,z (optional)<br>5: int (optional) | str (47)<br>int<br>int<br>int | empty<br>150.0<br>0,0,0<br>400.0 | Ship follows a target at this distance. Distance -1 means 2,500 m. Values 2 to 4 are an offset. Value 5 is the distance in metres within which the ship can fight and evade. In the original value 5 has no effect and this distance is always 400 m ([CO-100](../retail_bugs_fixed.md#co-100)). |
| `Trail` | 0: target name<br>1: distance | str (47)<br>int | empty | Ship flies behind a target at this distance. With `[AI] trail_as_follow = true` in `decomp_extended.ini` (default `false`) it flies as with `Follow`. |
| `GotoShip` | 0: kind (str)<br>1: target ship name (str, 47)<br>2: range -> `ArrivalRange` (float)<br>3: flag -> `FlyThrough` (str, `true` only)<br>4: int -> `MaxSpeed` (optional)<br>5: object name (optional, str 47)<br>6,7: ints -> `TetherNearRange`, `TetherFarRange` (with 5)<br>8: float -> `TetherCruiseRatio` (optional, with 5)<br>9: failure text id (optional, with 5; default 1) | mixed | op defaults: `ArrivalRange` 500.0, `MaxSpeed` -1.0, `TetherNearRange` 200.0, `TetherFarRange` 500.0 | Ship flies to an object. Value 3 is true only with the word `true`. Values from 6 on count only if value 5 is present. |
| `GotoSpline` | 0: kind (str)<br>1..12: four 3D control points, x,y,z each (float)<br>13: range -> `ArrivalRange` (float)<br>14: flag -> `FlyThrough` (bool)<br>15: int -> `MaxSpeed` (optional)<br>16: object name (optional, str 47)<br>17,18: ints -> `TetherNearRange`, `TetherFarRange` (with 16)<br>19: float -> `TetherCruiseRatio` (optional, with 16)<br>20: failure text id (optional, with 16; default 1) | mixed | op defaults as `GotoShip` | Ship flies along a curve through these control points. |
| `GotoVec` | 0: kind (str)<br>1,2,3: x,y,z (**int**)<br>4: range -> `ArrivalRange` (int)<br>5: flag -> `FlyThrough` (bool)<br>6: int -> `MaxSpeed` (optional)<br>7: object name (optional, str 47)<br>8,9: ints -> `TetherNearRange`, `TetherFarRange` (with 7)<br>10: float -> `TetherCruiseRatio` (optional, with 7)<br>11: failure text id (optional, with 7; default 1) | mixed | op defaults as `GotoShip` | Ship flies to a point. Coordinates are whole numbers. |
| `Guide` | 0: target name (str 47)<br>1,2,3: follow offset x,y,z (int)<br>4: kind (str)<br>5,6,7: destination x,y,z (int)<br>8: range (int)<br>9: fly through (bool)<br>10: maximum speed (int)<br>11,12: near and far tether ranges (int)<br>13: bool (opt.) -> `StartFollowing`<br>14: int (opt.), not used<br>15..18: floats (opt.) -> `SampleInterval`, `ProgressHighThreshold`, `ProgressLowThreshold`, `CourseAngleThreshold`<br>19: failure text id (opt.; default 1) | mixed | `StartFollowing` 1, `SampleInterval` 10.0, `ProgressHighThreshold` 10.0, `ProgressLowThreshold` -10.0, `CourseAngleThreshold` 0.3927 (pi/8) | Ship leads a target to a destination point and stays with it on the way at this offset. |
| `GuideShip` | 0: target name (str 47)<br>1,2,3: follow offset (int)<br>4: kind (str)<br>5: destination object name (str 47)<br>6: range (int)<br>7: fly through (bool)<br>8: maximum speed (int)<br>9,10: near and far tether ranges (int)<br>11..16: same optional fields as 13..18 of `Guide`<br>17: failure text id (opt.; default 1) | mixed | as `Guide` | Same as `Guide`, but the destination is an object. |
| `Face` | 0: `OBJECT` or `POINT`<br>`OBJECT`: 1: target name (str 47), 2: bool (opt.)<br>`POINT`: 1,2,3: x,y,z (float), 4: bool (opt.) | str | - | Ship turns to an object (`OBJECT`) or a point (`POINT`). With any other word the rest of the line is ignored. If the last value is `true`, the ship also turns its engine off. |
| `MakeNewFormation` | 0: formation nickname<br>1...: member names or `ADD_FOLLOWERS` | id<br>str (47) | none | This ship and the named ships fly in a formation from `formations.ini`. Only NPCs can be named, `Player` has no effect. If a named ship leads an old formation, `ADD_FOLLOWERS` dissolves it, and its players join the new one. A line with an unknown formation is ignored. |
| `FollowPlayer` | 0: formation nickname<br>1...: ship names | id<br>str (47) | none | Named ships follow this ship. Each one flies at its place in this formation, within 1,000 m. A line can have one ship more than the formation has places, further names are ignored. A line with an unknown or empty formation has no effect. |
| `SetPriority` | 0: priority | str | `ALWAYS_EXECUTE` | Sets how strictly the ship follows its next orders. `ALWAYS_EXECUTE`: nothing distracts it, neither damage nor missiles. `NORMAL`: it also reacts to such events and can fight on its way. Any other word means `ALWAYS_EXECUTE`. |
| `SetLifeTime` | 0: seconds | int | 0 | Seconds until the ship and its formation disappear. Time runs only while no player is near. |
| `StayInRange` | `x,y,z,radius [,bool]` **or** `name,radius [,bool]` | int, str (47) | see text | Ship stays inside a sphere: `x, y, z, radius` for a fixed place or `object, radius` around an object. `false` as last value ends this limit. |
| `StayOutOfRange` | same as `StayInRange` | | | Ship stays outside a sphere. Values as in `StayInRange`. |
| `WaitForPlayerManeuver` | 0: behaviour name | str (max 31 chars) | empty | Ship waits until the player flies in formation with it. Name has no effect. |

### Zone directives (`StayInRange` / `StayOutOfRange`)

Use `StayInRange = x, y, z, radius` for a fixed sphere or `StayInRange = object_name, radius` to centre it on an object. `StayOutOfRange` accepts the same forms. Coordinates and radius are whole numbers.

An additional last value `false` removes the ship's sphere, for example `StayInRange = 0, 0, 0, 800, false`. `true` has no effect.

A line with six or more values does not work. `ParseZone` ([MissionObjList.cpp](../../src/Game/Content/Missions/MissionObjList.cpp)) then takes the sphere from values 6 to 9.
