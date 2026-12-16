---
title: Liberty Defender ship data and simulation
summary: How the Liberty Defender's model, loadout and collision surfaces determine which parts can break off and what happens to their equipment.
cover: media/ship-anatomy/cover.svg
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

When the Liberty Defender loses its port wing, it loses the equipment mounted there too. The model (`.cmp`) puts the mount on the wing, the loadout decides what occupies it, and the collision hull (`.sur`) tells the game which part took the hit. The wing's `[CollisionGroup]` in `shiparch.ini` determines when it breaks off and what replaces it.

The Navy loadout `li_n_li_elite_loadout01` and the dealer package `le_package` use the same `li_elite` hull. They differ in equipment, armour and power supply. Even on the fully equipped Navy ship, the nose mount `HpWeapon05` stays empty.

## Ship archetype readers

[[Archetype::LoadShips]] creates an [[Archetype::CShipArchetype]] for each `[Ship]` in `DATA/SHIPS/shiparch.ini`. The readers try each key in order, starting with the root class, then the equipment class and finally the ship class.

On the client, the companion [[Archetype::CCliShipArchetype]] handles the remaining keys. The server has no companion factory and discards these keys. See the [archetype trail](#/trail/reading-a-ship-archetype) for the call sequence.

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
caption: Each hp_type entry in LegalHps pairs an equipment class with the hardpoints that accept it.
:::

The `[CollisionGroup]`, `[Simple]` and `[LOD]` sections belong to the preceding `[Ship]`. The loader numbers collision groups in file order, starting at 4.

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

`li_elite.cmp` contains a root part and eight fixed or hinged parts, each with its own `.3db` mesh. On first use, [[Archetype::CRootArchetype::Load]] loads the model through the engine. For models other than `.sph`, it also calls [[PhyArch::LoadSurfaces]] to load the matching `.sur` file, here `li_elite.sur`. The server loads the model without creating a Direct3D device. It needs the part hierarchy and hardpoints for collisions, gun positions and launches.

| Part | Joined to the root | Collision group | Holds the hardpoints |
|---|---|---|---|
| `Root` (hull) | - | - | the nose guns, cockpit, pilot, mount, shield generator, bay doors, headlight, two running lights |
| `Li_port_wing_lod1` | fixed, 1.7 m left, angled down | `Port_Wing` | `HpWeapon04`, `HpContrail02`, `HpDocklight02` |
| `Li_star_wing_lod1` | fixed, 1.7 m right, angled down | `Starboard_Wing` | `HpWeapon03`, `HpContrail01`, `HpDocklight01` |
| `Li_Spoiler_lod1` | fixed, 1.7 m up, 7.3 m back | `Spoiler` | `HpTurret01`, `HpCM01`, `HpMine01`, `HpRunningLight03`, `HpRunningLight04` |
| `Li_Engine01_lod1` | fixed, at the tail | - | `HpEngine01`, `HpEngineGlow` |
| `Li_Engine02_lod1` | fixed, under the tail | - | `HpEngine02`, `HpThruster01` |
| `Li_glass_lod1` | fixed, at the origin | - | none (the canopy) |
| `baydoor01_lod1`, `baydoor02_lod1` | revolute (hinged), animated by `Sc_open baydoor` | - | none |

The Defender has three mesh libraries. Level 0 contains 1,307 triangles, level 1 contains 783 and level 2 contains 264. The bay doors have only two levels. The client overrides the model's switch distances (100 m and 1,000 m) with `LODranges = 0, 75, 150, 1300` from the archetype.

[[Archetype::ReadLODValue]] multiplies each distance by `[Graphics] lod_range_scale` in `decomp_extended.ini` (default 3). At the standard field of view the Defender switches meshes at 225 m and 450 m and disappears at 3,900 m. Set `lod_range_scale = 1` to restore the original 75 m and 150 m switches and 1,300 m cutoff.

The renderer compares each range with the distance times the tangent of half the horizontal field of view. At 4:3 the half-angle is 35 degrees and its tangent is 0.700208. `ApplyArchLODRanges` in [[src/Freelancer/Client/Common/Graphics/ArchLod.cpp]] multiplies the ranges by the same factor, so they translate directly to metres at that field of view. A narrower view keeps the detailed meshes and the ship visible farther away.

Below 0.75 on the level-of-detail slider, levels below `MinSpecLOD` get an empty range. For three or more `LODranges` values, `MinSpecLOD` is 1, so the Defender starts at level 1. A `[LOD]` section with `obj = <part>` can override the ranges for one part. All Defender parts share the same list.

## Hardpoints

A hardpoint defines a position and orientation relative to a model part. Fixed hardpoints stay in place. Revolute hardpoints can turn about an axis between two angles. `Hp` marks equipment and effect mounts. `Dp` marks where to attach a damage cap after a part breaks off. The table converts the part positions in the `.cmp` to ship coordinates in metres. Positive x points right, y up and z backwards. The ship flies towards -z.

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
| `HpCloak01`, `HpRadar01` | Root | inside the hull | nothing in the stock data |

Some mounts, such as `HpCloak01` and `HpRadar01`, have no `hp_type` entry. In the equipment dealer's preview, [[CShipViewControl]] highlights free mounts that accept the selected gun or shield generator. On the server, [[PlayerData::EquipmentExceedsShipSpecs]] compares the player's highest gun and shield classes with the hull's limits.

Ship creation skips the class check for loadouts. The Navy Defender carries class 4 `li_gun01_mark04` guns on `HpWeapon03` and `HpWeapon04`, even though both mounts list only classes 1 to 3.

:::media media/ship-anatomy/hardpoints_equipment_annotated.png
caption: Equipment mounts seen from below. HpWeapon05 exists on the model but the Navy loadout leaves it empty.
alt: Coloured 3D markers identify attachment points on the underside of the Defender. Lines connect each marker to its model name.
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

:::media media/ship-anatomy/hardpoints_other_annotated.png
caption: Effect anchors and damage caps seen from above. HpContrail and HpDocklight attach to the wing tips.
alt: Rear view of the Defender with labelled markers on wings, spoiler and cockpit.
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

## Internal and external equipment

Each loadout line creates an [[EquipDesc]]. [[CEqObj::AddEquippedItem]] calls [[CShip::AllocEquip]] for engines, thrusters and tractors, or [[CEqObj::AllocEquip]] for other classes. It multiplies the archetype's hit points by the item's health and connects external equipment to its hardpoint.

Internal equipment has no model or hardpoint. The game ignores any hardpoint a loadout assigns to an internal item. Set `[Log] warn_internal_on_hardpoint = true` to find these entries in the log.

| Loadout line | Class | Where | Archetype values |
|---|---|---|---|
| `ge_le_engine_01` | [[CEEngine]] | internal | `max_force` 48000, `linear_drag` 599, `reverse_fraction` 0.2, `cruise_charge_time` 5 s, `cruise_power_usage` 20 |
| `infinite_power` | [[CEPower]] | internal | `capacity` 50000, `charge_rate` 50000, `thrust_capacity` 1000, `thrust_charge_rate` 1000 |
| `ge_s_scanner_02`, `ge_s_tractor_01` | [[CEScanner]], [[CETractor]] | internal | radar 5000 m, cargo scan 2000 m; beam 1500 m |
| `armor_scale_2` | [[CEArmor]] | internal | `hit_pts_scale` 1.3689 |
| `npc_shield01_mark03` | [[CEShieldGenerator]] | `HpShield01` | `max_capacity` 1124, `regeneration_rate` 1 per second, offline at 15% or less, minimum downtime 12 s |
| `ge_s_thruster_01` | [[CEThruster]] | `HpThruster01` | `max_force` 72000, `power_usage` 165 per second |
| `li_gun01_mark03`, 3 x `li_gun01_mark04` | [[CEGun]] | `HpWeapon01` to `04` | one barrel each, `refire_delay` 0.12 s |
| `li_turret02_mark01` | [[CEGun]] | `HpTurret01` | `refire_delay` 0.5 s, `auto_turret` |
| `ge_s_cm_01` and 20 flares | [[CECounterMeasureDropper]], cargo | `HpCM01` | |
| `LargeWhiteSpecial`, 4 x `SlowSmallBlue`, 2 x `DockingLightRedSmall` | [[CELightEquip]] | lights | |
| 2 x `contrail01` | [[CEAttachedFX]] | `HpContrail01`, `02` | [`li_contrail` wing trails](#/guide/alchemy-effects), scaled by throttle |

The [dealer package](#/guide/engine-and-light-upgrades) keeps the engine but replaces `infinite_power` with `li_elite_power01`. Its main pool stores 1,500 units and recharges at 157 per second. Its thrust capacitor stores 1,000 and recovers 100 per second. The `shield01_mark02_hf` shield has less capacity (895) but recovers 19.9 units per second. The package supplies no guns, thruster or armour.

Guns, shield generators, thrusters and droppers each have a model. [[CAttachedEquip]] joins its child hardpoint (`HP_child = HPConnect` for guns) to the ship's hardpoint. The ship's `.sur` determines which collision body the item uses.

:::excerpt CAttachedEquip::Connect
from: unsigned long const hpCRC
to: m_Attachment = new CPhysAttachment\(\);
caption: If the parent surface lists the hardpoint, the attached item shares the parent's collision body.
:::

The Defender's hull lists every gun, turret, torpedo, shield, thruster and dropper hardpoint. Equipment at these mounts uses [[CNonPhysAttachment]], which registers the hardpoint's CRC in the ship's part map. The hull surface with that CRC handles collisions. For unlisted hardpoints, [[CPhysAttachment]] builds a body from the equipment's own `.sur` and welds it to the ship.

The generator on `HpShield01` stores shield capacity. [[CEqObj::LinkShields]] reads `shield_link` to create a separate [[CEShield]] on `HpMount` using `li_elite_shield.3db`. The shield's `.sur` measures about 20.5 m wide, 10.5 m high and 21.6 m long. While the shield is online its surface participates in collisions. When it drops, a separate detector called a *phantom* can track objects inside the shield volume without pushing them out.

## Collision hull

`li_elite.sur` holds one record per part that collides, keyed by the CRC of the part's name. The loader reads each part's surface, bounds and hardpoints from separate chunks.

:::excerpt src/Game/Common/Physics/PhyArch.cpp
from: if \(CallDacomStricmp\(chunkTag, "surf"\) == 0\)
to: current.NotFixed = 0;
caption: Surface data, extents and hardpoints in a .sur part record
:::

| Part | Extents (m) | Surface | Hardpoints listed |
|---|---|---|---|
| Root (marked `!fxd`) | x -7.0 to 7.0, y -3.5 to 2.3, z -6.4 to 8.5 | 14852 bytes | 13: `HpMount`, `HpShield01`, `HpCloak01`, `HpTorpedo01`, `HpWeapon01` to `05`, `HpThruster01`, `HpCM01`, `HpMine01`, `HpTurret01` |
| Port wing | x -5.4 to 1.5, part frame | 1268 bytes | `HpWeapon04` |
| Starboard wing | x -1.6 to 5.4, part frame | 1380 bytes | `HpWeapon03` |
| Spoiler | x -2.9 to 2.9, part frame | 3012 bytes | `HpCM01`, `HpMine01`, `HpTurret01` |
| Engine02 | part frame | 2004 bytes | `HpThruster01` |
| Engine01 | part frame | 604 bytes | none |

[[PhySys::BuildIVPReal]] builds one rigid body from the root surface, including both wings. It has 466 triangles across 20 convex pieces, compared with 1,307 triangles in the level 0 model. The canopy and bay doors have no collision records.

Each piece identifies the damage recipient. Three belong to the root, five to detachable parts and twelve to hardpoints. The `HpMount` piece encloses the ship at shield radius. [[PhySys::CPhySurfaceManager]] excludes missing parts from collisions and ray tests.

Attached parts have no `!fxd` chunk, so `PhySys_BuildInstanceIVP_Real` keeps them in the ship's part map. On separation, `PhySys_SplitInstance` builds an independent body from the detached part's record. A wing's record includes its gun.

## Detachable collision groups

The three `[CollisionGroup]` sections after `li_elite` name a part (`obj`), assign hit points and specify what happens when the part loses them all.

| Group | Id | Part | `hit_pts` | `separable` | `root_health_proxy` | Cap left on the ship | Debris |
|---|---|---|---|---|---|---|---|
| `Starboard_Wing` | 4 | `Li_star_wing_lod1` | 267 | yes | true | `li_elite_dmg_star_wing_cap` at `DpStarboardwing` | `debris_small_ship`, mass 5 |
| `Port_Wing` | 5 | `Li_port_wing_lod1` | 267 | yes | true | `li_elite_dmg_port_wing_cap` at `DpPortwing` | `debris_small_ship`, mass 5 |
| `Spoiler` | 6 | `Li_Spoiler_lod1` | 400 | yes | true | `li_elite_dmg_Spoiler_cap` at `DpSpoiler` | `debris_small_ship`, mass 5 |

:::media media/ship-anatomy/groups_top_annotated.png
caption: Each collision piece belongs to a part or an equipment mount. The blue envelope belongs to HpMount.
alt: Top view of the in-game ship with hull pieces in grey, wings in green and cyan, spoiler in yellow, engines in orange and equipment mounts in red.
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

[[CSrvEqObj::DamageGroup]] divides incoming damage by the armour scale (1.3689 for the Navy Defender). On a player ship it also divides by `PLAYER_COLLISION_GROUP_HIT_PTS_SCALE` in `DATA/constants.ini` and applies the player's difficulty multiplier. With no armour, the stock group scale of 3 and a difficulty multiplier of 1, a 267-point wing survives until it takes 801 points of damage.

With `root_health_proxy = true`, the hull receives the original damage for its own calculation. Raising the group scale protects the wing but leaves hull damage unchanged.

:::excerpt CSrvEqObj::DamageGroup
from: A root-health-proxy group
to: return destroyed;
caption: DamageHull receives the incoming damage before the wing's reductions.
:::

At zero hit points, the server marks the group as "separated". [[CSrvEqObj::DestroyGroupContents]] destroys external equipment on the part except lights and attached effects. Losing the port wing also costs the gun on `HpWeapon04`.

[[ArchGroup::Destroy]] attaches the damage cap to the ship and creates a separate object with the group's mass. It pushes ship and part away from the joint with `parent_impulse` 240 and `child_impulse` 7.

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
  Srv->>Srv: At zero wing health, remove mounted equipment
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
caption: A test fuse detaches the port wing as debris. The wing carries its gun away and the hull recoils.
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_wing.ini
:::

:::media media/ship-anatomy/wing_after_annotated.png
caption: The cap li_elite_dmg_port_wing_cap covers the joint at DpPortwing. The equipment list drops from six entries to five.
alt: The Defender from the port side without its port wing, a callout on the cap, the wing drifting away below and a yellow frame round the weapons list with five entries
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_wing.ini
:::

## Physics body and controllers

[[CShip::InitPhysics]] uses the archetype's mass (150) and its optional `rotation_inertia` (8400 on each axis). Outside single player the centre of mass stays at the model origin. Controllers apply forces once per physics step.

- [[CEEngine]] multiplies `max_force` by throttle. In reverse it scales that force by `reverse_fraction` (0.2). This engine draws no power in normal flight.
- Cruise draws 20 units per second as soon as charging starts. For the first 5 s (`cruise_charge_time`) the engine still applies normal thrust. Over the next 5 s (`CRUISE_ACCEL_TIME`), cruise thrust rises to the force needed to hold 300 m/s at full throttle.
- [[CSteering]] turns the ship with `steering_torque` times the steering input on each axis.
- [[CEThruster]] applies `max_force` while the thrust capacitor can supply `power_usage`. [[CStrafeEngine]] applies `strafe_force` sideways and [[CNudgeEngine]] applies `nudge_force` along the nudge vector.

Each frame, [[CShip::Update]] calculates damping from the hull, active engine and current zone.

:::excerpt CShip::Update
from: float drag = shipArch->LinearDrag;
to: PhySys::SetDamping
caption: Linear and angular damping from the ship's and the engine's drag, set every frame
:::

The Defender reaches steady speed when drag balances thrust. Dividing torque by angular drag gives the corresponding turn rate.

| Motion | Force or torque | Drag | Top speed |
|---|---|---|---|
| Engine, full throttle | 48000 | 1 (ship) + 599 (engine) = 600 | 80 m/s |
| Engine and thruster | 48000 + 72000 | 600 | 200 m/s |
| Cruise | 603 x 300 | 1 + 599 + 3 (`CRUISE_DRAG`) = 603 | 300 m/s |
| Strafe | 20000 | 600 | 33 m/s |
| Pitch, yaw | 50000 | 40000 | 1.25 rad/s (72 degrees per second) |
| Roll | 230000 | 141000 | 1.63 rad/s (93 degrees per second) |

Mass and inertia determine how quickly the ship reaches these speeds. Linear damping equals drag divided by mass (4 per second here). Angular damping equals angular drag divided by moment of inertia. See [engine kill and zone drag](#/guide/flight-response?section=engine-kill-and-zone-drag) for the effect of a zone on normal flight and cruise.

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

The hull has 1,600 hit points (`hit_pts`). The Navy Defender's `armor_scale_2` divides incoming hull damage by 1.3689, so it takes about 2,190 points of damage to destroy the hull. The three hull fuses `intermed_damage_smallship01` to `03` light when the hull falls to 400, 200 and 133 hit points. Each piece of external equipment has hit points of its own (750 and 1026 for the two gun types, 1000 for the thruster), and on a player's ship `PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE` (5) applies to them.

The shield's capacity is the sum of its generators' `max_capacity`. [[CEShieldGenerator::Update]] adds `regeneration_rate` per second if the ship can cover the generator's normal draw plus `rebuild_power_draw` (an extra 10 per second here).

The Navy Defender's shield drops at 15% capacity or less. Its 12 s `offline_rebuild_time` is a **minimum delay**. [[CEShield::CanActivate]] also requires charge above 15% and, when the phantom is present, no objects registered inside it. A ship can therefore finish the countdown and still have no shield.

## Lights, engine effects, cockpit and camera

On the client, [[CClientGameobj::CreateEquipFX]] creates an effect wrapper for each item. [[CEEngine::CEEngine]] uses `num_exhaust_nozzles = 2` to find `HpEngine01` and `HpEngine02`. The engine wrapper attaches `flame_effect` and either `trail_effect` (NPC) or `trail_effect_player` (player) to each nozzle.

Each `[Light]` section controls blinking. Lights with `always_on = false`, including both red `DockingLightRedSmall` lights, start switched off. See [running lights by hardpoint](#/guide/engine-and-light-upgrades?section=running-lights-by-hardpoint) for a single-lamp replacement.

At rest, the chase camera starts at `HpCockpit`, 5.5 m forward of the model origin. It adds `camera_offset` in ship coordinates. The pilot model attaches to `HpPilot`. See [flight speed, chase camera and space dust](#/guide/flight-response) for how the view moves during acceleration and turns.

:::media media/ship-anatomy/camera_offsets_annotated.png
caption: Chase camera placement uses HpCockpit plus 8 m up and 34 m aft. HpCockpitEx is unused.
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

The plain arrows inside a box go from a class to the class derived from it. The [object tree](#/tree/objects), the [server object tree](#/tree/server-objects), the [client object tree](#/tree/client-objects), the [equipment tree](#/tree/equipment) and the [archetype tree](#/tree/archetypes) list every class.

| Piece | Server | Client |
|---|---|---|
| Archetype | [[Archetype::CShipArchetype]] | the same, and the companion [[Archetype::CCliShipArchetype]]: materials, levels of detail, cockpit, camera, sounds, hit effects |
| Model and `.sur` | loaded: parts, hardpoints, collision hull | loaded, and drawn |
| [[CShip]] | built by [[CStarSystem::CreateShip]] from the loadout | built by [[MultiplayerCreateShip]] from the `CREATESHIP` record (archetype, equipment list, collision group health, position, velocity, throttle) |
| Physics body and controllers | authoritative for NPCs; in multiplayer [[PhySys::RCBegin]] keeps the server's copy of a player ship on the client's reported path | authoritative for the local player's own ship; in multiplayer [[PhySys::RCBegin]] keeps copies of NPCs and other players on the server's path |
| Equipment | [[CEquip]] objects with a [[CServerEquip]] listener each (gun fire, thrust, tractor) | [[CEquip]] objects with a [[CClientEquip]] effect wrapper each (flames, muzzle flashes, lights, shield bubble) |
| Damage | decided by [[CSrvEqObj]]: hull, groups, equipment, shield, power | applied from `DAMAGEOBJECT` by [[IClientImpl::SendServerDamageObject]] |

In single player both sides run in one process and share Common.dll's object database: the server creates the [[CShip]] and the client's [[CClientShipGameobj]] wraps the same object. In multiplayer each side has its own [[CShip]], built by the same [[CShip::Init]]. The [spawn trail](#/trail/spawning-a-ship) follows a ship from the server to a client.

## Configuration checks for a new ship

- Match each `[CollisionGroup] obj` to a model part. `dmg_hp` and `dmg_obj` place the cap on the hull. `group_dmg_hp` and `group_dmg_obj` place the matching cap on the detached part.
- For equipment that shares the hull's collision body, include the hardpoint CRC in the part's `hpid` list in the `.sur` file. The `hp_type` line controls dealer compatibility separately.
- Keep physics data identical on the server and clients. The [settings reference](../ini/decomp_extended.md) marks changes that must match, including `[Cruise] drop_on_empty_power` and `[Cargo] external_equipment_uses_hold`.

### Missing ship parts and invalid equipment

The original client can crash when ship data is incomplete. The decomp logs a warning and skips the affected part or item. See [crash offsets](../crash_offsets.md) to identify the failing lookup.

- A launcher whose `projectile_archetype` does not exist is left out of the ship ([[CEqObj::AllocEquip]]).
- A collision group in a save or packet that the archetype does not have is left out ([[CEqObj::LoadArchGroups]]); the client's ship screens skip it as well ([CA-014](../retail_bugs_fixed.md#ca-014) and [CB-006](../retail_bugs_fixed.md#cb-006)).
- A `dmg_obj` that names no `[Simple]` archetype attaches nothing ([[ArchGroup::AttachDamageObjs]]).
- A `.sur` part without a surface builds no body, and the ship's controllers are not attached to the missing body.
