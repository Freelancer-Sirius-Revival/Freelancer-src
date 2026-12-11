---
title: Anatomy of a ship, the Liberty Defender taken apart
summary: One stock ship taken apart into its archetype, model parts and levels of detail, hardpoints, mounted equipment, collision hull and collision groups, physics body and controllers, hit points and power, and what server and client each hold of it.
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

## In brief

A ship in Freelancer is assembled from five sources: one `[Ship]` section of `DATA/SHIPS/shiparch.ini` (the archetype), a compound model (`.cmp`) that holds the visible parts, their levels of detail and the hardpoints, a collision file (`.sur`) of the same name that holds the collision hull of each part, a loadout or save that lists the equipment and the hardpoint each item sits on, and a few `[CollisionGroup]` sections that name the parts which can be shot off. Common.dll turns these into one [[CShip]]: an object with a physics body pushed by controllers (engine, steering, thrusters), equipment held by an [[EquipManager]], collision groups held as [[ArchGroup]] records, and a power pool. Server and client both build that object with the same code; the server wraps it in a [[CSrvShip]] that decides damage, the client in a [[CClientShipGameobj]] that draws it and adds effects, lights and sounds.

This guide takes one ship apart: the Liberty Defender, archetype `li_elite`, as the Liberty Navy flies it with the loadout `li_n_li_elite_loadout01`. Where the player's ship package `le_package` of the ship dealer differs, the guide says so.

:::media media/ship-anatomy/ship_title.png
caption: The Liberty Navy Defender at rest near Planet Manhattan, from the front left
alt: A dark blue fighter with swept wings, seen from the front left and slightly above
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

## The archetype: one section, three readers

