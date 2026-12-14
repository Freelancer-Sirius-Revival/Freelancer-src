---
title: Commodity purchases
summary: Purchase, cargo and cash requests link the dealer interface to server pricing and inventory updates.
icon: economy
subjects: [economy-and-trading, network-and-server, saves-and-accounts]
---
A purchase sends three requests to the server in order. The first records the purchase, the second adds cargo and the third deducts credits. In multiplayer, the server verifies the price before updating the balance.

## Dealer buy command

The NeuroNet commodity dealer shows the dealer's stock and the player's inventory. Clicking Buy calls [[CNNInventory::BuyFromDealer]], which limits the quantity to available stock, updates the local count and requests the purchase.

:::excerpt CNNInventory::BuyFromDealer
from: ClientMarket\* const market = GetClientLocationBaseMarket
to: ClientMarketRequestBuy\(market, GetClientLocationCurrentBase\(\), goodID, count\);
:::

## Purchase request

[[ClientMarketRequestBuy]] sends a `GFGoodBuyInfo` with the base, the good and the count through `IServer::GFGoodBuy`.

:::excerpt ClientMarketRequestBuy
:::

## Goods and pricing

[[ReqAddPlayerCargo]] requests delivery to the cargo bay. [[ReqPlayerSpendCash]] requests a deduction equal to the market entry's package price times the quantity. The trade stays pending until the server replies.

:::excerpt CNNInventory::BuyFromDealer
from: // The other dealers: into the hold, no voice.
to: m_TradePending = 1;
:::

## Cargo request

[[ReqAddPlayerCargo]] specifies the quantity and health, marks the goods as unmounted and sets the hardpoint to the cargo bay.

:::excerpt ReqAddPlayerCargo
:::

## Purchase tracking

[[Server::IServerImpl::GFGoodBuy]] calls [[AntiCheat::OnGoodBuy]] and sends `GF_GOOD_BUY` to the controllers. In multiplayer, the server records the purchase to price the subsequent cash request.

:::excerpt Server::IServerImpl::GFGoodBuy
:::

## Cargo addition

In multiplayer, [[Server::IServerImpl::ReqAddItem]] requires the player to be docked. [[PlayerData::AddEquipment]] combines stackable goods with existing cargo or assigns a new item ID.

:::excerpt Server::IServerImpl::ReqAddItem
:::

## Inventory notification

[[PlayerData::AddEquipment]] adds the [[EquipDesc]] to the player's list, sends `SETADDITEM` to the client and tells the controllers that the player's worth changed.

:::excerpt PlayerData::AddEquipment
from: EquipDesc desc;
to: PLAYER_WORTH_CHANGED
:::

## Server price calculation

[[Server::IServerImpl::ReqChangeCash]] calls [[AntiCheat::CashChange]] to calculate the amount. For a purchase from the current base's market, the server multiplies its unit price by the quantity and logs any discrepancy with the client's request.

:::excerpt AntiCheat::CashChange
from: if \(buy.Active && buy.Contained\)
to: int const amount = -\(int\)cost;
:::

## Credit balance update

[[PlayerData::AdjustCash]] clamps the new amount between zero and the cash limit, stores it, sends `SETCASH` to the client and announces the change of worth.

:::excerpt PlayerData::AdjustCash
:::

## Dealer display refresh

[[IClientImpl::SendServerSetAddItem]] updates the client's inventory. [[IClientImpl::SendServerSetCash]] updates the displayed balance. The dealer refreshes its lists using both updates.

:::excerpt IClientImpl::SendServerSetCash
:::
