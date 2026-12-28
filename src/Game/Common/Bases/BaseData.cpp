// The bases with their markets and rooms.
//
// Retail: Common.dll, Common\BaseData.cpp.

#include "Common/BaseData.h"
#include "Common/Archetype.h"
#include "Common/EquipmentArchetype.h"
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
#include <set>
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
    : GoodID(NO_GOOD_ID)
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
    : BaseID(NO_BASE_ID)
    , StartRoomID(NO_ROOM_ID)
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
UniverseBaseID BaseData::GetBaseID() const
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

BaseRoomID BaseData::GetStartLocation() const
{
    return StartRoomID;
}

// Retail: 0x06261dc0
std::map<TradeGoodID, MarketGoodInfo> const* BaseData::GetMarket() const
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
void BaseData::SetMarketGood(TradeGoodID goodID, int minInventory, int maxInventory,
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
              __FILE__, __LINE__, FormatLogID((unsigned int)BaseID, true), FormatLogID((unsigned int)goodID, true));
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
            snprintf(combined, sizeof(combined), "%X_%s", (unsigned int)BaseID, reader->GetValueString());
            StartRoomID = (BaseRoomID)CreateNicknameID(combined);
        }
        else if (reader->IsValue("price_variance"))
        {
            PriceVariance = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("ship_repair_cost"))
        {
            ShipRepairCost = reader->GetValueFloat(0);
        }
    }
    if (StartRoomID == NO_ROOM_ID)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No start room in base ini file %s\n",
              __FILE__, __LINE__, reader->GetFileName());
    }
}

// A block without a nickname or a file gives no room.
// Retail: 0x06264ea0
void BaseData::ReadRoomBlock(INIReader* reader)
{
    std::string nickname;
    std::string file;
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            nickname = reader->GetValueString();
        else if (reader->IsValue("file"))
            file = reader->GetValueString();
    }
    if (nickname.length() != 0 && file.length() != 0)
    {
        char combined[0x100];
        snprintf(combined, sizeof(combined), "%X_%s", (unsigned int)BaseID, nickname.c_str());
        RoomData* const room = new RoomData();
        Rooms.push_back(room);
        room->Init(BaseID, (BaseRoomID)CreateNicknameID(combined), nickname.c_str(), file.c_str());
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Invalid [Room] entry in ini file %s, nickname or file is missing\n",
              __FILE__, __LINE__, reader->GetFileName());
    }
}

// Retail: 0x06265100
void BaseData::ReadFromINI(char const* relPath, UniverseBaseID newBaseID)
{
    BaseID = newBaseID;

    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (reader.Open(fullPath, false))
    {
        reader.WarnUnknownNames();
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
BaseData* BaseDataList::GetBaseData(UniverseBaseID baseID) const
{
    std::map<UniverseBaseID, BaseData*>::const_iterator found = m_ByID.find(baseID);
    if (found != m_ByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find base %s\n", __FILE__, __LINE__,
          FormatLogID((unsigned int)baseID));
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
RoomData* BaseDataList::GetRoomData(BaseRoomID roomID) const
{
    std::map<BaseRoomID, RoomData*>::const_iterator found = m_RoomByID.find(roomID);
    if (found != m_RoomByID.end())
        return found->second;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find room %s\n", __FILE__, __LINE__,
          FormatLogID((unsigned int)roomID));
    return nullptr;
}

// Retail: 0x06266000
RoomData* BaseDataList::GetUnloadedRoomData(BaseRoomID roomID) const
{
    return GetRoomData(roomID);
}

// A base without an INI file keeps BaseID 0. The first of two equal ids wins.
// Retail: 0x06265780
void BaseDataList::Load()
{
    Universe::IBase const* base = Universe::GetFirstBase();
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
                  FormatLogID((unsigned int)base->GetID()));
        }

        base = Universe::GetNextBase();
    }

    for (BaseData* data : m_Bases)
    {
        m_ByID.insert(std::pair<UniverseBaseID const, BaseData*>(data->BaseID, data));
        for (RoomData* room : data->Rooms)
        {
            m_RoomByID.insert(std::pair<BaseRoomID const, RoomData*>(room->RoomID, room));
        }
    }
}

// Helpers local to this file.
namespace
{
    // Logs what makes a line useless or its good invisible: an unknown good, a hull, and equipment
    // without a name.
    void CheckMarketGood(INIReader& reader, BaseData const& base, CGoodInfo const* good)
    {
        char const* const baseName = FormatLogID((unsigned int)base.GetBaseID(), true);
        if (good == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [BaseGood] %s names MarketGood %s, which does not exist; "
                    "the line is left out\n",
                    __FILE__, __LINE__, reader.GetFileName(), baseName, reader.GetValueString(0));
            return;
        }
        if (good->Category == GOOD_CATEGORY_SHIP_HULL)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [BaseGood] %s names MarketGood %s, which is a hull; only "
                    "the package of a ship can be sold\n",
                    __FILE__, __LINE__, reader.GetFileName(), baseName, reader.GetValueString(0));
            return;
        }

        // The dealers look at the name of the equipment, not of the good.
        Archetype::CEquipmentArchetype const* const equip =
            good->Category == GOOD_CATEGORY_SHIP ? nullptr : Archetype::g_EquipmentDB.Find(good->ArchID);
        static std::set<TradeGoodID> s_ReportedNameless;
        if (equip != nullptr && equip->IDsName == 0 && s_ReportedNameless.insert(good->ID).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [BaseGood] %s names MarketGood %s, whose equipment has no "
                    "ids_name; %s\n",
                    __FILE__, __LINE__, reader.GetFileName(), baseName, reader.GetValueString(0),
                    good->Category == GOOD_CATEGORY_COMMODITY ? "it is shown without a name"
                                                              : "the dealer does not list it");
        }
    }

    // Reads one MarketGood line into the market of base. A line with an unknown good, a line before
    // the base and a line with only default values are left out.
    void ReadMarketGoodLine(INIReader& reader, BaseData* base)
    {
        TradeGoodID goodID = NO_GOOD_ID;
        CGoodInfo const* info = GoodList::FindByNickname(reader.GetValueString(0));
        // Without a single good, LoadMarketData has logged the reason.
        if (base != nullptr && !GoodListGet()->GetList()->empty())
            CheckMarketGood(reader, *base, info);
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

        if (goodID == NO_GOOD_ID || base == nullptr)
            return;

        // A later line replaces an earlier one.
        base->SetMarketGood(goodID, valueMinInventory, valueMaxInventory, (TransactionType)valueType,
                            valuePriceMult, valueLevel, valueRep);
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
    reader.WarnUnknownNames();

    if (GoodListGet()->GetList()->empty())
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: %s: no goods are loaded; the goods lines of freelancer.ini must "
              "stand above the markets lines\n",
              __FILE__, __LINE__, fullPath);
    }

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("BaseGood"))
            continue;

        BaseData* current = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("base"))
            {
                char const* nickname = reader.GetValueString();
                UniverseBaseID baseID = Universe::GetBaseID(nickname);
                if (baseID == NO_BASE_ID)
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
