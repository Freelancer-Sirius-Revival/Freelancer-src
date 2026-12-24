---
title: Ship goods, dealer listings and internal equipment
summary: How a ship good defines the starting loadout, which conditions list an item at the equipment dealer, and how the inventory mounts internal equipment by class. The example adds a second engine for the Liberty Defender at Planet Manhattan.
cover: media/engine-and-light-upgrades/cover.svg
schematic: media/engine-and-light-upgrades/schematic.svg
tags: [Equipment, Ships, Modding]
audience:
  - modders
  - contributors
symbols:
  - CNNInventory
  - CNNDealer
  - NNItemFilterMode
  - CEEngine
  - CELightEquip
  - PlayerData::ModifyEquipment
depends_on: []
pipeline_test: false
---

## Scope

This guide documents four parts of the equipment data and the client inventory code.

| Part | Data and code | Section |
|---|---|---|
| Starting loadout of a bought ship | `[Good]` with `category = ship` in `goods.ini`, `GoodInfoList::ReadGoodBlock` | [Ship goods](#/guide/engine-and-light-upgrades?section=ship-goods-and-the-starting-loadout) |
| Conditions for an item to be listed at the equipment dealer | [[NNItemFilterMode]] | [Listing conditions](#/guide/engine-and-light-upgrades?section=listing-conditions-in-nnitemfiltermode) |
| Buying and mounting internal equipment | [[CNNInventory::BuyFromDealer]], [[CNNInventory::ToggleEquip]], [[PlayerData::ModifyEquipment]] | [Buy and mount](#/guide/engine-and-light-upgrades?section=buy-and-mount-requests) |
| Sale and transfer restrictions for engines | `[Dealer]` and `[ShipDealer]` in `decomp_extended.ini` | [Sale and ship purchase](#/guide/engine-and-light-upgrades?section=engine-sale-and-ship-purchase) |

The stock game sells no engine, power plant, scanner or tractor beam: every ship receives them from its ship good, and `equipment\engine_good.ini` is empty. The dealer code handles these items when the data lists them.

Internal equipment has no hardpoint. [[CNNInventory::ToggleEquip]] equips one internal item per equipment class and unequips every other item of that class without comparing hardpoints. This replaces an engine, but it unequips all lights of a ship. The [light section](#/guide/engine-and-light-upgrades?section=lights-one-equipment-item-per-hardpoint) documents this and the data edits that change a single light.

The example used in all sections is `guide_engine`, a copy of `ge_lf_engine_01` with `max_force = 72000` and `cruise_charge_time = 2`, sold at Planet Manhattan (`Li01_01_base`). It raises the Liberty Defender's speed at full throttle from 80 m/s to 120 m/s and shortens the cruise charge time from 5 s to 2 s.

## Ship goods and the starting loadout

A ship good has one `hull` line and one `addon = <equipment nickname>, <hardpoint>, <count>` line per equipment item, with `internal` as the hardpoint of internal equipment. `GoodInfoList::ReadGoodBlock` in [[src/Game/Common/Archetypes/GoodList.cpp]] reads the lines and leaves out an `addon` that names no equipment, with an error in the log.

The Liberty Defender good in `DATA/EQUIPMENT/goods.ini`:

```ini
[Good]
nickname = le_package
category = ship
hull = le_hull
addon = ge_le_engine_01, internal, 1
addon = li_elite_power01, internal, 1
addon = ge_s_scanner_01, internal, 1
addon = ge_s_tractor_01, internal, 1
addon = shield01_mark02_hf, HpShield01, 1
addon = LargeWhiteSpecial, HpHeadlight, 1
addon = SlowSmallBlue, HpRunningLight01, 1
addon = SlowSmallBlue, HpRunningLight02, 1
addon = SlowSmallBlue, HpRunningLight03, 1
addon = SlowSmallBlue, HpRunningLight04, 1
addon = contrail01, HpContrail01, 1
addon = contrail01, HpContrail02, 1
addon = DockingLightRedSmall, HpDockLight01, 1
addon = DockingLightRedSmall, HpDockLight02, 1
```

| Lines | Count | Equipment class |
|---|---|---|
| `internal` | 4 | [[CEEngine]], power plant, scanner, tractor beam |
| `HpShield01` | 1 | Shield generator |
| `HpHeadlight`, `HpRunningLight01` to `04`, `HpDockLight01` and `02` | 7 | [[CELightEquip]] |
| `HpContrail01` and `02` | 2 | [[CEAttachedFX]] |

The ship has one [[CEEngine]]. `HpEngine01` and `HpEngine02` are hardpoints of the [Defender model](#/guide/ship-anatomy) where the client draws its flame effect, not `addon` lines.

Three data edits change the engine of a ship, each for a different set of ships.

| Edit | Applies to |
|---|---|
| Change the engine `addon` line of the ship good. | Ships bought after the change. |
| Change `max_force` in the `[Engine]` section of the existing engine. | Every loadout with that engine nickname, including existing saves. |
| Add a new `[Engine]`, a `[Good]` and a `MarketGood` line. | Ships whose pilot buys and mounts the new engine. |

The rest of the guide uses the third edit.

## Listing conditions in NNItemFilterMode

[[NNItemFilterMode]] returns the inventory tab of an equipment archetype. The dealer window and the player inventory both call it. It returns `NN_FILTER_NONE`, and the item is not listed, in two cases:

1. The equipment section has no `ids_name`. The `ids_name` of the good does not count.
2. No `[Good]` exists whose `equipment` key names the archetype.

The original also returns `NN_FILTER_NONE` while the player is docked and the market price of the good at the base is 0. Now such equipment is listed. If the `price` of the good itself is 0, the equipment is [fixed](../deviations.md#weapons-equipment-and-objects): the player cannot unmount, sell or transfer it.

Otherwise the tab is the filter of the item's `hp_type` in [`hardpoint_types.ini`](../ini/world-data.md#13-hardpoint-types-data-hardpoint_types), or without one follows from its class. Engines, power plants, scanners and tractor beams are listed on the cargo bay tab (`NN_FILTER_CARGO_BAY`), the fourth tab of the dealer window. Nanobots and shield batteries are on the same tab.

:::excerpt NNItemFilterMode
from: arch == nullptr
to: return NN_FILTER_CARGO_BAY;
caption: The two NN_FILTER_NONE conditions and the cargo bay tab for HP_TYPE_INTERNAL.
:::

## Example data for guide_engine

The stock INI files are binary (`BINI`). [Decode a file to text](../ini/parsers.md#turning-a-bini-file-into-text) before editing it; `INIReader` reads both forms. Use a separate installation and save, because the save will contain the new engine.

### Engine section

In `DATA/EQUIPMENT/engine_equip.ini`, copy the complete `[Engine]` section of `ge_lf_engine_01` and change three lines in the copy:

```ini
nickname = guide_engine
max_force = 72000
cruise_charge_time = 2
```

The copy keeps `linear_drag = 599` and `ids_name = 263687`, so it is listed as "Liberty Fighter Engine".

`ge_lf_engine_01` (Liberty Fighter) and `ge_le_engine_01` (Liberty Advanced Fighter) both have `max_force = 48000` and `linear_drag = 599`, so an unmodified `ge_lf_engine_01` does not change the Defender's speed.

### Goods

Add two goods to `DATA/EQUIPMENT/engine_good.ini`, which `[Data]` in `EXE/freelancer.ini` already loads. The good for `ge_le_engine_01` meets listing condition 2 for the engine that the Defender already has.

```ini
[Good]
nickname = ge_le_engine_01
equipment = ge_le_engine_01
category = equipment
price = 2000
combinable = false
item_icon = equipment\models\commodities\nn_icons\equipicon_engine.3db
ids_name = 263688
ids_info = 264688

[Good]
nickname = guide_engine
equipment = guide_engine
category = equipment
price = 1250
combinable = false
item_icon = equipment\models\commodities\nn_icons\equipicon_engine.3db
ids_name = 263687
ids_info = 264687
```

### Market lines

In `DATA/EQUIPMENT/market_misc.ini`, add two lines to the `[BaseGood]` section with `base = Li01_01_base`. The fields are `MarketGood = <good>, <level>, <reputation>, <min stock>, <max stock>, <type>, <price multiplier>`. The [economy guide](#/guide/economy-and-dealers?section=offers-stock-level-and-reputation) describes their effect at the dealers and the [market reference](../ini/world-data.md) each field.

```ini
[BaseGood]
base = Li01_01_base
MarketGood = guide_engine, 0, -1, 10, 10, 0, 1
MarketGood = ge_le_engine_01, 0, -1, 0, 0, 1, 1
```

| Line | Stock | Type | Result |
|---|---|---|---|
| `guide_engine` | 10 | 0: the base sells and buys | The dealer offers the engine for 1,250 credits. |
| `ge_le_engine_01` | 0 | 1: the base only buys | The base has a price of 2,000 credits for the engine and does not offer it. |

## Buy and mount requests

> The recordings and the request sequence of this section are from before [`hardpoint_types.ini`](../ini/world-data.md#13-hardpoint-types-data-hardpoint_types). Engines, power plants, scanners, tractor beams, repair droids, armor and cloaking devices are now mounted like weapons: `hp_type = hp_engine` in the `[Engine]` section, a hardpoint of that type on the ship, no switch that replaces the old engine. The dealer sells an engine only while the engine hardpoint is free (`[EquipmentDealer] require_free_hardpoint`), so unmount the old one first. The sequence below still applies to items without a hardpoint, such as lights.

### BuyFromDealer

[[CNNInventory::BuyFromDealer]] sends one of two requests for an item of the cargo bay tab at the equipment dealer.

| Condition | Request | Result |
|---|---|---|
| `[EquipmentDealer] mount_internal_on_buy = true` (default), count 1, not a nanobot or shield battery, and `HasEquippedOfClass` returns false | `ReqAddPlayerMountedCargo` | The item is added equipped. |
| Otherwise | `ReqAddPlayerCargo` | The item is added to the cargo hold, not equipped. |

The Defender has an equipped engine, so `HasEquippedOfClass` returns true and `guide_engine` is added to the cargo hold.

### ToggleEquip for an item without a hardpoint

The mount control is the switch at the upper left of the item icon. A click on the icon selects the row and sends no request.

For an item that is not on the weapons or equipment tab, [[CNNInventory::ToggleEquip]] does the following at the equipment dealer when the switch equips the item:

1. It reads the equipment class of the item with `GetClassType()`.
2. For every other loadout item with the same class it sends `ReqModifyPlayerEquip` with `equipped = false`.
3. It sends `ReqModifyPlayerEquip` with `equipped = true` for the item.

On the server, [[PlayerData::ModifyEquipment]] finds the item by its inventory ID and sets hardpoint, count, health and the equipped flag, but not the archetype. An engine is therefore replaced by a second inventory item, and the unequipped engine stays in the cargo hold.

:::excerpt CNNInventory::ToggleInternalItem
from: if \(otherArch->GetClassType
to: SetItemEquipped\(&other, false\)
caption: ToggleInternalItem, which ToggleEquip calls for internal equipment, skips items of another class and unequips the rest. It does not compare hardpoints.
:::

```mermaid
flowchart TD
  Buy["BuyFromDealer: guide_engine"] --> Hold["ReqAddPlayerCargo<br/>Second engine in the cargo hold"]
  Hold --> Switch["ToggleEquip on guide_engine"]
  Switch --> Old["ReqModifyPlayerEquip<br/>ge_le_engine_01 equipped = false"]
  Old --> New["ReqModifyPlayerEquip<br/>guide_engine equipped = true"]
  New --> Save["WriteLoadout: one cargo line, one equip line"]
  %% anchor Buy -> CNNInventory::BuyFromDealer
  %% anchor Switch -> CNNInventory::ToggleEquip
  %% anchor Old -> PlayerData::ModifyEquipment
  %% anchor New -> PlayerData::ModifyEquipment
  %% anchor Save -> src/Game/Server/CharacterFile.cpp
```

:::media media/engine-and-light-upgrades/dealer.mp4
caption: Purchase: the balance changes from 15,000 to 13,750 credits. Mount switch on the new engine: the switches of both engines change. Selecting ge_le_engine_01 for sale: the sale is not possible.
alt: The pilot buys the first engine of the dealer list, clicks its mount switch and selects the Liberty Advanced Fighter Engine.
symbols: [CNNInventory::BuyFromDealer, CNNInventory::ToggleEquip, CNNDealer]
recipe: tools/harnesses/fl_probe/equipment_comparison.py
:::

### Save records of the two engines

`WriteLoadout` in [[src/Game/Server/CharacterFile.cpp]] writes one line per inventory item, starting with the ID of the equipment nickname.

| Item state | Line |
|---|---|
| Not equipped | `cargo = <nickname ID>, <count>, , <health>, <mission flag>`. The health field is empty for health 1. |
| Equipped, internal | `equip = <nickname ID>, , <health>`. The hardpoint field is empty. |
| Equipped on a hardpoint | `equip = <nickname ID>, <hardpoint>, <health>` |

:::excerpt src/Game/Server/CharacterFile.cpp
from: if \(!item.Equipped\)
to: "base_equip" : "equip"
caption: WriteLoadout formats the cargo line and the two forms of the equip line.
:::

The engine lines of two decoded single-player saves. `3166720004` is the ID of `ge_le_engine_01` and `2768659274` is the ID of `guide_engine`.

```ini
; After the purchase
equip = 3166720004, , 1
cargo = 2768659274, 1, , , 0

; After ToggleEquip on guide_engine
cargo = 3166720004, 1, , , 0
equip = 2768659274, , 1
```

`WriteLoadout` skips an item whose equipment archetype is not loaded, so a save written after `guide_engine` is removed from `engine_equip.ini` has no line for it.

## Speed and cruise charge time

At full throttle without thruster, the speed is the engine force divided by the sum of engine drag and hull drag ([flight guide](#/guide/flight-response)). The Defender hull (`li_elite` in `shiparch.ini`) has `linear_drag = 1`.

| Engine | `max_force` | `linear_drag` engine + hull | Speed | `cruise_charge_time` |
|---|---|---|---|---|
| `ge_le_engine_01` | 48,000 | 599 + 1 | 80 m/s | 5 s |
| `guide_engine` | 72,000 | 599 + 1 | 120 m/s | 2 s |

While cruise is engaged, [[CEEngine::Update]] adds the update time to `m_CruiseChargeTimeElapsed` and sends `ENGINE_CRUISE_STATE_CHANGED` with `CRUISE_STATE_CHARGED` when the value reaches `cruise_charge_time`. The ship accelerates to cruise speed after that.

:::excerpt CEEngine::Update
from: if \(prev < engineArch->CruiseChargeTime
to: Notify\(INotify::ENGINE_CRUISE_STATE_CHANGED
caption: CEEngine::Update sends CRUISE_STATE_CHARGED in the update in which the elapsed time crosses the charge time.
:::

:::media media/engine-and-light-upgrades/engine-flight.mp4
caption: Two Defenders at the same start position with the same throttle and cruise commands. The bars are the recorded speed on a 300 m/s scale. Stock engine: 80 m/s, cruise acceleration after 5 s. guide_engine: 120 m/s, cruise acceleration after 2 s.
alt: Two speed bars. The upper settles at 80 m/s and the lower at 120 m/s. The lower bar starts to rise towards 300 m/s three seconds before the upper.
symbols: [CEEngine::Update, CShip::CollectForceComponents]
recipe: tools/harnesses/fl_probe/equipment_comparison.py
:::

The stock infocard `264687` states a theoretical speed of 0. With `[Inventory] extra_equipment_stats = true` in `decomp_extended.ini` (the default), [[src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp]] appends the speed calculated for the player's current hull and the cruise charge time to the card.

## Engine sale and ship purchase

Three [dealer settings](../ini/decomp_extended.md#dealer) in `decomp_extended.ini` restrict the sale and the transfer of engines.

| Setting | Default | Effect |
|---|---|---|
| `[Dealer] unsellable_classes` | `engine` | An item of a listed class cannot be sold to the equipment and commodity dealers. The test is the equipment class, so it also applies to an unequipped engine in the cargo hold. The message is "You can't sell your engine". |
| `[Dealer] untransferable_classes` | `engine` | An item of a listed class cannot be moved between the old and the new ship in the **Cargo Transfer** window of the ship dealer. |
| `[ShipDealer] classes_left_on_old_ship` | `engine, scanner, tractor, power` | [[CNNInventory::TransferEquipmentFromDealer]] does not move items of a listed class to the new ship. |

Without `engine` in `unsellable_classes`, the dealer also buys the equipped engine, and the server does not check that a ship has an engine.

Example: a player with both engines in the inventory buys a Patriot (`lf_package`). The engines stay on the Defender, and the purchase credits each at `[Economy] used_equipment_resale_fraction` (default 0.3) of its market price:

| Position | Credits |
|---|---|
| Balance before the purchase | 13,750 |
| Patriot price | 7,600 |
| Credit for `guide_engine` | 375 |
| Credit for `ge_le_engine_01` | 600 |
| Price shown in the Cargo Transfer window | 6,625 |
| Trade-in value of the Defender | 8,320 |
| Balance after the purchase: 13,750 + 8,320 - 6,625 | 15,445 |

The save written after the purchase contains neither Defender engine; the Patriot has `ge_lf_engine_01` from its own ship good.

:::media media/engine-and-light-upgrades/spare-engine.png
caption: Cargo Transfer window of the ship dealer. Both Defender engines are on the dealer side. Ship price 6,625 credits, balance 13,750 credits.
alt: The cargo transfer screen with two engines in the right list, a ship price of 6,625 and 13,750 credits in the inventory.
symbols: [CNNInventory::TransferEquipmentFromDealer, CNNDealer]
:::

## Power plants, scanners and tractor beams

These three classes report `HP_TYPE_INTERNAL` like engines, so the listing conditions, the two `BuyFromDealer` requests and the class comparison in `ToggleEquip` apply unchanged. Each item needs an `ids_name` on its section in `misc_equip.ini`, a `[Good]` and a `MarketGood` line.

The values in the table are from `misc_equip.ini`.

| Replacement | Changed values | Code |
|---|---|---|
| `li_elite_power01` by `li_fighter_power01` | `capacity` 1,500 to 1,300, `charge_rate` 157 to 126. `thrust_capacity` 1,000 and `thrust_charge_rate` 100 are equal. | [[CEPower::Update]] charges the two pools separately. |
| `ge_s_scanner_01` by `ge_s_scanner_02` | `range` 2,500 to 5,000. `cargo_scan_range` 2,000 is equal. | [[CEScanner::GetRadarRange]], [[CEScanner::GetCargoScanRange]] |
| `ge_s_tractor_01` by a copy with `max_length = 2200` | `max_length` 1,500 to 2,200. `reach_speed` 2,000 is equal. | [[CETractor::GetRange]] |

:::media media/engine-and-light-upgrades/dealer.png
caption: Cargo bay tab at the Manhattan equipment dealer with goods and market lines for all three classes. Left: the Defender's power plant, scanner and tractor beam. Right: the dealer stock. All goods in the picture use the engine icon.
alt: The dealer lists Liberty Heavy and Light Fighter Powerplants, Scanner, Deep Scanner and Light Tractor Beam on the cargo bay tab.
symbols: [CNNInventory, CEPower, CEScanner, CETractor]
:::

## Lights: one equipment item per hardpoint

### Light records in the ship good and the save

Each of the Defender's seven lights is a separate `addon` line with a hardpoint name and a separate `equip` line in the save. To change one light, change one of these lines.

Example: a different light on `HpRunningLight03`. Add a `[Light]` section to `DATA/EQUIPMENT/light_equip.ini`. `avg_delay` and `blink_duration` are the values of `SlowSmallBlue`.

```ini
[Light]
nickname = guide_lamp
inherit = SmallBlue
color = 255, 75, 15
glow_color = 255, 75, 15
min_color = 64, 15, 0
bulb_size = 0.12
glow_size = 0.9
avg_delay = 2
blink_duration = 3
```

For ships bought after the change, replace the `HpRunningLight03` line of `le_package`. For an existing ship, replace the corresponding `equip` line in a text save.

```ini
; goods.ini, le_package
addon = guide_lamp, HpRunningLight03, 1

; Text save
equip = guide_lamp, HpRunningLight03
```

[[src/Freelancer/Client/Common/CliArch.cpp]] copies `color` to `glow_color` only while all three glow channels are 0. `Blue` sets `color` and no `glow_color`, so every section that inherits from it, including `SmallBlue`, has a blue `glow_color` and keeps it when only `color` is changed. Set `glow_color` for the halo and `min_color` for the dark phase of the blink. The [light reference](../ini/archetypes-and-equipment.md) lists the other keys.

:::media media/engine-and-light-upgrades/light-colors.png
caption: Rear view of one Defender, three captures. Only HpRunningLight03 (left) changes. First: SlowSmallBlue. Second: colour changed, glow_color inherited, blue halo. Third: glow_color set, orange halo.
alt: The left spoiler light is blue, then pink with a blue halo, then orange. The right light is blue in all three captures.
symbols: [CELightEquip, Archetype::CCliEQLightArchetype::Read]
recipe: tools/harnesses/fl_probe/equipment_comparison.py
:::

### Lights at the equipment dealer

The stock `[Light]` sections have no `ids_name`, so [[NNItemFilterMode]] returns `NN_FILTER_NONE` for them (listing condition 1) and the inventory lists no lights, even with a priced good for `SlowSmallBlue`.

`[Equipment] light_hp_type` in `decomp_extended.ini` sets the hardpoint type that lights report (default `none`). With `internal`, a light with an `ids_name`, a `[Good]` and a market price is listed on the cargo bay tab, and equipping it executes the branch of [[CNNInventory::ToggleEquip]] for items without a hardpoint, which unequips every other light. Result on the Defender, from the decoded save:

| Before | After equipping the new light |
|---|---|
| 4 `SlowSmallBlue` equipped on `HpRunningLight01` to `04` | 4 `cargo` lines |
| 1 `LargeWhiteSpecial` equipped on `HpHeadlight` | 1 `cargo` line |
| 2 `DockingLightRedSmall` equipped on `HpDockLight01` and `02` | 2 `cargo` lines |
| 1 new light in the cargo hold | 1 `equip` line with an empty hardpoint field |

With `[Equipment] attached_fx_hp_type = internal`, `ToggleEquip` executes the same branch for [[CEAttachedFX]] items, so equipping a third item of that class unequips both `contrail01` items of the Defender.

The inventory has no control that selects a hardpoint for an item of the cargo bay tab. Replacing one light or one contrail at the dealer requires a change to `ToggleEquip` and to the dealer window.
