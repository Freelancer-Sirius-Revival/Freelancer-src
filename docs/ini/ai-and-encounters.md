# AI personalities, encounters, factions, NPC ships and loot

This page documents the `Content.dll` tables for NPC ships: pilot personalities, formations, encounter parameters, random encounters, faction properties, NPC ship archetypes and characters, and loot. `Content.dll` (`src/Game/Content/`) reads both text and binary (BINI) files through [`INIReader`](parsers.md).

**File locations.** The paths are fixed in the code, so these files have no `[Data]` entry. [System files](systems-and-bases.md) name the encounter parameter files.

[LoadContentGameTables](../../src/Game/Content/Core/GameTables.cpp) runs once during `GameSupport` construction to read the fixed tables. Missing files produce empty tables without a warning.

## Conventions used by every table below

* Names and enumerated values ignore case unless marked *exact*. The loader skips unknown keys and sections with a [warning in the log](parsers.md#iteration-model).
* An `id` can name a record that does not exist; the loader does not check it.
* The [common conventions](parsers.md#conventions-used-in-the-other-pages) apply.

| File (relative to Data path) | Section(s) | Loader | Sibling page |
|---|---|---|---|
| `missions\pilots_population.ini`, `missions\pilots_story.ini` | 16 block sections + `[Pilot]` | [PilotPersonalities.cpp](../../src/Game/Content/NPCs/PilotPersonalities.cpp) | this page |
| `missions\formations.ini` | `[Formation]` | [Formations.cpp](../../src/Game/Content/Encounters/Formations.cpp) | this page |
| encounter parameter files named by system files | `[EncounterFormation]`, `[Creation]` | [EncounterParameters.cpp](../../src/Game/Content/Encounters/EncounterParameters.cpp) | this page |
| `[MsnRandEnc]` of mission files, `[RandomEncounter]` of save data | populator keys | [RandomEncounters.cpp](../../src/Game/Content/Encounters/RandomEncounters.cpp) | this page, [missions.md](missions.md) |
| `RandomMissions\KillableSolars.ini`, `RandomMissions\VignetteCriticalLoot.ini` | `[KillableSolar]`, `[critical_loot]` | [RandomMissionLoot.cpp](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp) | [random-missions.md](random-missions.md) |
| `missions\faction_prop.ini` | `[FactionProps]` | [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp) | this page |
| `equipment\commodities_per_faction.ini` | `[FactionGood]` | [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp) | this page |
| `missions\empathy.ini` | `[RepChangeEffects]` | [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp) | this page |
| `missions\npcships.ini`, `missions\npcships_test.ini`, per-mission `npc_ship_file` | `[NPCShipArch]` | [NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp) | this page |
| `missions\specific_npc.ini` | `[NPC]` | [NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp) | [missions-support.md](missions-support.md#specific_npcini) |
| `missions\lootprops.ini` | `[mLootProps]`, `[PhantomLoot]` | [LootProps.cpp](../../src/Game/Content/Bases/LootProps.cpp) | this page |

---

## 1. Pilot personalities: `missions\pilots_population.ini`, `missions\pilots_story.ini`

[`LoadPilotPersonalities`](../../src/Game/Content/NPCs/PilotPersonalities.cpp) loads `pilots_population.ini` before `pilots_story.ini`. Both files define 16 kinds of behaviour blocks. Each `[Pilot]` selects blocks by nickname, one per behaviour.

The loader starts each block with its `pub::AI::Personality` [constructor defaults](../../src/Game/Common/AI/Personality.cpp), then applies the INI values. For each block type the loader keeps only the first definition of `CreateID(nickname)`. A story block therefore cannot override a population block with the same type and nickname.

- **deg** marks angles in degrees, including defaults. The loader multiplies file values by pi/180.
- **weight key** takes `key = NAME, weight`. The loader ignores unknown names, matches listed names case-insensitively and reads the weight as a float.
- **trueFalse** checks value 0 case-insensitively. Only `FALSE` disables the option. `TRUE` and **all other text** enable it.

Every block has this key:

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Name of this block. `[Pilot]` refers to it. |

### 1.1 `[EvadeDodgeBlock]`

Read by `LoadEvadeDodgeBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `evade_activate_range` | float | 500 | Distance in metres within which the ship reacts to the closest hostile ship with an evade. Hostile ship must target this ship or a follower in its formation. It must fly faster than 1 m/s. It must not be within 45 degrees of the nose of the ship that it targets. |
| `evade_dodge_cone_angle` | float deg | 45 | `WAGGLE` and `WAGGLE_RANDOM`: angle by which each dodge turns the ship away from its base direction. |
| `evade_dodge_cone_angle_variance_percent` | float | 0 | Fraction 0..1: each dodge shortens the cone angle by a random part of up to this fraction. |
| `evade_dodge_waggle_axis_cone_angle` | float deg | 0 | `WAGGLE`: each dodge also turns the ship about the other axis. Angle is random, up to this value to either side. |
| `evade_dodge_roll_angle` | float deg | 0 | `WAGGLE_RANDOM`: above 0, each dodge also rolls its heading by this angle about the forward axis. |
| `evade_dodge_interval_time` | float | 1.0 | Seconds between two dodge draws (new waggle direction, new slide direction, corkscrew roll flip). |
| `evade_dodge_interval_time_variance_percent` | float | 0 | Fraction 0..1: each interval is shortened by a random part of up to this fraction. |
| `evade_dodge_distance` | float | 100 | Speed of a dodge of an NPC depends on this distance in metres to the evaded ship. Closer, the ship flies at full engine speed. Farther away, it flies at the speed of the evaded ship, but at least 50 m/s. Distance varies at random by up to 20 %. |
| `evade_dodge_time` | float | 10 | Seconds of the dodge phase at the start of an evade. After it comes the break phase (`evade_break_time`). |
| `evade_dodge_slide_throttle` | float | 0.6 | `SLIDE`: strength of sideways thrust, 0 to 1. |
| `evade_dodge_turn_throttle` | float | 0.6 | `WAGGLE` and `WAGGLE_RANDOM`: strength of the turn towards the dodge heading, 0 to 1. |
| `evade_dodge_corkscrew_roll_throttle` | float | 1.0 | `CORKSCREW`: strength of roll. |
| `evade_dodge_corkscrew_roll_flip_direction` | trueFalse | false | `true`: a `CORKSCREW` reverses its roll direction at every dodge interval. |
| `evade_dodge_corkscrew_turn_throttle` | float | 0.15 | `CORKSCREW`: strength of pitch that is added to the roll. |
| `evade_dodge_direction_weight` | weight key | all 0 | `WAGGLE`: how often each direction is chosen, as relative weights of `RIGHT`, `LEFT`, `UP` and `DOWN`. The same direction is never chosen twice in a row. If no other direction has a weight, the ship dodges `DOWN`. |
| `evade_dodge_style_weight` | weight key | all 0 | How often each dodge style is chosen, as relative weights of `WAGGLE`, `WAGGLE_RANDOM`, `SLIDE` and `CORKSCREW`. Style is drawn once when an evade starts. If all weights are 0, it is `CORKSCREW`. |

### 1.2 `[EvadeBreakBlock]`

Read by `LoadEvadeBreakBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `evade_break_time` | float | 3.0 | Seconds of the break phase after the dodge phase. An evade ends after `evade_dodge_time` + `evade_break_time`, or earlier when the break manoeuvre is complete. |
| `evade_break_interval_time` | float | 100000 | Seconds between two draws of the break direction. With the default it is drawn once per break. |
| `evade_break_afterburner_delay` | float | 0 | `OUTRUN` and `SIDEWAYS`: seconds after the start of the break before the afterburner is switched on. |
| `evade_break_afterburner_delay_variance_percent` | float | 0 | Fraction 0..1: the delay is shortened by a random part of up to this fraction, drawn when an evade starts. |
| `evade_break_direction_weight` | weight key | all 0 | `SIDEWAYS`: how often each side is chosen, as relative weights of `RIGHT`, `LEFT`, `UP` and `DOWN`. Ship turns 120 degrees to this side. The same side is never chosen twice in a row. |
| `evade_break_roll_throttle` | float | 0 | Strength of roll in an `OUTRUN` break, and in a `SIDEWAYS` break while the ship does not turn. |
| `evade_break_turn_throttle` | float | 1.0 | `SIDEWAYS`: strength of the turn towards the break heading, 0 to 1. |
| `evade_break_style_weight` | weight key | all 0 | How often each break style is chosen, as relative weights. `SIDEWAYS`: ship turns 120 degrees. `OUTRUN`: it flies on, rolls and uses the afterburner. `REVERSE`: it flies backwards, away from the threat. Style is drawn once when an evade starts. If all weights are 0, it is `SIDEWAYS`. |
| `evade_break_attempt_reverse_time` | float | 4.0 | `REVERSE`: seconds that the ship waits for a chance to start. It can start only when the threat is within `evade_break_reverse_distance` behind it. After this time the attempt starts again. |
| `evade_break_reverse_distance` | float | 150 | `REVERSE`: distance in metres to the threat below which the ship flies backwards. Threat must be within 45 degrees of its tail. Manoeuvre ends when the ship is behind the threat, or after 6 s. |

### 1.3 `[BuzzHeadTowardBlock]`

Read by `LoadBuzzHeadTowardBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `buzz_head_toward_style_weight` | weight key | all 0 | How often each style of an attack run (buzz) is chosen, as relative weights of `STRAIGHT_TO`, `SLIDE` and `WAGGLE`. In an attack run the ship flies away from its target, then at it, then past it. Style applies to the first two parts. It is drawn for each attack run. If all weights are 0, it is `STRAIGHT_TO`. |
| `buzz_min_distance_to_head_toward` | float | 200 | Distance in metres to the target that divides an attack run. Closer than this at the start, the ship first flies away from the target. Farther away, it turns towards the target at once. On its way to the target it flies at full throttle outside this distance, and in its drawn style inside it. |
| `buzz_min_distance_to_head_toward_variance_percent` | float | 1.0 | Variation of `buzz_min_distance_to_head_toward`. For each attack run the distance is multiplied by a random factor between 1 - value and 1 + value (default: 0 to 2). |
| `buzz_max_time_to_head_away` | float | 4.0 | Longest time in seconds for which the ship flies away from its target. After it the attack run ends. |
| `buzz_head_toward_engine_throttle` | float | 1.0 | Engine throttle, 0 to 1, in an attack run: inside `buzz_min_distance_to_head_toward` on the way to the target, and during `WAGGLE` and corkscrew manoeuvres. If the ship is behind a target that flies in the same direction, it uses full throttle and afterburner instead. |
| `buzz_head_toward_turn_throttle` | float | 1.0 | Strength of turn, 0 to 1, on the way to the target inside `buzz_min_distance_to_head_toward`. Outside it the ship turns at full strength. |
| `buzz_head_toward_roll_throttle` | float | 0 | `STRAIGHT_TO`: strength of roll. Other than 0: the ship flies a corkscrew while it flies away, and on the way to the target when the target is within 22.5 degrees of its nose. `0`: it flies without a corkscrew. |
| `buzz_head_toward_roll_flip_direction` | trueFalse | false | `true`: corkscrew reverses its roll direction every `buzz_dodge_interval_time`. |
| `buzz_slide_throttle` | float | 1.0 | `SLIDE`: strength of sideways thrust, 0 to 1. On the way to the target the ship slides only when the target is within 11.25 degrees of its nose. |
| `buzz_slide_interval_time` | float | 2.0 | `SLIDE`: seconds between two draws of a slide direction. |
| `buzz_slide_interval_time_variance_percent` | float | 0.4 | Fraction 0..1: each slide interval is shortened by a random part of up to this fraction. |
| `buzz_dodge_direction_weight` | weight key | all 0 | `WAGGLE`: how often each direction is chosen, as relative weights of `RIGHT`, `LEFT`, `UP` and `DOWN`. The same direction is never chosen twice in a row. |
| `buzz_dodge_turn_throttle` | float | 1.0 | `WAGGLE`: strength of the turn towards the waggle heading, 0 to 1. |
| `buzz_dodge_cone_angle` | float deg | 45 | `WAGGLE`: angle by which each waggle turns the ship away from its base direction. On the way to the target this is the direction to the target. |
| `buzz_dodge_cone_angle_variance_percent` | float | 0 | Fraction 0..1: each waggle shortens the cone angle by a random part of up to this fraction. |
| `buzz_dodge_waggle_axis_cone_angle` | float deg | 0 | `WAGGLE`: each waggle also turns the ship about the other axis. Angle is random, up to this value to either side. |
| `buzz_dodge_roll_angle` | float deg | 0 | No effect, because only the `WAGGLE_RANDOM` style uses it and an attack run does not have this style. |
| `buzz_dodge_interval_time` | float | 2.0 | Seconds between two waggle draws, and between two corkscrew roll flips. |
| `buzz_dodge_interval_time_variance_percent` | float | 0 | Fraction 0..1: each interval is shortened by a random part of up to this fraction. |

### 1.4 `[BuzzPassByBlock]`

Read by `LoadBuzzPassByBlock`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `buzz_pass_by_style_weight` | weight key | all 0 | How the ship passes its target at the end of an attack run, as relative weights. `BREAK_AWAY`: it turns 120 degrees away. `STRAIGHT_BY`: it flies on at full throttle and rolls (`buzz_pass_by_roll_throttle`). `ENGINE_KILL`: it switches its engine off and turns to face the target. Style is drawn for each attack run. If all weights are 0, it is `BREAK_AWAY`. |
| `buzz_distance_to_pass_by` | float | 100 | Distance in metres to the target at which the ship starts to pass by. |
| `buzz_pass_by_time` | float | 3.0 | Seconds of the pass-by. After it the attack run ends. The next one starts with flying away from the target. |
| `buzz_break_direction_weight` | weight key | all 0 | `BREAK_AWAY`: how often each side is chosen, as relative weights of `RIGHT`, `LEFT`, `UP` and `DOWN`. Ship turns 120 degrees to this side. |
| `buzz_break_direction_cone_angle` | float | 0 | Not used. Turn is always 120 degrees. |
| `buzz_break_turn_throttle` | float | 1.0 | `BREAK_AWAY`: strength of the turn towards the break heading, 0 to 1. |
| `buzz_pass_by_roll_throttle` | float | 0 | `STRAIGHT_BY`: strength of roll. |
| `buzz_drop_bomb_on_pass_by` | trueFalse | false | `true`: every mine dropper of the ship drops one mine when the pass-by starts. |

### 1.5 `[TrailBlock]`, `[StrafeBlock]`, `[EngineKillBlock]`, `[RepairBlock]`

Read by `LoadTrailBlock`, `LoadStrafeBlock`, `LoadEngineKillBlock` and `LoadRepairBlock`.

| Section | Key | Type | Default | Meaning |
|---|---|---|---|---|
| `[TrailBlock]` | `trail_lock_cone_angle` | float deg | 30 | Trailing means that an NPC flies behind its target. This is the half-angle of the cone ahead of the ship in which the target counts as locked. When a locked target leaves the cone, the ship breaks off (trail break) before it trails again. |
| | `trail_break_time` | float | 2.5 | Seconds of a trail break. Ship flies straight ahead at full throttle and rolls (`trail_break_roll_throttle`). |
| | `trail_min_no_lock_time` | float | 4.0 | Seconds after a trail break. If the target is still outside the lock cone then, the ship rolls for a moment (`trail_break_roll_throttle`). |
| | `trail_break_roll_throttle` | float | 0 | Strength of roll in a trail break, and of the short roll after `trail_min_no_lock_time`. |
| | `trail_break_afterburner` | trueFalse | false | `true`: ship uses its afterburner in a trail break. |
| | `trail_max_turn_throttle` | float | 1.0 | Strength, 0 to 1, with which a trailing ship turns towards its target. |
| | `trail_distance` | float | 150 | Distance in metres behind the target at which an NPC trails it, measured from the edge of the target. For a trail order to the player ship, the distance of the order applies. |
| `[StrafeBlock]` | `strafe_run_away_distance` | float | 150 | Distance in metres that the ship flies away between two attack runs on a slow target. It flies roughly at a right angle to the target, in the horizontal plane. The next run starts when it is farther away than this and faces away from the target. Such runs are flown against targets at 20 m/s or less, except fighters, freighters and gunboats. |
| | `strafe_attack_throttle` | float | 1.0 | Engine throttle 0..1 of an attack run while the target is within 22.5 degrees of the nose. |
| | `strafe_turn_throttle` | float | 1.0 | Engine throttle 0..1 of an attack run while the target is more than 22.5 degrees off the nose. Not a turn rate. |
| `[EngineKillBlock]` | `engine_kill_search_time` | float | 6.0 | In an engine-kill manoeuvre the ship switches its engine off and turns to face its pursuer. This is the longest time in seconds that it waits until the target points at it within 11.25 degrees. Afterburner time does not count. If this does not happen in time, the manoeuvre ends. |
| | `engine_kill_face_time` | float | 3.0 | Seconds for which the ship faces the target after the target has pointed at it. Then the manoeuvre ends. |
| | `engine_kill_use_afterburner` | trueFalse | false | `true`: ship uses its afterburner at the start of an engine-kill manoeuvre, while the target is more than 90 degrees off its nose. Longest time: `engine_kill_afterburner_time`. |
| | `engine_kill_afterburner_time` | float | 0.5 | Seconds of afterburner per engine-kill manoeuvre. |
| | `engine_kill_max_target_distance` | float | 700 | Distance in metres to the closest hostile fighter or freighter within which the ship can fly an engine-kill manoeuvre. Ship must fly faster than 50 m/s. If the target is farther away than this when it points at the ship, the manoeuvre ends. |
| `[RepairBlock]` | `use_shield_repair_pre_delay` | float | 2.0 | Seconds between the moment when the shield drops to `use_shield_repair_at_damage_percent` and the use of one shield battery from the cargo. Only for NPCs. |
| | `use_shield_repair_post_delay` | float | 3.0 | Seconds after a shield battery before the ship can use the next one. |
| | `use_shield_repair_at_damage_percent` | float | 0.5 | Shield fraction 0..1 at or below which the ship uses a shield battery. |
| | `use_hull_repair_pre_delay` | float | 1.0 | Seconds between the moment when the hull drops to `use_hull_repair_at_damage_percent` and the use of one repair kit from the cargo. |
| | `use_hull_repair_post_delay` | float | 1.0 | Seconds after a repair kit before the ship can use the next one. |
| | `use_hull_repair_at_damage_percent` | float | 0.5 | Hull fraction 0..1 at or below which the ship uses a repair kit. |

### 1.6 `[GunBlock]`, `[MineBlock]`, `[MissileBlock]`

Read by `LoadGunBlock`, `LoadMineBlock` and `LoadMissileBlock`.

| Section | Key | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[GunBlock]` | `gun_fire_interval_time` | float | 0 | Seconds between two shots of a forward gun inside a burst. `0`: gun fires as fast as it can. `gun_fire_interval_variance_percent` varies it for each gun. |
| | `gun_fire_interval_variance_percent` | float | 0.5 | Variation of `gun_fire_interval_time`: each gun gets a random factor between 1 - value and 1 + value. |
| | `gun_fire_burst_interval_time` | float | 1.5 | Length of a burst of a forward gun in seconds. `gun_fire_burst_interval_variance_percent` varies it for each gun. |
| | `gun_fire_burst_interval_variance_percent` | float | 0.1 | Variation of burst and pause lengths of forward guns: each gun gets a random factor between 1 - value and 1 + value. |
| | `auto_turret_burst_interval_variance_percent` | float | 0.1 | Variation of burst and pause lengths of auto turrets: each gun gets a random factor between 1 - value and 1 + value. |
| | `gun_fire_no_burst_interval_time` | float | 0.1 | Pause between two bursts of a forward gun, in seconds. With `[NPC] gun_burst_pauses = false` in `decomp_extended.ini` guns do not pause. |
| | `gun_fire_accuracy_cone_angle` | float deg | 0 | Largest random aim error, as an angle. `gun_fire_accuracy_power` sets how often the error is large. Forward guns draw a new error every `gun_target_point_switch_time`, auto turrets for every shot. Against a player ship slower than 3.2 m/s there is no error. |
| | `gun_fire_accuracy_power` | float | 1.0 | Accuracy against player ships. The higher the value, the more shots go near the aim point. |
| | `gun_fire_accuracy_power_npc` | float | 6.0 | Accuracy against NPCs and other targets. The higher the value, the more shots go near the aim point. |
| | `gun_target_point_switch_time` | float | 1.5 | Seconds after which forward guns draw a new aim point. Until then the point moves with the target. |
| | `gun_range_threshold` | float | 1.0 | Distance within which the ship fires its guns, as a factor of the range of its longest gun. `gun_range_threshold_variance_percent` varies it for each ship. Auto turrets choose targets within 1.2 times this distance. |
| | `gun_range_threshold_variance_percent` | float | 0.2 | Variation of `gun_range_threshold`: each ship gets a random factor between 1 - value and 1 + value. |
| | `auto_turret_interval_time` | float | 0 | Seconds between two shots of an auto turret inside a burst. Each gun varies it by a random factor of 0.75 to 1.25. |
| | `auto_turret_burst_interval_time` | float | 1.0 | Length of a burst of an auto turret in seconds. |
| | `auto_turret_no_burst_interval_time` | float | 0 | Pause between two bursts of an auto turret in seconds. |
| | `fire_style` | string | `MULTIPLE` | `MULTIPLE`: all ready forward guns fire together. `SINGLE`: only the first ready gun in range fires. **Any other text** counts as `SINGLE`. |
| `[MineBlock]` | `mine_launch_interval` | float | 0 | Not used. Mine droppers use `missile_launch_interval_time`. |
| | `mine_launch_cone_angle` | float deg | 22.5 | Half-angle of the cone behind the ship in which a hostile ship makes it drop mines. Hostile ship must be within `mine_launch_range`, faster than 10 m/s and on nearly the same heading (within 18 degrees). This ship must fly faster than 20 m/s. |
| | `mine_launch_range` | float | 400 | Length in metres of the cone behind the ship (`mine_launch_cone_angle`). |
| `[MissileBlock]` | `missile_launch_range` | float | -1 | Distance in metres to the target within which missiles, torpedoes and cruise disruptors fire. With the default -1 they never fire. |
| | `missile_launch_allow_out_of_range` | trueFalse | false | Not used. `missile_launch_range` always applies. |
| | `missile_launch_interval_time` | float | 5.0 | Seconds between two launches of one launcher. `missile_launch_interval_variance_percent` varies it for missile launchers. Torpedo launchers and mine droppers vary it by a random factor of 0.8 to 1.2. |
| | `missile_launch_interval_variance_percent` | float | 0.4 | Variation of `missile_launch_interval_time`: each missile launcher gets a random factor between 1 - value and 1 + value. |
| | `missile_launch_cone_angle` | float deg | 22.5 | Largest angle between the direction of the launcher and the target at which guided missiles and cruise disruptors fire. For unguided missiles and torpedoes it is always 5.625 degrees. |
| | `anti_cruise_missile_min_distance` | float | 150 | Metres: cruise disruptors fire only at targets farther away than this. |
| | `anti_cruise_missile_max_distance` | float | 2500 | Metres: cruise disruptors fire only at targets nearer than this. |
| | `anti_cruise_missile_pre_fire_delay` | float | 2.0 | Seconds for which a target must be in cruise before a cruise disruptor fires at it. |
| | `anti_cruise_missile_interval_time` | float | 5.0 | Seconds between two launches of one cruise disruptor launcher. |

### 1.7 Reaction and countermeasure blocks

`LoadDamageReactionBlock` and `LoadMissileReactionBlock` read the first two sections, `LoadPilotPersonalities` reads `[CountermeasureBlock]`.

Each `_percent` key of `[DamageReactionBlock]` and `[FormationBlock]` is a threshold on the ship's damage level, as a fraction of maximum shield plus maximum hull: the level adds the weapon damage the ship takes (guns, missiles, torpedoes, cruise disruptors, mines, explosions) and drops by half of maximum shield plus hull per second. A reaction stays active for its `_time` key's seconds, or 1 s without one, after the level exceeds the threshold ([`DamageTimers::ReadPersonality`](../../src/Game/Common/AI/DamageTimers.cpp)).

| Section | Key | Type | Default | Meaning |
|---|---|---|---|---|
| `[DamageReactionBlock]` | `evade_break_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: ship ends its attack run or trail. With `force_attack_formation` of its job it also evades, starting with the break phase. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| | `evade_dodge_more_damage_trigger_percent` | float | 0.2 | Reaction to heavy damage during an evade: ship dodges with larger turns, at full strength and usually at shorter intervals until the dodge phase ends. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| | `drop_mines_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: mine droppers fire as fast as they can, even without a hostile ship behind. Ship must fly faster than 20 m/s. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| | `drop_mines_damage_trigger_time` | float | 1.0 | Seconds that the mine reaction lasts. |
| | `engine_kill_face_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: ship flies an engine-kill manoeuvre as soon as its conditions are met (`engine_kill_max_target_distance`). Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| | `engine_kill_face_damage_trigger_time` | float | 2.0 | Seconds that the engine-kill reaction lasts. |
| | `roll_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: ship rolls while it turns. In a dodge it rolls instead of turning. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| | `roll_damage_trigger_time` | float | 1.0 | Seconds that the roll reaction lasts. |
| | `afterburner_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: ship uses its afterburner when it dodges and when it passes its target. It may also use it to follow or trail another ship. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| | `afterburner_damage_trigger_time` | float | 1.5 | Seconds that the afterburner reaction lasts. |
| | `brake_reverse_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: for 1 s an evading ship flies a `REVERSE` break. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| | `fire_guns_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: guns and auto turrets fire without pauses. Forward guns also fire when the target is out of range or not in front of them. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| | `fire_guns_damage_trigger_time` | float | 1.0 | Seconds that the gun reaction lasts. |
| | `fire_missiles_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: launchers fire even if they do not point at the target. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| | `fire_missiles_damage_trigger_time` | float | 0.5 | Seconds that the missile reaction lasts. |
| `[MissileReactionBlock]` | `evade_missile_distance` | float | 250 | Distance in metres within which the ship reacts to a guided missile that closes on it. For the nearest one it estimates the time to impact (distance / closing speed). Missile reaction times and missile keys of `[FormationBlock]` are compared with this time. |
| | `evade_break_missile_reaction_time` | float | 0 | Seconds to missile impact from which the ship evades with a break turn. Tested first. |
| | `evade_slide_missile_reaction_time` | float | 0 | Seconds to missile impact from which the ship evades with a slide. Tested second. |
| | `evade_afterburn_missile_reaction_time` | float | 0 | Seconds to missile impact from which the ship evades with its afterburner. Tested third. |
| `[CountermeasureBlock]` | `countermeasure_active_time` | float | 1.0 | NPCs switch countermeasure droppers on and off in a cycle. This is the time in seconds, from the start of the cycle, for which they are on. |
| | `countermeasure_unactive_time` | float | 0 | Length in seconds of the whole cycle, not of its off part. Droppers are off from `countermeasure_active_time` until this time. If this value is not above `countermeasure_active_time`, they are always on. |

### 1.8 `[FormationBlock]`

Read by `LoadFormationBlock`.

A follower whose `[JobBlock]` sets `force_attack_formation` holds formation, and its evade, buzz, trail, strafe and engine-kill behaviours stay inactive, while its force-attack state is set and the force-attack cycle is in its active part ([`FormationLeaderState::MustHoldFormation`](../../src/Game/Common/AI/SystemManagerFormationLeader.cpp)). The force-attack state starts as the job's `force_attack_formation`. A **break-apart** clears it on every follower of the ship's formation leader and sets it again after the given delay. A delay of 0 or less leaves it cleared. A **regroup** sets it on those followers at once.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `force_attack_formation_active_time` | float | 1.0 | Applies to followers with `force_attack_formation`. In combat they alternate between flying in formation and fighting freely. This is the time in seconds in formation. |
| `force_attack_formation_unactive_time` | float | 0 | Time in seconds for which a follower with `force_attack_formation` fights freely before it returns to its place in the formation. The whole cycle lasts the sum of both times. |
| `break_formation_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: a follower with `force_attack_formation` leaves formation and flies the manoeuvre in `formation_exit_mode`. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| `break_formation_damage_trigger_time` | float | 4.0 | Seconds that the reaction to `break_formation_damage_trigger_percent` lasts. After the same time, all followers return to formation when `break_apart_formation_damage_trigger_percent` has released them. |
| `break_apart_formation_damage_trigger_percent` | float | 1.0 | Reaction to heavy damage: all followers in the formation of this ship leave their places and fight freely (break-apart). They return after `break_formation_damage_trigger_time`. This and the following break-apart keys apply to followers with `force_attack_formation`. Value: recent weapon damage that starts the reaction, as a fraction of maximum hull plus shield. |
| `break_apart_formation_damage_trigger_time` | float | 4.0 | Seconds that the break-apart reaction lasts. During this time damage does not start a new break-apart. |
| `break_formation_missile_reaction_time` | float | 0 | Seconds to missile impact (see `evade_missile_distance`) from which a follower with `force_attack_formation` leaves formation. |
| `break_apart_formation_missile_reaction_time` | float | 4.0 | Seconds to missile impact from which all followers in the formation of this ship leave their places and fight freely. They return after the same time. |
| `break_apart_formation_on_buzz_head_toward` | trueFalse | false | `true`: all followers in the formation leave their places and fight freely when this ship starts to fly at its target in an attack run. |
| `break_formation_on_buzz_head_toward_time` | float | 4.0 | Seconds after which followers return to their places when `break_apart_formation_on_buzz_head_toward` has released them. `0` or less: they do not return on their own. |
| `regroup_formation_on_buzz_head_toward` | trueFalse | false | `true`: all followers in the formation return to their places when this ship starts to fly at its target in an attack run. |
| `break_apart_formation_on_buzz_pass_by` | trueFalse | false | `true`: all followers in the formation leave their places and fight freely when this ship passes its target in an attack run. |
| `break_formation_on_buzz_pass_by_time` | float | 4.0 | Seconds after which followers return to their places when `break_apart_formation_on_buzz_pass_by` has released them. `0` or less: they do not return on their own. |
| `regroup_formation_on_buzz_pass_by` | trueFalse | false | `true`: all followers in the formation return to their places when this ship passes its target in an attack run. |
| `break_apart_formation_on_evade_dodge` | trueFalse | false | `true`: all followers in the formation leave their places and fight freely when this ship starts the dodge phase of an evade. |
| `break_formation_on_evade_dodge_time` | float | 4.0 | Seconds after which followers return to their places when `break_apart_formation_on_evade_dodge` has released them. `0` or less: they do not return on their own. |
| `regroup_formation_on_evade_dodge` | trueFalse | false | `true`: all followers in the formation return to their places when this ship starts the dodge phase of an evade. |
| `break_apart_formation_on_evade_break` | trueFalse | false | `true`: all followers in the formation leave their places and fight freely when this ship starts the break phase of an evade. |
| `break_formation_on_evade_break_time` | float | 4.0 | Seconds after which followers return to their places when `break_apart_formation_on_evade_break` has released them. `0` or less: they do not return on their own. |
| `regroup_formation_on_evade_break` | trueFalse | false | `true`: all followers in the formation return to their places when this ship starts the break phase of an evade. |
| `formation_exit_mode` | string | `NOTHING` | Manoeuvre that a follower flies when it leaves formation. `BREAK_AWAY_FROM_CENTER`: it turns away from the leader and flies on. `BREAK_AWAY_FROM_CENTER_AFTERBURNER`: the same with afterburner. `BRAKE_REVERSE`: it flies backwards. `OUTRUN`: it flies on, rolls and uses its afterburner. `NOTHING`: no manoeuvre. Any other text: default. `formation_exit_max_time` must be above 0. |
| `formation_exit_top_turn_break_away_throttle` | float | 1.0 | Strength of turn, 0 to 1, in the `BREAK_AWAY_FROM_CENTER` manoeuvres. |
| `formation_exit_roll_outrun_throttle` | float | 0 | Strength of roll in the `OUTRUN` manoeuvre. |
| `formation_exit_max_time` | float | 0 | Longest time in seconds for which a follower flies the manoeuvre in `formation_exit_mode`. `0`: no manoeuvre. |
| `leader_makes_me_tougher` | trueFalse | false | `true`: while its leader exists, an NPC follower uses the `[GunBlock]`, `[MineBlock]`, `[MissileBlock]` and `[RepairBlock]` values of the leader. When the leader is gone, it uses its own values again, also under a new leader. |

### 1.9 `[JobBlock]`

Read by `LoadJobBlock`.

A "toughness word" is `EASIEST` (0), `EASY` (1), `EQUAL` (2), `HARD` (3) or `HARDEST` (4); any other text reads as `EQUAL` (2). Ship class words are `FIGHTER`, `FREIGHTER`, `TRANSPORT`, `GUNBOAT`, `CRUISER`, `CAPITAL`, `TRADELANE`, `JUMPGATE`, `WEAPONS_PLATFORM`, `DESTROYABLE_DEPOT`, `SOLAR`, `ANYTHING`.

Where a toughness word sets a threshold, `EASIEST` to `HARDEST` select 0.15, 0.35, 0.65, 0.85 and 1.0, compared with the **hostile share**: the toughness of the hostile ships, stations and satellites in the ship's target list divided by that plus the toughness of the ship and its friendly entries ([`GetHostilePowerRatio`](../../src/Game/Common/AI/TargetManager.cpp)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `loot_preference` | string | none (0) | Loot that the ship collects with its tractor beam. `LT_COMMODITIES`: commodities, only `scan_for_cargo` goods if its faction has any. `LT_POTIONS`: repair kits and shield batteries. `LT_EQUIPMENT`: other equipment. `LT_ALL`: all three. `LT_NONE`: no loot. Words can be combined. With [`[Fixes] npc_loot_preference = false`](decomp_extended.md#fixes) NPCs collect nothing, as in the original, because the original files write `loot_preference` in lower case and only upper case is recognised. With upper case words, `LT_COMMODITIES` and `LT_POTIONS` then include equipment, and `scan_for_cargo` does not count. |
| `loot_flee_threshold` | toughness word | EQUAL (2) | Threat from which the NPC jettisons its contraband when a patrol scans it. Below it, the NPC refuses and the patrol turns hostile. Threat is the share of hostile ships in the total strength nearby. |
| `flee_scene_threat_style` | toughness word | HARD (3) | Ship flees while the hostile share is above this threshold. |
| `flee_when_hull_damaged_percent` | float | 0 | Fraction 0..1: ship flees when (hull + shield) / (maximum hull + maximum shield) is below this value. |
| `flee_when_leader_flees_style` | trueFalse | true | Ship flees while its leader flees. `false`: it does not follow the leader in this. |
| `flee_no_weapons_style` | trueFalse | true | Ship flees when it has no working gun, missile launcher or torpedo launcher. |
| `scene_toughness_threshold` | toughness word | EQUAL (2) | Ship chooses no target while the hostile share is above this threshold. |
| `target_toughness_preference` | toughness word | EQUAL (2) | Not used. |
| `wait_for_leader_target` | trueFalse | false | `true`: a follower chooses no target while its leader has none. |
| `maximum_leader_target_distance` | float | 5000 | Metres: a follower does not choose targets farther than this from its leader. |
| `combat_drift_distance` | - | - | Not used. The distance is always 10,000 m. |
| `attack_order` | list of ship class words | one record `ANYTHING`, range 5000, all weapon types | Ship classes that the ship attacks, separated by space, comma or tab. The first entry with a target in range decides. This list replaces the default. Each known word adds an entry with a range of 5,000 m and all weapon types. There are 12 entries, and `ANYTHING` uses two of them. Unknown words are ignored. |
| `attack_preference` | repeated: class word, range, weapons | see `attack_order` | Like `attack_order`, but one line per ship class, with its own range and weapons. Repeatable, at most 12 lines. Value 0: ship class word. Value 1: range in metres. Value 2: weapons, any of `GUNS`, `GUIDED`, `UNGUIDED` and `TORPEDO` in one text. Case does not matter. `UNGUIDED` also allows guided missiles, because the word contains `GUIDED`. A line with an unknown class changes nothing. A player's ship counts with the `type` of its `[Ship]`, like any other ship. `MINING` has no word, only `ANYTHING` matches it. Use only one of the two keys in a block, because both fill the same list from its start. |
| `attack_subtarget_order` | list of words | - | Not used. |
| `field_targeting` | string | `ALWAYS` (3) | How dense an asteroid field or nebula may be for the ship to choose targets in it. `NEVER`: only outside of fields. `LOW_DENSITY`: also at low density. `HIGH_DENSITY`: also at high density. `ALWAYS`: everywhere. Any other text counts as `LOW_DENSITY`. |
| `force_attack_formation` | trueFalse | false | `true`: in combat a follower stays in formation instead of attacking or evading on its own. `force_attack_formation_active_time` and `force_attack_formation_unactive_time` set how long. `false`: it fights freely. Without this key, the value of the inherited pilot applies. |
| `allow_player_targeting` | trueFalse | true | Ship can choose a player ship as target. `false`: it does not. |

### 1.10 `[Pilot]`

A pilot needs a `nickname`. The loader keeps the first pilot with each `CreateID(nickname)`.

| Key | Type | Meaning |
|---|---|---|
| `nickname` | id | Name of the pilot. NPC ship archetypes, mission files and solar NPC objects refer to it with `pilot`. |
| `inherit` | id | Pilot whose blocks this pilot uses, including its `job_id`. Put this key before keys that replace single blocks. The other pilot must be defined earlier, otherwise nothing is inherited. |
| `evade_dodge_id`, `evade_break_id`, `buzz_head_toward_id`, `buzz_pass_by_id`, `trail_id`, `strafe_id`, `engine_kill_id`, `repair_id`, `gun_id`, `mine_id`, `missile_id`, `damage_reaction_id`, `missile_reaction_id`, `countermeasure_id`, `formation_id`, `job_id` | id | Nickname of the block of this kind. If the block does not exist, default values apply. |

`GetPilotPersonality` replaces the corresponding defaults for each block it finds. If the pilot has a `job_id` after loading, the game looks up the parent again and applies the parent's job before the pilot's own job.

---

## 2. Formations: `missions\formations.ini`

[`LoadFormation`](../../src/Game/Content/Encounters/Formations.cpp) keeps the first `[Formation]` for each `CreateID(nickname)`. A formation without a `nickname` gets ID 0.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Formation ID, referenced by `formation` in encounter files and random encounters. |
| `pos` | 3 floats (x, y, z) | none | Place of one ship, in metres relative to the formation. Write one line per ship, in order. The first place is for the leader. |
| `pl_pos` | 3 floats (x, y, z) | none | Place that is reserved for the player. `pos` and `pl_pos` lines are counted together, in file order. |

Example (synthetic):

```
[Formation]
nickname = example_wedge
pos = 0, 0, 0
pos = -60, 0, -40
pos = 60, 0, -40
```

---

## 3. Encounter parameter files

A zone selects a spawn with [`encounter = id, level, chance`](systems-and-bases.md#34-zone-sections-systemzoneenumeratorcpp-and-zonepopulationcpp). In the system file, the second line of [`[EncounterParameters]`](systems-and-bases.md#31-encounterparameters) gives the path relative to the data folder. `EncounterParameters::Load` in [EncounterParameters.cpp](../../src/Game/Content/Encounters/EncounterParameters.cpp) parses the file once per entry.

Include at least one `[EncounterFormation]` section. Without one, the loader logs an error and the encounter spawns nothing.

### 3.1 `[EncounterFormation]`

Define one section per possible formation. `EncounterFormation::ParseSection` processes the ships in order. Place `make_class` and `pilot_job` after the ship they modify.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `ship_by_class` | int min, int max, id class, [int offset] | - | Adds a ship line: a number of ships from a class of NPC ships. Values 0 and 1: minimum and maximum number (missing: 0). Value 2: class. It is the nickname of a `[ShipClass]` in `missions\shipclasses.ini`, or directly an `npc_class` word or a mission property of the ship in `shiparch.ini`. See [`shipclasses.ini`](random-missions.md#shipclassesini). A `[ShipClass]` fits every NPC ship with one of its `member` words in `npc_class`. Value 3: optional difficulty offset (missing: 0). If the encounter belongs to a zone of level L, ships also need the class `diff<N>` in `npc_class`, with `N = max(1, L + offset)`. Give the first ship line a minimum of at least 1, because its first ship is the leader and a formation without a leader does not spawn. |
| `ship_by_npc_arch` | int min, int max, id arch | - | Adds a ship line with one fixed NPC ship. Values 0 and 1: minimum and maximum number. Value 2: nickname of its `[NPCShipArch]`. Only factions with an [`npc_ship`](#51-missionsfaction_propini---factionprops) line for this ship can fly the formation. If the zone has no such faction, the encounter is ignored and logged. |
| `make_class` | list of ids | - | Extra classes for ships of the last ship line. They only count for `density_restriction` of zones and do not change which ship is chosen. Ignored if no ship line comes before it. |
| `pilot` | - | - | Not used. Ships use `pilot` of their `[NPCShipArch]`. |
| `pilot_job` | id | empty | Job (a `[JobBlock]` nickname) for ships of the last ship line. Ignored if no ship line comes before it. |
| `formation` | id | empty | Formation from `formations.ini`. Only the first `formation` or `formation_by_class` line of a section counts. |
| `formation_by_class` | id | empty | Formation class. Each faction chooses its own formation for a class with a [`formation`](#51-missionsfaction_propini---factionprops) line. If a faction has no such line, its ships have no formation and an error is logged. Only the first `formation` or `formation_by_class` line of a section counts. |
| `behavior` | string | 0 | What ships do after they spawn. `trade`: they fly to a destination, dock and fly back with another good. `patrol_path`: they fly along a patrol path. `wander`: they fly to random points in their zone. `nothing`: they wait. `goto_guide` and `dock_guide` are guides for missions. `patrol_guide`: ships only follow their directives. Words must be in lower case. Any other text counts as `nothing`. |
| `arrival` | list of words | all places allowed | Ways in which the formation can appear, described in [NPC spawning on arrival](../architecture/npc-population.md#npc-spawning-on-arrival). Words: `tradelane`, `cruise`, `buzz`, `object_docking_ring`, `object_capital`, `object_jump_gate`, `object_station`, `object_all` (all four objects) and `all`. A leading `-` excludes a way that an earlier `all` or `object_all` allows. Unknown words are ignored. For `behavior = patrol_path` allow only `cruise`, because only this way gives the ships a path. Placed in another way, the formation does not spawn. |
| `longevity` | int | 24 | Lifetime of ships in seconds. An encounter ship starts with twice this value. `-1`: ships do not expire. See [NPC lifetimes and despawning](../architecture/npc-population.md#npc-lifetimes-and-despawning). |
| `allow_simultaneous_creation` | string | `true` | `false`: formation does not spawn again while ships of an earlier spawn exist. Write `yes`/`true` or `no`/`false` in lower case. Other text: default. |
| `zone_creation_distance` | int | 1500 | Largest distance in metres between a spawn point outside the zone and the zone. |
| `times_to_create` | `infinite` or int | `infinite` | How often the formation can spawn before the encounter is drawn again (see `permutation`). `infinite`, in lower case: no limit. |
| `feeling_to_formation` | string, int | none | Limits which faction can fly this formation: it must have this feeling towards the faction of another formation in the file. Value 0, in lower case: `friendly`, `hostile`, `same` (same faction) or `any`. Other text counts as `any`. Value 1: index of the other `[EncounterFormation]`, starting at 0. A line with an unknown index is ignored and logged. Only the first line counts. |
| `feeling_to_local`, `feeling_to_group`, `explicit_group`, `group_reroll_frequency` | - | - | Not used. `faction` lines of the zone and `feeling_to_formation` decide which faction flies. |

### 3.2 `[Creation]`

Read by `EncounterParameters::ParseCreation`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `permutation` | string, int weight, [int reroll interval] | see below | One possible choice of formations. Repeatable: the encounter draws one line by its weight. Value 0: formations, as positions of their `[EncounterFormation]` sections in the file, starting at 0. Separate them with blanks or `+`, for example `0 + 1* + 2`. A formation with `*` spawns at every population pass, without a draw and without density limits. Of the others, only the first that can spawn does. Value 1: weight, a whole number. Value 2: optional reroll interval in seconds. When at least this time has passed since the last pass, a new line is drawn. The last given interval counts for the whole encounter. An index without a formation is ignored and logged. |

If the file has no `permutation` key, one permutation containing every formation (indices 0..n-1, none starred) with weight 1 is created.

---

## 4. Random encounters

A random encounter is a scripted ambush ([RandomEncounters.cpp](../../src/Game/Content/Encounters/RandomEncounters.cpp)). [Missions](missions.md#msnrandenc) store the settings in `[MsnRandEnc]` and saves use `[RandomEncounter]`.

The mission loader reads `nickname` and `encounter_type`. The type selects either a trade lane ambush (`TL_Attack`, case-insensitive) or an open-space ambush (`SP_Attack`). Unknown types leave the previous objects unchanged.

### 4.1 Keys shared by `TL_Attack` and `SP_Attack`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `target_ship_name` | string | empty | Mission-object name of the ship that the encounter targets, at most 47 characters. Empty: player ship. |
| `attacker_rep_name` | string | drawn | Reputation group nickname of attackers. Without it, a hostile faction of the zone with fitting ships is drawn. If there is none, no attack takes place. |
| `attacker_rep` | int | -1 | Attacking faction as a group ID, as saved games write it. If `attacker_rep_name` is also given, the last of the two keys counts. |
| `pilot`, `pilot_id` | id, int | none | No effect. Attackers use `pilot` of their `[NPCShipArch]`. |
| `label` | id | none | Label for the created ships, for mission conditions and actions. Repeatable. |
| `formation` | id nickname, float, int, int, then pairs (class id, float) | - | Formation that can attack. Repeatable. Value 0: formation from `formations.ini`. Value 1: its weight in the draw. Values 2 and 3: minimum and maximum number of ships. From value 4 on: pairs of ship class and weight. An unknown or empty class is ignored. In `TL_Attack`, a pair without a weight is also ignored. |
| `orientation` | float deg, [float] | 90 deg, 2500 | Where attackers spawn, as seen from the target. Value 0: angle in degrees. Value 1: optional distance in metres. |
| `radius` | float | 7 | Free space in metres that a spawn point needs around it. A fraction is dropped. `0` or less: no check. |
| `num_forms` | int min, int max | 1, 3 | Minimum and maximum number of formations, inclusive. `0`: default. |

### 4.2 `TL_Attack` only (trade lane ambush)

Read by `CRandEncTLPopulator::Parse`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `target_tradelane_name` | string | drawn | Nickname of the trade lane ring to attack. Without it, a ring ahead of the player is drawn. |
| `target_tradelane` | int | 0 | Trade lane ring to attack, as an object ID instead of a nickname. |
| `tl_attack_chance` | int | 20 | Chance in percent of an attack when the player enters a trade lane. After each entry without an attack it rises by 15. It returns to this value when the player leaves space. With a fixed ring (`target_tradelane_name`) the attack always takes place. |
| `tl_attack_chance_read_in` | int | 20 | Value that `tl_attack_chance` returns to. Current chance does not change. Saved games use it. |
| `saved_formation` | int id, float, int, int, pairs | - | Like `formation`, but value 0 is a numeric ID. Saved games use it. |

### 4.3 `SP_Attack` only (open-space ambush)

Read by `CRandEncSPPopulator::Parse`.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `activation_type` | string, then floats | `time`, 180 to 300 s | When the attack starts. `location, x, y, z, range`: target is within this range in metres (default 2500). `time, minSeconds, maxSeconds`: after a random time between these two values. Other words are ignored. Only the first valid line counts. |
| `formation_position` | 3 floats | none | No effect. `orientation` and `radius` set the spawn point. |
| `arrival_obj` | int or string | 0 | Object that attackers launch from, as a nickname or an object ID. Without it they appear in open space. |

---

## 5. Factions

Read in [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp).

### 5.1 `missions\faction_prop.ini` - `[FactionProps]`

`CFactionProps::LoadFactionProps` reads the section. Use one section per faction and set `affiliation` in each. If you omit it, the section reuses the previous faction ID (initially 0). Only the first section for each faction populates the property and name tables.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `affiliation` | string | group 0 | Reputation group nickname of the faction. An unknown name is not reported. |
| `scan_announce` | bool | true | Patrols of the faction announce a cargo scan by voice, and also report when they found nothing. |
| `scan_chance` | float | 1.0 | Probability (0 to 1) that a patrol of the faction scans cargo of a ship that it may scan. |
| `scan_for_cargo` | string good nickname, int level | - | Good that patrols of this faction demand when they scan a ship. Repeatable. Value 0: good. Value 1: priority, `0`, `1` or `2` (anything else counts as 0). If a ship carries several of these goods, the patrol demands the one with the highest priority, then the one that takes most space. Without this key the faction does not scan cargo. As loot, its ships collect only these commodities ([`loot_preference`](#19-jobblock)). A line with an unknown good is ignored and logged. |
| `formation` | id, id | - | Formation that the faction flies for a formation class. Repeatable. Value 0: class, as in `formation_by_class` of encounter files. Value 1: formation from `formations.ini`. Only the first line of a class counts. A line with an unknown formation is ignored and logged. |
| `npc_ship` | id | - | Ship that the faction can fly: nickname of an `[NPCShipArch]`. Repeatable. Encounters need it for `ship_by_class` and for `ship_by_npc_arch`. Guide [Adding NPC patrols](../architecture/adding-npc-patrols.md#step-3-the-faction) has an example. |
| `msg_id_prefix` | string | empty | Voice line with which NPCs say the name of the faction, for example `gcs_refer_faction_li_n`. For the short form of the name, `_short` is added (`[Comm] short_faction_suffix`). |
| `mc_costume` | string | 0 | Costume nickname of the character that the faction shows in comms of its random missions. |
| `space_costume` | string head, string body, accessories... | - | Costume for pilots of the faction. Repeatable: each pilot gets a random one that fits its gender. Value 0: head. Value 1: body. Further values: accessory nicknames. |
| `voice` | string | - | Voice nickname for pilots of the faction. Repeatable: each pilot gets a random one that fits its role. |
| `jump_preference` | string | any (0) | Kind of jump that random missions of the faction use when they lead through other systems: `jumpgate` or `jumphole`, in lower case. Any other text: both. |
| `assassinate_target` | id | - | Not used. |
| `Legality` | string | unset | `lawful` or `unlawful`. Selects the word for formations of the faction in comms (patrol or raiders). Random missions of the faction use only zones of the same lawfulness. |
| `nickname_plurality` | string | `singular` | Grammatical number of the faction name in mission offers: `singular` or `plural`. Other text: default. |
| `firstname_male`, `firstname_female`, `lastname`, `formation_desig`, `large_ship_names` | int first, [int last] | empty | Names that the faction gives to its pilots (`firstname_male`, `firstname_female`, `lastname`), formations (`formation_desig`) and large ships (`large_ship_names`). Each line is a range of string IDs, from value 0 to value 1. Without value 1 it is one ID. Repeatable: ranges of the same key add up. |
| `firstname` | - | - | Not used. `firstname_male` and `firstname_female` set first names. |
| `large_ship_desig` | int | 0 | Resource ID of a word in names of large ships of the faction. Name consists of ship type, this word and a name from `large_ship_names`. |
| `rank_desig` | 5 ints | 0 | Rank words in names of pilots. Values 0 to 2: string IDs of the words for low, middle and high rank. Value 3: rank at which the middle word starts. Value 4: rank at which the high word starts. Rank is `level` of `[NPCShipArch]`. |

### 5.2 `equipment\commodities_per_faction.ini` - `[FactionGood]`

Goods that the traders of a faction carry. Read by `CFactionProps::LoadFactionGoods`.

| Key | Type | Meaning |
|---|---|---|
| `faction` | string | Reputation group nickname of the faction whose traders carry the goods of this section. `MarketGood` lines after a faction without a `[FactionProps]` entry are ignored and logged. |
| `MarketGood` | string | Nickname of a good that traders of the faction carry. Repeatable. `faction` must come before it in the same section. An unknown good is ignored and logged. |

### 5.3 `missions\empathy.ini` - `[RepChangeEffects]`

A missing file leaves the table empty. The loader keeps the first section for each `group` and sorts its empathy rates from lowest to highest.

| Key | Type | Meaning |
|---|---|---|
| `group` | string | Reputation group nickname that the effects of this section belong to. Without it the section has no effect. |
| `empathy_rate` | string group, float rate | When player reputation with `group` changes by D, reputation with the named group changes by `D * rate`. Repeatable. |
| `event` | string, float | Changes player reputation with `group` after an event. Value 0: event. `object_destruction`: player destroys one of its ships or objects, or a cargo pod of one of its depots (`type = DESTROYABLE_DEPOT`). `random_mission_success`, `random_mission_failure`, `random_mission_abortion`: player completes, fails or aborts one of its random missions. Other words are ignored. Value 1: change of reputation. |

---

## 6. NPC ships and characters

### 6.1 `missions\npcships.ini`, `missions\npcships_test.ini` and per-mission files - `[NPCShipArch]`

Read in [NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp). `npcships_test.ini` is read right after `npcships.ini` into the same table. A mission file can name a private file with `npc_ship_file` ([missions.md](missions.md)); it is parsed by the same function into the mission's own table. Entries are stored under `CreateID(nickname)`; the first definition of a nickname wins.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Archetype ID, referenced by `ship_by_npc_arch`, `npc_ship` and `npc_ship_arch`. |
| `ship_archetype` | string | 0 | Ship nickname, see [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md). |
| `pilot` | id | empty | Nickname of a pilot personality (`[Pilot]`). An unknown pilot has default values. An error is logged when its first ship is created. |
| `loadout` | string | 0 | Loadout nickname. |
| `state_graph` | string | -1 | How the ship chooses between flight manoeuvres: name of a state graph in `AI\state_graph.db`, for example `FIGHTER`. Case does not matter. An unknown name is stored as -1. |
| `npc_class` | list of ids | empty | Classes of the ship. A `ship_by_class` line can use this ship if its class is in this list, or one member of the `[ShipClass]` that it names. Repeatable. |
| `level` | string | 0 | Rank of the NPC. It selects the rank word in its name (`rank_desig`) and its extra loot (`[PhantomLoot] toughness_range`), and random missions choose ships by it. Text before the first digit is ignored: `d5` is 5. |

### 6.2 `[NPC]` records

`missions\specific_npc.ini` is on the page of [support tables](missions-support.md#specific_npcini), the `[NPC]` blocks of mission files are on the page of [mission scripts](missions.md#npc). Base [`GF_NPC` records](systems-and-bases.md#5-missionsmbasesini) accept the keys of `specific_npc.ini`.

### 6.3 Solar NPCs

Keys of an `[Object]` in a system file can make a solar object an NPC with a pilot and a state graph; see [`[Object]`](world-data.md#25-object).

---

## 7. Loot: `missions\lootprops.ini`

`LoadLootProps` in [LootProps.cpp](../../src/Game/Content/Bases/LootProps.cpp) reads `[mLootProps]` sections first. `LoadPhantomLoot` then reads `[PhantomLoot]` sections. The first `[mLootProps]` section of a nickname counts.

### 7.1 `[mLootProps]`

Describes how many units of a good drop from a destroyed NPC. A good without its own section uses the `default_commodity` or `default_equipment` section. When that section is missing, the good does not drop and the loot generator logs an error once ([SpaceSupport.cpp](../../src/Game/Content/SpaceSupport/SpaceSupport.cpp)).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Good nickname. Section applies when this good drops as cargo. |
| `drop_properties` | float, int, int, int, int, int | 0 for all | How many units of a good drop from a destroyed NPC. "Worth" is the combined worth of all players nearby. Value 0: chance in percent that a unit drops. Value 1: minimum worth. Below it nothing drops. Value 2: worth per unit. For each such amount above the minimum, one more unit can drop. `0`: all units can drop. Value 3: units added to this number. Value 4: maximum number of units that can drop, before the chance is applied. Value 5: maximum number that drops, after the chance is applied. |

### 7.2 `[PhantomLoot]`

Extra loot of destroyed NPC ships whose reputation rank is in a range. Every section whose range fits is drawn on its own. Ships of the Nomads drop none unless [`[Loot] phantom_loot_excludes_nomads`](decomp_extended.md#loot) is off.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Nickname of the item that drops. |
| `toughness_range` | int, int | 0, 0 | Ranks of destroyed ships that can drop the item: minimum and maximum, inclusive. Maximum `-1`: no upper limit. Rank is `level` of `[NPCShipArch]`. |
| `percent_chance` | float | 0 | Chance in percent that the item drops. |
| `num_to_drop` | int, int | 0, 0 | Minimum and maximum count, inclusive. |
