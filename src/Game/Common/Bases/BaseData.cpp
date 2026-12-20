// Bases and their markets: MarketGoodInfo, BaseData, BaseDataList and the BaseDataList_* entry
// points.
//
// BaseData reads a base's INI (the Base and Room blocks) and owns its room data list; the list
// finds bases by id and nickname.
//
// Retail: Common.dll, Common\BaseData.cpp.

#include "Common/BaseData.h"
#include "Common/GoodList.h"
#include "Archetypes/GoodsInternal.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <list>
#include <map>
#include <new>
#include <string>

using CmnGoods::PATH_CHARS;

// Constants local to this file.
namespace
{
    // The MarketGood price multiplier of a line that gives none.
    constexpr float DEFAULT_PRICE_MULT = 1.0f;

    // The MarketGood minimum reputation of a line that gives none: the lowest reputation, so
    // every player meets it.
    constexpr float NO_MIN_REP = -1.0f;

    // The ship_repair_cost of a base whose section does not set it.
    float s_DefaultShipRepairCost = 0.33f;

    const DecompExtended::Key BASE_KEYS[] = {
        DecompExtended::Float("Bases", "default_ship_repair_cost", &s_DefaultShipRepairCost, 0.33f,
                            DecompExtended::SIDE_CLIENT, "credits per hit point",
                            "ship_repair_cost of a base whose [BaseInfo] section does not give "
                            "one: the price of one missing hit point of hull or ship part at the "
                            "repair dealer.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_BaseKeysRegistration(BASE_KEYS);
} // namespace

// ---------------------------------------------------------------------------
// Bases / markets
// ---------------------------------------------------------------------------

// The Price DEFAULT_PRICE_MULT is the price multiplier's default leaking into the field it
// feeds, not a plausible price.
// Retail: 0x06264950
MarketGoodInfo::MarketGoodInfo()
    : GoodID(0)
    , Price(DEFAULT_PRICE_MULT)
    , MinInventory(0)
    , MaxInventory(0)
    , Type(TRANSACTION_BUY_AND_SELL)
    , MinLevel(0.0f)
    , MinRep(NO_MIN_REP)
{
}

// The copy constructor and operator= are defaulted in the header.
// Retail: 0x06264980
BaseData::BaseData()
    : BaseID(0)
    , StartRoomID(0)
    , PriceVariance(0.0f)
    , ShipRepairCost(s_DefaultShipRepairCost)
{
}

// Retail: 0x06264a40
BaseData::~BaseData()
{
    for (std::list<RoomData*>::iterator it = Rooms.begin(); it != Rooms.end(); ++it)
        delete *it;
    Rooms.clear();
}

// Retail: 0x06261d90
unsigned BaseData::GetBaseID() const
{
    return BaseID;
}

float BaseData::GetPriceVariance() const
{
    return PriceVariance;
}

float BaseData::GetShipRepairCost() const
{
    return ShipRepairCost;
}

unsigned BaseData::GetStartLocation() const
{
    return StartRoomID;
}

// Retail: 0x06261dc0
std::map<unsigned, MarketGoodInfo> const* BaseData::GetMarket() const
{
    return &Market;
}

// Retail: 0x06261dd0
std::list<RoomData*>* BaseData::GetRoomDataList()
{
    return &Rooms;
}

// The same body as GetRoomDataList.
// Retail: 0x06261dd0
std::list<RoomData*> const* BaseData::GetConstRoomDataList() const
{
    return &Rooms;
}

// An all-default line is a no-op: it does not erase an existing entry. Otherwise the entry is
// overwritten whether or not the key was already there.
// Retail: 0x06264b60
void BaseData::SetMarketGood(unsigned goodID, int minInventory, int maxInventory,
                               TransactionType type, float priceMult, float minLevel,
                               float minRep)
{
    if (minInventory == 0 && maxInventory == 0 && type == TRANSACTION_BUY_AND_SELL &&
        priceMult == DEFAULT_PRICE_MULT && minLevel == 0.0f && minRep == NO_MIN_REP)
    {
        return;
    }

    // A good that does not exist has no price; the market is left as it is.
    CGoodInfo const* const good = GoodList::FindByID(goodID);
    if (good == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Base %s: market good %s does not exist; the market "
              "entry is not set\n",
              __FILE__, __LINE__, FormatLogID(BaseID, true), FormatLogID(goodID, true));
        return;
    }

    MarketGoodInfo entry;
    entry.GoodID = goodID;
    // The product is exact in a double, so it truncates as the x87 one does.
    entry.Price = (float)(int)((double)good->Price * priceMult);
    entry.MinInventory = minInventory;
    entry.MaxInventory = maxInventory;
    entry.Type = type;
    entry.MinLevel = minLevel;
    entry.MinRep = minRep;

    Market[goodID] = entry;
}

// [Base]/[BaseInfo] block.
// Retail: 0x06264d80
void BaseData::ReadBaseBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            continue;
        if (reader->IsValue("start_room"))
        {
            char combined[0x100];
            sprintf(combined, "%X_%s", BaseID, reader->GetValueString());
            StartRoomID = CreateNicknameID(combined);
        }
        else if (reader->IsValue("price_variance"))
        {
            PriceVariance = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("ship_repair_cost"))
        {
            ShipRepairCost = reader->GetValueFloat(0);
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid ini data in file %s\n",
                  __FILE__, __LINE__, reader->GetFileName());
        }
    }
    if (StartRoomID == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No start room in base ini file %s\n",
              __FILE__, __LINE__, reader->GetFileName());
    }
}

