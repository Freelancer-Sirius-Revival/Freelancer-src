// BaseData and BaseDataList, the bases of the universe with their markets.
//
// Retail: Common.dll, Common\BaseData.cpp.

#pragma once

#include "Exports.h"
#include "RoomData.h"

#include <list>
#include <map>

class INIReader;

// How a base trades a good. The market filters of the server read these values.
enum TransactionType
{
    TRANSACTION_BUY_AND_SELL = 0,      // base both sells it and buys it
    TRANSACTION_DEMAND_ONLY = 1,      // base buys it only
    TRANSACTION_SALE_ONLY = 2,        // base sells it only
};

// One market entry of a base, from a MarketGood line or from BaseData::SetMarketGood. The value
// numbers are the positions in the MarketGood line; value 7 is not used.
struct COMMON_API MarketGoodInfo
{
    MarketGoodInfo();

    TradeGoodID GoodID;
    float Price;                    // the good's nominal price times value 6, without the fraction
    int MinInventory;               // value 3
    // The client stocks a good only if MinInventory is not 0 and this is positive.
    int MaxInventory;               // value 4
    TransactionType Type;           // value 5
    float MinLevel;                 // value 1
    float MinRep;                   // value 2
};

// One base. A copy shares the rooms, which the destructor deletes.
class COMMON_API BaseData
{
public:
    BaseData();
    ~BaseData();

    UniverseBaseID GetBaseID() const;  // retail: get_base_id
    float GetPriceVariance() const;  // retail: get_price_variance
    float GetShipRepairCost() const;  // retail: get_ship_repair_cost
    BaseRoomID GetStartLocation() const;  // retail: get_start_location
    const std::map<TradeGoodID, MarketGoodInfo>* GetMarket() const;  // retail: get_market
    std::list<RoomData*>* GetRoomDataList();  // retail: get_room_data_list
    const std::list<RoomData*>* GetConstRoomDataList() const;  // retail: get_const_room_data_list
    void ReadFromINI(const char* relPath, UniverseBaseID baseID);  // retail: read_from_ini
    // priceMult scales the good's nominal price.
    // retail: set_market_good
    void SetMarketGood(TradeGoodID goodID, int minInventory, int maxInventory,
                         TransactionType type, float priceMult, float minLevel,
                         float minRep);

private:
    // [Base] or [BaseInfo]: start_room, price_variance, ship_repair_cost.
    void ReadBaseBlock(INIReader* reader);  // retail: read_Base_block
    // [Room]: nickname and file.
    void ReadRoomBlock(INIReader* reader);  // retail: read_Room_block

public:

    UniverseBaseID BaseID;
    BaseRoomID StartRoomID;
    float PriceVariance;
    float ShipRepairCost;           // credits for one missing hit point
    std::map<TradeGoodID, MarketGoodInfo> Market;
    // Owned.
    std::list<RoomData*> Rooms;
};

// All bases. A copy shares the bases, which the destructor deletes.
class COMMON_API BaseDataList
{
public:
    BaseDataList();
    ~BaseDataList();

    void Load();  // retail: load
    // Under an unknown base name the goods go to the base before it.
    void LoadMarketData(const char* relPath);  // retail: load_market_data
    BaseData* GetBaseData(UniverseBaseID baseID) const;  // retail: get_base_data
    RoomData* GetRoomData(BaseRoomID roomID) const;  // retail: get_room_data
    // Like GetRoomData: the room can already be loaded.
    RoomData* GetUnloadedRoomData(BaseRoomID roomID) const;  // retail: get_unloaded_room_data
    std::list<BaseData*>* GetBaseDataList();  // retail: get_base_data_list
    const std::list<BaseData*>* GetConstBaseDataList() const;  // retail: get_const_base_data_list

private:
    std::list<BaseData*> m_Bases;
    std::map<UniverseBaseID, BaseData*> m_ByID;
    std::map<BaseRoomID, RoomData*> m_RoomByID;
};

COMMON_API void __cdecl BaseDataListLoad();  // retail: BaseDataList_load
// retail: BaseDataList_load_market_data
COMMON_API void __cdecl BaseDataListLoadMarketData(const char* relPath);
COMMON_API void __cdecl BaseDataListDestroy();  // retail: BaseDataList_destroy
COMMON_API BaseDataList* __cdecl BaseDataListGet();  // retail: BaseDataList_get
