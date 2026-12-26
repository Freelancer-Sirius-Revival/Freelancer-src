---
title: Commodity purchases
summary: Purchase, cargo and cash requests of the dealer screen, with the server's price calculation and inventory update.
icon: economy
subjects: [economy-and-trading, network-and-server, saves-and-accounts]
---
A purchase sends three requests to the server in order. The first records the purchase, the second adds cargo and the third deducts credits. In multiplayer, the server verifies the price before updating the balance.

## Dealer buy command

On the NeuroNet commodity trader, clicking Buy calls [[CNNInventory::BuyFromDealer]], which limits the quantity to available stock, updates the local count and requests the purchase.

:::excerpt CNNInventory::BuyFromDealer
from: ClientMarket\* const market = GetClientLocationBaseMarket
to: ClientMarketRequestBuy\(GetClientLocationCurrentBase\(\), goodID, count\);
:::

## Purchase request

[[ClientMarketRequestBuy]] sends a `GFGoodBuyInfo` with the base, the good and the count through `IServer::GFGoodBuy`.

:::excerpt ClientMarketRequestBuy
:::

## Goods and pricing

[[ReqAddPlayerCargo]] requests delivery to the cargo bay and [[ReqPlayerSpendCash]] a deduction of the market entry's package price times the quantity. The [economy guide](#/guide/economy-and-dealers?section=market-price-of-a-good-at-a-base) documents the calculation of the price. The trade stays pending until the server replies.

:::excerpt CNNInventory::BuyFromDealer
from: const bool inHold = AddPurchase
to: m_TradePending = true;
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
to: const int amount = -\(int\)cost;
:::

## Credit balance update

[[PlayerData::AdjustCash]] adds the amount. [[PlayerData::SetCash]] clamps the new sum between zero and the cash limit, stores it, sends `SETCASH` to the client and announces the change of worth.

:::excerpt PlayerData::SetCash
:::

## Dealer display refresh

[[IClientImpl::SendServerSetAddItem]] updates the client's inventory and [[IClientImpl::SendServerSetCash]] the displayed balance, and the dealer refreshes its lists from both.

:::excerpt IClientImpl::SendServerSetCash
:::
