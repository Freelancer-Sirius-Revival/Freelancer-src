// The market of a base as the client keeps it: the goods with price, stock and trade rules.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#pragma once

#include "Common/BaseData.h"

#include <list>
#include <map>

class BaseData;

struct ClientMarketGood
{
    MarketGoodInfo Info; // a default entry when the base does not list the good
    int Stock = 0;       // 0 when the base does not sell the good; else [Market] default_stock
    float PriceScale = 1.0f; // random, from 1 - variance to 1 + variance
    // Set and used only while the dealer sorts its list.
    bool CanBuy = false;
};

typedef std::map<TradeGoodID, ClientMarketGood> ClientMarket;

// Adds an entry for every good. Without base the data of the current base are used.
void ClientMarketFill(ClientMarket* market, float priceVariance, const BaseData* base);

// Appends the goods of a category that are in stock, in the order of their ids. Returns how many
// were added.
int ClientMarketCollectCategory(const ClientMarket* market,
                                std::list<const ClientMarketGood*>* out, unsigned category);

// In whole credits. 0 for a good that is not in the market, 1 for a negative price.
float ClientMarketGetPrice(const ClientMarket* market, TradeGoodID goodID);

// A TRANSACTION_* value, -1 for a good that is not in the market.
int ClientMarketGetTransactionType(const ClientMarket* market, TradeGoodID goodID);

// 0 for a good that is not in the market.
float ClientMarketGetMinLevel(const ClientMarket* market, TradeGoodID goodID);

// -1 for a good that is not in the market.
float ClientMarketGetMinRep(const ClientMarket* market, TradeGoodID goodID);

// Null for a good that is not in the market.
ClientMarketGood* ClientMarketFindEntry(ClientMarket* market, TradeGoodID goodID);

// These two send the request to the server.
void ClientMarketRequestBuy(UniverseBaseID baseID, TradeGoodID goodID, int count);

void ClientMarketRequestSell(UniverseBaseID baseID, TradeGoodID goodID, int count);

// baseID must be a base that is loaded.
ClientMarket* GetClientLocationBaseMarket(UniverseBaseID baseID);

// The player must be at a base.
BaseData* GetClientCurrentLocationBaseData();
