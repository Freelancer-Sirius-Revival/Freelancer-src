---
title: Adding a gun
summary: How a mod adds a new gun with INI files. The example is a class 2 gun with its own shot, name, infocard and price that the equipment dealer on Planet Manhattan sells and the Starflier can mount.
cover: media/adding-a-gun/cover.svg
schematic: media/adding-a-gun/schematic.svg
tags: [Modding, Equipment, Effects]
audience:
  - modders
symbols:
  - Archetype::CGunArchetype
  - Archetype::CMunitionArchetype
  - CGoodInfo
  - BaseData::SetMarketGood
  - LoadClientINIData
depends_on: []
pipeline_test: false
---

## Scope

This guide adds a gun to the game with new INI files, so no stock file except `freelancer.ini` changes. The example is the Amber Lance: a slow plasma gun with more damage per shot and a longer range than the original guns of its class.

| File | Content | Step |
|---|---|---|
| `DATA\FX\mod_gun_effects.ini` (new) | Look of the shot | [1](#/guide/adding-a-gun?section=step-1-the-look-of-the-shot) |
| `DATA\EQUIPMENT\mod_gun_equip.ini` (new) | Projectile and gun | [2](#/guide/adding-a-gun?section=step-2-the-projectile), [3](#/guide/adding-a-gun?section=step-3-the-gun) |
| `DATA\EQUIPMENT\mod_gun_good.ini` (new) | Price and icon | [4](#/guide/adding-a-gun?section=step-4-the-good) |
| `DATA\EQUIPMENT\mod_gun_market.ini` (new) | Offer at a base | [5](#/guide/adding-a-gun?section=step-5-the-offer) |
| `EXE\ModGunText.dll` (new) | Name and infocard | [6](#/guide/adding-a-gun?section=step-6-texts-in-your-own-dll) |
| `EXE\freelancer.ini` | Names of the new files | [7](#/guide/adding-a-gun?section=step-7-freelancer-ini) |

The sections refer to each other by nickname:

```mermaid
flowchart LR
  M["[BaseGood]<br/>MarketGood"] --> G["[Good]<br/>equipment"]
  G --> W["[Gun]<br/>projectile_archetype"]
  W --> P["[Munition]<br/>const_effect"]
  P --> E["[Effect]<br/>vis_beam"]
  E --> B["[BeamBolt]"]
  W -->|ids_name, ids_info| T["ModGunText.dll"]
```

Start each new nickname with a prefix of your mod, such as `mod_`, so that it does not replace an original one. The model, the sounds, the icon and the flash effects of the example are original ones.

The blocks below show the files of a test in the repository. The test buys the gun, mounts it and shoots with it.

## Step 1: The look of the shot

`DATA\FX\mod_gun_effects.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/gun/effects.ini
from: ^\[BeamBolt\]
to: ^vis_beam
:::

`[BeamBolt]` draws a glowing head with a tail. The colours are red, green, blue from 0 to 255, and the lengths and widths are in metres. The [effect reference](../ini/client-world-fx-effects.md#13-beamspear-and-beambolt) documents each key. `[Effect]` gives the beam the name that the projectile uses. An effect from an Alchemy file (`.ale`) is also possible ([effect lookup](#/guide/alchemy-effects?section=effect-lookup-from-ini-nickname-to-alchemy-effect)).

`[BeamBolt]` must be above `[Effect]`. In the other order, or with a wrong `vis_beam`, the shot is invisible but still does damage.

To use the look of an original gun, leave this step out and write its effect into `const_effect` in step 2, for example `li_laser_02_proj`.

## Step 2: The projectile

`DATA\EQUIPMENT\mod_gun_equip.ini`, first section:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/gun/equip.ini
from: ^\[Munition\]
to: ^one_shot_sound
:::

- `hull_damage` is the damage of one hit. The armour of the target divides it: a hit on a weapons platform with an armour scale of 2.19 takes 27 points instead of 60.
- `energy_damage` is additional damage to shields. The base damage to a shield is half of `hull_damage` plus `energy_damage`. `weapon_type` multiplies it by the type of the shield ([weapon modifiers](../ini/world-data.md#11-weapon-modifier-table-data-weaponmoddb)).
- `lifetime` is the flight time in seconds. The range is `lifetime` × `muzzle_velocity` of the gun, here 1.6 × 500 = 800 m.
- `const_effect`, `munition_hit_effect` and `one_shot_sound` are the shot, the impact and the sound of the shot.

The [munition reference](../ini/archetypes-weapons.md#munition) documents the other keys.

## Step 3: The gun

The second section of the same file:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/gun/equip.ini
from: ^\[Gun\]
to: ^turn_rate
:::

- `ids_name` and `ids_info` are the numbers of the texts from step 6. The equipment dealer does not list a gun without `ids_name`.
- `DA_archetype` is the model, `HP_child` the hardpoint of the model that is attached to the ship, and `use_animation` the animation of a shot. A gun with a wrong model path is sold and mounted, but does not fire.
- `hp_gun_type` is the class: `hp_gun_special_1` to `hp_gun_special_10` for guns, `hp_turret_special_1` to `hp_turret_special_10` for turrets. The gun fits a hardpoint of the ship that has the same name in its `hp_type` lines ([hardpoints](#/guide/ship-anatomy?section=hardpoints)). The three gun hardpoints of the Starflier take class 1 and 2, and one of them class 3. The dealer does not list a gun that fits no hardpoint of the player's ship.
- `projectile_archetype` is the munition from step 2. The order of the two sections has no effect.
- `refire_delay` is the time between two shots in seconds, and `power_usage` the energy of one shot. A gun that needs more energy than the `capacity` of the ship's power plant (1000 on the Starflier) never fires.
- `turn_rate` is the speed in degrees per second at which the gun follows the mouse. The default is 15, the original guns of this class have 90.

These are the differences from the original gun of the same class:

| | Justice Mk II | Amber Lance |
|---|---|---|
| `hull_damage` | 20.4 | 60 |
| `refire_delay` | 0.12 s | 0.4 s |
| Damage per second | 170 | 150 |
| `power_usage` | 6.38 | 18 |
| Energy per second | 53 | 45 |
| `muzzle_velocity` | 750 m/s | 500 m/s |
| Range | 600 m | 800 m |

The [gun reference](../ini/archetypes-weapons.md#gun) documents the other keys, and the [client reference](../ini/client-world-fx-archetypes.md#9-gun-minedropper-countermeasuredropper-launchers) the effects and sounds.

## Step 4: The good

`DATA\EQUIPMENT\mod_gun_good.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/gun/good.ini
from: ^\[Good\]
:::

The good gives the gun a price, an icon and the model in the preview. Name and infocard are those of the gun. Without a good the gun can be in the loadout of a ship, but no dealer trades it. The [goods reference](../ini/goods-loadouts-constants.md#goods-files-good) documents the keys.

## Step 5: The offer

`DATA\EQUIPMENT\mod_gun_market.ini`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/gun/market.ini
from: ^\[BaseGood\]
:::

`Li01_01_Base` is Planet Manhattan. The values are the level of the player, the reputation, two stock values, the kind of offer and the price factor. The economy guide documents them for [offers](#/guide/economy-and-dealers?section=offers-stock-level-and-reputation) and [prices](#/guide/economy-and-dealers?section=market-price-of-a-good-at-a-base). For a second base, add another `[BaseGood]` section with the same `MarketGood` line.

## Step 6: Texts in your own DLL

The game reads names and infocards from the string tables of resource DLLs. Write the texts into `mod_gun_text.rc`:

:::excerpt tools/harnesses/fl_probe/scenarios/modding/gun/text.rc
from: ^STRINGTABLE
:::

Build the DLL in the "x86 Native Tools Command Prompt" of Visual Studio and copy it into `EXE`. A resource editor can also create it.

```bat
rc /nologo mod_gun_text.rc
link /nologo /dll /noentry /machine:x86 /out:ModGunText.dll mod_gun_text.res
```

The number of a text in the INI files is **position of the DLL × 65536 + number of the string**. The position is the place of the `DLL` line in the `[Resources]` section of `freelancer.ini`, counted from 1. The original file has six lines, so the new DLL has position 7:

- `ids_name` = 7 × 65536 + 1 = 458753
- `ids_info` = 7 × 65536 + 2 = 458754

If the section of your installation has more lines, calculate the numbers with your position. Add the line at the end, because a line in between changes the numbers of all later DLLs.

The infocard is a plain text here. The client adds the class to the name and calculates the list of values beside the infocard, so neither belongs in the texts. An infocard with headings and colours is an HTML resource in the RDL format, as in `EquipResources.dll`.

Without the DLL the gun works, but the dealer shows only "(Class 2)" as its name and no infocard text. To avoid the DLL during a test, use the numbers of an original gun: 263358 and 264358 show the texts of the Justice Mk II.

## Step 7: freelancer.ini

Add the DLL at the end of `[Resources]` and the four files at the end of `[Data]` in `EXE\freelancer.ini`:

```ini
[Resources]
DLL = ModGunText.dll

[Data]
effects = fx\mod_gun_effects.ini
equipment = equipment\mod_gun_equip.ini
goods = equipment\mod_gun_good.ini
markets = equipment\mod_gun_market.ini
```

Add only the lines, not the section names, because both sections exist. The game reads the files in the order of the lines, so `equipment` must be above `goods`, and `goods` above `markets`. The paths are relative to `DATA`.

## Check in the game

Start a game, land on Planet Manhattan and open the equipment dealer. If the player's ship has a free hardpoint, the purchase also mounts the gun.

:::media media/adding-a-gun/dealer.jpg
caption: The Amber Lance at the equipment dealer. The client calculates the values on the right from the keys of the gun and the munition.
alt: Equipment dealer on Planet Manhattan. The Amber Lance, class 2, for 1,200 credits is selected, with its infocard text and a list of seven values.
recipe: tools/harnesses/fl_probe/scenarios/modding_gun.ini
:::

| Line of the infocard | Calculation | Value |
|---|---|---|
| Gun/Missile Class | highest `hp_gun_type` | 2 |
| Hull Damage Per Shot | `hull_damage` | 60 |
| Shield Damage Per Shot | `hull_damage` × 0.5 + `energy_damage` | 30 |
| Range | `lifetime` × `muzzle_velocity` | 800 m |
| Projectile Speed | `muzzle_velocity` | 500 m/s |
| Refire Rate | 1 / `refire_delay` | 2.50 |
| Energy Usage | `power_usage` | 18 |

:::media media/adding-a-gun/shot.jpg
caption: Two shots on their way to a weapons platform. Each hit takes 60 hit points, as the platform of the test has no armour.
alt: A Starflier seen from behind fires an orange bolt with a long tail at a weapons platform. A second bolt is just in front of the platform.
recipe: tools/harnesses/fl_probe/scenarios/modding_gun.ini
:::

Then search the log `%LOCALAPPDATA%\Freelancer\FLSpew.txt` for `ERROR` and `WARNING`. The new files add no such line when they are correct.

## Mistakes

### Mistakes in the log

The lines are without the time and the source file at their start.

| Mistake | Effect | Line in the log |
|---|---|---|
| `goods` above `equipment` in `freelancer.ini`, or a wrong `equipment` in the good | Not for sale | `[Good] mod_gun01 names equipment mod_gun01, which does not exist; the good is left out` |
| Wrong path in `freelancer.ini` | The file is missing | `Cannot open goods file ..\DATA\equipment\mod_gun_good.ini` |
| Wrong `base` in the offer | Not for sale | `base name Li01_1_Base is unknown in market data file ..\DATA\equipment\mod_gun_market.ini` |
| Wrong nickname in `MarketGood`, no `goods` line, or `markets` above `goods` | Not for sale | `..\DATA\equipment\mod_gun_market.ini: [BaseGood] 0xa7303e0d (Li01_01_Base) names MarketGood mod_gun1, which does not exist; the line is left out` |
| No `ids_name` in the gun | The dealer does not list the gun | `..\DATA\equipment\mod_gun_market.ini: [BaseGood] 0xa7303e0d (Li01_01_Base) names MarketGood mod_gun01, whose equipment has no ids_name; the dealer does not list it` |
| Wrong name in `hp_gun_type` | As without `hp_gun_type` | `..\DATA\equipment\mod_gun_equip.ini: [Gun] 0xa4506c41 (mod_gun01) names hp_gun_type hp_gun_special2, which does not exist; the name is left out` |
| No `refire_delay` | The gun fires a shot in each frame until the energy is used up. | `..\DATA\equipment\mod_gun_equip.ini: [Gun] 0xa4506c41 (mod_gun01) has no refire_delay above 0; it fires a shot in each frame` |
| Wrong `projectile_archetype` | The dealer does not list the gun | `[Gun] 0xa4506c41 names projectile_archetype 0x985ba544, which does not exist; the gun fits no hardpoint` |
| `projectile_archetype` names other equipment | The dealer does not list the gun | `projectile_archetype of launcher 0xa4506c41 (mod_gun01) names 0xa4506c41 (mod_gun01), which is no projectile of this launcher; the launcher has no projectile` |
| Misspelt key, here `refire_delay` | The key has its default. | `..\DATA\equipment\mod_gun_equip.ini: line 28: [Gun]: unknown key refire_dealy; the line is ignored` |
| Wrong `const_effect`, or no `effects` line | Invisible shots | `Munition 0xadc0efc0 names const_effect 0xb1c02d41, which is in no effects file; its shots have no effect` |
| Wrong `vis_beam`, or `[Effect]` above `[BeamBolt]` | Invisible shots | `[Effect] 0xb1c02d41 couldn't find [VisBeam] mod_gun01_beam.` |
| Wrong model path | The gun does not fire | `[Gun] 0xa4506c41 (mod_gun01) names DA_archetype equipment\models\weapons\li_plasma_blastr.cmp, which cannot be loaded; it has no model` |
| DLL not in `EXE` | No name | `Couldn't load ModGunText.dll! Error code 126` |

A number such as `0xa4506c41` is the ID that the game calculates from a nickname.

### Mistakes without a line in the log

| Mistake | Effect |
|---|---|
| No `markets` line in `freelancer.ini` | Not for sale |
| No `DLL` line, or wrong text numbers | No name and no infocard, or the texts of other items |
| Class too high for the player's ship | The dealer does not list the gun |
| No `hp_gun_type` | The gun fits the hardpoints of all gun, turret and torpedo classes. The name and the infocard show no class. |
| `power_usage` above the capacity of the power plant | The gun does not fire |

The economy guide lists [more mistakes in offers](#/guide/economy-and-dealers?section=mistakes-that-remove-or-change-an-offer).

## Multiplayer

The server and all clients need the same `equipment`, `goods` and `markets` files and the same order of the lines in `[Data]`, because the network packets contain the number that an item gets when its section is loaded instead of its nickname. With different files the same number names another item or none.

- The server calculates the damage of a hit from the `hull_damage` in its own files ([player shots](#/guide/netcode-authority?section=player-shots-and-client-hit-reports)).
- The server calculates the price of a purchase from its own `goods` and `markets` files ([purchases](#/guide/netcode-authority?section=purchases-sales-and-player-trades)).
- The effects file and the text DLL are necessary only on the clients.
