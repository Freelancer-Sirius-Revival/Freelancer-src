---
title: Equipment dealers and ship upgrades
summary: Sell a faster engine on Manhattan, follow it through a ship trade and change one running light without displacing the others.
cover: media/engine-and-light-upgrades/cover.svg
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

## Engine upgrades on Manhattan

Freelancer gives the Liberty Defender an engine when you buy the ship. The original markets never offer a replacement, but the equipment dealer can install one. With three INI edits, the Defender in this test went from **80 to 120 m/s** and charged for cruise in **two seconds instead of five**. The upgrade survived a save and reload. Trading the ship for a Patriot sold both engines.

Running lights need a different control. In a separate test, mounting a single lamp through the same inventory tab removed all four running lights, the headlight and both docking lights. The dealer replaces everything in the same equipment class, even when each item has a separate mount.

:::media media/engine-and-light-upgrades/engine-flight.mp4
caption: Two Defenders start at rest and receive the same throttle and cruise commands. The bars show measured speed against 300 m/s. The replacement starts accelerating into cruise three seconds earlier.
alt: The stock engine settles at 80 m/s and the test engine at 120 m/s. While the stock engine is still charging, the upgraded ship accelerates toward 300 m/s.
symbols: [CEEngine::Update, CShip::CollectForceComponents]
recipe: tools/harnesses/fl_probe/equipment_comparison.py
:::

## Ship packages, equipment and market stock

The Defender's `le_package` in `DATA/EQUIPMENT/goods.ini` supplies the starting loadout. These entries show the engine, other internal equipment and two pairs of external attachments.

```ini
addon = ge_le_engine_01, internal, 1
addon = li_elite_power01, internal, 1
addon = ge_s_scanner_01, internal, 1
addon = ge_s_tractor_01, internal, 1
addon = SlowSmallBlue, HpRunningLight03, 1
addon = SlowSmallBlue, HpRunningLight04, 1
addon = contrail01, HpContrail01, 1
addon = contrail01, HpContrail02, 1
```

