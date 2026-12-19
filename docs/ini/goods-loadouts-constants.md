# constants.ini, goods files and loadout files

Common.dll reads gameplay constants from `constants.ini`, trade goods from `[Good]` sections and equipment lists from `[Loadout]` sections. See [archetypes and equipment](archetypes-and-equipment.md) for the referenced object definitions and value types.

**File locations.** The `[Data]` section of [freelancer.ini](freelancer-ini.md) lists all three file types. Paths are relative to the data folder.

| `[Data]` key | Paths in `bin\freelancer.ini` | Reader |
|---|---|---|
| `constants` | `constants.ini` | `ReadConstants` ([Constants.cpp:374](../../src/Game/Common/Core/Constants.cpp#L374)) |
| `goods` (repeated) | `equipment\goods.ini`, `engine_good.ini`, `misc_good.ini`, `st_good.ini`, `weapon_good.ini` | `GoodInfoList::Load` ([GoodList.cpp:598](../../src/Game/Common/Archetypes/GoodList.cpp#L598)) |
| `loadouts` (repeated) | `ships\loadouts.ini`, `loadouts_special.ini`, `loadouts_utility.ini`, `solar\loadouts.ini` | `Loadout::Load` ([Loadout.cpp:134](../../src/Game/Common/Archetypes/Loadout.cpp#L134)) |

Section and key names are case-insensitive (see [parsers.md](parsers.md)). Per-base market price tables (`market_*.ini`) are a different file type, see [world-data.md](world-data.md).

---

## constants.ini

If `ReadConstants` cannot open the file, it returns false without logging an error. Otherwise it applies all recognised sections in order. Unknown keys log "Unknown Constant definition: <line>" except in `[CollisionConsts]`.

Missing keys retain their built-in defaults. Scalar keys use only the first parameter (`[0]`). Repeated sections can override earlier settings.

Types: `float` (`GetValueFloat`), `int` (float parsed, then truncated towards zero), `double`, `id` (`CreateID` of the whole value).

### `[Constants]`

Source: [Constants.cpp:374](../../src/Game/Common/Core/Constants.cpp#L374).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `TestValue` | float | 3.1415 | Read, never used. | [L268](../../src/Game/Common/Core/Constants.cpp#L268) |
| `TestString` | str (whole value, at most 127 chars) | `sample` | Read, never used. | [L378](../../src/Game/Common/Core/Constants.cpp#L378) |
| `COLLISION_DAMAGE_FACTOR` | float | 0.25 | Collision damage per m/s of relative speed: the server deals this value × speed to the struck object, times the striker's mass / the struck object's mass when the struck object is heavier (`Collision::CalcCollisionDamage`). | [L269](../../src/Game/Common/Core/Constants.cpp#L269) |
| `LOOT_OWNER_SAFE_TIME` | float | 1.0 | Seconds a dropped loot object stays in its dropper's collision group, so it does not collide with the dropper. Then `CLoot::Update` moves it into its own group. | [L270](../../src/Game/Common/Core/Constants.cpp#L270) |
| `LOOT_UNSEEN_LIFE_TIME` | float | 60.0 | Countdown in seconds. A player within `LOOT_UNSEEN_RADIUS` resets it when the server checks nearby ships. When it runs out, the server removes the loot. | [L272](../../src/Game/Common/Core/Constants.cpp#L272) |
| `LOOT_UNSEEN_RADIUS` | float | 2500.0 | Distance in metres: every 3 seconds the server resets the `LOOT_UNSEEN_LIFE_TIME` countdown of a loot object that has a player ship closer than this (`CSrvLoot::Update`). | [L272](../../src/Game/Common/Core/Constants.cpp#L272) |
| `MUSIC_CROSS_FADE_DELAY` | float | 30.0 | Seconds the client keeps the battle music after the last damage between the player and a hostile object. Each such hit restarts the time, and the system music changes no track while it runs. | [L273](../../src/Game/Common/Core/Constants.cpp#L273) |
| `JETTISONED_CARGO_VELOCITY` | float | 10.0 | Speed in m/s, randomised between 0.75 and 1.25 times this value, at which jettisoned cargo leaves the ship, added to the ship's velocity (`CSrvShip::ComputeJettisonLaunch`). | [L274](../../src/Game/Common/Core/Constants.cpp#L274) |
| `MUZZLE_CONE_ANGLE` | float | 90.0 | Angle in degrees: `CEGun::CanFire` refuses the shot (`FIRE_MUZZLE_CONE`) when the aim point is more than this angle off the first barrel's direction. | [L275](../../src/Game/Common/Core/Constants.cpp#L275) |
| `FIRE_FAILED_DELAY` | float | 1.0 | Seconds between "fire failed" sounds. | [L276](../../src/Game/Common/Core/Constants.cpp#L276) |
| `PLAYER_COLLISION_GROUP_HIT_PTS_SCALE` | float | 1.0 | Divisor of the damage the server applies to collision groups of player-owned objects, so 2.0 halves it. | [L278](../../src/Game/Common/Core/Constants.cpp#L278) |
| `PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE` | float | 1.0 | Divisor of the damage the server applies to mounted equipment of player-owned objects. | [L278](../../src/Game/Common/Core/Constants.cpp#L278) |
| `SND_CARGO_JETTISONED` | id | `cargo_jettison` | Sound the client plays at the ship's bay hardpoint when jettisoned cargo appears. Empty plays none (`CClientShipGameobj::PlayCargoJettisonSound`). | [L281](../../src/Game/Common/Core/Constants.cpp#L281) |
| `FIRE_FAILED_SOUND` | id | `fire_dry` | Sound the client plays when the player's launcher refuses to fire because of cruise, a trade lane or an active cloak, at most once per `FIRE_FAILED_DELAY`. | [L282](../../src/Game/Common/Core/Constants.cpp#L282) |
| `MAX_PLAYER_AMMO` | int | 50 | Most units of one munition, mine or countermeasure a ship carries: `CShip::GetAmmoCapacityRemaining` returns this value less the carried count, and the dealer limits purchases and free ammunition to it. | [L285](../../src/Game/Common/Core/Constants.cpp#L285) |

### `[EngineEquipConsts]`

These [floating-point settings](../../src/Game/Common/Core/Constants.cpp#L289) set cruise speed, cruise charge time and engine sound. Values below are the [built-in defaults](../../src/Game/Common/Core/Constants.cpp#L194).

| Key | Default | Meaning |
|---|---|---|
| `CRUISING_SPEED` | 300 | Cruise speed in m/s: the cruise thrust is the ship's total linear drag × this value × throttle (`CEEngine::GetCruiseThrust`), so the ship settles at this speed. The server's speed check also uses it as a bound. |
| `CRUISE_ACCEL_TIME` | 5 | Seconds the cruise thrust takes to ramp to full once cruise is charged. The ramp starts at the share of cruise thrust that the engine's `max_force` already gives. |
| `CRUISE_DRAG` | 3 | Linear drag added to the engine's `linear_drag` while cruise is engaged (`CEEngine::GetCruiseDrag`). |
| `CRUISE_DISRUPT_TIME` | 0 | Seconds a disrupted engine needs before cruise can charge again: an instant disengage (cruise disruptor) sets the charge timer to minus this value, and `CEEngine::Update` counts it back to 0. |
| `MAX_DELTA_FX_THROTTLE` | 0.1 | Largest change per second of the throttle value that drives the client's engine effects and engine sound. |
| `MAX_ENGINE_FX_THROTTLE` | 0.9 | Exhaust effect intensity at full throttle outside cruise (intensity = effect throttle × this value). While cruise charges, the intensity rises from there to 1. |
| `THROTTLE_STEADY_TIME`, `THROTTLE_ATTEN_MOD_RANGE` | 0 | Engine sound attenuation: once the effect throttle has stayed unchanged for `THROTTLE_STEADY_TIME` seconds, the attenuation of the engine sound loop moves by `DELTA_THROTTLE_ATTEN_MOD_STEADY` dB per second, floored at -`THROTTLE_ATTEN_MOD_RANGE` dB. |
| `DELTA_THROTTLE_ATTEN_MOD_CHANGING`, `DELTA_THROTTLE_ATTEN_MOD_STEADY` | 0 | dB per second added to the engine sound attenuation while the effect throttle changes (capped at 0 dB) and once it is steady (floored at -`THROTTLE_ATTEN_MOD_RANGE`). |
| `CRUISE_STEADY_TIME`, `DELTA_CRUISE_ATTEN_MOD_STEADY`, `CRUISE_ATTEN_MOD_RANGE` | 0 | Cruise sound attenuation: after `CRUISE_STEADY_TIME` seconds in cruise the cruise sound loop is attenuated by (time - `CRUISE_STEADY_TIME`) * `DELTA_CRUISE_ATTEN_MOD_STEADY` dB, floored at -`CRUISE_ATTEN_MOD_RANGE` dB. |

### `[ShieldEquipConsts]`

Source: [L411](../../src/Game/Common/Core/Constants.cpp#L411).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `HULL_DAMAGE_FACTOR` | float | 1.0 | Factor on the `hull_damage` of a munition or explosion that hits a shield: the shield takes `hull_damage` * this value + `energy_damage` (`CSrvEqObj::MunitionHitShield`, `ExplosionHitShield`). | [L305](../../src/Game/Common/Core/Constants.cpp#L305) |

### `[ThrusterEquipConsts]`

Source: [L420](../../src/Game/Common/Core/Constants.cpp#L420).

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `INTERIOR_SOUND_NAME` | id | `interior_thruster_sound` | Sound the client plays for the firing thrusters of the player's own ship in the first-person camera (`CThrusterSoundSource`). | [L317](../../src/Game/Common/Core/Constants.cpp#L317) |
| `EXTERIOR_SOUND_NAME` | id | `exterior_thruster_sound` | 3D sound the client plays for the firing thrusters of any ship, at their average position. | [L318](../../src/Game/Common/Core/Constants.cpp#L318) |
| `MAX_VOLUME_FORCE` | float | 20000 | Thrust at which the sound is loudest. | [L309](../../src/Game/Common/Core/Constants.cpp#L309) |
| `MIN_VOLUME_FORCE` | float | 5000 | Summed `max_force` of the firing thrusters at or below which the thruster sound plays at its lowest level (-7 dB). From here to `MAX_VOLUME_FORCE` the level rises linearly to 0 dB. | [L310](../../src/Game/Common/Core/Constants.cpp#L310) |
| `INSIDE_CONE_ANGLE` | float | 60 | Inner angle in whole degrees of the exterior thruster sound cone, which points out of the ship's rear (+Z). Inside it the sound plays unattenuated. | [L311](../../src/Game/Common/Core/Constants.cpp#L311) |
| `OUTSIDE_CONE_ANGLE` | float | 220 | Outer angle in whole degrees of that cone. Outside it the sound plays at `OUTSIDE_CONE_ATTENUATION`. | [L313](../../src/Game/Common/Core/Constants.cpp#L313) |
| `OUTSIDE_CONE_ATTENUATION` | float | -10 | Attenuation in dB of the exterior thruster sound outside the outer cone. | [L313](../../src/Game/Common/Core/Constants.cpp#L313) |

### `[PhySysConsts]`

[Physics settings](../../src/Game/Common/Core/Constants.cpp#L431) take floating-point values unless noted.

| Key | Type | Default | Meaning | Source |
|---|---|---|---|---|
| `PHYSICAL_SIM_RATE` | float | 16 | Physics steps per second: each system's IVP environment advances in steps of 1 / value seconds (`CPhysicalSystem`, `set_delta_PSI_time`). | [L322](../../src/Game/Common/Core/Constants.cpp#L322) |
| `MAX_SPAWNED_MINDIST_COUNT` | int | 100 | Most child distance trackers (mindists) IVP spawns for one pair of non-convex bodies. Above it `IVP_Complex_Mindist` examines no further sub-hulls. | [L354](../../src/Game/Common/Core/Constants.cpp#L354) |
| `ANOM_LIMITS_MAX_VELOCITY` | float | 1000 | Speed limit in m/s of any physics body: IVP scales a faster body's velocity down to 0.99 × this value (`IVP_Anomaly_Manager::MaxVelocityExceeded`). | [L324](../../src/Game/Common/Core/Constants.cpp#L324) |
| `ANOM_LIMITS_MAX_ANGULAR_VELOCITY_PER_PSI` | float | 0.94247788 | Rotation limit in radians per physics step: IVP scales the rotation of a body turning faster than this value * `PHYSICAL_SIM_RATE` rad/s down to 0.9 of that rate. | [L324](../../src/Game/Common/Core/Constants.cpp#L324) |
| `MATERIAL_FRICTION` | double | 0.1 | Friction coefficient of the one IVP material all bodies share (`PhySys::Startup`). | [L350](../../src/Game/Common/Core/Constants.cpp#L350) |
| `MATERIAL_ELASTICITY` | double | 0.9 | Elasticity of that shared material (`PhySys::Startup`). | [L350](../../src/Game/Common/Core/Constants.cpp#L350) |
| `MIN_TIME_BETWEEN_COLLISIONS` | double | 0.5 | Seconds: `CPhysicalSystem::event_pre_collision` records a contact as a game collision, and disables a projectile in it, only when the two bodies' previous collision is longer ago than this. | [L351](../../src/Game/Common/Core/Constants.cpp#L351) |
| `RMGR_LOOK_AHEAD_TIME_WORLD` / `_MAX_RADIUS_WORLD` / `_MIN_DISTANCE_WORLD` / `_MAX_DISTANCE_WORLD` | float | 1.0 / 5.0 / 100 / 1000 | Collision look-ahead distance of a body against the world (`IVP_Range_Manager::get_coll_range_in_world`): the smaller of speed * `TIME` and radius * `MAX_RADIUS`, clamped to `MIN_DISTANCE`..`MAX_DISTANCE` metres, less the distance covered in one step. Speed includes the fastest surface rotation. | [L325](../../src/Game/Common/Core/Constants.cpp#L325) |
| `RMGR_LOOK_AHEAD_MIN_SECONDS_WORLD` | float | 2.1 / 16 (computed once at startup. Not recomputed if `PHYSICAL_SIM_RATE` is overridden) | Lower bound of the world look-ahead: speed × this value + the body's radius. | [L330](../../src/Game/Common/Core/Constants.cpp#L330) |
| `RMGR_LOOK_AHEAD_TIME_INTRA` / `_MAX_RADIUS_INTRA` / `_MIN_DISTANCE_INTRA` / `_MAX_DISTANCE_INTRA` | float | 0.5 / 0.9 / 5 / 50 | The same look-ahead for a pair of bodies, with their summed speed and the smaller radius. The result is split between the two bodies by speed. | [L330](../../src/Game/Common/Core/Constants.cpp#L330) |
| `RMGR_LOOK_AHEAD_MIN_SECONDS_INTRA` | float | 2.1 / 16 (as above) | Lower bound of the pair look-ahead: summed speed × this value. | [L334](../../src/Game/Common/Core/Constants.cpp#L334) |
| `DEFAULT_LINEAR_DAMPING` | float | 1.0 | Linear damping of the child part bodies (mass 1) of a multi-part object other than a solar. These parts are welded into the root body (`PhySys::BuildIVPReal`). | [L335](../../src/Game/Common/Core/Constants.cpp#L335) |
| `DEFAULT_ANGULAR_DAMPING` | float x3 (`[0]`,`[1]`,`[2]`) | 2, 2, 2 | Angular damping per axis of those welded child part bodies. | [L435](../../src/Game/Common/Core/Constants.cpp#L435) |
| `GOLEM_CHILD_MASS` | float | 100000 | Mass of the child part bodies of a multi-part solar. Each part follows its animation under a golem controller (`PhySys::AttachGolemController`). | [L337](../../src/Game/Common/Core/Constants.cpp#L337) |
| `GOLEM_CHILD_LINEAR_DAMP` | float | 1.0 | Linear damping of those golem child part bodies. | [L338](../../src/Game/Common/Core/Constants.cpp#L338) |
| `GOLEM_CHILD_ANGULAR_DAMP` | float x3 | 1, 1, 1 | Angular damping per axis of those golem child part bodies. | [L442](../../src/Game/Common/Core/Constants.cpp#L442) |
| `GOLEM_MAX_DELTA_POSITION` | float | 10 | Distance in metres between a golem part and its animated position above which the golem controller teleports the part to it instead of pushing it (`beam_to_target`). | [L339](../../src/Game/Common/Core/Constants.cpp#L339) |
| `GOLEM_DELTA_ORIENTATION` | float | 1.5707964 | Rotation error above which the golem controller teleports the part to its animated orientation. | [L340](../../src/Game/Common/Core/Constants.cpp#L340) |
| `GOLEM_MAX_TRANSLATION_FORCE` | float x3 | 1e12, 1e12, 1e12 | Largest force per axis the golem controller applies to move a part towards its animated position. | [L449](../../src/Game/Common/Core/Constants.cpp#L449) |
| `GOLEM_MAX_TORQUE` | float | 1e12 | Largest torque per axis the golem controller applies to turn a part towards its animated orientation. | [L341](../../src/Game/Common/Core/Constants.cpp#L341) |
| `GOLEM_FORCE_FACTOR` / `GOLEM_TORQUE_FACTOR` | float | 0.8 / 0.8 | Share of the position / rotation error the golem controller corrects per step. | [L342](../../src/Game/Common/Core/Constants.cpp#L342) |
| `GOLEM_DAMP_FACTOR` / `GOLEM_ANGULAR_DAMP_FACTOR` | float | 1.0 / 1.0 | `GOLEM_DAMP_FACTOR`: share of the difference between the part's velocity and its animated velocity, and of its rotation speed, that the golem controller removes per step. `GOLEM_ANGULAR_DAMP_FACTOR` is read and stored. The golem controller does not use it. | [L342](../../src/Game/Common/Core/Constants.cpp#L342) |
| `RC_MAX_DELTA_POSITION` / `RC_MAX_DELTA_ORIENTATION` | float | 50 / 5 | Position error in metres / rotation error above which remote correction teleports an object to the pose last received over the network instead of steering it there (`PhySys::RCBegin`, `RCSet`). The server corrects player-owned objects in multiplayer this way, the client the ships, mines and countermeasures the server creates for it. | [L345](../../src/Game/Common/Core/Constants.cpp#L345) |

("Golem" is the physics controller of a rigid body; "RMGR" the region manager; "RC" the remote-controlled-body correction.)

### `[CommConsts]`

[Voice and chatter audibility](../../src/Game/Common/Core/Constants.cpp#L465)

| Key | Type | Default | Meaning |
|---|---|---|---|
| `COMM_PLAYER_FAR_DIST` | float | 2000 | Distance in metres (centre distance less the sender's radius) from which a message addressed to the player is played at `COMM_PLAYER_FAR_DIST_ATTEN`. Closer, it plays unattenuated. |
| `COMM_PLAYER_FAR_DIST_ATTEN` | float | -15 | Attenuation in dB of a message to the player sent from `COMM_PLAYER_FAR_DIST` or farther. |
| `CHATTER_MAX_DIST` | float | 2000 | For messages between other ships with priority above `WALLA_PRIORITY_CUTOFF`: distance in metres beyond which the client drops the message. Up to it the attenuation falls linearly from `CHATTER_START_ATTEN` to `CHATTER_MAX_DIST_ATTEN`. |
| `CHATTER_MAX_DIST_ATTEN` | float | -20 | Attenuation in dB of such a message at `CHATTER_MAX_DIST`. |
| `CHATTER_START_ATTEN` | float | -5 | Attenuation in dB of such a message at distance 0. |
| `COMM_CONFLICT_PRIORITY_CUTOFF` | int | -2 | A message that arrives while another one plays waits for the channel when its priority is above this value. Otherwise the client drops it. |
| `WALLA_MAX_DIST` | float | 2500 | Same as `CHATTER_MAX_DIST` for messages between other ships with priority at or below `WALLA_PRIORITY_CUTOFF` (background chatter). |
| `WALLA_MAX_DIST_ATTEN` | float | -26 | Attenuation in dB of such a message at `WALLA_MAX_DIST`. |
| `WALLA_START_ATTEN` | float | -8 | Attenuation in dB of such a message at distance 0. |
| `WALLA_PRIORITY_CUTOFF` | int | -4 | Priority at or below which a message between other ships uses the `WALLA_*` values instead of the `CHATTER_*` values. |

### `[CollisionConsts]`

Source: [Collision.cpp:23](../../src/Game/Common/Physics/Collision.cpp#L23).

Read by `Collision::Load` (called from `ReadConstants` for this header). Unknown keys are ignored without a message.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `damage` | `[0]` object-type name, `[1]` float | none | Read and stored per object type. No code uses it. Only the `Collision::CalcCollisionDamage` overload by type and `GetImpactDamageFromType` read it, and nothing calls them. Collision damage uses `[Constants] COLLISION_DAMAGE_FACTOR`. `[0]` is one of the object-type names of [archetypes-and-equipment.md](archetypes-and-equipment.md#object-type-names-type-). An unknown name logs a warning and, like `NONE`, is skipped. Repeated keys for one type: the **first** wins. | [L28](../../src/Game/Common/Physics/Collision.cpp#L28) |
| `max_impact_speed` | float | 250.0 | Read and stored; no code uses it. Only the uncalled `Collision::CalcCollisionDamage` overload by type divides by it. | [L38](../../src/Game/Common/Physics/Collision.cpp#L38) |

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

A goods file is a sequence of `[Good]` sections ([GoodList.cpp:598](../../src/Game/Common/Archetypes/GoodList.cpp#L598)). An unopenable file logs "Cannot open goods file". A `[GoodType]` section is obsolete and logs a warning; other sections are ignored. All goods files are merged into one global list. Prices are stored as `float`.

**Set `price` before the multipliers.** The loader calculates `good_buy_price`, `bad_buy_price`, `good_sell_price` and `bad_sell_price` from the current price as it reads them. For derived prices still at zero, `price` sets good buys and bad sales to 95% of the base price, bad buys and good sales to 105%.

If `nickname` already exists in the global list, the loader skips the section and keeps the first good. The original also adds the rejected record to the list.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | id (whole value) | hash of null (0) | Good key. | [L343](../../src/Game/Common/Archetypes/GoodList.cpp#L343) |
| `equipment` | id (whole value) | 0 | Nickname of the `Commodity` / equipment archetype the good stands for. Required for categories `Commodity` and `Equipment`: a good of these categories with no `equipment` line or an unknown archetype logs an error and is left out. After the section the good's `ids_name` / `ids_info` default to the archetype's, and for attached equipment `attachment_archetype` and `HP_child` default to the archetype's. | [L358](../../src/Game/Common/Archetypes/GoodList.cpp#L358) |
| `category` | `Commodity` \| `Equipment` \| `ShipHull` \| `Ship` | unknown (0xFFFFFFFF) | Case-insensitive. Any other value logs "unknown value: category = %s" and leaves the category unknown. Only `Commodity` and `Equipment` take their archetype id from `equipment`; the other categories get archetype id 0. | [L377](../../src/Game/Common/Archetypes/GoodList.cpp#L377) |
| `ship` | id (whole value) | 0 | For a `ShipHull` good: the ship archetype the hull stands for. The ship dealer and the base's ship pad show this ship for a `Ship` good through its `hull`, and `FindByShipArch` maps a ship archetype back to this good, whose `price` sets the ship's resale value. | [L398](../../src/Game/Common/Archetypes/GoodList.cpp#L398) |
| `hull` | nickname of another good | 0 | For a `Ship` good: its `ShipHull` good, which must come earlier in the goods files; a ship good whose hull good is not loaded yet is left out with an error in the log. | [L461](../../src/Game/Common/Archetypes/GoodList.cpp#L461) |
| `price` | int | 0 | Base price in credits. A base market sells the good at this price times the market's price multiplier (`BaseData` market entries). Goods a market does not list use this price. See the order note above. | [L402](../../src/Game/Common/Archetypes/GoodList.cpp#L402) |
| `good_buy_price`, `bad_buy_price`, `good_sell_price`, `bad_sell_price` | float multiplier | derived from `price` | Multiplier of `price`. `CNNInventory::SetDealIcon` compares the base's market price with the products to show the good, average or bad deal icon. | [L420](../../src/Game/Common/Archetypes/GoodList.cpp#L420), [L425](../../src/Game/Common/Archetypes/GoodList.cpp#L425), [L429](../../src/Game/Common/Archetypes/GoodList.cpp#L429), [L433](../../src/Game/Common/Archetypes/GoodList.cpp#L433) |
| `jump_dist` | int | 50 | Returned by `pub::Market::GetGoodJumpDist`. No code in `src/` calls that function. | [L437](../../src/Game/Common/Archetypes/GoodList.cpp#L437) |
| `ids_name` or `name` | int | archetype's (0 if none) | Display-name string id; both spellings are accepted. | [L369](../../src/Game/Common/Archetypes/GoodList.cpp#L369) |
| `ids_info` or `info_desc` | int | archetype's | Infocard string id; both spellings are accepted. | [L373](../../src/Game/Common/Archetypes/GoodList.cpp#L373) |
| `shop_archetype` | cstr | empty (falls back to `attachment_archetype`) | Model the dealer shows on the item's infocard (`GetTradeItemVisuals`), and in the repair list when `item_icon` is empty. | [L441](../../src/Game/Common/Archetypes/GoodList.cpp#L441) |
| `material_library` | cstr | empty | Material library for the `shop_archetype` model on the infocard. Empty uses the archetype's first material library. | [L445](../../src/Game/Common/Archetypes/GoodList.cpp#L445) |
| `item_icon` | cstr | empty | Model shown as the item's icon in the dealer, inventory and repair lists. For a `ShipHull` good, the ship model in the ship dealer's rows. | [L449](../../src/Game/Common/Archetypes/GoodList.cpp#L449) |
| `HP_child` | cstr | empty | Hardpoint of the `attachment_archetype` model that the client connects to the ship's hardpoint when it shows the item on a ship in a base room or ship view (`EquipVisualSet`). | [L453](../../src/Game/Common/Archetypes/GoodList.cpp#L453) |
| `attachment_archetype` | cstr | empty | Model the client shows mounted on a ship in a base room or ship view (`EquipVisualSet`). Empty shows nothing. | [L457](../../src/Game/Common/Archetypes/GoodList.cpp#L457) |
| `addon` | `[0]` equipment nickname, `[1]` hardpoint or `internal`, `[2]` int count, optional `[3]` slot | none | An extra item that is added to a bought ship. Repeated keys append. An `[0]` that names no equipment logs an error and the line is left out. `[1]` `internal` (case-insensitive) mounts in the cargo bay, any other text is a hardpoint name. `[2]` of 0 or less (or missing) becomes 1. `[3]`: `mid` or `high` (case-insensitive) selects the mid/high add-on list. Any other value or none selects the default list. | [L480](../../src/Game/Common/Archetypes/GoodList.cpp#L480) |
| `combinable` | bool | false | Several units may be merged into one cargo stack. | [L534](../../src/Game/Common/Archetypes/GoodList.cpp#L534) |
| `free_ammo` | `[0]` munition nickname (id), `[1]` int | 0, 0 | Ammunition sold together with the item: the dealer adds up to `[1]` units of munition `[0]` to the purchase and charges their market price, limited by the market's stock, free hold space and `MAX_PLAYER_AMMO` (`CNNInventory`). | [L364](../../src/Game/Common/Archetypes/GoodList.cpp#L364) |
| `msg_id_prefix` | str | empty | Name of the commodity's voice line, played when an NPC states the cargo it carries or wants. The key is tried for every key the section does not handle itself. | [L87](../../src/Game/Common/Core/Watchable.cpp#L87) |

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

Rules ([Loadout.cpp:134](../../src/Game/Common/Archetypes/Loadout.cpp#L134)):

* Only the **first** `nickname` of a section counts; later `nickname` lines are ignored. A second `[Loadout]` with an already-used nickname **replaces** the earlier content (the item list is cleared and refilled).
* `equip` and `cargo` lines before `nickname` are left out with an error in the log.
* Items receive consecutive ids in file order.
* The loader ignores `archetype` and any unrecognised keys.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `nickname` | id (whole value) | none | Loadout key. | [L150](../../src/Game/Common/Archetypes/Loadout.cpp#L150) |
| `equip` | `[0]` equipment, optional `[1]` hardpoint, optional `[2]` float health | - | Mounted item. `[0]` is the archetype nickname (hashed) **or** a decimal id: a value that parses as a non-zero integer is used as the id (`atoi` accepts a leading number, so a nickname such as `2fast` would be read as 2), else it is hashed. Without `[1]` the item is stored in the cargo bay (`BAY`, "internal"). With `[1]` it is mounted on that hardpoint. `[2]` is the health (default 1.0). Marked as equipped. | [L180](../../src/Game/Common/Archetypes/Loadout.cpp#L180), [reader L73](../../src/Game/Common/Archetypes/Loadout.cpp#L73) |
| `cargo` | `[0]` item, optional `[1]` int count, optional `[2]` hardpoint, optional `[3]` float health, optional `[4]` bool mission | count 1, health 1.0, mission false | Unmounted cargo. `[0]` as for `equip`. `[2]` empty means the cargo bay. **If `[2]` parses as a non-zero number, the rest of the line (hardpoint, health, mission) is ignored.** If the item's good is `combinable` and the entry is in the cargo bay, `EquipDesc::AddToStack` merges it into an earlier entry with the same archetype, mission flag and hardpoint (counts added). Without such an entry it is appended. The original loops forever when the first earlier entry of the archetype differs in mission flag or hardpoint. | [L186](../../src/Game/Common/Archetypes/Loadout.cpp#L186), [reader L99](../../src/Game/Common/Archetypes/Loadout.cpp#L99) |
| `archetype` | - | - | Tested and ignored. | [L197](../../src/Game/Common/Archetypes/Loadout.cpp#L197) |

Example (synthetic):

```ini
[Loadout]
nickname = demo_loadout
equip = demo_engine_01
equip = demo_gun_01, HpWeapon01
cargo = demo_commodity, 12
```
