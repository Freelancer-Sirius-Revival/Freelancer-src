// The bases with their markets and rooms.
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
    constexpr float DEFAULT_PRICE_MULT = 1.0f;

    // The lowest reputation: every player meets it.
    constexpr float NO_MIN_REP = -1.0f;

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
    for (RoomData* room : Rooms)
        delete room;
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

// Retail: 0x06261dd0
std::list<RoomData*> const* BaseData::GetConstRoomDataList() const
{
    return &Rooms;
}

// Only default values leave an existing entry as it is.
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
    // The product is exact in a double. Its fraction is cut.
    entry.Price = (float)(int)((double)good->Price * priceMult);
    entry.MinInventory = minInventory;
    entry.MaxInventory = maxInventory;
    entry.Type = type;
    entry.MinLevel = minLevel;
    entry.MinRep = minRep;

    Market[goodID] = entry;
}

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

// A block without a nickname or a file leaves a room without Init in the list.
// Retail: 0x06264ea0
void BaseData::ReadRoomBlock(INIReader* reader)
{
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

// Retail: 0x06265450
BaseDataList::BaseDataList()
{
}

// Retail: 0x06265560
BaseDataList::~BaseDataList()
{
    for (BaseData* base : m_Bases)
        delete base;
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

// Retail: 0x06261260
std::list<BaseData*> const* BaseDataList::GetConstBaseDataList() const
{
    return &m_Bases;
}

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

// A base without an INI file keeps BaseID 0. The first of two equal ids wins.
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

    for (BaseData* data : m_Bases)
    {
        m_ByID.insert(std::pair<unsigned const, BaseData*>(data->BaseID, data));
        for (RoomData* room : data->Rooms)
        {
            m_RoomByID.insert(std::pair<unsigned const, RoomData*>(room->RoomID, room));
        }
    }
}

// Helpers local to this file.
namespace
{
    // Reads one MarketGood line into the market of base. A line with an unknown good, a line before
    // the base and a line with only default values are left out.
    void ReadMarketGoodLine(INIReader& reader, BaseData* base)
    {
        unsigned goodID = 0;
        CGoodInfo const* info = GoodList::FindByNickname(reader.GetValueString(0));
        if (info != nullptr)
            goodID = info->ID;

        float valueLevel = 0.0f;
        float valueRep = NO_MIN_REP;
        int valueMinInventory = 0;
        int valueMaxInventory = 0;
        int valueType = TRANSACTION_BUY_AND_SELL;
        float valuePriceMult = DEFAULT_PRICE_MULT;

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

        if (goodID == 0 || base == nullptr)
            return;

        bool const changesDefault =
            valueMinInventory != 0 || valueMaxInventory != 0 ||
            valueType != TRANSACTION_BUY_AND_SELL || valuePriceMult != DEFAULT_PRICE_MULT ||
            valueLevel != 0.0f || valueRep != NO_MIN_REP;
        if (!changesDefault)
            return;

        MarketGoodInfo market;
        market.GoodID = goodID;
        // As in BaseData::SetMarketGood.
        double const product =
            (double)GoodList::FindByID(goodID)->Price * valuePriceMult;
        market.Price = (float)(int)product;
        market.MinInventory = valueMinInventory;
        market.MaxInventory = valueMaxInventory;
        market.Type = (TransactionType)valueType;
        market.MinLevel = valueLevel;
        market.MinRep = valueRep;

        // A later line replaces an earlier one.
        base->Market[goodID] = market;
    }
} // namespace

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
                ReadMarketGoodLine(reader, current);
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

// An earlier list is not deleted.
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