The `[Ship]` section of `li_elite` holds 68 lines of keys. [[Archetype::LoadShips]] creates an [[Archetype::CShipArchetype]] for it and hands each key down a chain of `Read` functions: [[Archetype::CShipArchetype::Read]] passes it to [[Archetype::CEqObjArchetype::Read]] first, which passes it to [[Archetype::CRootArchetype::Read]] first; a key no class takes goes to the client companion, an [[Archetype::CCliShipArchetype]] that only the client creates. The [archetype trail](#/trail/reading-a-ship-archetype) follows this path step by step. The server loads the same file without a companion factory, so the client-only keys are read and dropped there.

| Keys of `li_elite` | Value | Read by | Becomes |
|---|---|---|---|
| `nickname`, `type`, `ids_name`, `ids_info` | `li_elite`, `FIGHTER` | [[Archetype::CRootArchetype::Read]] | the id from [[CreateID]], the object type, name and infocard |
| `DA_archetype` | `ships\liberty\li_elite\li_elite.cmp` | [[Archetype::CRootArchetype::Read]] | the model, and through its name the `.sur` file |
| `hit_pts`, `mass`, `explosion_arch` | 1600, 150, `explosion_li_elite` | [[Archetype::CRootArchetype::Read]] | hull hit points, body mass, explosion |
| `fuse` (three lines) | `intermed_damage_smallship01..03` at 400, 200 and 133 hit points | [[Archetype::CEqObjArchetype::Read]] | fuses that light when the hull falls to that value |
| `shield_link` | `l_elite_shield01, HpMount, HpShield01` | [[Archetype::CEqObjArchetype::Read]] | the shield bubble, its hardpoint and the generator hardpoints |
| `steering_torque`, `angular_drag`, `rotation_inertia` | 50000 / 50000 / 230000, 40000 / 40000 / 141000, 8400 each | [[Archetype::CShipArchetype::Read]]; `rotation_inertia` the root | turning |
| `linear_drag`, `nudge_force`, `strafe_force`, `strafe_power_usage` | 1, 30000, 20000, 2 | [[Archetype::CShipArchetype::Read]] | straight-line handling |
| `hold_size`, `nanobot_limit`, `shield_battery_limit` | 30, 14, 14 | [[Archetype::CShipArchetype::Read]] | cargo and consumables |
| `hp_type` (17 lines) | see the hardpoint table | [[Archetype::CShipArchetype::Read]] | which equipment classes each hardpoint takes |
| `num_exhaust_nozzles`, `HP_bay_surface`, `HP_bay_external`, `HP_tractor_source`, `bay_door_anim` | 2, `HpBayDoor01`, `HpBayDoor02`, `HpTractor_Source`, `Sc_open baydoor` | [[Archetype::CShipArchetype::Read]] | engine nozzles, cargo bay and tractor beam |
| `max_bank_angle` | 30 | [[Archetype::CShipArchetype::Read]] | clamped to 180 degrees and stored in radians |
| `LODranges`, `material_library`, `envmap_material`, `surface_hit_effects` | `0, 75, 150, 1300` | [[Archetype::CCliObjArchetype::Read]] (client) | levels of detail, materials, hull hit effects |
| `cockpit`, `pilot_mesh`, `camera_offset`, `camera_*` | `cockpits\liberty\l_elite.ini`, `generic_pilot`, `8, 34` | [[Archetype::CCliShipArchetype::Read]] (client) | cockpit, pilot model, chase camera |

The `hp_type` lines name an equipment class and the hardpoints that accept it. [[Archetype::CShipArchetype::Read]] stores one entry per class:

:::excerpt Archetype::CShipArchetype::Read
from: if \(!reader.IsValue\("hp_type"\)\)
to: entry.Hardpoints.push_back\(hp\);
caption: An hp_type line becomes one entry of LegalHps: the class and its hardpoint names
:::

The `[CollisionGroup]`, `[Simple]` and `[LOD]` sections that follow a `[Ship]` belong to it; the loader numbers the collision groups from 4 upwards in the order they appear.

```mermaid
flowchart LR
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

## The model: nine parts and three levels of detail

`li_elite.cmp` is a compound model: a root part and eight parts fixed or hinged to it, each a `.3db` mesh of its own. [[Archetype::CRootArchetype::Load]] loads it on first use through the engine and, because its extension is not `.sph`, loads `li_elite.sur` from the same folder with [[PhyArch::LoadSurfaces]]. The server loads the model as well: it needs the part tree and the hardpoints for collisions, gun positions and launches, and creates no Direct3D device.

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

The meshes of all parts sit in three mesh libraries, one per level of detail: 1307 triangles at level 0, 783 at level 1 and 264 at level 2 (the bay doors have two levels). The model's own switch distances (100 m and 1000 m) are replaced on the client by the archetype's `LODranges = 0, 75, 150, 1300`. [[Archetype::ReadLODValue]] multiplies each distance by `[Graphics] lod_range_scale` of `decomp_extended.ini` (default 1) as it reads the key, and `ApplyArchLODRanges` in [[src/Freelancer/Client/Common/Graphics/ArchLod.cpp]] hands the ranges to the renderer multiplied by 0.700208. The renderer compares these ranges with the distance times the tangent of the camera's horizontal half-angle, 35 degrees at 4:3 (tan 35 degrees = 0.700208), so the factor cancels and the ranges act as metres at the standard field of view: the Defender is not drawn beyond 1300 m. With `lod_range_scale = 0.06` the measured cut-off lies between 70 and 80 m (1300 x 0.06 = 78 m). A narrower field of view keeps the ship and its detailed levels out to a greater distance. With the level-of-detail option below 0.75 the levels below `MinSpecLOD` (1 when `LODranges` has three or more values) get an empty range: on low detail the Defender starts at level 1. A `[LOD]` section with `obj = <part>` gives one part its own ranges; `li_elite` has none, so all parts share one list.

## Hardpoints: where everything attaches

A hardpoint is a named frame (a position and an orientation) inside one part of the model. A fixed hardpoint is rigid; a revolute hardpoint also has an axis and a minimum and maximum angle. Names starting with `Hp` are places for equipment and effects; names starting with `Dp` are the places where a damage cap is attached when a part breaks off. Positions below are in the ship's frame in metres (x right, y up, z backwards: the ship flies towards -z), computed from the part positions in the `.cmp`.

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

The model has hardpoints the archetype never names (`HpCloak01`, `HpRadar01`), and the `hp_type` lines name a gun class per hardpoint without any code checking a mounted item against them when the ship is built. The classes matter in two places: the ship preview of the equipment dealer ([[CShipViewControl]]) marks the free hardpoints whose class fits the selected gun or shield generator, and the server's check [[PlayerData::EquipmentExceedsShipSpecs]] compares the best gun and shield class of a player's equipment with the best the hull declares. Loadouts are not checked: the Navy loadout mounts the class 4 gun `li_gun01_mark04` on `HpWeapon03` and `HpWeapon04`, which take classes 1 to 3.

:::media media/ship-anatomy/hardpoints_equipment_annotated.png
caption: The hardpoints for equipment, from below, in front and to the left: guns, turret and torpedo (red), shield generator and bubble (blue), engine nozzles and thruster (orange), droppers (magenta)
alt: The Defender from below with coloured circles and the names of its weapon, shield, engine and dropper hardpoints
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

:::media media/ship-anatomy/hardpoints_other_annotated.png
caption: The other hardpoints, from above, behind and to the right: lights (yellow), contrails (cyan), cockpit camera and pilot (white), damage points (grey)
alt: The Defender from above and behind with the names of its light, contrail, cockpit and damage-point hardpoints
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

## Equipment: internal and external

Every line of the loadout becomes an [[EquipDesc]]; [[CEqObj::AddEquippedItem]] creates the equipment through [[CShip::AllocEquip]] (engine, thruster, tractor) or [[CEqObj::AllocEquip]] (all other classes), sets its hit points to the archetype's times the item's health, and connects external equipment to its hardpoint. Internal equipment has no hardpoint and no model; it lives in the hull. Internal equipment on a loadout line that names a hardpoint is mounted inside the hull all the same, and the hardpoint only gives a log line (`[Log] warn_internal_on_hardpoint`).

| Loadout line | Class | Where | Archetype values |
|---|---|---|---|
| `ge_le_engine_01` | [[CEEngine]] | internal | `max_force` 48000, `linear_drag` 599, `reverse_fraction` 0.2, `cruise_charge_time` 5 s, `cruise_power_usage` 20 |
| `infinite_power` | [[CEPower]] | internal | `capacity` 50000, `charge_rate` 50000, `thrust_capacity` 1000, `thrust_charge_rate` 1000 |
| `ge_s_scanner_02`, `ge_s_tractor_01` | [[CEScanner]], [[CETractor]] | internal | radar 5000 m, cargo scan 2000 m; beam 1500 m |
| `armor_scale_2` | [[CEArmor]] | internal | `hit_pts_scale` 1.3689 |
| `npc_shield01_mark03` | [[CEShieldGenerator]] | `HpShield01` | `max_capacity` 1124, `regeneration_rate` 1 per second, offline below 15 %, back after 12 s |
| `ge_s_thruster_01` | [[CEThruster]] | `HpThruster01` | `max_force` 72000, `power_usage` 165 per second |
| `li_gun01_mark03`, 3 x `li_gun01_mark04` | [[CEGun]] | `HpWeapon01` to `04` | one barrel each, `refire_delay` 0.12 s, `power_usage` 7.78 and 9.88 per shot |
| `li_turret02_mark01` | [[CEGun]] | `HpTurret01` | `refire_delay` 0.5 s, `power_usage` 20.38 per shot, `auto_turret` |
| `ge_s_cm_01` and 20 flares | [[CECounterMeasureDropper]], cargo | `HpCM01` | |
| `LargeWhiteSpecial`, 4 x `SlowSmallBlue`, 2 x `DockingLightRedSmall` | [[CELightEquip]] | lights | |
| 2 x `contrail01` | [[CEAttachedFX]] | `HpContrail01`, `02` | the `li_contrail` effect, scaled by the throttle |

The player's package `le_package` has the same engine, the power plant `li_elite_power01` (capacity 1500, 157 per second, thrust capacity 1000, 100 per second), the shield `shield01_mark02_hf` (895, 19.9 per second), no guns, no thruster and no armor.

A gun, shield generator, thruster or dropper brings a model of its own: [[CAttachedEquip]] creates an instance of it and joins the model's child hardpoint (`HP_child = HPConnect` for the guns) to the ship's hardpoint. Whether that instance gets a collision body of its own depends on the ship's `.sur`:

:::excerpt CAttachedEquip::Connect
from: unsigned long const hpCRC
to: m_Attachment = new CPhysAttachment\(\);
caption: A hardpoint listed in the parent part's .sur hardpoint list gives a non-physical attachment
:::

Every gun, turret, torpedo, shield, thruster and dropper hardpoint of the Defender is in the hull's list, so all equipment mounted there is a [[CNonPhysAttachment]]: it adds an entry to the ship's part map under the hardpoint's CRC and collides through the piece of the hull's surface that carries that CRC (next section). A hardpoint outside the list gives a [[CPhysAttachment]], which builds a body from the equipment's own `.sur` and welds it to the ship.

The shield is the exception among the external items. The generator on `HpShield01` holds capacity; the shield itself, a [[CEShield]] made by [[CEqObj::LinkShields]] from `shield_link`, is the bubble model `li_elite_shield.3db` on `HpMount`. Its `.sur` is about 20.5 m wide, 10.5 m high and 21.6 m long and becomes a phantom: a body that reports what enters it without pushing back.

:::media media/ship-anatomy/equipment_annotated.png
caption: The mounted equipment of the Navy loadout at its hardpoints; the engine, power plant, scanner, tractor and armor are internal
alt: The Defender with callouts naming each mounted gun, the turret, shield generator, shield bubble, thruster, dropper and the engine nozzle
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

## The collision hull

`li_elite.sur` holds one record per part that collides, keyed by the CRC of the part's name. Each record is a list of chunks:

:::excerpt src/Game/Common/Physics/PhyArch.cpp
from: if \(CallDacomStricmp\(chunkTag, "surf"\) == 0\)
to: current.NotFixed = 0;
caption: The chunks of one part in a .sur file: the surface, its extents and the free-part flag
:::

| Part | Extents (m) | Surface | Hardpoints listed |
|---|---|---|---|
| Root (marked `!fxd`) | x -7.0 to 7.0, y -3.5 to 2.3, z -6.4 to 8.5 | 14852 bytes | 13: `HpMount`, `HpShield01`, `HpCloak01`, `HpTorpedo01`, `HpWeapon01` to `05`, `HpThruster01`, `HpCM01`, `HpMine01`, `HpTurret01` |
| Port wing | x -5.4 to 1.5, part frame | 1268 bytes | `HpWeapon04` |
| Starboard wing | x -1.6 to 5.4, part frame | 1380 bytes | `HpWeapon03` |
| Spoiler | x -2.9 to 2.9, part frame | 3012 bytes | `HpCM01`, `HpMine01`, `HpTurret01` |
| Engine02 | part frame | 2004 bytes | `HpThruster01` |
| Engine01 | part frame | 604 bytes | none |

The canopy and the bay doors have no record and never collide. The root's surface covers the whole ship, wings included: [[PhySys::BuildIVPReal]] builds one body from it, and the other parts join the ship's part map without bodies of their own (they have no `!fxd` chunk, so `PhySys_BuildInstanceIVP_Real` keeps them with the ship). The surface is made of 20 convex pieces with 466 triangles, and each piece carries an id: 3 pieces with 104 triangles carry the root's, one piece each carries the id of the five other parts, and 12 pieces carry the CRC of a hardpoint (`HpWeapon01` to `05`, `HpTurret01`, `HpTorpedo01`, `HpShield01`, `HpThruster01`, `HpCM01`, `HpMine01`, `HpMount`), 12 to 16 triangles each for the equipment hardpoints and 100 for `HpMount`. The part map turns the id of a piece that is hit into a part or a piece of equipment. When a part is gone, [[PhySys::CPhySurfaceManager]] hides its pieces from collisions and rays. A part's own record (the wing's two pieces, wing and gun) becomes the body of the part when it breaks off and `PhySys_SplitInstance` makes it an object of its own.

The collision hull is coarser than the visible model: 466 triangles in 20 convex pieces against 1307 triangles of the model at level 0. The piece of `HpMount` is as large as the shield bubble and encloses the whole ship. Shots and collisions meet the collision hull, and the id of the piece that is hit decides which sub-object takes the damage: the hull, a collision group or a piece of equipment.

:::media media/ship-anatomy/hull_side_annotated.png
caption: The 20 pieces of the root record of li_elite.sur drawn over the ship (green), the piece of HpMount around it (blue)
alt: A green wireframe of convex pieces over the ship, inside a blue wireframe ellipsoid
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

:::media media/ship-anatomy/hull_top_annotated.png
caption: The same hull from above: the wing pieces follow the wings, the HpMount piece takes the outline of the shield bubble
alt: The collision hull from above, nose up, a blue twelve-sided outline around the green pieces
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

## Collision groups: parts that break off

Three `[CollisionGroup]` sections follow the `li_elite` section. Each names a part (`obj`), gives it hit points and says what happens when they run out:

| Group | Id | Part | `hit_pts` | `separable` | `root_health_proxy` | Cap left on the ship | Debris |
|---|---|---|---|---|---|---|---|
| `Starboard_Wing` | 4 | `Li_star_wing_lod1` | 267 | yes | true | `li_elite_dmg_star_wing_cap` at `DpStarboardwing` | `debris_small_ship`, mass 5 |
| `Port_Wing` | 5 | `Li_port_wing_lod1` | 267 | yes | true | `li_elite_dmg_port_wing_cap` at `DpPortwing` | `debris_small_ship`, mass 5 |
| `Spoiler` | 6 | `Li_Spoiler_lod1` | 400 | yes | true | `li_elite_dmg_Spoiler_cap` at `DpSpoiler` | `debris_small_ship`, mass 5 |

:::media media/ship-anatomy/groups_side_annotated.png
caption: The pieces of the hull coloured by the id they carry: root (grey), port wing (green), starboard wing (cyan), spoiler (yellow), engine parts (orange), equipment hardpoints (red), HpMount (blue)
alt: The collision hull in seven colours, from the front left
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

:::media media/ship-anatomy/groups_top_annotated.png
caption: The same pieces from above, nose up: each gun has a red piece of its own on the wing or the nose
alt: The coloured collision hull from above
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

A shot whose hull piece belongs to a group's part reaches [[CSrvEqObj::DamageGroup]] on the server. Armor divides the damage first (by 1.3689 for the Navy Defender); on a player's ship the group then divides it by `PLAYER_COLLISION_GROUP_HIT_PTS_SCALE` of `DATA/constants.ini` (3 in the stock data), so a player's wing holds 801 points of damage. With `root_health_proxy` the group passes the whole damage on to the hull as well:

:::excerpt CSrvEqObj::DamageGroup
from: A root-health-proxy group
to: return destroyed;
caption: A root-health-proxy group passes the original damage on to the hull
:::

At zero the server destroys the group with the fate "separated". [[CSrvEqObj::DestroyGroupContents]] destroys the external equipment on the part except lights and attached effects: the port wing takes the gun on `HpWeapon04` with it. [[ArchGroup::Destroy]] then attaches the cap to the ship, splits the part off as an object of its own with the group's mass, and pushes ship and part apart from the joint with `parent_impulse` 240 and `child_impulse` 7:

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
  Srv->>Srv: MunitionHit on sub-object 5 (Port_Wing)
  Srv->>Srv: DamageGroup: 267 points less the damage, the hull takes the damage too
  Srv->>Srv: DestroyGroup at 0: the gun on HpWeapon04 is destroyed
  Srv->>Grp: ApplyDamageList (multiplayer): Destroy, the wing splits off
  Srv->>Cli: DAMAGEOBJECT with the damage list
  Cli->>Grp: ApplyDamageList: Destroy, the client's copy splits off (in single player the shared object)
  %% anchor Srv -> CSrvEqObj
  %% anchor Grp -> ArchGroup::Destroy
  %% anchor Cli -> IClientImpl::SendServerDamageObject
```

:::media media/ship-anatomy/wing_breakoff.mp4
caption: A staged fuse destroys the collision group of the port wing with the fate debris: the wing and its gun fly off, the ship gets its push
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_wing.ini
:::

:::media media/ship-anatomy/wing_after_annotated.png
caption: Afterwards: the cap li_elite_dmg_port_wing_cap at DpPortwing, and the weapons list down from six entries to five
alt: The Defender from the port side without its port wing, a callout on the cap, the wing drifting away below and a yellow frame round the weapons list with five entries
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_wing.ini
:::

## The physics body and its controllers

[[CShip::InitPhysics]] builds the body with the archetype's mass (150) and, when `rotation_inertia` is given, an explicit inertia (8400 on each axis). Outside single player the body's centre of mass is pinned to the model origin. Nothing pushes the body by itself; controllers do, once per physics step:

- [[CEEngine]] pushes along the ship's forward axis with `max_force` times the throttle (times `reverse_fraction`, 0.2, in reverse) and draws `power_usage` times the throttle from the power pool (0 for this engine). In cruise it pushes with the total drag times `CRUISING_SPEED` (300 by default) after `cruise_charge_time` (5 s) and a ramp of `CRUISE_ACCEL_TIME` (5 s), and draws `cruise_power_usage` (20 per second).
- [[CSteering]] turns the ship with `steering_torque` times the steering input on each axis.
- [[CEThruster]] pushes forward with its `max_force` while the thrust capacitor can pay its `power_usage`; [[CStrafeEngine]] pushes sideways with `strafe_force` and [[CNudgeEngine]] along its nudge vector with `nudge_force`.

Drag is a damping that [[CShip::Update]] sets on the body every frame from the archetype, the engine and the zone the ship is in:

:::excerpt CShip::Update
from: float drag = shipArch->LinearDrag;
to: PhySys::SetDamping
caption: Linear and angular damping from the ship's and the engine's drag, set every frame
:::

A force against a drag proportional to speed gives a top speed of force divided by drag. For the Navy Defender:

| Motion | Force or torque | Drag | Top speed |
|---|---|---|---|
| Engine, full throttle | 48000 | 1 (ship) + 599 (engine) = 600 | 80 m/s |
| Engine and thruster | 48000 + 72000 | 600 | 200 m/s |
| Cruise | 603 x 300 | 1 + 599 + 3 (`CRUISE_DRAG`) = 603 | 300 m/s |
| Strafe | 20000 | 600 | 33 m/s |
| Pitch, yaw | 50000 | 40000 | 1.25 rad/s (72 degrees per second) |
| Roll | 230000 | 141000 | 1.63 rad/s (93 degrees per second) |

Mass and inertia set how fast the ship reaches these speeds: the linear damping is the drag divided by the mass (4 per second here), the angular damping the angular drag divided by the moment of inertia. A zone with a `drag_modifier` multiplies the drag; with `[Cruise] compensates_zone_drag` on (the default) the cruise force grows with it, so cruise speed stays at 300 m/s.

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

## Hit points, shield and power

The hull has 1600 hit points (`hit_pts`). Armor does not add points; the server divides hull and group damage by its `hit_pts_scale`, so the Navy Defender with `armor_scale_2` takes 2190 points of damage. The three hull fuses `intermed_damage_smallship01` to `03` light when the hull falls to 400, 200 and 133 hit points. Each piece of external equipment has hit points of its own (750 and 1026 for the two gun types, 1000 for the thruster), and on a player's ship `PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE` (5) applies to them.

The shield bubble's capacity is the sum of its generators' `max_capacity`. [[CEShieldGenerator::Update]] adds `regeneration_rate` per second while the shield is below full and the power pool can pay `rebuild_power_draw` (10 per second); below the `offline_threshold` the shield goes down and comes back after `offline_rebuild_time`.

The power plant fills two stores: the power pool for guns, shield and engine, and the thrust capacitor for thruster and strafing. With the player's `li_elite_power01` the pool holds 1500 and refills at 157 per second, while one `li_gun01_mark04` firing every 0.12 s draws 82 per second: two such guns firing together draw 165 per second and empty the pool in about three minutes. The Navy's four guns and turret draw about 350 per second; on `li_elite_power01` they empty it within 10 s. The thruster draws 165 per second from a capacitor of 1000 that refills at 100 per second, which gives about 15 s of thrust from full. The Navy's `infinite_power` refills 50000 per second and never runs dry.

:::media media/ship-anatomy/power_drain.mp4
caption: The four guns and the turret of the Navy loadout firing on li_elite_power01: the power gauge (framed) runs down within 10 s
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_power.ini
:::

:::media media/ship-anatomy/power_pair.png
caption: The power gauge before the first shot and after 10 s of fire, magnified in the row below
alt: Two views from the chase camera with the gauge window framed, and below them the gauge magnified: its top row full on the left and empty on the right
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_power.ini
:::

## Lights, engine effects, cockpit and camera

Lights, contrails and engine effects exist only on the client, as effect wrappers that [[CClientGameobj::CreateEquipFX]] makes for each piece of equipment. The engine wrapper attaches the engine's `flame_effect` and, for an NPC, its `trail_effect` (`trail_effect_player` on the player's ship) to each exhaust nozzle that [[CEEngine::CEEngine]] found: `HpEngine01` and `HpEngine02`, the names it builds from `num_exhaust_nozzles = 2`. The lights blink as their `[Light]` sections say; a light with `always_on = false`, such as the two red `DockingLightRedSmall`, starts switched off.

