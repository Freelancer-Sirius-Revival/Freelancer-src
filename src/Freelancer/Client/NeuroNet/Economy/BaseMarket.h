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
    int Stock;           // 0 when the base does not sell the good; else [Market] default_stock
    float PriceScale;    // random, from 1 - variance to 1 + variance
    // Set and used only while the dealer sorts its list.
    bool CanBuy;
};

typedef std::map<unsigned, ClientMarketGood> ClientMarket;

// Adds an entry for every good. Without base the data of the current base are used.
void ClientMarketFill(ClientMarket* market, float priceVariance, const BaseData* base);

// Appends the goods of a category that are in stock, in the order of their ids. Returns how many
// were added.
int ClientMarketCollectCategory(const ClientMarket* market,
                                std::list<const ClientMarketGood*>* out, unsigned category);

// In whole credits. 0 for a good that is not in the market, 1 for a negative price.
float ClientMarketGetPrice(const ClientMarket* market, unsigned goodID);

// A TRANSACTION_* value, -1 for a good that is not in the market.
int ClientMarketGetTransactionType(const ClientMarket* market, unsigned goodID);

// 0 for a good that is not in the market.
float ClientMarketGetMinLevel(const ClientMarket* market, unsigned goodID);

// -1 for a good that is not in the market.
float ClientMarketGetMinRep(const ClientMarket* market, unsigned goodID);

// Null for a good that is not in the market.
ClientMarketGood* ClientMarketFindEntry(ClientMarket* market, unsigned goodID);

// These two send the request to the server.
void ClientMarketRequestBuy(unsigned baseID, unsigned goodID, int count);

void ClientMarketRequestSell(unsigned baseID, unsigned goodID, int count);

// baseID must be a base that is loaded.
ClientMarket* GetClientLocationBaseMarket(unsigned baseID);

// The player must be at a base.
BaseData* GetClientCurrentLocationBaseData();
