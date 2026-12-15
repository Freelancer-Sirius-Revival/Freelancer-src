---
title: Engines and running lights at the equipment dealer
summary: Add a replacement engine to the Manhattan dealer with INI edits and trace why running lights need a different mount control.
cover: media/engine-and-light-upgrades/cover.svg
audience:
  - modders
  - contributors
symbols:
  - CEEngine
  - CELightEquip
  - CNNInventory
  - CNNDealer
  - NNItemFilterMode
depends_on: []
pipeline_test: false
---

## Engine replacement on the Liberty Defender

Freelancer already lets the equipment dealer install a different engine. The original game data gives the Defender an engine when you buy the ship, but never puts a replacement on sale. In a single-player test with modified INIs, the Manhattan dealer sold a second engine for 1,250 credits. The pilot could install the replacement, but the dealer refused to buy the spare.

Running lights also come with the ship. Each one has its own hardpoint. Giving a lamp a price and putting it on the market still left it out of the dealer list.

:::media media/engine-and-light-upgrades/dealer.png
caption: Manhattan with the test market loaded. The Defender has a Liberty Advanced Fighter Engine on the left. The dealer offers a Liberty Fighter Engine on the right.
alt: The inventory shows 15,000 credits. The middle panel offers to buy one Liberty Fighter Engine for 1,250 credits.
symbols: [CNNDealer, CNNInventory]
:::

## Ship package and mount points

These lines come from `le_package` in `DATA/EQUIPMENT/goods.ini`. The package supplies the initial equipment. Changing it affects newly purchased ships. An existing character has a separate equipment list.

```ini
addon = ge_le_engine_01, internal, 1
addon = SlowSmallBlue, HpRunningLight01, 1
addon = SlowSmallBlue, HpRunningLight02, 1
addon = SlowSmallBlue, HpRunningLight03, 1
addon = SlowSmallBlue, HpRunningLight04, 1
```

[[CEEngine]] uses `HpEngine01` and `HpEngine02` for exhaust. Both nozzles belong to one internal engine. Each [[CELightEquip]] attaches to the hardpoint in its own equipment record. On the [Defender model](ship-anatomy.md), the spoiler carries running lights 03 and 04. The headlight and docking lights have separate records too.

## Engine goods and market stock

To reproduce the test, use a separate game copy and a disposable Defender save. In `bin/freelancer.ini` the `[Data]` section already loads `equipment\engine_good.ini`. The original file contains no goods. Replace that empty binary INI in the test copy with this text file. Pricing both engines lets the inventory show the installed engine as well as its replacement.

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
nickname = ge_lf_engine_01
equipment = ge_lf_engine_01
category = equipment
price = 1250
combinable = false
item_icon = equipment\models\commodities\nn_icons\equipicon_engine.3db
ids_name = 263687
ids_info = 264687
```

Add `markets = equipment\upgrade_market.ini` under `[Data]` and create `DATA/EQUIPMENT/upgrade_market.ini`. The first entry puts the replacement on the shelf. The second gives the original engine a local price with no stock for sale. See [market file fields](../ini/world-data.md) for the rank, reputation and stock columns.

```ini
[BaseGood]
base = Li01_01_base
MarketGood = ge_lf_engine_01, 0, -1, 10, 10, 0, 1
MarketGood = ge_le_engine_01, 0, -1, 0, 0, 1, 1
```

[[NNItemFilterMode]] checks the equipment archetype for a name, looks up the corresponding good and rejects a zero market price while docked. The engine reports `HP_TYPE_INTERNAL`, so look under the fourth inventory icon, beside the gear.

:::excerpt NNItemFilterMode
from: int const hpType
to: return NN_FILTER_CARGO_BAY;
caption: The inventory puts internal equipment in the same list as nanobots and shield batteries.
:::

### Engine performance in the dealer

The two Liberty engines have identical thrust and drag. This swap tests fitting an engine without changing flight performance. The original information card in the capture shows zero for theoretical speed. The extra lines below it come from `[Inventory] extra_equipment_stats = true` in `decomp_extended.ini`.

[[src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp]] divides the engine's maximum force by the sum of engine and hull drag. For the Defender, `48000 / (599 + 1)` gives **80 m/s**. Both engines take five seconds to charge for cruise.

## Mounting and selling the spare

Buy the Liberty Fighter Engine, then click the small mount switch in the top left corner of its inventory icon. The purchase leaves the original engine installed because `[EquipmentDealer] mount_internal_on_buy` only fills an empty equipment class. The switch moves the original into the hold and mounts the new one.

:::media media/engine-and-light-upgrades/spare-engine.png
caption: After the swap, the first row has an open mount switch and the second has a closed one. Selecting the spare still gives the message “You can't sell your engine.”
alt: Both engines remain in the inventory. The original Liberty Advanced Fighter Engine is selected and the balance has fallen to 13,750 credits.
symbols: [CNNInventory::ToggleEquip, CNNDealer]
:::

The [dealer settings](../ini/decomp_extended.md#dealer) explain the refusal. `unsellable_classes = engine` applies to every engine, including spares. A separate setting, `untransferable_classes`, keeps engines from moving between ships at the ship dealer. Clearing the sale restriction would also let the player sell the last engine.

[[CNNInventory::ToggleEquip]] sends separate requests to unmount other items of the same class and mount the selected one. [[PlayerData::ModifyEquipment]] changes the mount state of an existing item. Buying the replacement first gives it its own item ID.

For a mod that allows trade-ins, have the server validate the **completed exchange**. Require one compatible engine to remain mounted, check the price and available hold space, then apply both changes together. Rejecting every individual unmount would block the first half of the existing swap.

## Running light selection by hardpoint

The test also gave `SlowSmallBlue` a 150-credit equipment good and the same market stock as the Liberty Fighter Engine. The light stayed hidden even with `[Equipment] light_hp_type = internal`. Both runs produced the same dealer screen.

- **Display name.** The original `SlowSmallBlue` light has no `ids_name` on its equipment archetype. A name on the good alone fails the first check in [[NNItemFilterMode]].
- **Mount selection.** Lights report `HP_TYPE_NONE` by default. Changing the reported type to `internal` gives named lights the engine's mounting rule. Selecting one would unmount the other lights of the same class, including the headlight and docking lights.

A light selector could list the ship's existing running light records by hardpoint. To replace `HpRunningLight03`, the dealer would preview the new color and blink timing on that mount, then ask the server to exchange only the item at that location. The server would check that the ship still has that mount and that both items are decorative running lights. The other three lamps, the headlight and the docking lights would keep their assignments.

The [equipment definitions](../ini/archetypes-and-equipment.md) already describe light color and blink timing. [[src/Game/Server/CharacterFile.cpp]] saves mounted equipment with its hardpoint, leaves that field empty for internal equipment and writes loose items as cargo. A mod could reuse that format.

The probe verified the single-player dealer screens, purchase, mount switches and sale refusal. Launch, save and reload, ship transfers and multiplayer still need testing. The running light selector and the combined trade-in are design proposals.