The cockpit view sits at `HpCockpit`, 5.5 m ahead of the origin. The chase camera starts from the same hardpoint and adds `camera_offset`: 8 m up and 34 m back, which puts it 8 m above and 28.5 m behind the origin, close to the model's `HpCockpitEx` at (0, 7, 34.5), which the camera does not read. The pilot model `generic_pilot` sits at `HpPilot`.

:::media media/ship-anatomy/camera_offsets_annotated.png
caption: From the port side: the cockpit camera at HpCockpit and the chase camera 8 m above and 34 m behind it
alt: The Defender from the side with a yellow box at its nose, a cyan box above and behind it and a line between them
recipe: tools/harnesses/fl_probe/scenarios/scene_ship_anatomy.ini
:::

## What the server holds and what the client holds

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
| Physics body and controllers | the authority | the same body and controllers; in multiplayer [[PhySys::RCBegin]] keeps the copies of other ships on the server's path |
| Equipment | [[CEquip]] objects with a [[CServerEquip]] listener each (gun fire, thrust, tractor) | [[CEquip]] objects with a [[CClientEquip]] effect wrapper each (flames, muzzle flashes, lights, shield bubble) |
| Damage | decided by [[CSrvEqObj]]: hull, groups, equipment, shield, power | applied from `DAMAGEOBJECT` by [[IClientImpl::SendServerDamageObject]] |

