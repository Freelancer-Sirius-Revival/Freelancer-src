---
title: Economy, bases and trading
summary: Base markets, dealer prices and multiplayer cash and cargo updates.
icon: economy
order: 9
guides: [economy-and-dealers, netcode-authority, engine-and-light-upgrades]
---
[[CGoodInfo]] defines each good once. [[BaseData]] and [[MarketGoodInfo]] track local prices and stock at each base. The client's NeuroNet dealer screens display the market and send purchase, cargo and cash requests to the server. In multiplayer, the server calculates the purchase price and updates inventory and credits in [[PlayerData]].

## Entry points
- [[CGoodInfo]]: category, archetype, base price, ship package extras and bundled ammunition.
- [[GoodList::FindByID]]: looks up a good by ID.
- [[BaseData]]: rooms and market at one base.
- [[MarketGoodInfo]]: local price after applying the base multiplier, stock limits and buy/sell rules.
- [[CNNInventory::BuyFromDealer]]: limits a purchase to the dealer's stock, updates the local count and sends the purchase requests.
- [[ClientMarketGetPrice]]: the price the client shows for a good at a base.
- [[PlayerData::AdjustCash]]: updates the player's balance on the server.
- [[AntiCheat::CashChange]]: checks multiplayer purchase prices.

## Modules
- Common: goods in [[src/Game/Common/Archetypes/GoodList.cpp]] and bases and markets in [[src/Game/Common/Bases/BaseData.cpp]].
- Freelancer: the dealer and trade screens in `src/Freelancer/Client/NeuroNet/Economy`.
- Server: cash, cargo and the trade checks in [[src/Game/Server/PlayerData.cpp]] and [[src/Game/Server/AntiCheat.cpp]].
- Content: base characters and mission vendors in bars.

## Data files
- DATA/EQUIPMENT/goods.ini [Good]: commodities, cargo of random missions, ship hulls and ship packages. The goods for equipment are in the `*_good.ini` files.
- DATA/EQUIPMENT/market_commodities.ini [BaseGood]: local buy and sell lists and price multipliers.
- DATA/EQUIPMENT/market_misc.ini [BaseGood]: equipment each base buys and sells.
- DATA/EQUIPMENT/market_ships.ini [BaseGood]: the ships each base sells.
- DATA/UNIVERSE/universe.ini [Base]: maps each base nickname to its data file.