// [Room] block. The RoomData is new-ed and appended BEFORE the keys are read; when
// the block lacks a nickname or a file the never-initialised RoomData stays in the list, its
// Loaded whatever the heap held (RoomData's constructor does not write it).
// Retail: 0x06264ea0
void BaseData::ReadRoomBlock(INIReader* reader)
{
    // A (possibly null) pointer is appended either way.
    RoomData* room = new (std::nothrow) RoomData();
    Rooms.push_back(room);

    std::string nickname;
    std::string file;
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            nickname = reader->GetValueString();
        else if (reader->IsValue("file"))
            file = reader->GetValueString();
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid ini data in file %s\n",
                  __FILE__, __LINE__, reader->GetFileName());
        }
    }
    if (nickname.length() != 0 && file.length() != 0)
    {
        // Init copies both strings with MallocStrcpy; RoomData::Destroy frees them.
        char combined[0x100];
        sprintf(combined, "%X_%s", BaseID, nickname.c_str());
        room->Init(BaseID, CreateNicknameID(combined), nickname.c_str(), file.c_str());
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Invalid [Room] entry in ini file %s, nickname or file is missing\n",
              __FILE__, __LINE__, reader->GetFileName());
    }
}

// BaseID is stored before the open.
// Retail: 0x06265100
void BaseData::ReadFromINI(char const* relPath, unsigned newBaseID)
{
    BaseID = newBaseID;

    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (reader.Open(fullPath, false))
    {
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Base") || reader.IsHeader("BaseInfo"))
            {
                ReadBaseBlock(&reader);
            }
            else if (reader.IsHeader("Room"))
            {
                ReadRoomBlock(&reader);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid ini block in file %s\n",
                      __FILE__, __LINE__, reader.GetFileName());
            }
        }
        reader.Close();
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open base .ini file %s\n",
              __FILE__, __LINE__, fullPath);
    }
}

// Variables local to this file.
namespace
{
    BaseDataList* s_BaseDataList = nullptr;
} // namespace

// Copy ctor / operator= are defaulted.
// Retail: 0x06265450
BaseDataList::BaseDataList()
{
}

// Retail: 0x06265560
BaseDataList::~BaseDataList()
{
    for (std::list<BaseData*>::iterator it = m_Bases.begin(); it != m_Bases.end(); ++it)
        delete *it;
}

// Retail: 0x06265f80
BaseData* BaseDataList::GetBaseData(unsigned baseID) const
{
    std::map<unsigned, BaseData*>::const_iterator found = m_ByID.find(baseID);
    if (found != m_ByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find base %s\n", __FILE__, __LINE__,
          FormatLogID(baseID));
    return nullptr;
}

// Retail: 0x06261260
std::list<BaseData*>* BaseDataList::GetBaseDataList()
{
    return &m_Bases;
}

// The same body as GetBaseDataList.
// Retail: 0x06261260
std::list<BaseData*> const* BaseDataList::GetConstBaseDataList() const
{
    return &m_Bases;
}

// Like GetUnloadedRoomData, this returns the room without loading its INI.
// Retail: 0x06266080
RoomData* BaseDataList::GetRoomData(unsigned roomID) const
{
    std::map<unsigned, RoomData*>::const_iterator found = m_RoomByID.find(roomID);
    if (found != m_RoomByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find room %s\n", __FILE__, __LINE__,
          FormatLogID(roomID));
    return nullptr;
}

// The lookup also returns rooms that have already been loaded.
// Retail: 0x06266000
RoomData* BaseDataList::GetUnloadedRoomData(unsigned roomID) const
{
    std::map<unsigned, RoomData*>::const_iterator found = m_RoomByID.find(roomID);
    if (found != m_RoomByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find room %s\n", __FILE__, __LINE__,
          FormatLogID(roomID));
    return nullptr;
}