One [[CEEngine]] drives the ship. Its two exhaust nozzles, `HpEngine01` and `HpEngine02`, tell the client where to draw the effects. Each [[CELightEquip]] and [[CEAttachedFX]] occupies a named location on the [Defender model](#/guide/ship-anatomy). Two copies of `contrail01` produce two trails.

| Change | Edit | Who sees it |
| --- | --- | --- |
| Supply a different engine with the hull | `addon` in the ship package | Pilots who buy that package afterward |
| Increase the force of an existing engine | `max_force` in its `[Engine]` section | Every loadout using that nickname, including existing saves |
| Offer an optional upgrade | New `[Engine]`, `[Good]` and `MarketGood` | Pilots who buy and mount the new item |

### Engine definition

Use a test installation and a disposable save. Decode binary INIs before editing them. In `DATA/EQUIPMENT/engine_equip.ini`, duplicate the **entire** `[Engine]` section for `ge_lf_engine_01`. Keep the sounds, effects and drag. Replace these three lines in the copy.

```ini
nickname = guide_engine
max_force = 72000
cruise_charge_time = 2
```

Keeping `ids_name = 263687` gives the copy the display name **Liberty Fighter Engine**. For a released mod, give it its own name and description. The stock Liberty Fighter and Advanced Fighter engines both produce 48,000 units of force, so selling the unmodified fighter engine would leave the Defender just as fast.

### Equipment prices

The `[Data]` section of `bin/freelancer.ini` already loads `equipment\engine_good.ini`. The stock file has no goods. Put these sections in that file. Giving the original engine a good makes it visible in the pilot's inventory.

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

### Manhattan market entries

Find Manhattan's `[BaseGood]` section in `DATA/EQUIPMENT/market_misc.ini`. Append the two `MarketGood` lines to that section. The first entry stocks the upgrade. The second prices the Defender's original engine without putting it on the shelf. See [market fields](../ini/world-data.md) for the level, reputation and stock limits.

```ini
[BaseGood]
base = Li01_01_base
MarketGood = guide_engine, 0, -1, 10, 10, 0, 1
MarketGood = ge_le_engine_01, 0, -1, 0, 0, 1, 1
```

At the **Equipment Dealer**, open the fourth tab, beside the gear. If the engine is missing, check the equipment's own `ids_name`, the good's `equipment` reference and the price at this base. [[NNItemFilterMode]] rejects an unnamed archetype even if the good has a name. A missing good or a local price of zero also hides the item.

:::excerpt NNItemFilterMode
from: int const hpType
to: return NN_FILTER_CARGO_BAY;
caption: The engine reports HP_TYPE_INTERNAL, so the inventory lists it alongside nanobots and shield batteries.
:::

## Buying, mounting and saving an engine

Buy the Liberty Fighter Engine for 1,250 credits. Then click the **small switch at the upper left of its icon** in the inventory. Clicking the image below the switch selects the row and leaves the original engine running. Select the old engine to see the sale restriction.

:::media media/engine-and-light-upgrades/dealer.mp4
caption: The balance falls from 15,000 to 13,750 on purchase. The two switches change together only when the pilot mounts the new engine. The dealer refuses to buy the spare.
alt: The pilot buys the first engine on the dealer list, closes its mount switch and selects the original Liberty Advanced Fighter Engine.
symbols: [CNNInventory::BuyFromDealer, CNNInventory::ToggleEquip, CNNDealer]
recipe: tools/harnesses/fl_probe/equipment_comparison.py
:::

[[CNNInventory::BuyFromDealer]] checks whether the ship already has an equipped item of this class. With `[EquipmentDealer] mount_internal_on_buy = true`, a single internal item can fill an empty class automatically. The Defender already has an engine, so the purchase goes into cargo.

```mermaid
flowchart TD
  Buy["Buy guide_engine"] --> Hold["Add a second item to cargo"]
  Hold --> Switch["Click its mount switch"]
  Switch --> Old["Mark the stock engine unequipped"]
  Old --> New["Mark the new engine equipped"]
  New --> Save["Write cargo and equip records"]
  %% anchor Buy -> CNNInventory::BuyFromDealer
  %% anchor Switch -> CNNInventory::ToggleEquip
  %% anchor Old -> PlayerData::ModifyEquipment
  %% anchor New -> PlayerData::ModifyEquipment
  %% anchor Save -> src/Game/Server/CharacterFile.cpp
```

[[CNNInventory::ToggleEquip]] sends separate requests for the two changes. [[PlayerData::ModifyEquipment]] finds each owned item by its inventory ID and changes its mount state. It cannot turn one engine model into another. That is why the pilot must own the replacement first.

### Save records before and after the switch

These are the two engine records from two decoded single-player saves. The numbers identify the equipment nicknames. `3166720004` is `ge_le_engine_01` and `2768659274` is `guide_engine`. The balance was 13,750 credits in both saves.

```ini
; Bought the upgrade, selected its row
equip = 3166720004, , 1
cargo = 2768659274, 1, , , 0

; Bought the upgrade, clicked its mount switch
cargo = 3166720004, 1, , , 0
equip = 2768659274, , 1
```

[[src/Game/Server/CharacterFile.cpp]] leaves the hardpoint field empty for an internal mount. The final `1` on the `equip` line means full health. On the `cargo` line the `1` is the quantity. Keep the new engine definition loaded when reopening this save.

### Flight speed and cruise timing

After reloading each save and launching from Manhattan, the first ship held **80 m/s** at full throttle and the second held **120 m/s**. The [flight model](#/guide/flight-response) balances forward force against engine and hull drag. The Defender contributes 1 unit of drag and either engine contributes 599.

| Engine | Full throttle without boost | Time before cruise acceleration |
| --- | --- | --- |
| `ge_le_engine_01` | 48,000 / (599 + 1) = 80 m/s | 5 s |
| `guide_engine` | 72,000 / (599 + 1) = 120 m/s | 2 s |

The test engine's original information card lists zero for theoretical speed. The extra lines from `[Inventory] extra_equipment_stats = true` in `decomp_extended.ini` use the current hull in [[src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp]]. The flight comparison uses recorded ship velocities. It starts both ships at the same position in open space to exclude the launch sequence.

:::excerpt CEEngine::Update
from: if \(prev < engineArch->CruiseChargeTime
to: Notify\(INotify::ENGINE_CRUISE_STATE_CHANGED
caption: The engine signals that charging has finished. The ship still has to accelerate to cruise speed.
:::

## Engine resale and ship transfers

The equipment dealer tells the pilot "You can't sell your engine" even when the selected engine is loose cargo. The ship dealer uses different rules. In a copy of the upgraded save with enough rank to buy a Patriot, both Defender engines appeared on the dealer's side of **Cargo Transfer**.

:::media media/engine-and-light-upgrades/spare-engine.png
caption: The Patriot costs 7,600 credits. The dealer credits 375 for the upgrade and 600 for the stock engine, bringing the price to 6,625 before the Defender trade-in.
alt: The cargo transfer screen lists both engines on the right, with a ship price of 6,625 and 13,750 credits in the inventory.
symbols: [CNNInventory::TransferEquipmentFromDealer, CNNDealer]
:::

The dealer valued the outgoing ship at 8,320 credits. Buying the Patriot left **13,750 + 8,320 - 6,625 = 15,445 credits**. The autosave confirmed that balance and contained neither Defender engine. The Patriot came with its own `ge_lf_engine_01` from `lf_package`.

Three [dealer settings](../ini/decomp_extended.md#dealer) govern different parts of the transaction.

| Setting | Default effect |
| --- | --- |
| `[Dealer] unsellable_classes` | Refuses a direct sale of any engine, even a spare. |
| `[ShipDealer] classes_left_on_old_ship` | Skips engines, scanners, tractors and power plants when [[CNNInventory::TransferEquipmentFromDealer]] automatically fits the new ship. |
| `[Dealer] untransferable_classes` | Blocks the pilot from manually moving engines between the two ships. |

Removing `engine` from the manual transfer list leaves the automatic rule in place. Removing it from the sale restriction would also expose the **last** engine for sale. A mod that allows trade-ins needs to check the resulting loadout before accepting payment.

## Power plants, scanners and tractors

These three classes also report `HP_TYPE_INTERNAL`. To list them, use the same good and market entries as for the engines, with the corresponding nicknames and resource IDs from `misc_equip.ini`. The test market used the engine icon for all three classes.

:::media media/engine-and-light-upgrades/dealer.png
caption: The Defender's power plant, scanner and tractor appear in the left inventory. Manhattan offers alternatives on the right. The prices and shared icon belong to this test market.
alt: The dealer lists Liberty Heavy and Light Fighter Powerplants, Scanner, Deep Scanner and Light Tractor Beam in the cargo bay tab.
symbols: [CNNInventory, CEPower, CEScanner, CETractor]
:::

| Swap | Result from the equipment definitions and code |
| --- | --- |
| `li_elite_power01` to `li_fighter_power01` | Capacity falls from 1,500 to 1,300 and recharge from 157 to 126 per second. Both have a 1,000-unit thruster reserve that recharges at 100 per second. [[CEPower::Update]] replenishes the two pools separately. |
| `ge_s_scanner_01` to `ge_s_scanner_02` | Radar range doubles from 2,500 to 5,000 m. Cargo scans still require a target within 2,000 m. [[CEScanner::GetRadarRange]] and [[CEScanner::GetCargoScanRange]] both account for interference. |
| Copy `ge_s_tractor_01` and raise `max_length` from 1,500 to 2,200 | [[CETractor::GetRange]] uses the new reach. The arm still extends at the original `reach_speed` of 2,000. |

The probe checked the inventory listings. The figures in this table come from the definitions and runtime formulas. The flight test measured the engine upgrade only.

## Running lights by hardpoint

### Changing one lamp in a loadout

To replace the left spoiler lamp on a newly bought Defender, add this definition to `light_equip.ini`. It uses the original blink timing.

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

Replace only the `HpRunningLight03` line in `le_package`. For an existing test ship, change the corresponding `equip` entry in a disposable text save instead.

```ini
; In the package
addon = guide_lamp, HpRunningLight03, 1

; In a text save
equip = guide_lamp, HpRunningLight03
```

:::media media/engine-and-light-upgrades/light-colors.png
caption: Rear view of the same Defender. Only HpRunningLight03 changes. The lamp on the right stays blue in all three captures.
alt: The left spoiler lamp starts blue, develops a pink center with a blue halo and finally glows orange when the glow color is set explicitly.
symbols: [CELightEquip, Archetype::CCliEQLightArchetype::Read]
recipe: tools/harnesses/fl_probe/equipment_comparison.py
:::

`SmallBlue` inherits its glow from `Blue`. In [[src/Freelancer/Client/Common/CliArch.cpp]], the client copies `color` into `glow_color` only if all three glow channels are still zero. The middle capture keeps the inherited blue glow. Set `glow_color` explicitly for the halo and `min_color` for the dim phase. See [light definitions](../ini/archetypes-and-equipment.md) for the other fields.

### Why the internal mount switch removes seven lights

A 150-credit good for `SlowSmallBlue` stayed hidden because the stock lamp has no `ids_name` on the equipment itself. In a separate test, a new lamp with a temporary name on its `[Light]` definition, a priced good and `[Equipment] light_hp_type = internal` appeared in the cargo bay tab. The pilot bought one and clicked its mount switch.

| Before mounting | After mounting, from the decoded save |
| --- | --- |
| Four `SlowSmallBlue` lamps on `HpRunningLight01` through `04` | Four cargo records |
| One `LargeWhiteSpecial` on `HpHeadlight` | One cargo record |
| Two `DockingLightRedSmall` lamps on `HpDockLight01` and `02` | Two cargo records |
| One new lamp in the hold | One `equip` record with an empty hardpoint |

The inventory treats an internal class as a single choice. [[CNNInventory::ToggleEquip]] compares the class of every other item with the selected item's class. All seven original lamps are lights, regardless of their location or purpose.

:::excerpt CNNInventory::ToggleEquip
from: if \(otherArch->GetClassType
to: other->SetEquipped\(false\)
caption: The class comparison explains why mounting one internal light also disconnects docking lights.
:::

A pair of contrails poses the same design problem. Both use `contrail01`, but `HpContrail01` and `HpContrail02` must remain distinct. Changing `attached_fx_hp_type` to `internal` would again select by class. A dealer should offer a matched pair or let the pilot choose each attachment.

## Proposed dealer controls and server checks

The following design would require client and server changes. The tests above used existing controls.

**Engine trade-in.** Show the fitted engine and proposed replacement together, with the current hull's top speed, charge time and net price. Offer **Keep spare** and **Trade in**. The server should check that the resulting ship has one compatible engine, enough cargo space for any spare and enough cash. Rejecting every individual unmount would break the existing two-step swap.

**Running light replacement.** List the ship's existing running light hardpoints. Selecting `HpRunningLight03` should highlight that lamp in the ship preview and show its color and blink cycle. Keep the headlight and docking lights out of the list. Use the same hardpoint for the replacement even when several lamps have the same nickname.

```mermaid
flowchart TD
  Pick["Select HpRunningLight03 and a replacement"] --> Quote["Preview one lamp and the net price"]
  Quote --> Check{"Mount, old item and offer still valid?"}
  Check -->|No| Refresh["Keep the loadout and refresh the offer"]
  Check -->|Yes| Apply["Exchange one lamp and settle the price"]
  Apply --> Sync["Return updated equipment and balance"]
```

**Multiplayer.** Send the server the old item ID, hardpoint, requested good and trade-in choice. The server should recheck ownership, base stock, price and mount compatibility against its current data. Apply the equipment and credit changes together. A stale selection should leave both unchanged. The existing save format already records a hardpoint per equipped item.

## Probe setup

The [probe](../../tools/harnesses/README.md) needs a built client and a local game installation. From the repository root, run the following command with FFmpeg on the path.

```text
python -m tools.harnesses.fl_probe.equipment_comparison --ffmpeg ffmpeg
```

The recipe stages the test data and disposable profiles, records the dealer and two flights, then captures three versions of the spoiler. The save, ship trade, additional inventory and seven-light checks were separate single-player runs. Multiplayer and the proposed controls remain untested.
