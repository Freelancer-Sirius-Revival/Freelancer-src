# constants.ini, goods files and loadout files

Common.dll reads gameplay constants from `constants.ini`, trade goods from `[Good]` sections and equipment lists from `[Loadout]` sections. See [archetypes and equipment](archetypes-and-equipment.md) for the referenced object definitions and value types.

**File locations.** The `[Data]` section of [freelancer.ini](freelancer-ini.md) lists all three file types.

| `[Data]` key | Paths in `bin\freelancer.ini` | Reader |
|---|---|---|
| `constants` | `constants.ini` | `ReadConstants` ([Constants.cpp](../../src/Game/Common/Core/Constants.cpp)) |
| `goods` (repeated) | `equipment\goods.ini`, `engine_good.ini`, `misc_good.ini`, `st_good.ini`, `weapon_good.ini` | `GoodInfoList::Load` ([GoodList.cpp](../../src/Game/Common/Archetypes/GoodList.cpp)) |
| `loadouts` (repeated) | `ships\loadouts.ini`, `loadouts_special.ini`, `loadouts_utility.ini`, `solar\loadouts.ini` | `Loadout::Load` ([Loadout.cpp](../../src/Game/Common/Archetypes/Loadout.cpp)) |

Per-base market price tables (`market_*.ini`) are a different file type, see [world-data.md](world-data.md).

---

## constants.ini

If `ReadConstants` cannot open the file, it returns false without logging an error. Otherwise it applies all recognised sections in order. No program reads the section `[AsteroidConsts]` of the original's file.

Missing keys retain their built-in defaults. Scalar keys use only the first parameter (`[0]`). Repeated sections can override earlier settings.

