# AI personalities, encounters, factions, NPC ships and loot

This page documents the `Content.dll` tables for NPC ships: pilot personalities, formations, encounter parameters, random encounters, faction properties, NPC ship archetypes and characters, and loot. `Content.dll` (`src/Game/Content/`) reads both text and binary (BINI) files through [`INIReader`](parsers.md).

**File locations.** [OpenContentDataINI](../../src/Game/Content/Core/DataPath.cpp#L16) resolves each relative path against `[Freelancer] data path` in [freelancer.ini](freelancer-ini.md). Use backslashes. The paths are fixed in the code, so these files have no `[Data]` entry. [System files](systems-and-bases.md) name the encounter parameter files.

[LoadContentGameTables](../../src/Game/Content/Core/GameTables.cpp#L37) runs once during `GameSupport` construction to read the fixed tables. Missing files produce empty tables without a warning.

## Conventions used by every table below

* Names and enumerated values ignore case unless marked *exact*. The loader skips unknown keys and sections.
* Repeated sections load in file order. Where the first definition wins, later sections with the same nickname have no effect.
* `id` is the case-insensitive hash of a nickname. A successful hash does not guarantee that the named record exists.
* Parameter indices start at zero. Missing fields read as `""` or `0`. A missing key leaves the [default](README.md#page-conventions) in place.

| File (relative to Data path) | Section(s) | Loader | Sibling page |
|---|---|---|---|
| `missions\pilots_population.ini`, `missions\pilots_story.ini` | 16 block sections + `[Pilot]` | [PilotPersonalities.cpp](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L1010) | this page |
| `missions\formations.ini` | `[Formation]` | [Formations.cpp](../../src/Game/Content/Encounters/Formations.cpp#L113) | this page |
| encounter parameter files named by system files | `[EncounterFormation]`, `[Creation]` | [EncounterParameters.cpp](../../src/Game/Content/Encounters/EncounterParameters.cpp#L312) | this page |
| `[MsnRandEnc]` of mission files, `[RandomEncounter]` of save data | populator keys | [RandomEncounters.cpp](../../src/Game/Content/Encounters/RandomEncounters.cpp#L1208) | this page, [missions.md](missions.md) |
| `RandomMissions\KillableSolars.ini`, `RandomMissions\VignetteCriticalLoot.ini` | `[KillableSolar]`, `[critical_loot]` | [RandomMissionLoot.cpp](../../src/Game/Content/RandomMissions/RandomMissionLoot.cpp#L234) | this page, [random-missions.md](random-missions.md) |
| `missions\faction_prop.ini` | `[FactionProps]` | [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp#L746) | this page |
| `equipment\commodities_per_faction.ini` | `[FactionGood]` | [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp#L921) | this page |
| `missions\empathy.ini` | `[RepChangeEffects]` | [FactionProps.cpp](../../src/Game/Content/NPCs/FactionProps.cpp#L955) | this page |
| `missions\npcships.ini`, `missions\npcships_test.ini`, per-mission `npc_ship_file` | `[NPCShipArch]` | [NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L41) | this page |
| `missions\specific_npc.ini` | `[NPC]` | [NpcArchetypes.cpp](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L234) | this page |
| `missions\lootprops.ini` | `[mLootProps]`, `[PhantomLoot]` | [LootProps.cpp](../../src/Game/Content/Bases/LootProps.cpp#L39) | this page |

---

## 1. Pilot personalities: `missions\pilots_population.ini`, `missions\pilots_story.ini`

[`LoadPilotPersonalities`](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L1010) loads `pilots_population.ini` before `pilots_story.ini`. Both files define 16 kinds of behaviour blocks. Each `[Pilot]` selects blocks by nickname, one per behaviour.

The loader starts each block with its `pub::AI::Personality` [constructor defaults](../../src/Game/Common/AI/Personality.cpp#L38), then applies the INI values. Every block needs a `nickname`. For each block type the loader keeps only the first definition of `CreateID(nickname)`. A story block therefore cannot override a population block with the same type and nickname.

- **deg** marks angles in degrees, including defaults. The loader multiplies file values by pi/180.
- **weight key** takes `key = NAME, weight`. The loader ignores unknown names, matches listed names case-insensitively and reads the weight as a float.
- **trueFalse** checks value 0 case-insensitively. Only `FALSE` disables the option. `TRUE` and **all other text** enable it.

### 1.1 `[EvadeDodgeBlock]`

Source: [PilotPersonalities.cpp:121](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L121), defaults [Personality.cpp:38](../../src/Game/Common/AI/Personality.cpp#L38).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `evade_activate_range` | float | 500 | Metres. `CEvadeBehavior` watches the closest hostile within this range and becomes ready when that ship targets this ship or one of its formation followers, flies faster than 1 m/s and lies outside the 45-degree cone ahead of the ship it targets. |
| `evade_dodge_cone_angle` | float deg | 45 | Angle by which each `WAGGLE` and `WAGGLE_RANDOM` dodge turns the heading off its base direction (`CDodgeIdea::Update`). |
| `evade_dodge_cone_angle_variance_percent` | float | 0 | Fraction 0..1: each dodge shortens the cone angle by a random part of up to this fraction. |
| `evade_dodge_waggle_axis_cone_angle` | float deg | 0 | `WAGGLE`: a second turn about the other axis, drawn uniformly between minus and plus this angle. |
| `evade_dodge_roll_angle` | float deg | 0 | `WAGGLE_RANDOM`: when above 0, the dodge heading is also rolled by this angle about the forward axis. |
| `evade_dodge_interval_time` | float | 1.0 | Seconds between two dodge draws (new waggle direction, new slide direction, corkscrew roll flip). |
| `evade_dodge_interval_time_variance_percent` | float | 0 | Fraction 0..1: each interval is shortened by a random part of up to this fraction. |
| `evade_dodge_distance` | float | 100 | Gap in metres to the evaded ship that sets a non-player dodge's speed: closer than this distance (times a factor 1.0 to 1.2 drawn per interval) minus 5 m the ship flies at its full engine speed, otherwise at the evaded ship's speed, at least 50 m/s. |
| `evade_dodge_time` | float | 10 | Seconds of the dodge phase at the start of an evade. The break phase (`evade_break_time`) follows. |
| `evade_dodge_slide_throttle` | float | 0.6 | `SLIDE`: scale 0..1 of the sideways thrust perpendicular to the drawn slide direction. |
| `evade_dodge_turn_throttle` | float | 0.6 | `WAGGLE` and `WAGGLE_RANDOM`: scale 0..1 of the turn command towards the dodge heading. |
| `evade_dodge_corkscrew_roll_throttle` | float | 1.0 | `CORKSCREW`: roll throttle (axis throttle about the ship's z axis). |
| `evade_dodge_corkscrew_roll_flip_direction` | trueFalse | false | `CORKSCREW`: when true, every dodge interval reverses the roll direction. |
| `evade_dodge_corkscrew_turn_throttle` | float | 0.15 | `CORKSCREW`: axis throttle about the ship's x axis, applied together with the roll throttle. |
| `evade_dodge_direction_weight` | weight key | all 0 | `WAGGLE`: relative weights of the names `RIGHT`, `LEFT`, `UP`, `DOWN`. Each draw excludes the previous direction. With no weight left the draw gives `DOWN` (`GenericWeightedPick`). |
| `evade_dodge_style_weight` | weight key | all 0 | Relative weights of the names `WAGGLE`, `WAGGLE_RANDOM`, `SLIDE`, `CORKSCREW`, drawn once when the evade starts (`CEvadeBehavior::PickDodgeStyle`). All 0 gives `CORKSCREW`. |

### 1.2 `[EvadeBreakBlock]`

Source: [L190](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L190), defaults [Personality.cpp:67](../../src/Game/Common/AI/Personality.cpp#L67).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `evade_break_time` | float | 3.0 | Seconds of the break phase after the dodge phase. The evade ends after `evade_dodge_time` + `evade_break_time`, or earlier when the break manoeuvre completes. |
| `evade_break_interval_time` | float | 100000 | Seconds between two draws of the break direction. The default draws once per break. |
| `evade_break_afterburner_delay` | float | 0 | Seconds after the break starts before the `OUTRUN` and `SIDEWAYS` breaks switch the afterburner on. |
| `evade_break_afterburner_delay_variance_percent` | float | 0 | Fraction 0..1: the delay is shortened by a random part of up to this fraction, drawn when the evade starts. |
| `evade_break_direction_weight` | weight key | all 0 | `SIDEWAYS`: relative weights of `RIGHT`, `LEFT`, `UP`, `DOWN`. The break heading is the ship's heading turned 120 degrees to the drawn side. Each draw excludes the previous direction. |
| `evade_break_roll_throttle` | float | 0 | Roll throttle (axis throttle about the ship's z axis) of the `OUTRUN` break, and of the `SIDEWAYS` break while it is not turning. |
| `evade_break_turn_throttle` | float | 1.0 | `SIDEWAYS`: scale 0..1 of the turn command towards the break heading. |
| `evade_break_style_weight` | weight key | all 0 | Relative weights of `SIDEWAYS` (turn 120 degrees off the heading), `OUTRUN` (fly on, roll, afterburner) and `REVERSE` (full reverse throttle away from the threat), drawn once when the evade starts. All 0 gives `SIDEWAYS`. |
| `evade_break_attempt_reverse_time` | float | 4.0 | `REVERSE`: seconds counted while the reverse cannot start (threat not within `evade_break_reverse_distance` behind the ship). Reaching it restarts the count. |
| `evade_break_reverse_distance` | float | 150 | `REVERSE`: gap in metres below which the break throttles to full reverse, when the threat is within 45 degrees of dead astern. The reverse ends once the ship is past the threat's beam or after 6 s. |

### 1.3 `[BuzzHeadTowardBlock]`

Source: [L244](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L244), defaults [Personality.cpp:89](../../src/Game/Common/AI/Personality.cpp#L89).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `buzz_head_toward_style_weight` | weight key | all 0 | Relative weights of `STRAIGHT_TO`, `SLIDE`, `WAGGLE`, drawn each time the buzz engages (`CBuzzBehavior::RecomputeApproach`). All 0 gives `STRAIGHT_TO`. The style selects the manoeuvre of the head-away and head-toward stages. |
| `buzz_min_distance_to_head_toward` | float | 200 | Gap in metres to the target: closer, the buzz flies away from the target (head-away stage). Farther, it turns towards it. During the head-toward run the style's manoeuvre runs inside this distance and a full-throttle lock-on outside it. |
| `buzz_min_distance_to_head_toward_variance_percent` | float | 1.0 | Fraction: each time the buzz engages, the distance is multiplied by a factor drawn uniformly from 1 - value to 1 + value (0 to 2 for the default). |
| `buzz_max_time_to_head_away` | float | 4.0 | Seconds the head-away stage may last before the buzz ends. |
| `buzz_head_toward_engine_throttle` | float | 1.0 | Engine throttle 0..1 of the head-toward lock-on inside `buzz_min_distance_to_head_toward` and of the dodge manoeuvres of both stages. The lock-on uses full throttle and the afterburner while the ship flies the same way as the target and lies behind it. |
| `buzz_head_toward_turn_throttle` | float | 1.0 | Turn throttle 0..1 of the head-toward lock-on inside `buzz_min_distance_to_head_toward`. Outside it the lock-on turns at 1. |
| `buzz_head_toward_roll_throttle` | float | 0 | `STRAIGHT_TO`: when not 0, the head-away stage, and a head-toward run with the target within 22.5 degrees of the nose, fly a corkscrew with this roll throttle; 0 turns away from the target and locks on to it instead. |
| `buzz_head_toward_roll_flip_direction` | trueFalse | false | When true, the corkscrew reverses its roll direction every `buzz_dodge_interval_time`. |
| `buzz_slide_throttle` | float | 1.0 | `SLIDE`: scale 0..1 of the sideways thrust of the slide (head-away stage, and head-toward with the target within 11.25 degrees of the nose). |
| `buzz_slide_interval_time` | float | 2.0 | `SLIDE`: seconds between two draws of the slide direction. |
| `buzz_slide_interval_time_variance_percent` | float | 0.4 | Fraction 0..1: each slide interval is shortened by a random part of up to this fraction. |
| `buzz_dodge_direction_weight` | weight key | all 0 | `WAGGLE`: relative weights of `RIGHT`, `LEFT`, `UP`, `DOWN`. Each draw excludes the previous direction. |
| `buzz_dodge_turn_throttle` | float | 1.0 | `WAGGLE`: scale 0..1 of the turn command towards the waggle heading. |
| `buzz_dodge_cone_angle` | float deg | 45 | `WAGGLE`: angle by which each waggle turns the heading off its base direction (the direction to the target during the head-toward run). |
| `buzz_dodge_cone_angle_variance_percent` | float | 0 | Fraction 0..1: each waggle shortens the cone angle by a random part of up to this fraction. |
| `buzz_dodge_waggle_axis_cone_angle` | float deg | 0 | `WAGGLE`: a second turn about the other axis, drawn uniformly between minus and plus this angle. |
| `buzz_dodge_roll_angle` | float deg | 0 | Copied to the dodge, which applies it only in the `WAGGLE_RANDOM` style. The buzz does not use that style, so the value has no effect. |
| `buzz_dodge_interval_time` | float | 2.0 | Seconds between two waggle draws, and between two corkscrew roll flips. |
| `buzz_dodge_interval_time_variance_percent` | float | 0 | Fraction 0..1: each interval is shortened by a random part of up to this fraction. |

### 1.4 `[BuzzPassByBlock]`

Source: [L318](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L318), defaults [Personality.cpp:120](../../src/Game/Common/AI/Personality.cpp#L120).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `buzz_pass_by_style_weight` | weight key | all 0 | Relative weights of `BREAK_AWAY` (a `SIDEWAYS` break away from the target), `STRAIGHT_BY` (fly on at full throttle, rolling at `buzz_pass_by_roll_throttle`) and `ENGINE_KILL` (engine off, turn to face the target), drawn each time the buzz engages. All 0 gives `BREAK_AWAY`. |
| `buzz_distance_to_pass_by` | float | 100 | Gap in metres to the target at which the head-toward run ends and the pass-by starts. |
| `buzz_pass_by_time` | float | 3.0 | Seconds of the pass-by. Then the buzz ends and its next run starts with the head-away stage. |
| `buzz_break_direction_weight` | weight key | all 0 | `BREAK_AWAY`: relative weights of `RIGHT`, `LEFT`, `UP`, `DOWN`. The break heading is the ship's heading turned 120 degrees to the drawn side. |
| `buzz_break_direction_cone_angle` | float | 0 | Stored as written, **no degree conversion**. No code uses it. |
| `buzz_break_turn_throttle` | float | 1.0 | `BREAK_AWAY`: scale 0..1 of the turn command towards the break heading. |
| `buzz_pass_by_roll_throttle` | float | 0 | `STRAIGHT_BY`: roll throttle (axis throttle about the ship's z axis). |
| `buzz_drop_bomb_on_pass_by` | trueFalse | false | When true, every mine dropper of the ship drops one mine when the pass-by starts (`SystemManagerGunGroupManager::DropAllMines`). |

### 1.5 `[TrailBlock]`, `[StrafeBlock]`, `[EngineKillBlock]`, `[RepairBlock]`

| Section | Key | Type | Default | Source / meaning |
|---|---|---|---|---|
| `[TrailBlock]` | `trail_lock_cone_angle` | float deg | 30 | [L376](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L376), [defaults](../../src/Game/Common/AI/Personality.cpp#L140). Half-angle of the cone ahead of an NPC that trails its target: the target counts as locked while inside it, and when a locked target leaves it the ship flies the trail break (`CTrailBehavior::OnUpdate`). |
| | `trail_break_time` | float | 2.5 | Seconds of the trail break: full throttle straight ahead, rolling at `trail_break_roll_throttle`. |
| | `trail_min_no_lock_time` | float | 4.0 | Seconds after a trail break, with the target still outside the lock cone, until the ship gives one tick of roll at `trail_break_roll_throttle`. |
| | `trail_break_roll_throttle` | float | 0 | Roll throttle of the trail break and of the `trail_min_no_lock_time` roll. |
| | `trail_break_afterburner` | trueFalse | false | When true, the trail break uses the afterburner. |
| | `trail_max_turn_throttle` | float | 1.0 | Turn throttle 0..1 with which the trailing ship keeps its nose on the target. |
| | `trail_distance` | float | 150 | Metres between the target's radius and the point behind the target that an NPC trails. A player's trail uses the distance of the trail order instead. |
| `[StrafeBlock]` | `strafe_run_away_distance` | float | 150 | [L403](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L403), [defaults](../../src/Game/Common/AI/Personality.cpp#L154). Metres: after an attack run the ship flies to a point this far away, roughly perpendicular to the target in the horizontal plane, and starts the next run once it faces away from the target and is farther than this distance plus the target's radius (`CStrafeBehavior`, which attacks targets other than fighters, freighters and gunboats that fly at 20 m/s or less). |
| | `strafe_attack_throttle` | float | 1.0 | Engine throttle 0..1 of the attack run while the target is within 22.5 degrees of the nose. |
| | `strafe_turn_throttle` | float | 1.0 | Engine throttle 0..1 of the attack run while the target is more than 22.5 degrees off the nose. Not a turn rate. |
| `[EngineKillBlock]` | `engine_kill_search_time` | float | 6.0 | [L422](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L422), [defaults](../../src/Game/Common/AI/Personality.cpp#L164). Seconds the engine-kill manoeuvre (`CFaceBehavior`) turns towards the target waiting for the lock, counted once any afterburner phase has ended. The lock counts when the target's nose points at this ship within 11.25 degrees, whatever this ship's own heading. Without the lock in that time the manoeuvre aborts. |
| | `engine_kill_face_time` | float | 3.0 | Seconds the ship keeps facing the target after the lock. Then the manoeuvre ends. |
| | `engine_kill_use_afterburner` | trueFalse | false | Stored as float 1.0 / 0.0. When true, the manoeuvre burns the afterburner while the target is more than 90 degrees off the nose, for at most `engine_kill_afterburner_time`. |
| | `engine_kill_afterburner_time` | float | 0.5 | Seconds of afterburner per engine-kill manoeuvre. |
| | `engine_kill_max_target_distance` | float | 700 | Metres: the engine-kill becomes ready for the closest hostile fighter or freighter within this range while the ship flies faster than 50 m/s. After the lock it ends when the gap to the target exceeds this value. |
| `[RepairBlock]` | `use_shield_repair_pre_delay` | float | 2.0 | [L448](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L448), [defaults](../../src/Game/Common/AI/Personality.cpp#L176). Seconds between the shield falling to `use_shield_repair_at_damage_percent` and the use of one shield battery from the cargo (`CPotionHelper::Update`, NPCs only). |
| | `use_shield_repair_post_delay` | float | 3.0 | Seconds after a shield battery before the threshold is tested again. |
| | `use_shield_repair_at_damage_percent` | float | 0.5 | Remaining shield fraction 0..1 at or below which the ship uses a shield battery. |
| | `use_hull_repair_pre_delay` | float | 1.0 | Seconds between the hull falling to `use_hull_repair_at_damage_percent` and the use of one repair kit from the cargo. |
| | `use_hull_repair_post_delay` | float | 1.0 | Seconds after a repair kit before the threshold is tested again. |
| | `use_hull_repair_at_damage_percent` | float | 0.5 | Remaining hull fraction 0..1 at or below which the ship uses a repair kit. |

### 1.6 `[GunBlock]`, `[MineBlock]`, `[MissileBlock]`

| Section | Key | Type | Default | Meaning / allowed values |
|---|---|---|---|---|
| `[GunBlock]` ([L465](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L465), [defaults](../../src/Game/Common/AI/Personality.cpp#L191)) | `gun_fire_interval_time` | float | 0 | Seconds between two shots of a forward gun inside a burst, times a factor drawn per gun from 1 +- `gun_fire_interval_variance_percent` when the personality is applied (`RandomizeSlotTiming`); 0 fires at every refire of the gun. |
| | `gun_fire_interval_variance_percent` | float | 0.5 | Fraction: spread of the forward-gun shot interval (factor 1 - value to 1 + value). |
| | `gun_fire_burst_interval_time` | float | 1.5 | Seconds a burst of a forward gun lasts, times a factor drawn per gun from 1 +- `gun_fire_burst_interval_variance_percent`. |
| | `gun_fire_burst_interval_variance_percent` | float | 0.1 | Fraction: spread of the forward-gun burst and pause lengths (factor 1 - value to 1 + value). |
| | `auto_turret_burst_interval_variance_percent` | float | 0.1 | Fraction: spread of the auto-turret burst and pause lengths (factor 1 - value to 1 + value). |
| | `gun_fire_no_burst_interval_time` | float | 0.1 | Seconds of the pause between two bursts of a forward gun. `[NPC] gun_burst_pauses = false` in `decomp_extended.ini` skips the pause. |
| | `gun_fire_accuracy_cone_angle` | float deg | 0 | Maximum aim error: the aim point is offset by this angle times r^power, r uniform 0..1 (`ComputeLeadFirePosition`). Forward guns draw a new aim point every `gun_target_point_switch_time`, auto turrets every shot. A player target slower than 3.2 m/s gets no error. |
| | `gun_fire_accuracy_power` | float | 1.0 | Exponent of the aim error against player ships. A higher value puts more shots near the aim point. |
| | `gun_fire_accuracy_power_npc` | float | 6.0 | Exponent of the aim error against non-player targets. |
| | `gun_target_point_switch_time` | float | 1.5 | Seconds the forward guns keep one aim point, held in the target's frame, before they draw a new one. |
| | `gun_range_threshold` | float | 1.0 | Factor on the longest gun range. The product, times a factor drawn from 1 +- `gun_range_threshold_variance_percent` when the personality is applied, is the distance within which the guns fire. Auto turrets pick targets within 1.2 times that distance. |
| | `gun_range_threshold_variance_percent` | float | 0.2 | Fraction: spread of the gun range factor (1 - value to 1 + value). |
| | `auto_turret_interval_time` | float | 0 | Seconds between two shots of an auto-turret gun inside a burst, times a factor 0.75 to 1.25 drawn per gun. |
| | `auto_turret_burst_interval_time` | float | 1.0 | Seconds a burst of an auto-turret gun lasts. |
| | `auto_turret_no_burst_interval_time` | float | 0 | Seconds of the pause between two bursts of an auto-turret gun. |
| | `fire_style` | string | `MULTIPLE` | `MULTIPLE` stores 0; **any other text stores 1** (`SINGLE` is the documented word). `MULTIPLE` fires every ready forward gun; `SINGLE` stops after the first ready gun in range (`UpdateGunFireState`). |
| `[MineBlock]` ([L521](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L521), [defaults](../../src/Game/Common/AI/Personality.cpp#L214)) | `mine_launch_interval` | float | 0 | Read and stored. No code uses it. Mine droppers use `missile_launch_interval_time`. |
| | `mine_launch_cone_angle` | float deg | 22.5 | Half-angle of the cone behind the ship: a hostile ship inside it, within `mine_launch_range`, faster than 10 m/s and on a heading within 18 degrees of this ship's, makes the ship drop mines while it flies faster than 20 m/s (`HasHostileInMineCone`). |
| | `mine_launch_range` | float | 400 | Metres: the length of that cone. |
| `[MissileBlock]` ([L540](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L540), [defaults](../../src/Game/Common/AI/Personality.cpp#L224)) | `missile_launch_range` | float | -1 | Metres from the launcher to the target within which missiles, torpedoes and cruise disruptors fire. The default -1 never fires. |
| | `missile_launch_allow_out_of_range` | trueFalse | false | Read and stored. No code uses it. |
| | `missile_launch_interval_time` | float | 5.0 | Seconds between two launches of one launcher, drawn per launcher: missiles times 1 +- `missile_launch_interval_variance_percent`, torpedoes and mine droppers times 0.8 to 1.2 (`RandomizeSlotTiming`). |
| | `missile_launch_interval_variance_percent` | float | 0.4 | Fraction: spread of the missile launch interval (factor 1 - value to 1 + value). |
| | `missile_launch_cone_angle` | float deg | 22.5 | Guided missiles and cruise disruptors fire while the launcher points at the target within this angle. Unguided missiles and torpedoes use 5.625 degrees instead. |
| | `anti_cruise_missile_min_distance` | float | 150 | Metres: a cruise disruptor fires at a target farther than this. |
| | `anti_cruise_missile_max_distance` | float | 2500 | Metres: a cruise disruptor fires at a target nearer than this. |
| | `anti_cruise_missile_pre_fire_delay` | float | 2.0 | Seconds the target must have been in cruise before a cruise disruptor fires. |
| | `anti_cruise_missile_interval_time` | float | 5.0 | Seconds between two launches of one cruise-disruptor launcher. |

### 1.7 Reaction and countermeasure blocks

Each `_percent` key of `[DamageReactionBlock]` and `[FormationBlock]` is a threshold on the ship's damage level, as a fraction of maximum shield plus maximum hull: the level adds the weapon damage the ship takes (guns, missiles, torpedoes, cruise disruptors, mines, explosions) and drops by half of maximum shield plus hull per second. A reaction stays active for its `_time` key's seconds, or 1 s without one, after the level exceeds the threshold ([`RefreshTimerThresholdsFromPersonality`](../../src/Game/Common/AI/SystemManagerTimerTable.cpp#L357)).

| Section | Key | Type | Default | Source / meaning |
|---|---|---|---|---|
| `[DamageReactionBlock]` | `evade_break_damage_trigger_percent` | float | 1.0 | [L580](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L580), [defaults](../../src/Game/Common/AI/Personality.cpp#L240). While active, the buzz and trail behaviours end. With the job's `force_attack_formation` set, the evade behaviour is also selected and skips to its break phase. |
| | `evade_dodge_more_damage_trigger_percent` | float | 0.2 | Once active during an evade, the dodge uses 3 times the cone and waggle axis angles (at most 90 degrees), half the interval (twice the interval when it is 1 s or less) and full turn and slide throttle for the rest of the dodge phase. |
| | `drop_mines_damage_trigger_percent` | float | 1.0 | While active, the mine droppers fire whenever their launcher is ready, without the mine cone and the launch interval. The ship must still fly faster than 20 m/s. |
| | `drop_mines_damage_trigger_time` | float | 1.0 | Seconds the drop-mines reaction stays active. |
| | `engine_kill_face_damage_trigger_percent` | float | 1.0 | While active, the behaviour selection runs again each tick until the engine-kill manoeuvre runs, and that manoeuvre is selected outright when its conditions hold. |
| | `engine_kill_face_damage_trigger_time` | float | 2.0 | Seconds the engine-kill reaction stays active. |
| | `roll_damage_trigger_percent` | float | 1.0 | While active, dodge manoeuvres replace their turn command with a full roll, and buzz, trail and formation steering face with world z as up vector. |
| | `roll_damage_trigger_time` | float | 1.0 | Seconds the roll reaction stays active. |
| | `afterburner_damage_trigger_percent` | float | 1.0 | While active, dodge manoeuvres fly at full throttle with the afterburner, the buzz starts its pass-by with the afterburner, and throttle matching (trail, follow) may use the afterburner. |
| | `afterburner_damage_trigger_time` | float | 1.5 | Seconds the afterburner reaction stays active. |
| | `brake_reverse_damage_trigger_percent` | float | 1.0 | While active (1 s), the evade flies a `REVERSE` break. |
| | `fire_guns_damage_trigger_percent` | float | 1.0 | While active, guns and auto turrets fire regardless of burst timing, and forward guns also fire out of range and off target. |
| | `fire_guns_damage_trigger_time` | float | 1.0 | Seconds the fire-guns reaction stays active. |
| | `fire_missiles_damage_trigger_percent` | float | 1.0 | While active, launchers fire without pointing at the target within the launch cone. |
| | `fire_missiles_damage_trigger_time` | float | 0.5 | Seconds the fire-missiles reaction stays active. |
| `[MissileReactionBlock]` | `evade_missile_distance` | float | 250 | [L624](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L624), [defaults](../../src/Game/Common/AI/Personality.cpp#L265). Metres: the nearest guided missile closing on the ship within this distance gives the estimated impact time (distance / closing speed) that the reaction times below and the `[FormationBlock]` missile keys compare with (`UpdateCandidateScan`). |
| | `evade_break_missile_reaction_time` | float | 0 | Seconds: at an estimated impact time at or below this, the evade behaviour is selected and dodges the missile in `BREAK` mode (tested first). |
| | `evade_slide_missile_reaction_time` | float | 0 | Seconds: the same in `SLIDE` mode (tested second). |
| | `evade_afterburn_missile_reaction_time` | float | 0 | Seconds: the same in `AFTERBURN` mode (tested third). |
| `[CountermeasureBlock]` | `countermeasure_active_time` | float | 1.0 | read inline in [L1147](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L1147), [defaults](../../src/Game/Common/AI/Personality.cpp#L276). Seconds at the start of each countermeasure cycle during which an NPC's countermeasure droppers are switched on (`CmDropperWatcher::Update`). |
| | `countermeasure_unactive_time` | float | 0 | Length in seconds of the whole cycle, not of the off part: the droppers are off from `countermeasure_active_time` to this time. A value at or below `countermeasure_active_time` keeps them on. |

### 1.8 `[FormationBlock]`

Source: [L637](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L637), defaults [Personality.cpp:285](../../src/Game/Common/AI/Personality.cpp#L285).

A follower whose `[JobBlock]` sets `force_attack_formation` holds formation, and its evade, buzz, trail, strafe and engine-kill behaviours stay inactive, while its force-attack state is set and the force-attack cycle is in its active part ([`FollowerDirectiveGateA`](../../src/Game/Common/AI/SystemManagerFormationLeader.cpp#L721)). The force-attack state starts as the job's `force_attack_formation`. A **break-apart** clears it on every follower of the ship's formation leader and sets it again after the given delay. A delay of 0 or less leaves it cleared ([`NotifyLeaderBreakApart`](../../src/Game/Common/AI/SystemManagerFormationLeader.cpp#L773)). A **regroup** sets it on those followers at once.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `force_attack_formation_active_time` | float | 1.0 | Seconds of each force-attack cycle in which the follower holds formation. |
| `force_attack_formation_unactive_time` | float | 0 | Seconds of each force-attack cycle in which the follower's combat behaviours may run. The cycle lasts the sum of both times. |
| `break_formation_damage_trigger_percent` | float | 1.0 | Damage-level threshold (see 1.7). While active, a follower with the force-attack state set leaves formation and flies `formation_exit_mode`. |
| `break_formation_damage_trigger_time` | float | 4.0 | Seconds the break-formation reaction stays active. Also the delay of the break-apart that `break_apart_formation_damage_trigger_percent` sends. |
| `break_apart_formation_damage_trigger_percent` | float | 1.0 | Damage-level threshold. Each activation sends one break-apart with the delay `break_formation_damage_trigger_time`. |
| `break_apart_formation_damage_trigger_time` | float | 4.0 | Seconds the break-apart reaction stays active. |
| `break_formation_missile_reaction_time` | float | 0 | Seconds: at an estimated missile impact time (see `evade_missile_distance`) at or below this, a follower with the force-attack state set leaves formation. |
| `break_apart_formation_missile_reaction_time` | float | 4.0 | Seconds: at an estimated missile impact time at or below this, the ship sends one break-apart whose delay is this same value. |
| `break_apart_formation_on_buzz_head_toward` | trueFalse | false | When true, the start of a buzz head-toward run sends a break-apart. |
| `break_formation_on_buzz_head_toward_time` | float | 4.0 | Delay in seconds of that break-apart. |
| `regroup_formation_on_buzz_head_toward` | trueFalse | false | When true, the start of a buzz head-toward run sends a regroup. |
| `break_apart_formation_on_buzz_pass_by` | trueFalse | false | When true, the start of a buzz pass-by sends a break-apart. |
| `break_formation_on_buzz_pass_by_time` | float | 4.0 | Delay in seconds of that break-apart. |
| `regroup_formation_on_buzz_pass_by` | trueFalse | false | When true, the start of a buzz pass-by sends a regroup. |
| `break_apart_formation_on_evade_dodge` | trueFalse | false | When true, the start of the evade's dodge phase sends a break-apart. |
| `break_formation_on_evade_dodge_time` | float | 4.0 | Delay in seconds of that break-apart. |
| `regroup_formation_on_evade_dodge` | trueFalse | false | When true, the start of the evade's dodge phase sends a regroup. |
| `break_apart_formation_on_evade_break` | trueFalse | false | When true, the start of the evade's break phase sends a break-apart. |
| `break_formation_on_evade_break_time` | float | 4.0 | Delay in seconds of that break-apart. |
| `regroup_formation_on_evade_break` | trueFalse | false | When true, the start of the evade's break phase sends a regroup. |
| `formation_exit_mode` | string | `NOTHING` | `BREAK_AWAY_FROM_CENTER` (0), `BREAK_AWAY_FROM_CENTER_AFTERBURNER` (1), `BRAKE_REVERSE` (2), `OUTRUN` (3), `NOTHING` (5). Any other text leaves the default. The manoeuvre a follower flies after it leaves formation (`CBaseFollowerBehavior::UpdateFormationExit`): turn away from the leader and fly on (1 adds the afterburner), full reverse throttle, or an `OUTRUN` break. |
| `formation_exit_top_turn_break_away_throttle` | float | 1.0 | Turn throttle 0..1 of the `BREAK_AWAY_FROM_CENTER` exits. |
| `formation_exit_roll_outrun_throttle` | float | 0 | Roll throttle of the `OUTRUN` exit. |
| `formation_exit_max_time` | float | 0 | Seconds after leaving formation during which the follower flies the exit manoeuvre. The default 0 skips it. |
| `leader_makes_me_tougher` | trueFalse | false | When true, a non-player follower uses its formation leader's `[GunBlock]`, `[MineBlock]`, `[MissileBlock]` and `[RepairBlock]` values while the leader lives. Once the leader is gone it returns to its own values and the flag is cleared. |

### 1.9 `[JobBlock]`

Source: [L780](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L780), defaults [Personality.cpp:320](../../src/Game/Common/AI/Personality.cpp#L320).

A "toughness word" is `EASIEST` (0), `EASY` (1), `EQUAL` (2), `HARD` (3) or `HARDEST` (4); any other text reads as `EQUAL` (2). Ship class words are `FIGHTER`, `FREIGHTER`, `TRANSPORT`, `GUNBOAT`, `CRUISER`, `CAPITAL`, `TRADELANE`, `JUMPGATE`, `WEAPONS_PLATFORM`, `DESTROYABLE_DEPOT`, `SOLAR`, `ANYTHING` (table in the source at [PilotPersonalities.cpp:76](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L76)).

Where a toughness word sets a threshold, `EASIEST` to `HARDEST` select 0.15, 0.35, 0.65, 0.85 and 1.0, compared with the **hostile share**: the toughness of the hostile ships, stations and satellites in the ship's target list divided by that plus the toughness of the ship and its friendly entries ([`GetHostilePowerRatio`](../../src/Game/Common/AI/TargetManager.cpp#L416)).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `loot_preference` | string | none (0) | Substring tests on the whole text: contains `LT_ALL` -> 7; else contains `LT_NONE` -> 0; else the OR of `LT_COMMODITIES` (1), `LT_EQUIPMENT` (2), `LT_POTIONS` (4). |
| `loot_flee_threshold` | toughness word | EQUAL (2) | When a patrol scans the NPC's contraband and the hostile share is at or above the threshold, the NPC jettisons the cargo. Below it, the scan turns hostile (`CTargetManager::GetScanResponse`). |
| `flee_scene_threat_style` | toughness word | HARD (3) | The ship flees while the hostile share is above the threshold (`CFleeBehavior::OnEvaluateReadiness`). |
| `flee_when_hull_damaged_percent` | float | 0 | Fraction 0..1: the ship flees when (hull + shield) / (maximum hull + maximum shield) is below this value. |
| `flee_when_leader_flees_style` | trueFalse | true | When true, the ship flees while its formation or follow leader flees. |
| `flee_no_weapons_style` | trueFalse | true | When true, the ship flees when it has no gun, missile or torpedo launcher that is neither destroyed nor disabled. |
| `scene_toughness_threshold` | toughness word | EQUAL (2) | While the hostile share is above the threshold, the ship picks no target (`CTargetManager::IsAggressionAboveThreshold`). |
| `target_toughness_preference` | toughness word | EQUAL (2) | Read and stored. No code uses it. |
| `wait_for_leader_target` | trueFalse | false | When true, a follower picks no target while its leader has none. |
| `maximum_leader_target_distance` | float | 5000 | Metres: a follower skips targets farther than this from its leader. |
| `combat_drift_distance` | - | - | Recognised, value discarded. |
| `attack_order` | list of ship class words | one record `ANYTHING`, range 5000, all weapon types | Separators: space, comma, tab. Replaces the default list. Each known word adds a record with range 5000 and all weapon types. The word `ANYTHING` adds **two** records (as in the original). Unknown words are skipped. |
| `attack_preference` | repeated: class word, range, weapons | see `attack_order` | Value 0 ship class word, value 1 float range, value 2 text containing any of `GUNS` (1), `GUIDED` (2), `UNGUIDED` (4), `TORPEDO` (8), tested on the upper-cased text. `UNGUIDED` also contains `GUIDED`, so it sets both bits 2 and 4. The n-th occurrence fills record n; at most 12 records. An unknown class word leaves that record as it was; the list is always terminated after the record just processed. |
| `attack_subtarget_order` | list of words | `ANYTHING` | Separators space, comma, tab. Words: `ANYTHING` (6), `GUNS` (0), `TURRETS` (1), `LAUNCHERS` (2), `TOWERS` (3), `ENGINES` (4), `HULL` (5); unknown words are skipped. The list is not length-checked. |
| `field_targeting` | string | `ALWAYS` (3) | `NEVER` (0), `LOW_DENSITY` (1), `HIGH_DENSITY` (2), `ALWAYS` (3); any other text -> 1. |
| `force_attack_formation` | trueFalse | false | An explicit value overrides the pilot's setting. Omitting the key preserves it. |
| `allow_player_targeting` | trueFalse | true | When false, the ship does not pick a player ship as target. |

### 1.10 `[Pilot]`

Source: [L888](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L888).

A pilot needs a `nickname`. The loader keeps the first pilot with each `CreateID(nickname)`.

| Key | Type | Meaning |
|---|---|---|
| `nickname` | id | Pilot id; the key other tables use (`pilot` in NPC ship archetypes, mission and random-encounter files, solar NPC objects). |
| `inherit` | id | Put this before any overrides. [`LoadPilot`](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L923) copies each non-empty block reference from an already loaded parent, including `job_id`. A parent defined after the pilot supplies no references. |
| `evade_dodge_id`, `evade_break_id`, `buzz_head_toward_id`, `buzz_pass_by_id`, `trail_id`, `strafe_id`, `engine_kill_id`, `repair_id`, `gun_id`, `mine_id`, `missile_id`, `damage_reaction_id`, `missile_reaction_id`, `countermeasure_id`, `formation_id`, `job_id` | id | Nickname of the block of that kind. A reference to a block that does not exist is ignored when the personality is built (the default block stays). |

[`GetPilotPersonality`](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L1232) replaces the corresponding defaults for each block it finds. If the pilot has a `job_id` after loading, the game [looks up the parent again](../../src/Game/Content/NPCs/PilotPersonalities.cpp#L1346) and applies the parent's job before the pilot's own job.

---

## 2. Formations: `missions\formations.ini`

[`LoadFormation`](../../src/Game/Content/Encounters/Formations.cpp#L113) keeps the first `[Formation]` for each `CreateID(nickname)`. A formation without a `nickname` gets ID 0.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Formation id, referenced by `formation` in encounter files and random-encounter sections. |
| `pos` | 3 floats (x, y, z) | none | One ship slot. Repeat the key once per slot; slots keep file order and index. |
| `pl_pos` | 3 floats (x, y, z) | none | A slot reserved for the player. Shares the slot list with `pos` (the order of the two keys fixes the slot indices). |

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

A zone selects a spawn with [`encounter = id, level, chance`](systems-and-bases.md#34-zone-sections-systemzoneenumeratorcpp-and-zonepopulationcpp). In the system file, the second line of [`[EncounterParameters]`](systems-and-bases.md#31-encounterparameters) gives the path relative to the data folder. [EncounterParameters](../../src/Game/Content/Encounters/EncounterParameters.cpp#L312) parses the file once per entry.

Include at least one `[EncounterFormation]` section. Without one, the original and the decomp index an empty array, which is undefined behaviour.

### 3.1 `[EncounterFormation]`

Define one section per possible formation. The [parser](../../src/Game/Content/Encounters/EncounterParameters.cpp#L82) processes ships in order. Place `make_class` and `pilot_job` after the ship they modify. See [formation defaults](../../src/Game/Content/Encounters/EncounterParameters.cpp#L61).

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `ship_by_class` | int min, int max, id class, [int offset] | - | Adds a ship line that is filled from a class of NPC ships. Value 0 minimum count, value 1 maximum count (both read unconditionally, a missing one is 0), value 2 class id: either the nickname of a `[ShipClass]` in `missions\shipclasses.ini` (an NPC ship archetype fits if one of that class's `member` ids is in its `npc_class` list) or directly an `npc_class` word of an archetype (or a mission property of its ship in `shiparch.ini`); see [random-missions.md](random-missions.md), value 3 optional difficulty offset (0 if absent). When the encounter is bound to a zone with level L the class `diff<N>` is added to the line, with `N = max(1, L + offset)`; an archetype fits a line only if it satisfies **every** class of the line, so archetypes are expected to carry the matching `diff<N>` word in their `npc_class`. |
| `ship_by_npc_arch` | int min, int max, id arch | - | Adds a ship line that names one `[NPCShipArch]` nickname directly (section 6). |
| `make_class` | list of ids | - | All values are added (duplicates ignored) to the last ship line's extra class list (accepted as additional classes of the line). Ignored if no ship line precedes. |
| `pilot` | - | - | Recognised and ignored. |
| `pilot_job` | id | empty | Job (a `[JobBlock]` nickname) for the last ship line; ignored if no ship line precedes. |
| `formation` | id | empty | Formation from `formations.ini`. Taken only while neither `formation` nor `formation_by_class` has been set (first one wins). |
| `formation_by_class` | id | empty | Same rule, mutually exclusive with `formation`. |
| `behavior` | string | 0 | Exact (case-sensitive) words: `nothing` (1), `trade` (2), `patrol_path` (3), `wander` (4), `goto_guide` (5), `dock_guide` (6), `patrol_guide` (7). Any other non-empty text -> 1; absent -> 0. Parser: [Guides.cpp:111](../../src/Game/Content/Guides/Guides.cpp#L111). |
| `arrival` | list of words | all places allowed | Resets the arrival mask to "none", then each word sets a place: `all`, `tradelane`, `object_all`, `object_docking_ring`, `object_capital`, `object_jump_gate`, `object_station`, `cruise`, `buzz`. A leading `-` makes that word clear instead of set (so it only matters after `all` or `object_all`). Unknown words are ignored; words are cut at 49 characters. |
| `longevity` | int | 24 | |
| `allow_simultaneous_creation` | string | `true` | Exact lower-case `yes`/`true` -> true, `no`/`false` -> false, other text leaves the default. |
| `zone_creation_distance` | int | 1500 | Stored as a double. |
| `times_to_create` | `infinite` or int | infinite (-1) | Exact `infinite`, otherwise `atoi`. |
| `feeling_to_formation` | string, int | mask 7, value -1 | Value 0: `friendly` (mask 1), `hostile` (4), `same` (8), `any` (7); other text leaves the mask. Value 1: int feeling value. Only the first occurrence is evaluated; after it, the other `feeling_*` keys are ignored. |
| `feeling_to_local`, `feeling_to_group`, `explicit_group` | - | - | Recognised (until `feeling_to_formation` has been read) but only reset the feeling value to -1; their values are not used. |

`group_reroll_frequency` (`synch`, `every`, `once`) exists in the parser, but the only call site never passes that key, so the branch is unreachable and the reroll mode stays `every`.

### 3.2 `[Creation]`

Parser: [EncounterParameters.cpp:443](../../src/Game/Content/Encounters/EncounterParameters.cpp#L443).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `permutation` | string, int weight, [int reroll interval] | see below | Repeatable. Value 0 is a list of formation indices (0-based position of the `[EncounterFormation]` section in the file) separated by blanks or `+`; a `*` after an index marks that formation as starred (created whenever the zone refreshes). Example `0 + 1* + 2`. Value 1 is the selection weight, read as an **int**. Value 2 (optional int) sets the encounter's reroll interval; the last one given wins. Any character other than blank, `+`, digit or `*` starts a new number (not validated). |

If the file has no `permutation` key, one permutation containing every formation (indices 0..n-1, none starred) with weight 1 is created.

---

## 4. Random encounters

A random encounter is a scripted ambush. `CRandEncPopulator` decides from the controller messages when the ambush spawns, and `CRandEncParams` holds the formations and spawn values. [Missions](missions.md) store the settings in `[MsnRandEnc]` and saves use `[RandomEncounter]`.

The mission loader reads `nickname` and `encounter_type`. The type selects either a [trade lane ambush](../../src/Game/Content/Encounters/RandomEncounters.cpp#L1208) (`TL_Attack`, case-insensitive) or an [open-space ambush](../../src/Game/Content/Encounters/RandomEncounters.cpp#L1444) (`SP_Attack`). Unknown types leave the previous objects unchanged.

The populator rereads the section into the parameter object, then restores the reader position so the mission loader can continue. The same objects write these keys to the save file.

### 4.1 Keys shared by `TL_Attack` and `SP_Attack`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `target_ship_name` | string | empty | Mission-object name of the ship the encounter targets (at most 47 characters). Empty means the player's ship. |
| `attacker_rep_name` | string | -1 | Reputation group nickname of the attackers. |
| `attacker_rep` | int | -1 | Same as a raw group id (saved games). The last of the two keys wins. |
| `pilot` | id | none | Pilot personality nickname for the attackers (section 1). |
| `pilot_id` | int | none | Same as a raw id. |
| `label` | id | none | Repeatable; each value is hashed and added to the label list of the created ships. |
| `formation` | id nickname, float, int, int, then pairs (class id, float) | - | Repeatable. Value 0 is both the entry's nickname and the `formations.ini` formation. Value 1 float formation weight. Values 2 and 3 are the minimum and maximum ship count. From value 4 on, pairs `ship class id, weight`; a class that is unknown or empty is skipped. In `TL_Attack`, a pair whose weight is missing is also skipped. |
| `orientation` | float deg, [float] | 90 deg, 2500 | Value 0 spawn angle in degrees, optional value 1 spawn distance. |
| `radius` | float | 7 | Clearance radius for the spawn point (truncated to int); 0 or less skips the check. |
| `num_forms` | int min, int max | 0, 0 | Number of formations to create; the count for this activation is drawn immediately with `rand()` between min and max inclusive. |

### 4.2 `TL_Attack` only (trade lane ambush)

Source: [RandomEncounters.cpp:1208](../../src/Game/Content/Encounters/RandomEncounters.cpp#L1208).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `target_tradelane_name` | string | 0 | Nickname of the ring object to attack. |
| `target_tradelane` | int | 0 | Same as a raw object id. |
| `tl_attack_chance` | int | 20 | Percent chance; sets both the working value and the value restored on `reset`. |
| `tl_attack_chance_read_in` | int | 20 | Sets only the restore value. |
| `saved_formation` | int id, float, int, int, pairs | - | Like `formation`, but value 0 is a raw numeric id (used by saved games). |

### 4.3 `SP_Attack` only (open-space ambush)

Source: [RandomEncounters.cpp:1444](../../src/Game/Content/Encounters/RandomEncounters.cpp#L1444).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `activation_type` | string, then floats | `time`, 180 to 300 s | Only the first accepted line counts. `location, x, y, z, range`: triggers when the target is within that range (the range is stored squared, as int; default 2500). `time, minSeconds, maxSeconds`: value 1 is the lower and value 2 the upper bound; the trigger time is picked with `rand()` between the two truncated values. Other words are ignored. Without the key, the first activation check behaves as `time` with bounds 180 and 300 seconds. |
| `formation_position` | 3 floats | none | Repeatable fixed position (weight 1.0) for the formation. |
| `arrival_obj` | int or string | 0 | If `atoi` of the text is non-zero the number is used as an object id, otherwise the text is a nickname. Dock target for the spawned ships. |

### 4.4 `RandomMissions\KillableSolars.ini` and `VignetteCriticalLoot.ini`

The `[KillableSolar]` and `[critical_loot]` tables loaded by the random-mission generator (`RandomMissionLoot.cpp`) are documented in full in [random-missions.md](random-missions.md).

---

## 5. Factions

### 5.1 `missions\faction_prop.ini` - `[FactionProps]`

Source: [FactionProps.cpp:746](../../src/Game/Content/NPCs/FactionProps.cpp#L746).

Use one section per faction and set `affiliation` in each. If you omit it, the section reuses the previous faction ID (initially 0). Only the first section for each faction populates the property and name tables. See [FactionProps.cpp:232](../../src/Game/Content/NPCs/FactionProps.cpp#L232) for defaults.

| Key | Type | Default | Meaning / allowed values |
|---|---|---|---|
| `affiliation` | string | group 0 | Reputation group nickname of the faction. Also fetches the group's short name for the name tables. Not validated against the groups. |
| `scan_announce` | bool | true | |
| `scan_chance` | float | 1.0 | |
| `scan_for_cargo` | string good nickname, int level | - | Repeatable. Value 0 is a good (hashed to an archetype id), value 1 is `0`, `1` or `2` (anything else is stored as 0). An identical pair is not added twice. |
| `formation` | id, id | - | Repeatable map entry `CreateID(value 0) -> CreateID(value 1)`; a repeated key keeps its first value. |
| `npc_ship` | id | - | Repeatable; an `[NPCShipArch]` nickname (section 6) the faction may fly. |
| `msg_id_prefix` | string | empty | Name of the faction's voice lines. NPC messages that name the faction play the line with this name, and the short form appends `_short` (`[Comm] short_faction_suffix`). |
| `mc_costume` | string | 0 | Costume nickname for the faction's bar characters (`GetCostumeID`). |
| `space_costume` | string head, string body, accessories... | - | Repeatable. Value 0 head body part, value 1 body part, values 2.. accessory nicknames. |
| `voice` | string | - | Repeatable voice nickname (`GetVoiceID`). |
| `jump_preference` | string | any (0) | Exact `jumpgate` (1) or `jumphole` (2); any other text -> any. |
| `assassinate_target` | id | - | Repeatable. |
| `Legality` | string | unset | `lawful` or `unlawful`; sets the faction's legality name ids. |
| `nickname_plurality` | string | `singular` | `singular` or `plural`; other text leaves the default. |
| `firstname_male`, `firstname_female`, `lastname`, `formation_desig`, `large_ship_names` | int first, [int last] | empty | Repeatable ranges of consecutive resource ids; a missing second value repeats the first. Each key keeps its own list; the counts add up. |
| `firstname` | - | - | Recognised and ignored. |
| `large_ship_desig` | int | 0 | |
| `rank_desig` | 5 ints | 0 | Values 0–2 are the designation ids for three rank bands, values 3 and 4 the two rank thresholds (rank below threshold 3 uses designation 0, below threshold 4 designation 1, otherwise designation 2). |

### 5.2 `equipment\commodities_per_faction.ini` - `[FactionGood]`

Source: [FactionProps.cpp:921](../../src/Game/Content/NPCs/FactionProps.cpp#L921).

| Key | Type | Meaning |
|---|---|---|
| `faction` | string | Reputation group nickname. Selects the faction whose list is extended. A faction without a `[FactionProps]` entry makes the following `MarketGood` lines fault (no null check, as in the original). |
| `MarketGood` | string | Repeatable; good nickname (`GetGoodID`) appended to the faction's list. `faction` must precede it in the same section. |

### 5.3 `missions\empathy.ini` - `[RepChangeEffects]`

Source: [FactionProps.cpp:955](../../src/Game/Content/NPCs/FactionProps.cpp#L955).

`LoadContentGameTables` supplies the path. A missing file leaves the table empty. The loader keeps the first section for each `group` and sorts its empathy rates from lowest to highest.

| Key | Type | Meaning |
|---|---|---|
| `group` | string | Reputation group nickname the effects apply to. A section without it is stored under group -1. |
| `empathy_rate` | string group, float rate | Repeatable. When the player's reputation with `group` changes by D, the reputation with the named group changes by `D * rate`. |
| `event` | string, float | Per-event rate. Value 0 (exact words, case-insensitive): `object_destruction`, `random_mission_success`, `random_mission_failure`, `random_mission_abortion`; other words are ignored. Value 1 the rate. |

---

## 6. NPC ships and characters

### 6.1 `missions\npcships.ini`, `missions\npcships_test.ini` and per-mission files - `[NPCShipArch]`

Source: [NpcArchetypes.cpp:41](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L41).

`npcships_test.ini` is read right after `npcships.ini` into the same table. A mission file can name a private file with `npc_ship_file` ([missions.md](missions.md)); it is parsed by the same function into the mission's own table. Entries are stored under `CreateID(nickname)`; the first definition of a nickname wins.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Archetype id (referenced by `ship_by_npc_arch`, `npc_ship`, `npc_ship_arch`). |
| `ship_archetype` | string | 0 | Ship nickname (`GetShipID`, see [archetypes-ships-solars-asteroids.md](archetypes-ships-solars-asteroids.md)). |
| `pilot` | id | empty | Pilot personality nickname (section 1). |
| `loadout` | string | 0 | Loadout nickname (`GetLoadoutID`). |
| `state_graph` | string | -1 | Name of a leader state graph in `AI\state_graph.db` (compared case-insensitively); unknown names give -1. |
| `npc_class` | list of ids | empty | All values are added (duplicates ignored). A `ship_by_class` line (section 3.1) fits this archetype when its class, or one member of the `[ShipClass]` it names, is in this list. |
| `level` | string | 0 | Leading non-digit characters are skipped, then `atoi`; so `d5` reads as 5. |

### 6.2 `missions\specific_npc.ini` - `[NPC]`

Source: [NpcArchetypes.cpp:160](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L160).

The [story launcher](../../src/Game/Content/Missions/StoryLauncher.cpp#L33) keeps the first record for each `CreateID(nickname)`, even if a body part, voice or individual name is missing. Base [`GF_NPC` records](systems-and-bases.md#5-missionsmbasesini) accept the same keys.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Record id. |
| `base_appr` | string | none | Costume nickname (`GetCostumeID`); if it resolves, the whole appearance is copied from it. Later `head`/`body`/... lines overwrite single parts. |
| `head` | string | 0 | Head model. |
| `body` | string | 0 | Body model. |
| `lefthand`, `righthand` | string | 0 | Left and right hand models. |
| `accessory` | string | - | Repeatable accessory nickname; the count grows per line. |
| `voice` | string | 0 | Voice nickname (`GetVoiceID`). |
| `individual_name` | int | 0 | Resource id of the character's name. |
| `affiliation` | string | -1 | Reputation group nickname. |

### 6.3 `[NPC]` blocks of mission files

Source: [NpcArchetypes.cpp:367](../../src/Game/Content/NPCs/NpcArchetypes.cpp#L367).

Mission files ([missions.md](missions.md)) declare actors with `[NPC]`; `LoadMsnNpc` reads these keys. The caller ignores the return value and stores unnamed records under ID 0. For each ID, the first definition wins.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Required. |
| `space_costume` | string head, string body, accessories... | 0 | As in `[FactionProps]`. |
| `voice` | string | 0 | Voice nickname (cut at 79 characters). |
| `npc_ship_arch` | id | empty | `[NPCShipArch]` nickname. |
| `affiliation` | string | -1 | Reputation group nickname. |
| `individual_name` | int | 0 | Resource id. |

### 6.4 Solar NPCs

The `[Object]` sections of system files can turn a solar object into an NPC with the keys `base`, `reputation`, `pilot`, `behavior` and `msg_id_prefix`; they are read by `ParseSolarNpcKey` ([SolarNpc.cpp:21](../../src/Game/Content/NPCs/SolarNpc.cpp#L21)) and are documented in [systems-and-bases.md](systems-and-bases.md#33-object-sections-solar-npc-keys).

---

## 7. Loot: `missions\lootprops.ini`

[`LoadLootProps`](../../src/Game/Content/Bases/LootProps.cpp#L39) reads `[mLootProps]` sections first. [`LoadPhantomLoot`](../../src/Game/Content/Bases/LootProps.cpp#L77) then reads `[PhantomLoot]` sections. Each list preserves file order and returns the first matching ID.

### 7.1 `[mLootProps]`

Describes how many units of a good drop from a destroyed NPC. A good without its own section uses the `default_commodity` or `default_equipment` section. When that section is missing, the good does not drop and the loot generator logs an error once ([SpaceSupport.cpp:404](../../src/Game/Content/SpaceSupport/SpaceSupport.cpp#L404)).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Good nickname (matched against the good of the dropped cargo). |
| `drop_properties` | float, int, int, int, int, int | 0 for all | Six positional values. Value 0 is a drop chance in percent (stored divided by 100). Values 1–5 are integers consumed by the loot generator ([SpaceSupport.cpp:426](../../src/Game/Content/SpaceSupport/SpaceSupport.cpp#L426)): value 1 a minimum worth (sum of the players' worth) below which nothing drops, value 2 the divisor applied to the excess worth (0 keeps the item count), value 3 a base amount added to the scaled amount, value 4 a cap on that sum (which is also limited by the carried item count), value 5 a cap on the final count after the chance has been applied (fields `MinWorth`, `WorthPerUnit`, `BonusCount`, `MaxCandidates`, `MaxDrops`). |

### 7.2 `[PhantomLoot]`

Extra loot added to ships whose reputation rank falls in a range (see the same function in `SpaceSupport.cpp`).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | ID of the dropped item (used as the archetype id). |
| `toughness_range` | int, int | 0, 0 | Inclusive range of the ship's reputation rank that qualifies; a maximum of `-1` means no upper limit. |
| `percent_chance` | float | 0 | Chance in percent (stored divided by 100). |
| `num_to_drop` | int, int | 0, 0 | Minimum and maximum count (`min + rand() * (max - min + 1) / 32768`). |
