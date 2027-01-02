---
title: Goods, prices and dealers
summary: Which files define a good and its price, how the dealers of a base calculate purchase, sale, ship and repair prices, and how a mod adds a commodity, an equipment offer and a ship package. Planet Manhattan (Li01_01_Base) is the example throughout.
cover: media/economy-and-dealers/cover.svg
schematic: media/economy-and-dealers/schematic.svg
tags: [Bases, Equipment, Modding]
audience:
  - modders
  - contributors
symbols:
  - CGoodInfo
  - MarketGoodInfo
  - BaseData::SetMarketGood
  - ClientMarketFill
  - ClientMarketGetPrice
  - CNNDealer::GetMaxBuyCount
  - CNNInventory::SellSelected
  - CNNDealer::BuyShip
  - NNShipResaleValue
  - CNNRepair
  - pub::Player::GetAssetValue
depends_on: []
pipeline_test: false
---

## Scope

This guide documents the data and the code behind the commodity trader, the equipment dealer, the ship dealer and the repair window of a base.

| Part | Data and code | Section |
|---|---|---|
| Goods and their files | `[Good]`, `[BaseGood]`, [[GoodInfoList]] | [Files that define a good](#/guide/economy-and-dealers?section=files-that-define-a-good) |
| Price of a good at a base | [[BaseData::SetMarketGood]], [[ClientMarketGetPrice]] | [Market price](#/guide/economy-and-dealers?section=market-price-of-a-good-at-a-base) |
| Offers and purchase limits | [[ClientMarketFill]], [[CNNDealer::FindMarketRefusal]], [[CNNDealer::GetMaxBuyCount]] | [Offers](#/guide/economy-and-dealers?section=offers-stock-level-and-reputation), [quantity](#/guide/economy-and-dealers?section=quantity-limits-of-a-purchase) |
| Sale, ship trade and repair | [[CNNInventory::SellSelected]], [[CNNDealer::BuyShip]], [[CNNRepair]] | [Sale](#/guide/economy-and-dealers?section=sale-price), [ships](#/guide/economy-and-dealers?section=ship-price-and-trade-in), [repair](#/guide/economy-and-dealers?section=repair-price) |
| Net worth | [[pub::Player::GetAssetValue]] | [Net worth](#/guide/economy-and-dealers?section=net-worth) |
| New offers in a mod | INI examples | [Adding offers](#/guide/economy-and-dealers?section=adding-offers-in-a-mod) |

The requests of a purchase are in the [commodity purchase trail](#/trail/buying-a-commodity), and the checks of the multiplayer server in the [authority guide](#/guide/netcode-authority?section=purchases-sales-and-player-trades). The `[Economy]`, `[Market]`, `[Dealer]`, `[EquipmentDealer]`, `[ShipDealer]` and `[Repair]` keys in this guide are settings of [decomp_extended.ini](../ini/decomp_extended.md).

## Files that define a good

A good is a `[Good]` section. It gives a price and an icon to something that another file defines. A market line offers the good at a base.

| File in `DATA` | Section | Defines |
|---|---|---|
| `EQUIPMENT\select_equip.ini` | `[Commodity]` | Name, volume and hit points of a commodity |
| `EQUIPMENT\weapon_equip.ini`, `st_equip.ini`, `misc_equip.ini`, `engine_equip.ini` | `[Gun]`, `[Munition]`, `[ShieldGenerator]`, ... | Name, volume and function of equipment |
| `SHIPS\shiparch.ini` | `[Ship]` | Hold size, hit points and limits of a ship |
| `EQUIPMENT\goods.ini` | `[Good]` | Commodities, ship hulls and ship packages |
| `EQUIPMENT\weapon_good.ini`, `st_good.ini`, `misc_good.ini`, `engine_good.ini` | `[Good]` | Goods for equipment |
| `EQUIPMENT\market_commodities.ini`, `market_misc.ini`, `market_ships.ini` | `[BaseGood]` | Offers and price multipliers of each base |

The key `category` of a good selects how the good is joined to the other records.

| `category` | Joined by | Example |
|---|---|---|
| `commodity`, `equipment` | `equipment = <nickname>` of a section in an equipment file | `commodity_boron`, `li_gun01_mark02` |
| `shiphull` | `ship = <nickname>` of a `[Ship]` section | `lf_hull` for `li_fighter` |
| `ship` | `hull = <nickname>` of a `shiphull` good, and one `addon` line for each item of equipment | `lf_package` |

```mermaid
flowchart LR
  Arch["Equipment or ship section"] --> Good["[Good]<br/>price"]
  Good --> Entry["MarketGood line<br/>multiplier, stock, level, reputation"]
  Entry --> Market["Market of the base in the client"]
  Market --> Buy["Purchase"]
  Market --> Sell["Sale"]
  Market --> Ship["Ship trade"]
  Market --> Repair["Repair"]
  Good --> Worth["Net worth"]
  %% anchor Good -> CGoodInfo
  %% anchor Entry -> MarketGoodInfo
  %% anchor Market -> ClientMarketFill
  %% anchor Buy -> CNNInventory::BuyFromDealer
  %% anchor Sell -> CNNInventory::SellSelected
  %% anchor Ship -> CNNDealer::BuyShip
  %% anchor Repair -> CNNRepair
  %% anchor Worth -> pub::Player::GetAssetValue
```

- The file of a market line has no effect on the dealer that shows the good. The category and the equipment class of the good select the dealer and the tab.
- The equipment of a bought ship is defined by the `addon` lines of its package. A `[Loadout]` section is not used for it. Loadouts equip NPC ships and stations ([loadout files](../ini/goods-loadouts-constants.md)).
- Goods load before markets, and a hull good must be above the package that names it. The [Good](../ini/goods-loadouts-constants.md) and [market](../ini/world-data.md#4-market-files-data-markets) references list every key.

## Market price of a good at a base

The market price is the `price` of the good times the multiplier of the market line, cut to whole credits. A purchase and a sale of a commodity use the same price, so a base has no margin between them.

:::excerpt BaseData::SetMarketGood
from: MarketGoodInfo entry;
to: Market\[goodID\] = entry;
caption: The market entry of a base stores the finished price.
:::

A good without a market line at the base has its `price` as market price. The dealer does not offer it and buys it.

Boron has `price = 120`. The line for Planet Manhattan in `market_commodities.ini` is:

```ini
MarketGood = commodity_boron, 0, -1, 150, 500, 0, 1.3
```

120 × 1.3 is 156, but the price in the game is 155. The multiplier is stored as a 32-bit float, which holds 1.3 as 1.29999995, and the fraction of 155.999994 is cut. 283 of the 1,994 stock commodity lines lose one credit in this way. A multiplier with an exact binary value, such as 1.25 or 1.5, has no such loss.

| Good at Manhattan | `price` | Multiplier | Exact product | Market price |
|---|---|---|---|---|
| Boron | 120 | 1.3 | 156 | 155 |
| Niobium | 320 | 2.85 | 912 | 911 |
| Food Rations | 58 | 0.8621 | 50.0018 | 50 |
| H-Fuel | 300 | 1.2 | 360 | 360 |

:::media media/economy-and-dealers/boron.jpg
caption: Commodity trader of Planet Manhattan with stock data. Boron costs 155 credits, and the trader pays 911 credits for a unit of Niobium. 20 units of Boron fit into the hold of 25 that has five units of Niobium.
alt: The trade window with Boron selected at 155 credits, a maximum of 20 and five units of Niobium on the player's side.
symbols: [ClientMarketGetPrice, CNNDealer::GetMaxBuyCount]
recipe: tools/harnesses/fl_probe/scenarios/scene_economy_prices.ini
:::

[[ClientMarketGetPrice]] applies two further rules:

- `[BaseInfo] price_variance = v` in the file of a base multiplies each price by a random factor between 1 - v and 1 + v. The client draws the factors when it loads the base. No stock base has the key.
- `[Market] max_good_price` (default 9,999,999) is the highest price of one unit.

`price` is an integer key. A fraction is cut before the multiplier applies: `price = 91.5` of `missile01_mark02_ammo` counts as 91.

### Colour of the price mark

The commodity trader marks each price green, yellow or red. [[CNNInventory::SetDealIcon]] compares the market price with four products of `price`.

| Side | Green | Red | Yellow |
|---|---|---|---|
| Purchase | at most `good_buy_price` × `price` | at least `bad_buy_price` × `price` | between them |
| Sale | at least `good_sell_price` × `price` | at most `bad_sell_price` × `price` | between them |

The four keys have no effect on the price. [[GoodInfoList]] multiplies them by the `price` that it has read so far, so `price` must be above them in the section.

## Offers: stock, level and reputation

The fields of a market line are `MarketGood = <good>, <level>, <reputation>, <minimum stock>, <maximum stock>, <type>, <multiplier>`.

| Field | Effect in the dealers |
|---|---|
| Level | A player below this level cannot buy the good. |
| Reputation | A player whose reputation with the faction of the base is lower cannot buy the good. |
| Minimum and maximum stock | The base offers the good when the minimum is not 0 and the maximum is above 0. |
| Type | 0: the base buys and sells. 1: the base only buys. 2: the base only sells. |
| Multiplier | Factor of the market price. |

The type does not decide whether the good is offered. The 2,894 stock lines with type 1 also have the stock 0. The ticker of the news window, the commodity lists of `Content.dll` ([[CContentBase::GetCommoditiesForSale]]) and the original cheat detector use the type. Type 2 removes the price from the player's list, but the dealer still pays the market price for the good.

[[ClientMarketFill]] sets the stock each time the player docks. The number is `[Market] default_stock` (2,130,706,432), or the maximum of the line with `[Market] stock_from_market_file = true`. A sale adds the units to the stock, so the dealer offers them until the player docks again, also at a base that only buys the good.

Level and reputation do not hide an offer. The equipment dealer and the ship dealer show the row in grey below the others. The commodity trader has no grey rows: [[CNNDealer::FindMarketRefusal]] tests both values when the player selects the row.

- The level applies in single player. `[Dealer] rank_requirement` switches it off, and `rank_requirement_in_multiplayer` adds multiplayer.
- The reputation is the one with the faction of the space object that docks at the base. -1 allows everyone.
- The stock levels are 0 to 32, and the stock reputations -1 to 0.75. Commodity lines have level 0 and reputation -1.

> **Original bugs, fixed in the decomp:** [CB-232](../retail_bugs_fixed.md#cb-232), [CB-279](../retail_bugs_fixed.md#cb-279)
>
> - **CB-232.** When a base sells a ship with a reputation condition, **Buy** can open another ship than the selected one.
> - **CB-279.** In multiplayer the ship dealer compares a required reputation with the reputation that the player's own faction has with the faction of the base.

## Quantity limits of a purchase

[[CNNDealer::GetMaxBuyCount]] returns the smallest of these numbers.

| Limit | Value | Applies to |
|---|---|---|
| Credits | credits / price | Goods with a price above 0 |
| Stock | stock of the base | All goods |
| Hold | (`hold_size` - used volume) / `volume` | Goods with a volume. Not an item that is mounted on a free hardpoint |
| One at a time | 1 | Weapons, equipment and internal equipment |
| Ship limits | `nanobot_limit`, `shield_battery_limit` less the units on board | Nanobots and shield batteries |
| Ammunition | `ammo_limit` of the projectile, else `MAX_PLAYER_AMMO` (50), less the units on board | Ammunition, mines and countermeasures |

- The used volume is the sum of count × `volume` of all items that are not on an external hardpoint. A mounted gun with `volume = 50` uses no hold space. The same gun in the hold uses 50 units.
- All 40 stock commodities with a good have `volume = 1`.
- A weapon or an external item also needs a free hardpoint that takes it (`[EquipmentDealer] require_free_hardpoint`). Without a hardpoint that takes it, the row is grey (`require_capable_hardpoint`).

### Equipment with free ammunition

A good with `free_ammo = <munition>, <count>` is sold together with ammunition, and the price of the row contains the ammunition. The ammunition is not free: [[CNNInventory::GetMarketPackagePrice]] adds count × market price of the ammunition. The count is lower when the base has no stock of the ammunition, when the hold is full or when the player reaches the limit of the ammunition (`ammo_limit`, else `MAX_PLAYER_AMMO`).

The Javelin launcher `missile01_mark01` costs 500 credits and has `free_ammo = missile01_mark01_ammo, 10`. A missile costs 25 credits, so the row shows 500 + 10 × 25 = 750 credits.

## Sale price

| Item | The dealer pays for each unit |
|---|---|
| Commodity | market price |
| Good with `combinable = true` (ammunition, nanobots) | market price |
| Other equipment, bought since the dealer window was opened | market price |
| Other equipment | health × (market price × 0.5 + 0.5), cut to whole credits |

The factor 0.5 is `Resale::USED_EQUIPMENT_FRACTION` in [[src/include/Common/ResaleFractions.h]], 0.3 in the original. The added 0.5 rounds the result for an undamaged item to the nearest credit. The code uses a value a little below 0.5.

| Used item | Market price | Health | Calculation | Paid |
|---|---|---|---|---|
| Justice Mk II (`li_gun01_mark02`) | 860 | 1 | 430 + 0.5 | 430 |
| Justice Mk III (`li_gun01_mark03`) | 1,830 | 0.5 | 0.5 × (915 + 0.5) | 457 |

The multiplier of the market line applies to used equipment too. An item without a good cannot be sold. `[Dealer] unsellable_classes` excludes [engines](#/guide/engine-and-light-upgrades?section=engine-sale-and-ship-purchase).

> **Original bug, fixed in the decomp:** [CB-003](../retail_bugs_fixed.md#cb-003)
>
> The price in the list for a damaged item can differ by one credit from the price that the dealer pays.

## Ship price and trade-in

The ship dealer lists up to three packages. The price of a package is the market price of its hull good plus the market price of each `addon` item that has a good.

| Package | Hull good | Items with a good | Price at Manhattan |
|---|---|---|---|
| Patriot, `lf_package` | `lf_hull` 6,600 | `shield01_mark01_lf` 1,000 | 7,600 |
| Rhino, `lfr_package` | `lfr_hull` 7,900 | `shield01_mark01_fr` 1,270 | 9,170 |
| Startracker, `gf2_package` | `gf2_hull` 15,300 | `shield01_mark02_lf` 1,720 | 17,020 |

A package has no price of its own, so the multiplier of its market line has no effect. A market line of the hull good changes the price of the ship. It changes the trade-in value of that ship at the base by the same factor.

The trade-in value of the player's ship ([[NNShipResaleValue]]) is calculated in two steps:

1. Market price of the hull good × hull health × mean health of the collision groups, cut to whole credits.
2. The result × 0.5 (`Resale::SHIP_FRACTION` in [[src/include/Common/ResaleFractions.h]], 0.8 in the original), cut to whole credits.

[[GoodInfoList::FindByShipArch]] returns the hull good: the first good with this ship.

### Equipment and cargo in the Cargo Transfer window

[[CNNInventory::TransferEquipmentFromDealer]] moves the items of the old ship, the most expensive first, to a free hardpoint of the new ship or else to its hold. Items that do not fit, items without a good and the classes in `[ShipDealer] classes_left_on_old_ship` (engine, scanner, tractor beam, power plant) stay on the dealer's side.

| Item | Effect on the cost |
|---|---|
| Item of the old ship on the player's side | None |
| Item of the old ship on the dealer's side | Sold at the [sale price](#/guide/economy-and-dealers?section=sale-price) |
| `addon` item of the package on the player's side | Bought at the market price |
| `addon` item of the package on the dealer's side | Not bought |

:::excerpt CNNDealer::ShipPriceWithEquipment
caption: ownResale is the value of the old ship's items on the dealer's side, partnerResale the value of the package items on the player's side. [[CNNDealer::BuyShip]] subtracts the trade-in value of the old ship.
:::

**Ship Price** in the window does not contain the trade-in value. A negative cost raises the player's credits. The new ship starts without damage.

Example: a Patriot with a hull health of 0.65 is traded for a Rhino.

| Position | Credits |
|---|---|
| Balance before the purchase | 13,924 |
| Rhino hull | -7,900 |
| Rhino shield | -1,270 |
| Trade-in of the Patriot: 6,600 × 0.65 cut to 4,289, × 0.5 | +2,144 |
| Balance after the purchase | 6,898 |

:::media media/economy-and-dealers/ship-transfer.jpg
caption: Cargo Transfer window for the Rhino. The two guns of the Patriot have moved to the new ship and cost nothing. The ship price is hull plus shield, 9,170 credits, without the trade-in value.
alt: The transfer window with two weapons on the player's side, a ship price of 9,170 and a balance of 13,924 credits.
symbols: [CNNDealer::BuyShip, CNNInventory::TransferEquipmentFromDealer]
recipe: tools/harnesses/fl_probe/scenarios/scene_economy_prices.ini
:::

## Repair price

[[CNNRepair]] lists the hull, each damaged collision group and each damaged item with a name. Each row is cut to whole credits and costs at least 1 credit.

| Row | Price |
|---|---|
| Hull | (1 - health) × `hit_pts` of the ship × repair cost of the base |
| Collision group | (1 - health) × `hit_pts` of the group × repair cost of the base |
| Equipment | (1 - health) × (market price × `[Repair] equipment_cost_fraction`, cut to whole credits) × count |

The repair cost of the base is `[BaseInfo] ship_repair_cost` in the file of the base. No stock base has the key, so all use the default 0.33 (`[Bases] default_ship_repair_cost`). The price of the ship has no effect, except with `[Repair] hull_cost_from_ship_price = true`.

| Damage | Calculation | Price |
|---|---|---|
| Patriot hull, 1,300 hit points, health 0.65 | 0.35 × 1,300 × 0.33 | 150 |
| Thruster `ge_s_thruster_01`, 500 credits, health 0.6 | 0.4 × 150 | 59 |
| Justice Mk III, 1,830 credits, health 0.5 | 0.5 × 549 | 274 |

The product for the thruster is a little below 60, because health is a 32-bit float.

## Net worth

The net worth is the sum of the credits and the asset value. [[pub::Player::GetAssetValue]] calculates the asset value on the server from the `price` of each good. Market lines have no effect on it.

| Asset | Value |
|---|---|
| Ship | 0.5 × `price` of the hull good, without the damage |
| Commodity, ammunition and other goods with `combinable = true` | count × `price` |
| Other equipment | 0.5 × (health × `price`, cut to whole credits) × count |
| Item without a good | 0 |

The purchase of a gun therefore lowers the net worth by about half of its price, and the purchase of a ship by half of its hull price. A commodity that is bought below its `price` raises it.

| Use | Rule |
|---|---|
| Story | Between two missions [[CStory::AdvanceMission]] waits until the net worth has grown by the value in `[Story] next_mission_worth` ([mission guide](#/guide/mission-scripting)). |
| Level in the story | [[CContentPlayerState::SetMissionNumber]] raises the level by 1 at 18 stages of the story. The net worth has no effect. |
| Level after the story and in multiplayer | [[CContentPlayerState::RecalculateRank]] takes the level from the points in [PTough.ini](../ini/missions-support.md#ptoughini). The first point above 0 is 11,000 credits for level 1. After the story the level does not fall. |
| Original cheat detector | It uses the market prices of the base in place of `price` ([conditions](../security.md#original-cheat-detector)). |

## Client calculation and server checks

The client calculates every price and limit in this guide and sends the results.

| Step | Single player | Multiplayer |
|---|---|---|
| Stock, level, reputation, quantity | Client | Client. The original cheat detector tests hold capacity and goods that the base does not sell when the server saves the docked character. |
| Purchase of goods | The server applies the client's amount. | The server calculates market price × count. |
| Sale | The server applies the client's amount. | The server calculates stackable goods and limits the price of other items. |
| Ship trade | The server applies the client's balance. | The server limits the new balance. |
| Repair | The server applies the client's amount and health. | The same. The server logs a rise of the hull health without a payment. |

[Cash](../security.md#cash) in the security document gives the conditions and limits. A server and its clients need the same goods and market files and versions with the same resale fractions. The server does not know the random factors of `price_variance`, so it applies the client's amount at a base with that key.

## Adding offers in a mod

The examples add three offers to Planet Manhattan. The stock files are binary INI files. [Decode a file to text](../ini/parsers.md#turning-a-bini-file-into-text) before you edit it. The game reads both forms.

`ids_name` is the number of a string in a resource DLL. The examples use stock strings, so the game shows the name "Fertilizers" and the infocard of Boron for the commodity.

### Commodity

The section in `EQUIPMENT\select_equip.ini`:

```ini
[Commodity]
nickname = commodity_mod_seeds
ids_name = 261624
ids_info = 65887
units_per_container = 20
pod_appearance = cargopod_drab
loot_appearance = lootcrate_drab
volume = 2
hit_pts = 250
```

The good in `EQUIPMENT\goods.ini`:

```ini
[Good]
nickname = commodity_mod_seeds
equipment = commodity_mod_seeds
category = commodity
price = 100
good_buy_price = 0.8
bad_buy_price = 1.2
good_sell_price = 1.4
bad_sell_price = 1.1
combinable = true
item_icon = Equipment\models\commodities\nn_icons\COMMOD_chemicals.3db
```

The offer in `EQUIPMENT\market_commodities.ini`:

```ini
[BaseGood]
base = Li01_01_base
MarketGood = commodity_mod_seeds, 0, -1, 150, 500, 0, 1.25
```

The market price is 125 credits. The mark is red, because 125 is above 1.2 × 100. A Patriot with an empty hold of 25 takes 12 units.

A base can have several `[BaseGood]` sections. A later line for the same good replaces the earlier one. A base that only buys the commodity has the line `MarketGood = commodity_mod_seeds, 0, -1, 0, 0, 1, 1.8`.

### Equipment offer

Existing equipment with a good needs only a line in `EQUIPMENT\market_misc.ini`. `fc_lr_gun01_mark01` (Azrael) has `price = 500`:

```ini
[BaseGood]
base = Li01_01_base
MarketGood = fc_lr_gun01_mark01, 0, -1, 10, 10, 0, 1.5
```

New equipment also needs its own section with an `ids_name` and a good. The [equipment guide](#/guide/engine-and-light-upgrades?section=example-data-for-guide-engine) shows both for an engine.

### Ship package

The package in `EQUIPMENT\goods.ini`, below the hull good `le_hull`:

```ini
[Good]
nickname = mod_le_package
category = ship
hull = le_hull
addon = ge_le_engine_01, internal, 1
addon = li_elite_power01, internal, 1
addon = ge_s_scanner_01, internal, 1
addon = ge_s_tractor_01, internal, 1
addon = shield01_mark01_hf, HpShield01, 1
addon = li_gun01_mark02, HpWeapon01, 1
addon = ge_s_repair_01, internal, 5
```

The offer in `EQUIPMENT\market_ships.ini`:

```ini
[BaseGood]
base = Li01_01_base
MarketGood = gf2_package, 0, -1, 0, 0, 1
MarketGood = mod_le_package, 0, -1, 1, 1, 0
MarketGood = le_hull, 0, -1, 0, 0, 1, 1.5
```

- The first line removes the Startracker, because the dealer lists three ships and Manhattan already has three. It has the type 1 because a line with only default values is left out and does not replace the stock line.
- The third line sets the factor of the hull price. Its stock is 0.
- The price is 10,400 × 1.5 + 1,080 + 860 + 5 × 200 = 18,540 credits.

A new ship also needs a `shiphull` good with its `ship`, `price` and `item_icon`. Give each ship one hull good. The client uses the first one for the trade-in value.

:::media media/economy-and-dealers/mod-offers.jpg
caption: The three dealers of Planet Manhattan with the example data. Fertilizers for 125 credits, Azrael for 750 credits and the Defender for 18,540 credits are the new offers.
alt: Three dealer lists side by side. The selected rows are Fertilizers at 125, Azrael at 750 and Defender at 18,540 credits.
symbols: [ClientMarketFill, CNNShipTrader]
recipe: tools/harnesses/fl_probe/scenarios/scene_economy_mod.ini
:::

### Mistakes that remove or change an offer

| Mistake | Effect | Message in the log |
|---|---|---|
| `equipment` of the good names no section | The good is left out, and its market lines with it. | Error with both names |
| `hull` names no good above the package | The package is left out. | Error with both names |
| `addon` names no equipment | The ship is sold without the item. | Error |
| `MarketGood` names no good, or a hull | The good is not for sale. | Error with both names |
| `base` names no base | The lines go to the base of the `base` line before it in the section, or are left out. | Warning |
| Minimum or maximum stock is 0 or missing | The base does not offer the good. | None |
| Equipment section without `ids_name` | The equipment dealer does not list the item. The commodity trader shows a row without a name. | Error, if a base has the good |
| Good with `price = 0`, or a product below 1 | The dealers do not list the good. | None |
| More than three ship packages at a base | The dealer shows three of them. The order of the lines has no effect on the choice. | None |
| Multiplier on the line of a ship package | The price does not change. | None |
| Second `[Good]` with the same nickname | The first one counts. | None |
| `price` below `good_buy_price` and the other three keys | The marks have the wrong colour. | None |

The [equipment guide](#/guide/engine-and-light-upgrades?section=listing-conditions-in-nnitemfiltermode) documents the listing conditions of the equipment dealer.

> **Original bugs, fixed in the decomp:** [CB-283](../retail_bugs_fixed.md#cb-283), [CA-028](../retail_bugs_fixed.md#ca-028)
>
> A base offers a commodity with the price 0, and the player clicks a row below its place in the list.
>
> - **CB-283.** The click selects the good of the row above.
> - **CA-028.** The first of these rows selects the good without a price, and the client crashes.
