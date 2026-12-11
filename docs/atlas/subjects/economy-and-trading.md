---
title: Economy, bases and trading
summary: Goods and their prices, base markets, the dealer screens, cash and cargo, and how the server keeps them in multiplayer.
icon: economy
order: 9
guides: [netcode-authority]
---
Goods are listed once ([[CGoodInfo]] in the good list) and each base has a market of base goods with prices and stock ([[BaseData]], [[MarketGoodInfo]]). The NeuroNet dealers on the client show those markets and send the purchase, the cargo and the cash change to the server, which keeps the player's credits and items in [[PlayerData]]; in multiplayer the server prices the purchase itself.

## Start here
- [[CGoodInfo]]: one good: its category, archetype, nominal price, the addons of a ship package and the ammunition packed with a gun.
- [[GoodList::FindByID]]: the lookup of a good by id.
- [[BaseData]]: one base: its rooms and its market.
- [[MarketGoodInfo]]: one good of a base market: the price after the base's multiplier, stock limits and whether the base buys, sells or both.
- [[CNNInventory::BuyFromDealer]]: the client's purchase from a dealer.
- [[ClientMarketGetPrice]]: the price the client shows for a good at a base.
- [[PlayerData::AdjustCash]]: the server's change of the player's credits.
- [[AntiCheat::CashChange]]: the server's own price of a purchase in multiplayer.

## Where it lives
- Common: goods in [[src/Game/Common/Archetypes/GoodList.cpp]] and bases and markets in [[src/Game/Common/Bases/BaseData.cpp]].
- Freelancer: the dealer and trade screens in `src/Freelancer/Client/NeuroNet/Economy`.
- Server: cash, cargo and the trade checks in [[src/Game/Server/PlayerData.cpp]] and [[src/Game/Server/AntiCheat.cpp]].
- Content: base characters and the mission vendors of the bars.

## Data files
- DATA/EQUIPMENT/goods.ini [Good]: commodities and ship packages; the other `*_good.ini` files list equipment goods.
- DATA/EQUIPMENT/market_commodities.ini [BaseGood]: what each base sells and buys, at which price factor.
- DATA/EQUIPMENT/market_ships.ini [BaseGood]: the ships each base sells.
- DATA/UNIVERSE/universe.ini [Base]: the bases of the universe and their files.
