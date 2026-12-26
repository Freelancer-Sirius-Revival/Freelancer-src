---
title: Adding a ship
summary: How a mod adds a new player ship with INI files. The example is a fast light fighter with an original model, its own engine and power plant, name, infocard and price that the ship dealer on Planet Manhattan sells.
cover: media/adding-a-ship/cover.svg
schematic: media/adding-a-ship/schematic.svg
tags: [Modding, Ships, Equipment]
audience:
  - modders
symbols:
  - Archetype::CShipArchetype
  - Archetype::CEngineArchetype
  - CGoodInfo
  - BaseData::SetMarketGood
depends_on: [adding-a-gun]
pipeline_test: false
---

## Scope

This guide adds a ship to the game with new INI files, so no stock file except `freelancer.ini` changes. The example is the Kestrel, a light fighter with the model of the Dagger. It flies 110 m/s instead of 80 m/s and turns faster than the original light fighters, but has only 900 hit points.

| File | Content | Step |
|---|---|---|
| `DATA\EQUIPMENT\mod_ship_equip.ini` (new) | Engine and power plant | [1](#/guide/adding-a-ship?section=step-1-engine-and-power-plant) |
| `DATA\SHIPS\mod_ship.ini` (new) | The ship | [2](#/guide/adding-a-ship?section=step-2-the-ship) |
| `DATA\EQUIPMENT\mod_ship_good.ini` (new) | Price and equipment | [3](#/guide/adding-a-ship?section=step-3-hull-and-package) |
| `DATA\EQUIPMENT\mod_ship_market.ini` (new) | Offer at a base | [4](#/guide/adding-a-ship?section=step-4-the-offer) |
| `EXE\ModShipText.dll` (new) | Name and infocard | [5](#/guide/adding-a-ship?section=step-5-the-texts) |
| `EXE\freelancer.ini` | Names of the new files | [6](#/guide/adding-a-ship?section=step-6-freelancer-ini) |

The sections refer to each other by nickname:

```mermaid
flowchart LR
  M["[BaseGood]<br/>MarketGood"] --> P["[Good] ship<br/>hull, addon"]
  P -->|hull| H["[Good] shiphull<br/>ship"]
  P -->|addon| E["[Engine], [Power]<br/>and other equipment"]
  H --> S["[Ship]"]
  S -->|ids_name, ids_info| T["ModShipText.dll"]
```

The blocks below show the files of a test in the repository. The test buys the ship, launches and measures its top speed.

## Step 1: Engine and power plant

`DATA\EQUIPMENT\mod_ship_equip.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/equip.ini
from: ^\[Engine\]
to: ^thrust_charge_rate
:::

- `max_force` and `linear_drag` set the top speed ([flight](#/guide/adding-a-ship?section=flight)).
- `flame_effect`, `trail_effect` and the sounds are those of an original light fighter.
- `capacity` is the energy for guns, `charge_rate` the energy that returns per second. The two `thrust` keys are the same for the thruster.

The reference documents the keys of the [engine](../ini/archetypes-and-equipment.md#engine), its [effects and sounds](../ini/client-world-fx-archetypes.md#6-engine) and the [power plant](../ini/archetypes-and-equipment.md#power).

To use an original engine and power plant, leave this step out and write their nicknames into the package in step 3, for example `ge_gf1_engine_01` and `ge_fighter_power01` of the Starflier.

## Step 2: The ship

`DATA\SHIPS\mod_ship.ini` has one `[Ship]` section and a `[CollisionGroup]` section for each wing. The [ship reference](../ini/archetypes-ships-solars-asteroids.md#ship) and the [client reference](../ini/client-world-fx-archetypes.md#3-ship) document all keys.

### Name and model

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/ship.ini
from: ^\[Ship\]
to: ^LODranges
:::

- `ship_class_ids` is the string id of the class name that the dealer shows: 923 light fighter, 924 heavy fighter, 925 freighter, 926 very heavy fighter, or an own text. 0 shows none.
- `ids_name` and the four `ids_info` keys are the numbers of the texts from step 5.
- `DA_archetype` is the model and `material_library` its textures. Without the model the ship is invisible and does not fly. Without the textures the preview at the dealer is empty, and in space the ship is visible only while another ship uses the same file.
- `LODranges` are the distances in metres at which the model changes to a simpler level of detail ([model parts](#/guide/ship-anatomy?section=model-parts-and-levels-of-detail)).

### Hull and hold

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/ship.ini
from: ^hit_pts
to: ^surface_hit_effects = 300
:::

- `hit_pts` is the strength of the hull without armour.
- The third value of `fuse` is the number of hit points at which the ship starts to smoke or burn. The example uses 25% and 12% of `hit_pts`.
- `nanobot_limit` and `shield_battery_limit` are the highest numbers that the ship can carry.

### Flight

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/ship.ini
from: ^mass
to: ^num_exhaust_nozzles
:::

These values and those of the engine decide how the ship flies:

| Property | Calculation | Starflier | Defender | Kestrel |
|---|---|---|---|---|
| Top speed | `max_force` / (`linear_drag` of ship + engine) | 80 m/s | 80 m/s | 66000 / 600 = 110 m/s |
| Turn rate | `steering_torque` / `angular_drag` | 1.67 rad/s | 1.25 rad/s | 30000 / 15000 = 2 rad/s |
| Turn delay | `rotation_inertia` / `angular_drag` | 0.25 s | 0.21 s | 2500 / 15000 = 0.17 s |
| Speed sideways | `strafe_force` / (`linear_drag` of ship + engine) | 33 m/s | 33 m/s | 24000 / 600 = 40 m/s |

- The turn rate is the highest speed of a turn, and the turn delay the time until the ship has 63% of it. A high turn rate with a short delay makes a ship agile. Freighters have 0.9 rad/s.
- The three values of `steering_torque`, `angular_drag` and `rotation_inertia` are for pitch, yaw and roll.
- `mass` does not change the top speed. It decides how fast the ship accelerates and how far it drifts.
- In cruise every ship flies 300 m/s. A thruster adds its force to `max_force`.

[Physics body and controllers](#/guide/ship-anatomy?section=physics-body-and-controllers) documents the calculation, and [Top speed from thrust and linear drag](#/guide/flight-response?section=top-speed-from-thrust-and-linear-drag) the way the speed changes over time.

### Hardpoints

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/ship.ini
from: ^shield_link
to: ^hp_type = hp_countermeasure_dropper
:::

A hardpoint is a named point of the model. Each `hp_type` line allows a type of equipment on some of them. The Kestrel takes guns of class 1 and 2 on all four gun hardpoints and class 3 on two. Without the lines the player can mount no gun, shield or thruster ([hardpoints](#/guide/ship-anatomy?section=hardpoints)).

`shield_link` connects the shield generator with the bubble around the ship. The bubble must fit the model, so the example takes the original one of the Dagger.

To find the names of the hardpoints of an original model, look at the `hp_type` lines of its ship in `shiparch.ini` and at the `addon` lines of its package in `goods.ini`.

### Cockpit and camera

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/ship.ini
from: ^cockpit
to: ^camera_turn_look_ahead
:::

`cockpit` is the file for the view from inside and must fit the model. `camera_offset` is the place of the chase camera: 9 m above and 33 m behind the cockpit. Use higher values for a larger ship ([camera](#/guide/flight-response?section=chase-camera-position-and-speed-look-ahead)).

### Wings that can break off

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/ship.ini
from: ^\[CollisionGroup\]
to: ^separation_explosion
:::

`obj` is a part of the model with its own `hit_pts`. When they are used up, the part breaks off with everything on its hardpoints. The second section, for the other wing, has the same keys. Without the sections the ship works, but no wing breaks off ([detachable collision groups](#/guide/ship-anatomy?section=detachable-collision-groups)).

### Short form

`inherit` copies the values of an original ship, so only the differences are necessary:

```ini
[Ship]
nickname = mod_ship01
inherit = bw_fighter
ids_name = 458753
hit_pts = 900
```

It must be above the keys that change a value. It does not copy `fuse` and `shield_link` ([ship `inherit`](../ini/archetypes-ships-solars-asteroids.md#ship-inherit)).

## Step 3: Hull and package

`DATA\EQUIPMENT\mod_ship_good.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/good.ini
from: ^\[Good\]
:::

The dealer sells a package: the hull and the equipment that the ship has when the player buys it. The hull must be above the package. Each `addon` is a nickname, a hardpoint or `internal`, and a number.

- The price in the shop is the price of the hull plus the prices of the addons, here 9,000 + 1,000. An addon without a good, such as the engine, costs nothing.
- The ship can launch only with an engine, a power plant and a scanner.
- Without `ge_s_tractor_01` it cannot collect loot.

A `[Loadout]` section is not necessary, because loadouts are for NPC ships ([Adding NPC patrols](#/guide/adding-npc-patrols?section=step-1-the-loadout)). The [engine guide](#/guide/engine-and-light-upgrades?section=ship-goods-and-the-starting-loadout) documents packages.

## Step 4: The offer

`DATA\EQUIPMENT\mod_ship_market.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/market.ini
from: ^\[BaseGood\]
:::

A ship dealer shows three ships at most, and Planet Manhattan (`Li01_01_Base`) already offers three. The first `MarketGood` line removes the Startracker, so that the new ship gets a place. Without this line the dealer shows the Kestrel in place of another ship.

The second line offers the package from step 3, not the hull. The economy guide documents the [values](#/guide/economy-and-dealers?section=offers-stock-level-and-reputation) and the [price of a ship](#/guide/economy-and-dealers?section=ship-price-and-trade-in).

## Step 5: The texts

`mod_ship_text.rc`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/ship/text.rc
from: ^STRINGTABLE
:::

[Texts in your own DLL](#/guide/adding-a-gun?section=step-6-texts-in-your-own-dll) describes how to build `ModShipText.dll` and how to calculate the numbers. They are 458753 to 458755 when the DLL is the seventh in `[Resources]`.

The infocard of a ship at the dealer has three parts:

| Key | Text | Example |
|---|---|---|
| `ids_info1` | Description | String 2 |
| `ids_info2` | Names of the values | 66608, the original text that all ships use |
| `ids_info3` | Values | String 3 |

The game does not calculate the values of a ship, so string 3 must repeat what the ship has. Its lines are in the order of the names: guns and turrets, armour, cargo space, batteries and nanobots, best and highest gun class, other equipment. The empty lines at its start are necessary, because text 66608 starts with a heading.

`ids_info` is the text that the player sees about this ship in space.

## Step 6: freelancer.ini

Add the DLL at the end of `[Resources]` and the four files at the end of `[Data]` in `EXE\freelancer.ini`:

```ini
[Resources]
DLL = ModShipText.dll

[Data]
equipment = equipment\mod_ship_equip.ini
ships = ships\mod_ship.ini
goods = equipment\mod_ship_good.ini
markets = equipment\mod_ship_market.ini
```

`equipment` must be above `goods`, and `goods` above `markets`. [Step 7 of the gun guide](#/guide/adding-a-gun?section=step-7-freelancer-ini) documents the order and the paths.

## Check in the game

Start a game, land on Planet Manhattan and open the ship dealer. The example costs 10,000 credits minus the value of the old ship.

:::media media/adding-a-ship/dealer.jpg
caption: The Kestrel at the ship dealer. The list on the right has three places, and the Startracker has given its place to the new ship.
alt: Ship dealer on Planet Manhattan. The Kestrel, a light fighter for 10,000 credits, is selected, with its model, description and seven values.
recipe: tools/harnesses/fl_probe/scenarios/modding_ship.ini
:::

Launch and fly with full throttle without cruise. The number at the lower right is the speed. It must be the top speed from the table in step 2.

:::media media/adding-a-ship/flight.jpg
caption: The Kestrel at full throttle. The display shows 110 m/s, the calculated top speed.
alt: The Kestrel from behind with a burning engine and trails at both wings. The display below shows 100% throttle and a speed of 110.
recipe: tools/harnesses/fl_probe/scenarios/modding_ship.ini
:::

Then search the log `%LOCALAPPDATA%\Freelancer\FLSpew.txt` for `ERROR` and `WARNING`. The new files add no such line when they are correct. The ship anatomy guide has a [list of checks for a new ship](#/guide/ship-anatomy?section=configuration-checks-for-a-new-ship).

## Mistakes

### Mistakes in the log

The lines are without the time and the source file at their start.

| Mistake | Effect | Line in the log |
|---|---|---|
| Wrong `ship` in the hull, or no `ships` line in `freelancer.ini` | Not for sale | `[Good] 0x99cd0a40 (mod_ship01_package) has no hull with an existing ship; it is not shown` |
| Wrong `hull` in the package, or the package above the hull | Not for sale | `[Good] mod_ship01_package names hull mod_ship1_hull, which is no earlier good; the good is left out` |
| Wrong `addon`, or `goods` above `equipment` | The part is missing. Without engine, power plant or scanner the ship cannot launch. | `[Good] mod_ship01_package names addon mod_ship1_engine, which is no equipment; the addon is left out` |
| Wrong nickname in `MarketGood` | Not for sale | `..\DATA\equipment\mod_ship_market.ini: [BaseGood] 0xa7303e0d (Li01_01_Base) names MarketGood mod_ship1_package, which does not exist; the line is left out` |
| The hull in `MarketGood` instead of the package | Not for sale | `..\DATA\equipment\mod_ship_market.ini: [BaseGood] 0xa7303e0d (Li01_01_Base) names MarketGood mod_ship01_hull, which is a hull; only the package of a ship can be sold` |
| Wrong hardpoint in an `addon` | The part is not visible | `Object (0xb8c49b8c (mod_ship01)) missing hardpoint (HpHeadlght) for item (0x870945cd (LargeWhiteSpecial))` |
| Wrong model path | The ship is invisible and does not fly | `[Ship] 0xb8c49b8c (mod_ship01) names DA_archetype ships\border_world\bw_fighter\bw_fightr.cmp, which cannot be loaded; it has no model` |
| Wrong path of a texture file | No preview at the dealer | `MaterialLib::Load(ships\border_world\bw_shps.mat) couldn't load file.` |
| Wrong or missing `cockpit` | No cockpit, and wrong cameras | `cockpit file not found '..\DATA\cockpits\corsair\bw_fightr.ini'` |
| Wrong shield in `shield_link` | No shield bubble | `Failed to create shield(0xb085480c) on hardpoint(HpMount). (Ignorable)` |
| No `mass` | The ship flies 990 m/s | `..\DATA\ships\mod_ship.ini: [Ship] 0xb8c49b8c (mod_ship01) has no mass; its mass is 1` |
| Wrong type in `hp_type` | The equipment cannot be mounted | `..\DATA\ships\mod_ship.ini: [Ship] 0xb8c49b8c (mod_ship01) names hp_type hp_gun_special1, which does not exist; the line is ignored` |
| Wrong `obj` in a `[CollisionGroup]` | The wing does not break off | `[CollisionGroup] of ship 0xb8c49b8c (mod_ship01) names obj bw_port_wing1_lod1, which is no part of ships\border_world\bw_fighter\bw_fighter.cmp; the group has no effect` |
| Wrong `fuse` | No smoke | `[Ship] 0xb8c49b8c (mod_ship01) names fuse 0x9e4a0c88 (intermed_damage_smallship2), which does not exist; the line has no effect` |
| Wrong `explosion_arch` | No explosion | `[Ship] 0xb8c49b8c (mod_ship01) names explosion_arch 0x999d8540 (explosion_li_fightr), which does not exist; there is no explosion` |
| Nickname of an original ship | The original ship stays | `[Ship] nickname = 0x860c7bc0 (bw_fighter) value is not unique. Aborted second version.` |

### Mistakes without a line in the log

| Mistake | Effect |
|---|---|
| Four offers at a base | The dealer shows only three |
| No engine, power plant or scanner in the package | The ship cannot launch. The button of the launch pad shows the reason. |
| No `material_library` | No preview at the dealer |
| `linear_drag` 0 in the engine | The ship flies 990 m/s |
| No `steering_torque` | The ship does not turn |
| No `hp_type` lines | The equipment cannot be mounted |
| No `ids_name` | No name in the list of the dealer |
| No `ids_info1`, `ids_info2` or `ids_info3` | "Object Unknown" instead of the text |
| No `DLL` line, or wrong text numbers | "IDS?" as the name, or the texts of other items |

## Multiplayer

The server and all clients need the same `equipment`, `ships`, `goods` and `markets` files and the same order of the lines in `[Data]`, because the network packets contain the number that a ship or an item gets when its section is loaded. With different files the same number names another ship or none.

- The server calculates damage, price and cargo space from its own files ([netcode authority](#/guide/netcode-authority)).
- Each client moves its own ship, so a client with other flight values flies differently ([ship updates](#/guide/netcode-ship-updates)).
- The text DLL is necessary only on the clients.
