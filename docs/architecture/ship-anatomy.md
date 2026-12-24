---
title: Ship archetype, model, collision hull and equipment of the Liberty Defender
summary: How Common.dll, the server and the client build a ship from its shiparch.ini archetype, .cmp model, .sur collision hull and loadout, with the Liberty Defender's values for hardpoints, equipment, collision groups, part separation, physics and damage, and how the decomp handles incomplete ship data.
cover: media/ship-anatomy/cover.svg
schematic: media/ship-anatomy/schematic.svg
tags: [Ships, Equipment, Physics]
audience:
  - modders
  - contributors
symbols:
  - Archetype::CShipArchetype
  - Archetype::CCliShipArchetype
  - CShip
  - CEqObj
  - ArchGroup
  - CAttachedEquip
  - PhyArch::LoadSurfaces
  - PhySys::BuildIVPReal
  - CSrvShip
  - CClientShipGameobj
depends_on: []
pipeline_test: false
---

## Scope

This guide documents how the ship code builds a [[CShip]] from four sources of data and how hardpoints, equipment, collision groups, physics and damage use that data. The example is the Liberty Defender (`li_elite`).

| Data | Read by | Section |
|---|---|---|
| `[Ship]` in `DATA/SHIPS/shiparch.ini` | [[Archetype::CShipArchetype::Read]], on the client also [[Archetype::CCliShipArchetype::Read]] | [Archetype readers](#/guide/ship-anatomy?section=ship-archetype-readers) |
| Model `li_elite.cmp`: parts, levels of detail, hardpoints | [[Archetype::CRootArchetype::Load]] | [Model parts](#/guide/ship-anatomy?section=model-parts-and-levels-of-detail), [Hardpoints](#/guide/ship-anatomy?section=hardpoints) |
| Loadout from `loadouts.ini`, a ship good or a save | [[CEqObj::AddEquippedItem]] | [Equipment](#/guide/ship-anatomy?section=internal-and-external-equipment) |
| Collision hull `li_elite.sur` | [[PhyArch::LoadSurfaces]], [[PhySys::BuildIVPReal]] | [Collision hull](#/guide/ship-anatomy?section=collision-hull) |
| `[CollisionGroup]` in `shiparch.ini` | [[ArchGroup]], [[CSrvEqObj::DamageGroup]] | [Collision groups](#/guide/ship-anatomy?section=detachable-collision-groups) |

The guide shows which key controls each property, which side reads it, and which entries must agree: `hp_type` and the `.sur` hardpoint list, `[CollisionGroup] obj` and the model parts, and the physics values on server and clients.

The values are those of the Navy loadout `li_n_li_elite_loadout01` unless a sentence names the dealer package `le_package`. Both use the `li_elite` hull and leave `HpWeapon05` empty.

Differences from the original:

- `[Graphics] lod_range_scale` in `decomp_extended.ini` (default 15) multiplies the level-of-detail distances ([deviations](../deviations.md)).
- `[Log] warn_internal_on_hardpoint` logs loadout lines that put internal equipment on a hardpoint.
- Incomplete ship data is logged and left out where the original can crash, including [CA-014](../retail_bugs_fixed.md#ca-014) and [CB-006](../retail_bugs_fixed.md#cb-006) ([list](#/guide/ship-anatomy?section=missing-ship-parts-and-invalid-equipment)).

## Ship archetype readers

[[Archetype::LoadShips]] creates an [[Archetype::CShipArchetype]] for each `[Ship]` in `DATA/SHIPS/shiparch.ini` and passes each key to the first reader that accepts it: [[Archetype::CRootArchetype::Read]], then the client companion [[Archetype::CCliShipArchetype]], then [[Archetype::CEqObjArchetype::Read]] and [[Archetype::CShipArchetype::Read]]. The server has no companion factory, so it ignores the client keys. The [archetype trail](#/trail/reading-a-ship-archetype) shows the call sequence.

| Keys of `li_elite` | Value | Read by | Becomes |
|---|---|---|---|
| `nickname`, `type`, `ids_name`, `ids_info` | `li_elite`, `FIGHTER` | [[Archetype::CRootArchetype::Read]] | the id from [[CreateID]], the object type, name and infocard |
| `DA_archetype` | `ships\liberty\li_elite\li_elite.cmp` | [[Archetype::CRootArchetype::Read]] | the model, and through its name the `.sur` file |
| `hit_pts`, `mass`, `explosion_arch` | 1600, 150, `explosion_li_elite` | [[Archetype::CRootArchetype::Read]] | hull hit points, body mass, explosion |
| `fuse` (three lines) | `intermed_damage_smallship01..03` at 400, 200 and 133 hit points | [[Archetype::CEqObjArchetype::Read]] | fuses that light when the hull falls to that value |
| `shield_link` | `l_elite_shield01, HpMount, HpShield01` | [[Archetype::CEqObjArchetype::Read]] | the shield bubble, its hardpoint and the generator hardpoints |
| `steering_torque`, `angular_drag`, `rotation_inertia` | 50000 / 50000 / 230000, 40000 / 40000 / 141000, 8400 each | [[Archetype::CShipArchetype::Read]] for torque and drag, the root for inertia | turning |
| `linear_drag`, `nudge_force`, `strafe_force`, `strafe_power_usage` | 1, 30000, 20000, 2 | [[Archetype::CShipArchetype::Read]] | straight-line handling |
| `hold_size`, `nanobot_limit`, `shield_battery_limit` | 30, 14, 14 | [[Archetype::CShipArchetype::Read]] | cargo and consumables |
| `hp_type` (17 lines) | see the hardpoint table | [[Archetype::CShipArchetype::Read]] | which equipment classes each hardpoint takes |
| `num_exhaust_nozzles`, `HP_bay_surface`, `HP_bay_external`, `HP_tractor_source`, `bay_door_anim` | 2, `HpBayDoor01`, `HpBayDoor02`, `HpTractor_Source`, `Sc_open baydoor` | [[Archetype::CShipArchetype::Read]] | engine nozzles, cargo bay and tractor beam |
| `max_bank_angle` | 30 | [[Archetype::CShipArchetype::Read]] | clamped to 180 degrees and stored in radians |
| `LODranges`, `material_library`, `envmap_material`, `surface_hit_effects` | `0, 75, 150, 1300` | [[Archetype::CCliObjArchetype::Read]] (client) | levels of detail, materials, hull hit effects |
| `cockpit`, `pilot_mesh`, `camera_offset`, `camera_*` | `cockpits\liberty\l_elite.ini`, `generic_pilot`, `8, 34` | [[Archetype::CCliShipArchetype::Read]] (client) | cockpit, pilot model, chase camera |

:::excerpt Archetype::CShipArchetype::Read
from: if \(!reader.IsValue\("hp_type"\)\)
to: entry.Hardpoints.push_back\(hp\);
caption: Each hp_type line adds a LegalHps entry: one equipment class and the hardpoints that accept it.
:::

[[Archetype::LoadShips]] assigns each `[CollisionGroup]` and `[LOD]` section to the preceding `[Ship]` and numbers the collision groups of a ship in file order, starting at 4. A `[Simple]` section in the same file is a separate archetype, such as a damage cap that `dmg_obj` names.

```mermaid
flowchart TB
  Ini["shiparch.ini [Ship] li_elite"] --> Load["Archetype::LoadShips"]
  Load --> Read["Archetype::CShipArchetype::Read"]
  Load --> CliRead["Archetype::CCliShipArchetype::Read (client)"]
  Load --> Groups["ReadCollisionGroup: 3 groups"]
  Read --> Model["Archetype::CRootArchetype::Load"]
  Model --> Cmp["li_elite.cmp: parts, levels, hardpoints"]
  Model --> Sur["PhyArch::LoadSurfaces: li_elite.sur"]
  Loadout["loadouts.ini or save: equipment list"] --> Init["CShip::Init"]
  Read --> Init
  Init --> Body["PhySys::BuildIVPReal"]
  Init --> ArchGroups["CEqObj::LoadArchGroups"]
  Init --> Equip["CEqObj::AddEquippedItem"]
  %% anchor Load -> Archetype::LoadShips
  %% anchor Read -> Archetype::CShipArchetype::Read
  %% anchor CliRead -> Archetype::CCliShipArchetype::Read
  %% anchor Model -> Archetype::CRootArchetype::Load
  %% anchor Sur -> PhyArch::LoadSurfaces
  %% anchor Init -> CShip::Init
  %% anchor Body -> PhySys::BuildIVPReal
  %% anchor ArchGroups -> CEqObj::LoadArchGroups
  %% anchor Equip -> CEqObj::AddEquippedItem
```

## Model parts and levels of detail

[[Archetype::CRootArchetype::Load]] loads the model on first use and, for a model that is not a `.sph`, calls [[PhyArch::LoadSurfaces]] for the `.sur` file of the same name, here `li_elite.sur`. The server also loads the model, without a Direct3D device, because collisions, gun positions and launches need the part hierarchy and the hardpoints.

`li_elite.cmp` has a root part and eight fixed or revolute parts, each with its own `.3db` mesh.

| Part | Joined to the root | Collision group | Holds the hardpoints |
|---|---|---|---|
| `Root` (hull) | - | - | the nose guns, cockpit, pilot, mount, shield generator, bay doors, headlight, two running lights |
| `Li_port_wing_lod1` | fixed, 1.7 m left, angled down | `Port_Wing` | `HpWeapon04`, `HpContrail02`, `HpDocklight02` |
| `Li_star_wing_lod1` | fixed, 1.7 m right, angled down | `Starboard_Wing` | `HpWeapon03`, `HpContrail01`, `HpDocklight01` |
| `Li_Spoiler_lod1` | fixed, 1.7 m up, 7.3 m back | `Spoiler` | `HpTurret01`, `HpCM01`, `HpMine01`, `HpRunningLight03`, `HpRunningLight04` |
| `Li_Engine01_lod1` | fixed, at the tail | - | `HpEngine01`, `HpEngineGlow` |
| `Li_Engine02_lod1` | fixed, under the tail | - | `HpEngine02`, `HpThruster01` |
| `Li_glass_lod1` | fixed, at the origin | - | none (the canopy) |
| `baydoor01_lod1`, `baydoor02_lod1` | revolute, animated by `Sc_open baydoor` | - | none |

The model has three levels of detail: level 0 has 1,307 triangles, level 1 783 and level 2 264. The bay doors have two levels. The client replaces the model's switch distances (100 m and 1,000 m) with `LODranges = 0, 75, 150, 1300` from the archetype.

[[Archetype::ReadLODValue]] multiplies each `LODranges` value by `[Graphics] lod_range_scale` in `decomp_extended.ini` (default 15; 1 gives the original distances). At the standard field of view the Defender switches meshes at 1,125 m and 2,250 m and disappears at 19,500 m; with `lod_range_scale = 1` at 75 m, 150 m and 1,300 m.

The renderer compares each range with the distance times the tangent of half the horizontal field of view. `ApplyArchLODRanges` in [[src/Freelancer/Client/Common/Graphics/ArchLod.cpp]] multiplies the ranges by 0.700208, the tangent of 35 degrees (half the field of view at 4:3), so at that field of view the ranges are distances in metres. A wide screen shows more at the sides but uses the 4:3 angle here, so its distances are the same. A narrower field of view, as in a zoomed view, keeps the detailed meshes and the ship visible farther away.

With the level-of-detail slider below 0.75, `ApplyArchLODRanges` gives the levels below `MinSpecLOD` an empty range. `MinSpecLOD` is 1, or 0 when `LODranges` has fewer than three values, so at this setting the Defender is drawn from level 1. A `[LOD]` section with `obj = <part>` sets the ranges of one part; the stock `shiparch.ini` has none, so all Defender parts use `LODranges`.

## Hardpoints

A hardpoint is a position and orientation in a model part, either fixed or revolute (turning about one axis between two angles). `Hp` names are equipment and effect mounts; `Dp` names are where a damage cap attaches after a part separates. The table gives positions in ship coordinates in metres: +x right, +y up, +z aft. The ship flies towards -z.

| Hardpoint | Part | Position (x, y, z) | Takes |
|---|---|---|---|
| `HpWeapon01`, `HpWeapon02` | Root | (+0.9 / -0.9, -0.4, -3.4) | guns of class 1 to 4 (`hp_gun_special_1..4`); revolute about y, -45 to 45 degrees |
| `HpWeapon05` | Root | (0, 1.4, -3.4) | guns of class 1 to 3 |
| `HpWeapon03`, `HpWeapon04` | wings | (+5.0 / -5.0, -1.8, 4.9) | guns of class 1 to 3; revolute, 15 degrees towards the fuselage and 45 degrees outwards |
| `HpTurret01` | Spoiler | (0, 2.3, 7.4) | turrets of class 1 to 4; revolute through a full turn |
| `HpTorpedo01` | Root | (0, -1.1, -4.2) | torpedoes (`hp_torpedo_special_1`, `_2`) |
| `HpShield01` | Root | (0, 2.3, 4.7) | shield generators `hp_elite_shield_special_1..4` |
| `HpThruster01` | Engine02 | (0, -2.4, 6.7) | `hp_thruster` |
| `HpCM01`, `HpMine01` | Spoiler | (+2.8 / -2.8, 1.4, 7.3) | `hp_countermeasure_dropper`, `hp_mine_dropper` |
| `HpEngine01`, `HpEngine02` | Engine01, Engine02 | (0, 0.3, 8.2), (0, -1.6, 7.2) | exhaust nozzles of the engine (`num_exhaust_nozzles = 2`) |
| `HpHeadlight`, `HpRunningLight01..04`, `HpDocklight01`, `02` | Root, Spoiler, wing tips | the docking lights at (+6.9 / -6.9, -3.3, -0.7) | lights |
| `HpContrail01`, `02` | wing tips | (+6.9 / -6.9, -3.3, 2.2) | attached effects |
| `HpMount` | Root | (0, -4.6, 1.7) | the shield bubble; the point a launching ship is placed by |
| `HpCockpit`, `HpPilot`, `HpCockpitEx` | Root | (0, 0, -5.5), (0, -0.2, -4.2), (0, 7, 34.5) | cockpit camera, pilot model |
| `HpTractor_Source`, `HpBayDoor01`, `02` | Root | at the headlight; above the hull | tractor beam origin, cargo bay |
| `DpPortwing`, `DpStarboardwing`, `DpSpoiler`, `DpEngine01`, `02` | Root | at the joints of the parts | damage caps |
| `HpCloak01`, `HpRadar01` | Root | inside the hull | nothing in the stock data; no `hp_type` line |

The equipment dealer uses [[CShipViewControl]] to find a free mount whose `hp_type` accepts the selected gun or shield generator. On a multiplayer server [[PlayerData::EquipmentExceedsShipSpecs]] checks that every mounted item of the player is on a hardpoint that takes its type (the original compares only the highest gun and shield classes with the hull's). [[CEqObj::AddEquippedItem]] does not compare a loadout item with `hp_type`, so the Navy loadout mounts class 4 `li_gun01_mark04` guns on `HpWeapon03` and `HpWeapon04`, which take classes 1 to 3, and `npc_shield01_mark03` (`hp_fighter_shield_special_3`) on `HpShield01`, which takes only `hp_elite_shield_special_1..4`.

> **Original bug, fixed in the decomp:** [CO-015](../retail_bugs_fixed.md#co-015)
>
> A turret that can turn all the way round counts as aimed when the target passes behind its mount, so it can fire while it is still up to 40 degrees off. In the decomp it fires only when the barrel points at the target.

:::media media/ship-anatomy/hardpoints_equipment_annotated.png
caption: Equipment mounts of the model seen from below, occupied or not. HpWeapon05 is empty in the Navy loadout.
alt: Coloured 3D markers identify attachment points on the underside of the Defender. Lines connect each marker to its model name.
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

:::media media/ship-anatomy/hardpoints_other_annotated.png
caption: Light, contrail, cockpit and damage cap hardpoints seen from behind and above. HpContrail and HpDocklight are at the wing tips.
alt: Rear view of the Defender with labelled markers on wings, spoiler and cockpit.
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

## Internal and external equipment

Each loadout line creates an [[EquipDesc]]. [[CEqObj::AddEquippedItem]] creates the item with [[CShip::AllocEquip]] for engines, thrusters and tractors and with [[CEqObj::AllocEquip]] for the other classes, sets its hit points to the archetype's `hit_pts` times the item's health, and connects external equipment to its hardpoint. It ignores a hardpoint on an internal item; with `[Log] warn_internal_on_hardpoint = true` in `decomp_extended.ini` it logs a warning for each such line.

| Loadout line | Class | Where | Archetype values |
|---|---|---|---|
| `ge_le_engine_01` | [[CEEngine]] | internal | `max_force` 48000, `linear_drag` 599, `reverse_fraction` 0.2, `cruise_charge_time` 5 s, `cruise_power_usage` 20 |
| `infinite_power` | [[CEPower]] | internal | `capacity` 50000, `charge_rate` 50000, `thrust_capacity` 1000, `thrust_charge_rate` 1000 |
| `ge_s_scanner_02`, `ge_s_tractor_01` | [[CEScanner]], [[CETractor]] | internal | radar 5,000 m, cargo scan 2,000 m; beam 1,500 m |
| `armor_scale_2` | [[CEArmor]] | internal | `hit_pts_scale` 1.3689 |
| `npc_shield01_mark03` | [[CEShieldGenerator]] | `HpShield01` | `max_capacity` 1124, `regeneration_rate` 1 per second, offline at 15% or less, minimum downtime 12 s |
| `ge_s_thruster_01` | [[CEThruster]] | `HpThruster01` | `max_force` 72000, `power_usage` 165 per second |
| `li_gun01_mark03`, 3 x `li_gun01_mark04` | [[CEGun]] | `HpWeapon01` to `04` | one barrel each, `refire_delay` 0.12 s |
| `li_turret02_mark01` | [[CEGun]] | `HpTurret01` | `refire_delay` 0.5 s, `auto_turret` |
| `ge_s_cm_01` and 20 flares | [[CECounterMeasureDropper]], cargo | `HpCM01` | |
| `LargeWhiteSpecial`, 4 x `SlowSmallBlue`, 2 x `DockingLightRedSmall` | [[CELightEquip]] | lights | |
| 2 x `contrail01` | [[CEAttachedFX]] | `HpContrail01`, `02` | [`li_contrail` wing trails](#/guide/alchemy-effects), scaled by throttle |

The [dealer package](#/guide/engine-and-light-upgrades) `le_package` has the same engine, `ge_s_scanner_01` (radar 2,500 m) and `li_elite_power01` instead of `infinite_power`: a main pool of 1,500 units recharging at 157 per second and a thrust capacitor of 1,000 recovering 100 per second. Its shield generator `shield01_mark02_hf` has less capacity (895) and regenerates 19.9 units per second. It has no guns, thruster or armour.

[[CAttachedEquip::Connect]] joins the item's `HP_child` hardpoint (`HPConnect` for guns) to the ship's hardpoint and selects the collision body by the ship's `.sur`.

:::excerpt CAttachedEquip::Connect
from: const unsigned long hpCRC
to: m_Attachment = std::make_unique<CPhysAttachment>\(\);
caption: If the parent surface lists the hardpoint, the attached item shares the parent's collision body.
:::

When the `.sur` part lists the hardpoint's CRC, the item gets a [[CNonPhysAttachment]], which registers the CRC in the ship's part map, so hits on the hull piece with that CRC go to the item. Otherwise [[CPhysAttachment]] builds a body from the item's own `.sur` and welds it to the ship. `li_elite.sur` lists every gun, turret, torpedo, shield, thruster and dropper hardpoint.

> **Original bug, fixed in the decomp:** [CO-098](../retail_bugs_fixed.md#co-098)
>
> A server crashes when two shots or bumps in the same moment hit an item with a body of its own and the first one destroys it. It is the crash `engbase.dll` 124bd. The decomp ignores the second hit.

[[CEqObj::LinkShields]] reads `shield_link`: for the first generator on a listed hardpoint (`HpShield01`) it creates a [[CEShield]] from `l_elite_shield01` (`li_elite_shield.3db`) on `HpMount`, and it links every generator on the listed hardpoints to that shield. The shield's `.sur` measures about 20.5 m wide, 10.5 m high and 21.6 m long. [[CEShield::ActivateInternal]] enables the collisions of the shield surface while the shield is online and disables them while it is offline.

## Collision hull

[[PhyArch::LoadSurfaces]] reads one record per part from `li_elite.sur`, keyed by the CRC of the part name, with chunks for the surface (`surf`), the extents (`exts`), the hardpoint CRCs (`hpid`) and the `!fxd` flag.

:::excerpt src/Game/Common/Physics/PhyArch.cpp
from: if \(CallDacomStricmp\(chunkTag, "surf"\) == 0\)
to: current.NotFixed = 0;
caption: Surface data, extents and hardpoints in a .sur part record
:::

| Part | Extents (m) | Surface | Hardpoints listed |
|---|---|---|---|
| Root (marked `!fxd`) | x -7.0 to 7.0, y -3.5 to 2.3, z -6.4 to 8.5 | 14,852 bytes | 13: `HpMount`, `HpShield01`, `HpCloak01`, `HpTorpedo01`, `HpWeapon01` to `05`, `HpThruster01`, `HpCM01`, `HpMine01`, `HpTurret01` |
| Port wing | x -5.4 to 1.5, part frame | 1,268 bytes | `HpWeapon04` |
| Starboard wing | x -1.6 to 5.4, part frame | 1,380 bytes | `HpWeapon03` |
| Spoiler | x -2.9 to 2.9, part frame | 3,012 bytes | `HpCM01`, `HpMine01`, `HpTurret01` |
| Engine02 | part frame | 2,004 bytes | `HpThruster01` |
| Engine01 | part frame | 604 bytes | none |

[[PhySys::BuildIVPReal]] builds the ship's rigid body from the root record, whose surface covers the whole ship including both wings: 466 triangles in 20 convex pieces, against 1,307 triangles in the level 0 mesh. The canopy and bay doors have no collision records.

Each piece has the CRC of the part or hardpoint that takes its damage: three pieces belong to the root, five to the wing, spoiler and engine parts and twelve to hardpoints. The `HpMount` piece encloses the ship at shield radius. [[PhySys::CPhySurfaceManager]] leaves the pieces of separated parts out of collisions and ray tests.

The wing, spoiler and engine records have no `!fxd` chunk, so `PhySys_BuildInstanceIVP_Real` adds these parts to the ship's part map and builds no body for them. On separation, `PhySys_SplitInstance` builds a body from the separated part's record; a wing's record lists its gun hardpoint.

## Detachable collision groups

A `[CollisionGroup]` names a model part (`obj`), its hit points and what happens to the part at 0 hit points. `li_elite` has three:

| Group | ID | Part | `hit_pts` | `separable` | `root_health_proxy` | Cap left on the ship | Debris |
|---|---|---|---|---|---|---|---|
| `Starboard_Wing` | 4 | `Li_star_wing_lod1` | 267 | yes | true | `li_elite_dmg_star_wing_cap` at `DpStarboardwing` | `debris_small_ship`, mass 5 |
| `Port_Wing` | 5 | `Li_port_wing_lod1` | 267 | yes | true | `li_elite_dmg_port_wing_cap` at `DpPortwing` | `debris_small_ship`, mass 5 |
| `Spoiler` | 6 | `li_Spoiler_lod1` | 400 | yes | true | `li_elite_dmg_Spoiler_cap` at `DpSpoiler` | `debris_small_ship`, mass 5 |

:::media media/ship-anatomy/groups_top_annotated.png
caption: Collision pieces from above, coloured by the part or hardpoint that takes their damage. The blue envelope is the HpMount piece.
alt: Top view of the in-game ship with hull pieces in grey, wings in green and cyan, spoiler in yellow, engines in orange and equipment mounts in red.
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

[[CSrvEqObj::DamageGroup]] divides the damage by the armour's `hit_pts_scale` (1.3689 for the Navy Defender). On a player's ship it also divides by `PLAYER_COLLISION_GROUP_HIT_PTS_SCALE` (3 in `DATA/constants.ini`) and multiplies by the player's difficulty scale, so a 267-point wing without armour at difficulty scale 1 takes 801 points of damage.

With `root_health_proxy = true`, `DamageGroup` also passes the damage before these reductions to the hull. Raising `PLAYER_COLLISION_GROUP_HIT_PTS_SCALE` therefore protects the wing but not the hull.

:::excerpt CSrvEqObj::DamageGroup
from: if \(group->IsRootHealthProxy\(\)
to: return destroyed;
caption: DamageHull receives the incoming damage before the wing's reductions.
:::

At 0 hit points `DamageGroup` destroys the group with the fate `SEPARATED`. [[CSrvEqObj::DestroyGroupContents]] destroys the external equipment mounted on the part except lights and attached effects, so the gun on `HpWeapon04` is destroyed with the port wing.

[[ArchGroup::Destroy]] attaches the `dmg_obj` cap at `dmg_hp` on the ship, detaches the part as a debris object with the group's `mass`, attaches the `group_dmg_obj` cap to the part if the group has one, and pushes ship and part apart at the joint with `parent_impulse` (240) and `child_impulse` (7).

:::excerpt ArchGroup::Destroy
from: ComputeExplosiveImpulses\(m_RootIndex
to: m_Owner->Notify\(INotify::ARCH_GROUP_SEPARATED, this\);
caption: A separable group splits off as debris with its own mass and impulses
:::

```mermaid
sequenceDiagram
  participant Srv as CSrvEqObj (server)
  participant Grp as ArchGroup (both sides)
  participant Cli as CClientShipGameobj (client)
  Srv->>Srv: Port wing hit (group 5)
  Srv->>Srv: Calculate wing and hull damage separately
  Srv->>Srv: At zero wing health, destroy mounted equipment
  opt Multiplayer
    Srv->>Grp: Separate the server's copy of the wing
  end
  Srv->>Cli: Send DAMAGEOBJECT
  Cli->>Grp: Separate the wing on the client
  %% anchor Srv -> CSrvEqObj
  %% anchor Grp -> ArchGroup::Destroy
  %% anchor Cli -> IClientImpl::SendServerDamageObject
```

:::media media/ship-anatomy/wing_breakoff.mp4
caption: A test fuse destroys the port wing's collision group. The wing separates as debris with its gun, and the hull recoils.
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_wing.ini
:::

:::media media/ship-anatomy/wing_after_annotated.png
caption: After the separation: the cap li_elite_dmg_port_wing_cap covers the joint at DpPortwing, and the weapons list has five entries instead of six.
alt: The Defender from the port side without its port wing, a callout on the cap, the wing drifting away below and a yellow frame round the weapons list with five entries
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_wing.ini
:::

## Physics body and controllers

[[CShip::InitPhysics]] builds the body with the archetype's `mass` (150) and, when set, `rotation_inertia` (8400 on each axis). Outside single player [[PhySys::BuildIVPReal]] sets the centre of mass to the model origin. Controllers apply forces once per physics step.

A controller derives from [[PhySys::CController]]. In each step the physics library calls its `do_simulation_controller`, which adds a force with [[PhySys::CController::Push]] or a torque with [[PhySys::CController::Rotate]]. After the steps of a frame, [[CPhysicalSystem::Update]] copies the pose of each body to its object.

- [[CEEngine]] applies `max_force` times throttle, in reverse scaled by `reverse_fraction` (0.2). `ge_le_engine_01` has `power_usage = 0`, so it draws no power outside cruise.
- Cruise draws `cruise_power_usage` (20 units per second) from the start of charging. For the first 5 s (`cruise_charge_time`) the engine applies normal thrust. Over the next 5 s (`CRUISE_ACCEL_TIME`), cruise thrust rises to the force that holds 300 m/s at full throttle.
- [[CSteering]] applies `steering_torque` times the steering input on each axis.
- [[CEThruster]] applies `max_force` while the thrust capacitor can supply `power_usage`. [[CStrafeEngine]] applies `strafe_force` sideways and [[CNudgeEngine]] applies `nudge_force` along the nudge vector.

[[CShip::Update]] sets the damping every frame from the drag of the hull, the active engine and the current zone.

:::excerpt CShip::Update
from: float drag = shipArch->LinearDrag;
to: PhySys::SetDamping
caption: Linear and angular damping from the ship's and the engine's drag, set every frame
:::

The top speed is force divided by drag, and the top turn rate is torque divided by angular drag.

| Motion | Force or torque | Drag | Top speed |
|---|---|---|---|
| Engine, full throttle | 48000 | 1 (ship) + 599 (engine) = 600 | 80 m/s |
| Engine and thruster | 48000 + 72000 | 600 | 200 m/s |
| Cruise | 603 × 300 | 1 + 599 + 3 (`CRUISE_DRAG`) = 603 | 300 m/s |
| Strafe | 20000 | 600 | 33 m/s |
| Pitch, yaw | 50000 | 40000 | 1.25 rad/s (72 degrees per second) |
| Roll | 230000 | 141000 | 1.63 rad/s (93 degrees per second) |

Mass and inertia set how fast the ship reaches these values: linear damping is drag divided by mass (4 per second here), angular damping is angular drag divided by the moment of inertia. [Engine kill and zone drag](#/guide/flight-response?section=engine-kill-and-zone-drag) documents the effect of a zone on normal flight and cruise.

[[CEPower::Update]] charges the power pool and the thrust capacitor separately. The diagram shows which equipment draws from each.

```mermaid
flowchart LR
  Power["CEPower::Update"] -->|charge_rate| Pool["power pool, capacity"]
  Power -->|thrust_charge_rate| Cap["thrust capacitor"]
  Pool -->|power_usage per shot| Guns["CELauncher: guns, turret, dropper"]
  Pool -->|rebuild_power_draw| Shield["CEShieldGenerator::Update"]
  Pool -->|throttle x power_usage, cruise_power_usage| Engine["CEEngine controller"]
  Cap -->|power_usage per second| Thruster["CEThruster controller"]
  Cap -->|strafe_power_usage| Strafe["CStrafeEngine controller"]
  %% anchor Power -> CEPower::Update
  %% anchor Guns -> CELauncher
  %% anchor Shield -> CEShieldGenerator::Update
  %% anchor Engine -> CEEngine
  %% anchor Thruster -> CEThruster
  %% anchor Strafe -> CStrafeEngine
```

## Hull and shield damage

The hull has `hit_pts = 1600`. [[CSrvEqObj::DamageHullScaled]] divides hull damage by the armour's `hit_pts_scale` (1.3689 for `armor_scale_2`), so the Navy Defender's hull takes about 2,190 points of damage. The hull fuses `intermed_damage_smallship01` to `03` light at 400, 200 and 133 hit points.

Each external item has its own hit points: 750 for `li_gun01_mark03`, 1026 for `li_gun01_mark04`, 1000 for the thruster. On a player's ship [[CSrvEqObj::DamageEquip]] divides damage to attached equipment by `PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE` (5 in `DATA/constants.ini`).

The shield's capacity is the sum of its generators' `max_capacity`, its offline threshold the average of their `offline_threshold` and its rebuild time the largest `offline_rebuild_time`. [[CEShieldGenerator::Update]] adds `regeneration_rate` per second, also while the shield is offline, when the ship's power covers the generator's `constant_power_draw` plus `rebuild_power_draw` (0 + 10 per second here).

The Navy Defender's shield goes offline at 15% of its capacity or less. [[CEShield::CanActivate]] brings it back when the 12 s `offline_rebuild_time` has passed and the charge is above 15%. At `regeneration_rate = 1`, the charge needs about 169 s to rise from 0 to 15% of 1,124, so the shield stays offline after the 12 s.

> **Original bug, fixed in the decomp:** [CB-173](../retail_bugs_fixed.md#cb-173)
>
> The infocard of a shield generator shows `max_capacity`, although the shield already fails at `offline_threshold`. The decomp shows only the capacity above that point.

## Lights, engine effects, cockpit and camera

On the client, [[CClientEquippedObj::CreateEquipFX]] creates an effect wrapper for each item. [[CEEngine::CEEngine]] uses `num_exhaust_nozzles = 2` to find `HpEngine01` and `HpEngine02`. The engine wrapper attaches `flame_effect` and either `trail_effect` (NPC) or `trail_effect_player` (player) to each nozzle.

Each `[Light]` section sets the blinking of its light. Lights with `always_on = false`, including both red `DockingLightRedSmall` lights, start switched off. [Light records](#/guide/engine-and-light-upgrades?section=light-records-in-the-ship-good-and-the-save) documents the replacement of a single light.

The chase camera is placed at `HpCockpit`, 5.5 m forward of the model origin, plus `camera_offset = 8, 34`: at rest 8 m up and 34 m aft of `HpCockpit`. The pilot model attaches to `HpPilot`. [Ship top speed and chase camera](#/guide/flight-response) documents how the view moves during acceleration and turns.

:::media media/ship-anatomy/camera_offsets_annotated.png
caption: The chase camera at rest: HpCockpit plus 8 m up and 34 m aft, 28.5 m aft of the model origin. HpCockpitEx is unused.
alt: Port view with separate markers for the cockpit, model origin, chase camera and unused HpCockpitEx. Cyan lines measure both components of the offset.
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

## Server and client ship state

```mermaid
flowchart TB
  subgraph Common["Common.dll, on both sides"]
    CObj["CObject"] --> CSim["CSimple"] --> CEq["CEqObj"] --> CSh["CShip"]
    ShipArch["Archetype::CShipArchetype"]
    EqMgr["EquipManager"]
    Groups["ArchGroupManager"]
  end
  subgraph Server["Server.dll"]
    SG["CSrvGameObject"] --> SE["CSrvEqObj"] --> SS["CSrvShip"]
    SEq["CServerEquip"]
  end
  subgraph Client["freelancer.exe"]
    CG["CClientGameobj"] --> CE["CClientEquippedObj"] --> CS["CClientShipGameobj"]
    CEqFX["CClientEquip"]
    CliArch["Archetype::CCliShipArchetype"]
  end
  CSh -. archetype .-> ShipArch
  CEq -. equipment .-> EqMgr
  CEq -. collision groups .-> Groups
  SS -->|wraps| CSh
  CS -->|wraps| CSh
  SE -->|one listener per equipment| SEq
  CG -->|one effect wrapper per equipment| CEqFX
  ShipArch -. companion, client only .-> CliArch
  %% anchor CObj -> CObject
  %% anchor CSim -> CSimple
  %% anchor CEq -> CEqObj
  %% anchor CSh -> CShip
  %% anchor ShipArch -> Archetype::CShipArchetype
  %% anchor EqMgr -> EquipManager
  %% anchor Groups -> ArchGroupManager
  %% anchor SG -> CSrvGameObject
  %% anchor SE -> CSrvEqObj
  %% anchor SS -> CSrvShip
  %% anchor SEq -> CServerEquip
  %% anchor CG -> CClientGameobj
  %% anchor CE -> CClientEquippedObj
  %% anchor CS -> CClientShipGameobj
  %% anchor CEqFX -> CClientEquip
  %% anchor CliArch -> Archetype::CCliShipArchetype
```

Plain arrows inside a box go from a class to its derived class. The [object tree](#/tree/objects), the [server object tree](#/tree/server-objects), the [client object tree](#/tree/client-objects), the [equipment tree](#/tree/equipment) and the [archetype tree](#/tree/archetypes) list every class.

| Piece | Server | Client |
|---|---|---|
| Archetype | [[Archetype::CShipArchetype]] | the same, and the companion [[Archetype::CCliShipArchetype]]: materials, levels of detail, cockpit, camera, sounds, hit effects |
| Model and `.sur` | loaded: parts, hardpoints, collision hull | loaded, and drawn |
| [[CShip]] | built by [[CStarSystem::CreateShip]] from the loadout | built by [[MultiplayerCreateShip]] from the `CREATESHIP` record (archetype, equipment list, collision group health, position, velocity, throttle) |
| Physics body and controllers | authoritative for NPCs; in multiplayer [[PhySys::RCBegin]] keeps the server's copy of a player ship on the client's reported path | authoritative for the local player's own ship; in multiplayer [[PhySys::RCBegin]] keeps copies of NPCs and other players on the server's path |
| Equipment | [[CEquip]] objects with a [[CServerEquip]] listener each (gun fire, thrust, tractor) | [[CEquip]] objects with a [[CClientEquip]] effect wrapper each (flames, muzzle flashes, lights, shield bubble) |
| Damage | decided by [[CSrvEqObj]]: hull, groups, equipment, shield, power | applied from `DAMAGEOBJECT` by [[IClientImpl::SendServerDamageObject]] |

In single player both sides run in one process and share Common.dll's object database, so there is one [[CShip]] per ship: the client creates the player's ship and the server's [[CSrvShip]] wraps it, and the server creates every other ship and the client's [[CClientShipGameobj]] wraps it. In multiplayer each side has its own [[CShip]], built by the same [[CShip::Init]]. The [spawn trail](#/trail/spawning-a-ship) follows a ship from the server to a client.

## Configuration checks for a new ship

- Match each `[CollisionGroup] obj` to a model part. `dmg_hp` and `dmg_obj` place the cap on the hull; `group_dmg_hp` and `group_dmg_obj` place the matching cap on the separated part.
- For equipment that shares the hull's collision body, list the hardpoint CRC in the part's `hpid` chunk of the `.sur` file. `hp_type` controls only where players can mount equipment.
- Keep physics data identical on the server and clients. The [settings reference](../ini/decomp_extended.md) marks the settings that must match, including `[Cruise] drop_on_empty_power` and `[Cargo] external_equipment_uses_hold`.

### Missing ship parts and invalid equipment

> **Original bugs, fixed in the decomp:** [CA-014](../retail_bugs_fixed.md#ca-014), [CB-006](../retail_bugs_fixed.md#cb-006), [crash offsets](../crash_offsets.md)
>
> The client can crash on incomplete ship data. The list of crash offsets gives the failing lookup for each crash.

The decomp logs an error or warning and leaves the part or item out.

- [[CEqObj::AllocEquip]] leaves out a gun, mine dropper or countermeasure dropper whose `projectile_archetype` does not exist.
- [[CEqObj::LoadArchGroups]] leaves out a collision group from a save or packet that the archetype does not have; the client's ship screens skip it as well ([CA-014](../retail_bugs_fixed.md#ca-014) and [CB-006](../retail_bugs_fixed.md#cb-006)).
- [[ArchGroup::AttachDamageObjs]] attaches nothing for a `dmg_obj` that names no `[Simple]` archetype, nor a cap whose model has no hardpoint `DpConnect`.
- A `.sur` part without a surface builds no body, and the ship's controllers are not attached to the missing body.