In single player both sides run in one process and share Common.dll's object database: the server creates the [[CShip]] and the client's [[CClientShipGameobj]] wraps the same object. In multiplayer each side has its own [[CShip]], built by the same [[CShip::Init]]. The [spawn trail](#/trail/spawning-a-ship) follows a ship from the server to a client.

## What you can change

- **Handling** in `shiparch.ini`: `linear_drag`, `angular_drag`, `steering_torque`, `rotation_inertia`, `mass`, `strafe_force`, `nudge_force`. The top speed depends on the engine's `max_force` and `linear_drag` in `engine_equip.ini` as much as on the ship. These values must be the same on server and clients, since both run the physics.
- **Hardpoints and classes**: `hp_type` lines decide what the dealer offers and what the server's check allows; the hardpoints themselves come from the model. A hardpoint added to the `.cmp` needs its CRC in the `hpid` list of the part's `.sur` record for the equipment on it to share the hull's collision pieces.
- **Collision groups**: `hit_pts`, `separable`, `root_health_proxy`, `destroy_parent`, `parent_impulse`, `child_impulse`, `mass`, `dmg_hp` / `dmg_obj` (caps on the ship), `group_dmg_hp` / `group_dmg_obj` (caps on the piece), `debris_type`, `separation_explosion`, `fuse`, `linked_equip`. `obj` must name a part of the model.
- **Levels of detail**: `LODranges` and `[LOD]` sections in `shiparch.ini`; `[Graphics] lod_range_scale` in `decomp_extended.ini` scales every range on the client.
- **Cameras**: `camera_offset` and the `camera_*` turn and acceleration keys; `HpCockpit` in the model.
- **Player scales**: `PLAYER_COLLISION_GROUP_HIT_PTS_SCALE` and `PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE` in `DATA/constants.ini`.
- **decomp_extended.ini**: `[Cruise] compensates_zone_drag` and `[Cruise] drop_on_empty_power` (client and server must match), `[Cargo] external_equipment_uses_hold` (must match), `[Damage] energy_damage_drains_power` (server), `[Steering] nudge_change_threshold`, `[Log] warn_internal_on_hardpoint`. The reference is [decomp_extended.md](../ini/decomp_extended.md).

## Differences from the original

With stock data a ship is built, flies and breaks apart as in the original. The decomp adds guards for data the original crashes on; each writes a line to the log and carries on ([deviations.md](../deviations.md#all-modules-guards-against-faults-the-original-also-has), [crash_offsets.md](../crash_offsets.md)):

- A launcher whose `projectile_archetype` does not exist is left out of the ship ([[CEqObj::AllocEquip]]).
- A collision group in a save or packet that the archetype does not have is left out ([[CEqObj::LoadArchGroups]]); the client's ship screens skip it as well (CA-014 and CB-006 in [retail_bugs_fixed.md](../retail_bugs_fixed.md)).
- A `dmg_obj` that names no `[Simple]` archetype attaches nothing ([[ArchGroup::AttachDamageObjs]]).
- A `.sur` part without a surface builds no body, and the ship's controllers are not attached to the missing body.

`[Graphics] lod_range_scale` (default 1, the original's distances) is the one key that changes how this guide's ship looks.

## Related

- Atlas: [Ships](#/atlas/ships), [Physics and collision](#/atlas/physics-and-collision), [Equipment and weapons](#/atlas/equipment-and-weapons).
- Trails: [an ini file becomes a ship archetype](#/trail/reading-a-ship-archetype), [a ship spawns on the server and appears on a client](#/trail/spawning-a-ship), [firing a gun](#/trail/firing-a-gun).
- Guides: [scene rendering, one space frame](#/guide/scene-rendering-frame-anatomy) for how the parts and levels of detail are drawn.
