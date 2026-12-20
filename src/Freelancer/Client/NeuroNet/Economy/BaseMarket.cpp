// The client market's fill from the base data, its price and trade-rule lookups and the buy and
// sell requests to the server. Declared in BaseMarket.h.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#include "BaseMarket.h"

#include "Network/LoginMgr.h"
#include "Space/PlayerSpawn.h"

#include "Common/GoodList.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/IServer.h"

#include <stdlib.h>

// Constants local to this file.
namespace
{
    // The default of [Market] default_stock.
    constexpr int MARKET_DEFAULT_STOCK = 0x7f000000;
} // namespace

// Helpers local to this file.
namespace
{
    // The highest price ClientMarketGetPrice gives ([Market] max_good_price).
    float s_MaxGoodPrice = 9999999.0f;
    // The client stock of a good the base's market limits ([Market] default_stock).
    int s_DefaultStock = MARKET_DEFAULT_STOCK;
    // Such a good's client stock is the market file's maximum stock ([Market]
    // stock_from_market_file).
    bool s_StockFromMarketFile = false;

    const DecompExtended::Key MARKET_KEYS[] = {
        DecompExtended::Float("Market", "max_good_price", &s_MaxGoodPrice, 9999999.0f,
                            DecompExtended::SIDE_CLIENT, "credits",
                            "Highest unit price of a good at a base; a higher price (base price "
                            "times the base's price variance) is cut to it. The server prices "
                            "the player's worth without this limit. A multiplayer server "
                            "computes purchase prices with the default value; client and server "
                            "are expected to use the same value.")
            .AtLeast(0.0),
        DecompExtended::Int("Market", "default_stock", &s_DefaultStock, MARKET_DEFAULT_STOCK,
                          DecompExtended::SIDE_CLIENT, "units",
                          "Stock the client gives a good whose market entry has a minimum stock "
                          "other than 0 and a maximum stock above 0; buying lowers it until the "
                          "next docking. 0 hides such goods.")
            .AtLeast(0.0),
        DecompExtended::Bool("Market", "stock_from_market_file", &s_StockFromMarketFile, false,
                           DecompExtended::SIDE_CLIENT,
                           "Use the maximum stock in each market entry "
                           "instead of default_stock. The client restocks "
                           "on docking. The server does not track stock."),
    };

    DecompExtended::Registration s_MarketKeysRegistration(MARKET_KEYS);
} // namespace

// Draw a price scale for every good in list order, including goods the base never stocks.
// Retail: 0x00437de0
void ClientMarketFill(ClientMarket* market, float priceVariance, BaseData const* base)
{
    GoodInfoList const* const goods = GoodListGet();
    std::list<CGoodInfo*> const* const list = goods->GetList();
    if (list->empty())
        return;

    // Both bounds of the scale are rounded to float.
    float const low = (float)(1.0 - (double)priceVariance);
    float const range = (float)(
        ((double)priceVariance + 1.0) - (double)low);

    for (std::list<CGoodInfo*>::const_iterator it = list->begin(); it != list->end(); ++it)
    {
        CGoodInfo const* const good = *it;

        ClientMarketGood entry;
        entry.Stock = 0;
        entry.PriceScale = 0.0f;
        entry.CanBuyFlags = 0;
        unsigned const key = good->ID;

        std::map<unsigned, MarketGoodInfo> const* const source =
            base != nullptr ? &base->Market : &GetClientCurrentLocationBaseData()->Market;

        std::map<unsigned, MarketGoodInfo>::const_iterator found = source->find(key);
        if (found != source->end())
        {
            entry.Info = found->second;
        }
        else
        {
            entry.Info.GoodID = good->ID;
            entry.Info.Price = good->Price;
            entry.Info.MinInventory = 0;
            entry.Info.MaxInventory = 0;
            entry.Info.Type = TRANSACTION_BUY_AND_SELL;
        }

        if (entry.Info.MinInventory != 0 && entry.Info.MaxInventory > 0)
            entry.Stock = s_StockFromMarketFile ? entry.Info.MaxInventory : s_DefaultStock;

        // The sum is kept in double until the final store.
        int const roll = rand();
        entry.PriceScale = (float)((double)roll * (1.0 / (RAND_MAX + 1.0)) *
                                                  (double)range +
                                              (double)low);

        (*market)[key] = entry;
    }
}

// Append pointers into the market in good ID order. Existing entries in out do not count.
// Retail: 0x00437f70
int ClientMarketCollectCategory(ClientMarket const* market,
                                std::list<ClientMarketGood const*>* out, unsigned category)
{
    // The map in key order.
    int count = 0;
    for (ClientMarket::const_iterator it = market->begin(); it != market->end(); ++it)
    {
        ClientMarketGood const& entry = it->second;
        if (entry.Stock <= 0)                        // signed
            continue;
        CGoodInfo const* const good = GoodList::FindByID(entry.Info.GoodID);
        if (good == nullptr)
            continue;
        if (good->Category != category)
            continue;
        out->push_back(&entry);
        ++count;
    }
    return count;
}

// Retail: 0x00438060
float ClientMarketGetPrice(ClientMarket const* market, unsigned goodID)
{
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return 0.0f;

    // Truncate to whole credits before applying the price limits.
    ClientMarketGood const& entry = it->second;
    int const truncated =
        (int)((double)entry.Info.Price * (double)entry.PriceScale);
    float price = (float)truncated;

    if ((double)truncated > (double)s_MaxGoodPrice)
        price = s_MaxGoodPrice;
    // Below 0 becomes 1.0.
    if (price < 0.0f)
        price = 1.0f;
    return price;
}

// Retail: 0x00438100
int ClientMarketGetTransactionType(ClientMarket const* market, unsigned goodID)
{
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return -1;
    return (int)it->second.Info.Type;
}

// Retail: 0x00438160
float ClientMarketGetMinLevel(ClientMarket const* market, unsigned goodID)
{
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return 0.0f;
    return it->second.Info.MinLevel;
}

// Retail: 0x004381c0
float ClientMarketGetMinRep(ClientMarket const* market, unsigned goodID)
{
    ClientMarket::const_iterator it = market->find(goodID);
    if (it == market->end())
        return -1.0f;
    return it->second.Info.MinRep;
}

// Retail: 0x00437d90
ClientMarketGood* ClientMarketFindEntry(ClientMarket* market, unsigned goodID)
{
    ClientMarket::iterator it = market->find(goodID);
    if (it == market->end())
        return nullptr;
    return &it->second;
}

// Retail: 0x00438220
void ClientMarketRequestBuy(ClientMarket const* market, unsigned baseID, unsigned goodID, int count)
{
    (void)market;
    GFGoodBuyInfo info;
    info.BaseID = baseID;
    info.Field_0x04 = 0;
    info.GoodID = goodID;
    info.Count = (unsigned)count;
    g_Server->GFGoodBuy(info, GetPlayerConnectionID());
}

// Retail: 0x00438270
void ClientMarketRequestSell(ClientMarket const* market, unsigned baseID, unsigned goodID, int count)
{
    (void)market;
    GFGoodSellInfo info;
    info.BaseID = baseID;
    info.GoodID = goodID;
    info.Count = (unsigned)count;
    g_Server->GFGoodSell(info, GetPlayerConnectionID());
}