// A base without an ini keeps BaseID 0 (ReadFromINI is what stores it). The two maps are
// filled only after the whole walk, by insert, so the first of two equal keys wins.
// Retail: 0x06265780
void BaseDataList::Load()
{
    Universe::IBase* base = Universe::GetFirstBase();
    while (base != nullptr)
    {
        BaseData* data = new BaseData();
        m_Bases.push_back(data);

        char const* file = base->GetFile();
        if (file != nullptr && file[0] != '\0')
        {
            data->ReadFromINI(file, base->GetID());
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No ini file for base %s\n", __FILE__, __LINE__,
                  FormatLogID(base->GetID()));
        }

        base = Universe::GetNextBase();
    }

    for (std::list<BaseData*>::iterator baseIt = m_Bases.begin(); baseIt != m_Bases.end(); ++baseIt)
    {
        BaseData* data = *baseIt;
        m_ByID.insert(std::pair<unsigned const, BaseData*>(data->BaseID, data));
        for (std::list<RoomData*>::iterator roomIt = data->Rooms.begin();
             roomIt != data->Rooms.end(); ++roomIt)
        {
            m_RoomByID.insert(std::pair<unsigned const, RoomData*>((*roomIt)->RoomID, *roomIt));
        }
    }
}

// An unknown "base" name only warns and leaves the current base as it was.
// Retail: 0x06265900
void BaseDataList::LoadMarketData(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open market .ini file %s\n",
              __FILE__, __LINE__, fullPath);
        return;
    }

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("BaseGood"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Unknown ini block [%s] in market .ini file %s - ignoring\n",
                  __FILE__, __LINE__, reader.GetHeaderPtr(), fullPath);
            continue;
        }

        BaseData* current = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("base"))
            {
                char const* nickname = reader.GetValueString();
                unsigned baseID = Universe::GetBaseID(nickname);
                if (baseID == 0)
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: base name %s is unknown in market data file %s",
                          __FILE__, __LINE__, nickname, fullPath);
                }
                else
                {
                    current = GetBaseData(baseID);
                }
            }
            else if (reader.IsValue("MarketGood"))
            {
                unsigned goodID = 0;
                CGoodInfo const* info = GoodList::FindByNickname(reader.GetValueString(0));
                if (info != nullptr)
                    goodID = info->ID;

                // The record is assembled only once the line is kept.
                float valueLevel = 0.0f;        // index 1  -> MinLevel
                float valueRep = NO_MIN_REP;    // index 2  -> MinRep
                int valueMinInventory = 0;      // index 3  -> MinInventory
                int valueMaxInventory = 0;      // index 4  -> MaxInventory
                int valueType = TRANSACTION_BUY_AND_SELL; // index 5
                float valuePriceMult = DEFAULT_PRICE_MULT; // index 6 -> feeds Price

                if (!reader.IsValueEmpty(1))
                    valueLevel = reader.GetValueFloat(1);
                if (!reader.IsValueEmpty(2))
                    valueRep = reader.GetValueFloat(2);
                if (!reader.IsValueEmpty(3))
                    valueMinInventory = reader.GetValueInt(3);
                if (!reader.IsValueEmpty(4))
                    valueMaxInventory = reader.GetValueInt(4);
                if (!reader.IsValueEmpty(5))
                    valueType = reader.GetValueInt(5);
                if (!reader.IsValueEmpty(6))
                    valuePriceMult = reader.GetValueFloat(6);
                // Index 7 is read and discarded.
                if (!reader.IsValueEmpty(7))
                    reader.GetValueFloat(7);

                bool keep = false;
                if (goodID != 0 && current != nullptr)
                {
                    if (valueMinInventory != 0 || valueMaxInventory != 0 ||
                        valueType != TRANSACTION_BUY_AND_SELL || valuePriceMult != DEFAULT_PRICE_MULT ||
                        valueLevel != 0.0f || valueRep != NO_MIN_REP)
                    {
                        keep = true;
                    }
                }

                if (keep)
                {
                    MarketGoodInfo market;
                    market.GoodID = goodID;
                    // The product of two floats is exact in a double, so it truncates as the
                    // x87 one does.
                    double const product =
                        (double)GoodList::FindByID(goodID)->Price * valuePriceMult;
                    market.Price = (float)(int)product;
                    market.MinInventory = valueMinInventory;
                    market.MaxInventory = valueMaxInventory;
                    market.Type = (TransactionType)valueType;
                    market.MinLevel = valueLevel;
                    market.MinRep = valueRep;

                    // Assign-over-existing, not insert-if-absent.
                    current->Market[goodID] = market;
                }
            }
            else
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Unknown ini data: [%s]  %s = %s in market .ini file - ignoring\n",
                      __FILE__, __LINE__, reader.GetHeaderPtr(), reader.GetNamePtr(),
                      reader.GetValueString());
            }
        }
    }
    reader.Close();
}

// The previous list is not destroyed -- it is overwritten.
// Retail: 0x06266110
void __cdecl BaseDataListLoad()
{
    s_BaseDataList = new BaseDataList();
    s_BaseDataList->Load();
}

// Retail: 0x06266270
void __cdecl BaseDataListLoadMarketData(char const* relPath)
{
    s_BaseDataList->LoadMarketData(relPath);
}

void __cdecl BaseDataListDestroy()
{
    delete s_BaseDataList;
    s_BaseDataList = nullptr;
}

BaseDataList* __cdecl BaseDataListGet()
{
    return s_BaseDataList;
}