An `int` on this page is read as a float and truncated towards zero. The other types are the [common types](parsers.md#conventions-used-in-the-other-pages).

### `[Constants]`

Source: [Constants.cpp](../../src/Game/Common/Core/Constants.cpp).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `TestValue` | float | - | No effect. |
| `TestString` | str | - | No effect. |
| `COLLISION_DAMAGE_FACTOR` | float | 0.25 | Collision damage per m/s of relative speed. A struck object that is heavier than the other one gets less damage: damage × mass of the other object / its own mass. |
| `LOOT_OWNER_SAFE_TIME` | float | 1.0 | Seconds in which dropped loot does not collide with the ship that dropped it. |
| `LOOT_UNSEEN_LIFE_TIME` | float | 60.0 | Seconds until loot disappears when no player is near. A player ship within `LOOT_UNSEEN_RADIUS` starts the time again. |
| `LOOT_UNSEEN_RADIUS` | float | 2500.0 | Distance in metres within which a player ship stops loot from disappearing (`LOOT_UNSEEN_LIFE_TIME`). Server checks this every 3 seconds. |
| `MUSIC_CROSS_FADE_DELAY` | float | 30.0 | Seconds for which battle music continues after the last damage between the player and a hostile object. Each new hit starts the time again. Music does not change during this time. |
| `JETTISONED_CARGO_VELOCITY` | float | 10.0 | Speed in m/s at which jettisoned cargo leaves the ship, in addition to the ship's own speed. Each piece gets a random factor from 0.75 to 1.25. |
| `MUZZLE_CONE_ANGLE` | float | 90.0 | Largest angle in degrees between the barrel and the aim point at which a gun fires. At a larger angle the gun does not fire. A gun can have its own [`muzzle_cone`](archetypes-weapons.md). For a gun with several barrels the first one counts. |
| `FIRE_FAILED_DELAY` | float | 1.0 | Shortest time in seconds between two `FIRE_FAILED_SOUND` sounds. |
| `PLAYER_COLLISION_GROUP_HIT_PTS_SCALE` | float | 1.0 | Resistance of ship parts of players (collision groups): damage is divided by this value. `2.0`: half the damage. |
| `PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE` | float | 1.0 | Resistance of mounted equipment of players: damage is divided by this value. `2.0`: half the damage. |
| `SND_CARGO_JETTISONED` | id | `cargo_jettison` | Sound of jettisoned cargo when it leaves a ship. Empty: no sound. |
| `FIRE_FAILED_SOUND` | id | `fire_dry` | Sound when the player fires but the weapon does not, because of cruise, a trade lane or an active cloak. It plays at most once per `FIRE_FAILED_DELAY` seconds. |
| `MAX_PLAYER_AMMO` | int | 50 | Largest number of units that a ship carries of one kind of ammunition, mine or countermeasure, unless that projectile has its own [`ammo_limit`](archetypes-weapons.md#projectile-keys-munition-mine-countermeasure). It also limits purchases and free ammunition at the dealer. |

### `[EngineEquipConsts]`

These [floating-point settings](../../src/Game/Common/Core/Constants.cpp) set cruise speed, cruise charge time and engine sound. Values below are the [built-in defaults](../../src/Game/Common/Core/Constants.cpp).

| Key | Default | Meaning |
|---|---|---|
| `CRUISING_SPEED` | 300 | Cruise speed in m/s of engines without their own [`cruise_speed`](archetypes-and-equipment.md#engine). Speed check of the server also uses it. |
| `CRUISE_ACCEL_TIME` | 5 | Seconds in which a ship accelerates to full cruise thrust after cruise is charged. An engine with a high `max_force` starts closer to full thrust. |
| `CRUISE_DRAG` | 3 | Additional linear drag of the engine during cruise. It is added to `linear_drag` of the engine. |
| `CRUISE_DISRUPT_TIME` | 0 | Seconds before a ship can charge cruise again after a cruise disruptor hit. |
| `MAX_DELTA_FX_THROTTLE` | 0.1 | Largest change of engine effects and engine sound per second when the throttle changes. Throttle goes from 0 to 1, so `0.1` means 10 seconds from idle to full. |
| `MAX_ENGINE_FX_THROTTLE` | 0.9 | Strength of the engine exhaust effect at full throttle without cruise. While cruise charges, it rises from this value to 1. |
| `THROTTLE_STEADY_TIME`, `THROTTLE_ATTEN_MOD_RANGE` | 0 | Engine sound gets quieter at steady throttle. After `THROTTLE_STEADY_TIME` seconds without a change its volume changes by `DELTA_THROTTLE_ATTEN_MOD_STEADY` dB per second (negative: quieter), until it is `THROTTLE_ATTEN_MOD_RANGE` dB quieter. |
| `DELTA_THROTTLE_ATTEN_MOD_CHANGING`, `DELTA_THROTTLE_ATTEN_MOD_STEADY` | 0 | Change of engine sound volume in dB per second. `DELTA_THROTTLE_ATTEN_MOD_CHANGING`: while the throttle changes (positive: louder), up to normal volume. `DELTA_THROTTLE_ATTEN_MOD_STEADY`: at steady throttle (negative: quieter), down to `THROTTLE_ATTEN_MOD_RANGE` dB below normal volume. |
| `CRUISE_STEADY_TIME`, `DELTA_CRUISE_ATTEN_MOD_STEADY`, `CRUISE_ATTEN_MOD_RANGE` | 0 | Cruise sound gets quieter during a long cruise. After `CRUISE_STEADY_TIME` seconds its volume changes by `DELTA_CRUISE_ATTEN_MOD_STEADY` dB per second (negative: quieter), until it is `CRUISE_ATTEN_MOD_RANGE` dB quieter. |

### `[ShieldEquipConsts]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `HULL_DAMAGE_FACTOR` | float | 1.0 | Factor for hull damage of a weapon that hits a shield. Shield loses `hull_damage` (without its sign) × this value + `energy_damage`. |

### `[ThrusterEquipConsts]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `INTERIOR_SOUND_NAME` | id | `interior_thruster_sound` | Thruster sound of the player's own ship in first-person view. |
| `EXTERIOR_SOUND_NAME` | id | `exterior_thruster_sound` | Thruster sound of ships in all other cases. It is a 3D sound at the average position of the firing thrusters. |
| `MAX_VOLUME_FORCE` | float | 20000 | Thrust at which the thruster sound is loudest. |
| `MIN_VOLUME_FORCE` | float | 5000 | Thrust up to which the thruster sound is quietest (-7 dB): sum of `max_force` of the firing thrusters. From here to `MAX_VOLUME_FORCE` it gets louder evenly, up to 0 dB. |
| `INSIDE_CONE_ANGLE` | float | 60 | Exterior thruster sound has full volume within this angle behind the ship. Angle of the inner sound cone in whole degrees. |
| `OUTSIDE_CONE_ANGLE` | float | 220 | Outside this angle behind the ship the exterior thruster sound is quieter by `OUTSIDE_CONE_ATTENUATION`. Angle of the outer sound cone in whole degrees. |
| `OUTSIDE_CONE_ATTENUATION` | float | -10 | Change of volume in dB of the exterior thruster sound outside `OUTSIDE_CONE_ANGLE`. Negative: quieter. |

### `[PhySysConsts]`

[Physics settings](../../src/Game/Common/Core/Constants.cpp) take floating-point values unless noted.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `PHYSICAL_SIM_RATE` | float | 16 | Physics steps per second. |
| `MAX_SPAWNED_MINDIST_COUNT` | int | 100 | Limit for the collision check of two bodies with complex shape: largest number of part pairs that physics tracks for them. Further parts of the shapes are not checked. |
| `ANOM_LIMITS_MAX_VELOCITY` | float | 1000 | Largest speed of any object in m/s. A faster object is slowed down to 0.99 × this value. |
| `ANOM_LIMITS_MAX_ANGULAR_VELOCITY_PER_PSI` | float | 0.94247788 | Largest rotation of any object per physics step in radians. A body that turns faster is slowed down to 0.9 × this limit. |
| `MATERIAL_FRICTION` | double | 0.1 | Friction of all objects in collisions. |
| `MATERIAL_ELASTICITY` | double | 0.9 | Elasticity of all objects in collisions: how strongly they bounce off. |
| `MIN_TIME_BETWEEN_COLLISIONS` | double | 0.5 | Seconds after a collision in which a new contact of the same two objects does not count. Such a contact causes no damage and does not stop a projectile. |
| `RMGR_LOOK_AHEAD_TIME_WORLD` / `RMGR_LOOK_AHEAD_MAX_RADIUS_WORLD` / `RMGR_LOOK_AHEAD_MIN_DISTANCE_WORLD` / `RMGR_LOOK_AHEAD_MAX_DISTANCE_WORLD` | float | 1.0 / 5.0 / 100 / 1000 | How far ahead physics looks for collisions of an object with its surroundings. Distance is the smaller of speed × `TIME` and radius × `MAX_RADIUS`, but at least `MIN_DISTANCE` and at most `MAX_DISTANCE` metres. Distance covered in one step is subtracted. Speed includes rotation. |
| `RMGR_LOOK_AHEAD_MIN_SECONDS_WORLD` | float | 2.1 / 16 (computed once at startup, not again if `PHYSICAL_SIM_RATE` is overridden) | Lower limit of the distance above (`..._WORLD`): speed × this value + radius of the object. |
| `RMGR_LOOK_AHEAD_TIME_INTRA` / `RMGR_LOOK_AHEAD_MAX_RADIUS_INTRA` / `RMGR_LOOK_AHEAD_MIN_DISTANCE_INTRA` / `RMGR_LOOK_AHEAD_MAX_DISTANCE_INTRA` | float | 0.5 / 0.9 / 5 / 50 | Same as the `..._WORLD` keys, for two objects that approach each other. Their speeds are added and the smaller radius counts. Faster object gets the larger part of the distance. |
| `RMGR_LOOK_AHEAD_MIN_SECONDS_INTRA` | float | 2.1 / 16 (as above) | Lower limit of the distance for two objects (`..._INTRA`): sum of their speeds × this value. |
| `DEFAULT_LINEAR_DAMPING` | float | 1.0 | Linear damping of the parts of a ship or other object with several parts. Does not apply to solars. |
| `DEFAULT_ANGULAR_DAMPING` | float x3 (`[0]`,`[1]`,`[2]`) | 2, 2, 2 | Rotation damping per axis of the same parts as in `DEFAULT_LINEAR_DAMPING`. |
| `GOLEM_CHILD_MASS` | float | 100000 | Mass of each moving part of a solar with several parts. Such a part follows its animation: physics pushes it towards the animated position. Other `GOLEM_*` keys control this. |
| `GOLEM_CHILD_LINEAR_DAMP` | float | 1.0 | Linear damping of the moving parts of a solar. |
| `GOLEM_CHILD_ANGULAR_DAMP` | float x3 | 1, 1, 1 | Rotation damping per axis of the moving parts of a solar. |
| `GOLEM_MAX_DELTA_POSITION` | float | 10 | Largest distance in metres between a moving part of a solar and its animated position. If it is farther away, it is set to this position at once instead of being pushed. |
| `GOLEM_DELTA_ORIENTATION` | float | 1.5707964 | Largest rotation error of a moving part of a solar. If it is larger, the part is set to its animated orientation at once. Value is half the angle in radians, so the default means 180 degrees. |
| `GOLEM_MAX_TRANSLATION_FORCE` | float x3 | 1e12, 1e12, 1e12 | Largest force per axis that pushes a moving part of a solar towards its animated position. |
| `GOLEM_MAX_TORQUE` | float | 1e12 | Largest torque per axis that turns a moving part of a solar towards its animated orientation. |
| `GOLEM_FORCE_FACTOR` / `GOLEM_TORQUE_FACTOR` | float | 0.8 / 0.8 | Share of the position error and of the rotation error of a moving solar part that is corrected per physics step. |
| `GOLEM_DAMP_FACTOR` / `GOLEM_ANGULAR_DAMP_FACTOR` | float | 1.0 / 1.0 | `GOLEM_DAMP_FACTOR`: share of the speed error of a moving solar part that is removed per physics step, also for its rotation. `GOLEM_ANGULAR_DAMP_FACTOR`: no effect. |
| `RC_MAX_DELTA_POSITION` / `RC_MAX_DELTA_ORIENTATION` | float | 50 / 5 | Largest error between the shown and the received position of an object. If the error is larger, the object jumps to the received position. A smaller error is corrected by steering. Position is in metres, rotation is half the angle in radians. Server uses this in multiplayer for objects of players, the client for ships, mines and countermeasures of the server. |

("Golem" is the physics controller of a rigid body; "RMGR" the range manager (`IVP_Range_Manager`); "RC" the remote-controlled-body correction.)

### `[CommConsts]`

[Voice and chatter audibility](../../src/Game/Common/Core/Constants.cpp)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `COMM_PLAYER_FAR_DIST` | float | 2000 | Distance in metres from which a message to the player is quieter (`COMM_PLAYER_FAR_DIST_ATTEN`). Closer, it has full volume. Distance is measured from the hull of the sender. |
| `COMM_PLAYER_FAR_DIST_ATTEN` | float | -15 | Change of volume in dB of a message to the player from `COMM_PLAYER_FAR_DIST` or farther. Negative: quieter. |
| `CHATTER_MAX_DIST` | float | 2000 | Distance in metres up to which the player hears messages between other ships. Volume falls evenly from `CHATTER_START_ATTEN` to `CHATTER_MAX_DIST_ATTEN`. Applies to messages with priority above `WALLA_PRIORITY_CUTOFF`. |
| `CHATTER_MAX_DIST_ATTEN` | float | -20 | Volume in dB of a message between other ships at `CHATTER_MAX_DIST`. Negative: quieter. |
| `CHATTER_START_ATTEN` | float | -5 | Volume in dB of a message between other ships at distance 0. Negative: quieter. |
| `COMM_CONFLICT_PRIORITY_CUTOFF` | int | -2 | Priority up to which a new message is dropped if another message is playing. A message with a higher priority waits. |
| `WALLA_MAX_DIST` | float | 2500 | Distance in metres up to which the player hears background chatter: messages between other ships with a priority of `WALLA_PRIORITY_CUTOFF` or lower. |
| `WALLA_MAX_DIST_ATTEN` | float | -26 | Volume in dB of background chatter at `WALLA_MAX_DIST`. Negative: quieter. |
| `WALLA_START_ATTEN` | float | -8 | Volume in dB of background chatter at distance 0. Negative: quieter. |
| `WALLA_PRIORITY_CUTOFF` | int | -4 | Priority up to which a message between other ships counts as background chatter. It then uses the `WALLA_*` keys, otherwise the `CHATTER_*` keys. |

### `[CollisionConsts]`

Source: [Collision.cpp](../../src/Game/Common/Physics/Collision.cpp).

Read by `Collision::Load` (called from `ReadConstants` for this header).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `damage` | `[0]` object-type name, `[1]` float | none | No effect: use `[Constants] COLLISION_DAMAGE_FACTOR` for collision damage. Value 0 is an [object type](archetypes-and-equipment.md#object-type-names-type-), value 1 a damage value. An unknown type logs a warning and is ignored. Of two lines for one type the first one counts. |
| `max_impact_speed` | float | 250.0 | No effect. |

Example (synthetic):

```ini
[PhySysConsts]
PHYSICAL_SIM_RATE = 16
DEFAULT_ANGULAR_DAMPING = 2, 2, 2

[CollisionConsts]
damage = FIGHTER, 10
max_impact_speed = 250
```

---

## Goods files: `[Good]`

A goods file is a sequence of `[Good]` sections ([GoodList.cpp](../../src/Game/Common/Archetypes/GoodList.cpp)). An unopenable file logs "Cannot open goods file". A `[GoodType]` section is obsolete and logs a warning; other sections are ignored. All goods files are merged into one global list. [Goods, prices and dealers](../architecture/economy-and-dealers.md) documents how the dealers use a good, with examples for a mod. Prices are stored as `float`.

**Set `price` before the multipliers.** The loader calculates `good_buy_price`, `bad_buy_price`, `good_sell_price` and `bad_sell_price` from the current price as it reads them. For derived prices still at zero, `price` sets good buys and bad sales to 95% of the base price, bad buys and good sales to 105%.

If `nickname` already exists in the global list, the loader skips the section and keeps the first good. The original also adds the rejected record to the list.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id (whole value) | 0 | Name of the good. Markets, ships and other goods refer to it. |
| `equipment` | id (whole value) | 0 | Nickname of the equipment or commodity that is sold as this good. Required for the categories `Commodity` and `Equipment`. Without it, or with an unknown name, the good is left out and an error is logged. Without lines of their own, `ids_name`, `ids_info` and, for attached equipment, `attachment_archetype` and `HP_child` come from the equipment. |
| `category` | `Commodity` \| `Equipment` \| `ShipHull` \| `Ship` | unknown | Kind of good, in any letter case. An unknown word logs an error and the good has no kind. Only `Commodity` and `Equipment` use the key `equipment`. |
| `ship` | id (whole value) | 0 | Ship that a `ShipHull` good stands for. Ship dealer and ship pad of the base show it for a `Ship` good that names this hull. `price` of the hull sets the resale value of the ship. |
| `hull` | nickname of another good | 0 | Hull of a `Ship` good: nickname of its `ShipHull` good. Hull must come earlier in the goods files. Otherwise the ship is left out and an error is logged. |
| `price` | int | 0 | Base price in credits. A market multiplies it by its own price factor. Goods that a market does not list cost exactly this price. Equipment with a price of 0 is [fixed](../deviations.md#weapons-equipment-and-objects): the player cannot unmount, sell or transfer it. Put this line before `good_buy_price` and the other three price keys, because they multiply it. |
| `good_buy_price`, `bad_buy_price`, `good_sell_price`, `bad_sell_price` | float multiplier | derived from `price` | Limits for the deal icon at the dealer, as factors of `price`. Dealer compares its price with them and shows a good, average or bad deal. Put these keys after `price`. |
| `jump_dist` | int | 50 | No effect. |
| `ids_name` or `name` | int | archetype's (0 if none) | String ID of the name. Both spellings are accepted. |
| `ids_info` or `info_desc` | int | archetype's | String ID of the infocard. Both spellings are accepted. |
| `shop_archetype` | cstr | empty (falls back to `attachment_archetype`) | Model on the infocard of the item. Repair list also shows it if `item_icon` is empty. |
| `material_library` | cstr | empty | Material library for the model of `shop_archetype`. Empty: first material library of the archetype. |
| `item_icon` | cstr | empty | Model that is the icon of the item in dealer, inventory and repair lists. For a `ShipHull` good: ship model in the list of the ship dealer. |
| `HP_child` | cstr | empty | Hardpoint on the model of `attachment_archetype` that is joined to the hardpoint of the ship. Used where a base shows the ship with its equipment. |
| `attachment_archetype` | cstr | empty | Model of the item on a ship in a base room or in ship view. Empty: item is not visible there. |
| `addon` | `[0]` equipment nickname, `[1]` hardpoint or `internal`, `[2]` int count, optional `[3]` slot | none | Extra item that comes with a bought ship: `addon = equipment, hardpoint, count, list`. Repeatable. `internal` as hardpoint puts it into the cargo hold. A count of 0 or less, or no count, means 1. Optional last value `mid` or `high` selects the mid or high list, anything else the default list. A line with unknown equipment is left out and an error is logged. |
| `combinable` | bool | false | `true`: several units form one cargo stack. |
| `free_ammo` | `[0]` munition nickname (id), `[1]` int | 0, 0 | Ammunition that the dealer adds to a purchase of this item. Player pays its market price. Value 0: ammunition. Value 1: largest number of units. Stock of the market, free hold space and the `ammo_limit` of the ammunition or `MAX_PLAYER_AMMO` can reduce the number. |
| `msg_id_prefix` | str | empty | Voice line with the name of the commodity. It plays when an NPC names cargo that it carries or demands. |

If a good's `nickname` differs from its `equipment` (both non-zero) the warning "Good (%s) nickname different from equipment" is logged.

With `price = 200` and `good_sell_price = 1.2`, a market price of 240 credits or more shows the good-sale icon.

```ini
[Good]
nickname = demo_commodity
equipment = demo_commodity
category = commodity
price = 200
good_sell_price = 1.2
```

---

## Loadout files: `[Loadout]`

Solar archetypes, system objects, NPC definitions and goods can refer to a named loadout of equipment and cargo. The loader reads only `[Loadout]` sections. If the file cannot be opened, it logs `unable to open Loadout file`.

Rules ([Loadout.cpp](../../src/Game/Common/Archetypes/Loadout.cpp)):

* Only the **first** `nickname` of a section counts; later `nickname` lines are ignored. A second `[Loadout]` with an already-used nickname **replaces** the earlier content (the item list is cleared and refilled).
* `equip` and `cargo` lines before `nickname` are left out with an error in the log.
* Items receive consecutive ids in file order.
* The loader ignores unknown keys.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `nickname` | id (whole value) | none | Name of the loadout. Ships, solars and missions refer to it. |
| `equip` | `[0]` equipment, optional `[1]` hardpoint, optional `[2]` float health | - | Mounted item: `equip = equipment, hardpoint, health`. Without a hardpoint the item lies in the cargo hold. Health is 1.0 if it is missing. Equipment is a nickname or a number. A nickname that starts with a digit is read as a number, because `2fast` counts as 2. Do not use such nicknames. |
| `cargo` | `[0]` item, optional `[1]` int count, optional `[2]` hardpoint, optional `[3]` float health, optional `[4]` bool mission | count 1, health 1.0, mission false | Item in the cargo hold: `cargo = item, count, hardpoint, health, mission`. Only the item is required, written as in `equip`. Leave the hardpoint empty for the cargo hold. **A number as hardpoint makes the game ignore the rest of the line.** `true` as last value marks a mission item. Units of a `combinable` good form one stack if their mission flags and hardpoints are the same. Original: the game hangs if the first earlier entry of the item differs in one of them. |
| `archetype` | id (whole value) | - | Ship archetype that this loadout is for. The game ignores it. |

Example (synthetic):

```ini
[Loadout]
nickname = demo_loadout
equip = demo_engine_01
equip = demo_gun_01, HpWeapon01
cargo = demo_commodity, 12
```
