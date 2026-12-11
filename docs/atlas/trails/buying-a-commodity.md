---
title: Buying a commodity
summary: The dealer screen's buy button, three requests to the server (the purchase, the cargo, the cash), the server's check of the price in multiplayer, and the cargo and credits coming back to the client.
icon: economy
subjects: [economy-and-trading, network-and-server, saves-and-accounts]
---
Trade at a base is driven by the client. The commodity dealer sends the server three requests in a row: the purchase, the item for the hold and the change of cash. The server keeps the player's cargo and money; in multiplayer it prices the purchase itself. The steps follow a player buying goods from a commodity dealer.

## The dealer screen buys

The NeuroNet commodity dealer is a pair of inventory lists, the dealer's and the player's. The buy button ends in [[CNNInventory::BuyFromDealer]], which caps the count at the stock the client knows, lowers that stock and asks the server for the purchase.

:::excerpt CNNInventory::BuyFromDealer
from: ClientMarket\* const market = GetClientLocationBaseMarket
to: ClientMarketRequestBuy\(market, GetClientLocationCurrentBase\(\), goodID, count\);
:::

## The purchase request

[[ClientMarketRequestBuy]] sends a `GFGoodBuyInfo` with the base, the good and the count through `IServer::GFGoodBuy`.

:::excerpt ClientMarketRequestBuy
:::

## The goods and the price

A commodity goes into the cargo bay through [[ReqAddPlayerCargo]]. Then [[ReqPlayerSpendCash]] asks for the price: the package price of the market entry times the count. The client marks the trade as pending until the server answers.

:::excerpt CNNInventory::BuyFromDealer
from: // The other dealers: into the hold, no voice.
to: m_TradePending = 1;
:::

## The cargo request

[[ReqAddPlayerCargo]] is one of the small request functions of the player module. It names the cargo bay as the hardpoint, the count and the health, unmounted.

:::excerpt ReqAddPlayerCargo
:::

## The server notes the purchase

[[Server::IServerImpl::GFGoodBuy]] tells [[AntiCheat::OnGoodBuy]] about the purchase and dispatches `GF_GOOD_BUY` to the controllers. In multiplayer the purchase is remembered so that the cash request that follows can be priced.

:::excerpt Server::IServerImpl::GFGoodBuy
:::

## The server adds the cargo

[[Server::IServerImpl::ReqAddItem]] works only while the player is docked in multiplayer. [[PlayerData::AddEquipment]] stacks a combinable good onto the cargo already held or gives it a new id.

:::excerpt Server::IServerImpl::ReqAddItem
:::

## The item list changes and the client hears it

[[PlayerData::AddEquipment]] adds the [[EquipDesc]] to the player's list, sends `SETADDITEM` to the client and tells the controllers that the player's worth changed.

:::excerpt PlayerData::AddEquipment
from: EquipDesc desc;
to: PLAYER_WORTH_CHANGED
:::

## The server prices the purchase

[[Server::IServerImpl::ReqChangeCash]] lets [[AntiCheat::CashChange]] decide the amount. Right after a purchase at the player's base for a good the base sells, the amount is the server's unit price times the count; a claim that differs is written to the log.

:::excerpt AntiCheat::CashChange
from: if \(buy.Active && buy.Contained\)
to: int const amount = -\(int\)cost;
:::

## The cash changes

[[PlayerData::AdjustCash]] clamps the new amount between zero and the cash limit, stores it, sends `SETCASH` to the client and announces the change of worth.

:::excerpt PlayerData::AdjustCash
:::

## The client shows the new state

On the client [[IClientImpl::SendServerSetAddItem]] adds the item to the player's equipment list and [[IClientImpl::SendServerSetCash]] sets the credits the interface shows. The dealer lists refresh from both.

:::excerpt IClientImpl::SendServerSetCash
:::
