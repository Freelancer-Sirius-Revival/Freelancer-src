// The goods list, the goods of a trade and the lookups between goods and archetypes.
//
// s_GoodInfoList is a static object. This file is initialised after EquipDesc.cpp, Constants.cpp
// and Loadout.cpp.
//
// Retail: Common.dll, Common\GoodList.cpp.

#include "ArchetypeInternal.h"
#include "Common/EquipmentArchetype.h"
#include "Common/GoodList.h"
#include "GoodsInternal.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <vector>

using CmnGoods::PATH_CHARS;

// Helpers local to this file.
namespace
{
    // The longest nickname in a log line.
    constexpr size_t NICKNAME_CHARS = 0x80;

    // For the prices that a [Good] does not give. The good buy and the bad sell price are low, the
    // other two high.
    constexpr float LOW_PRICE_FACTOR = 0.95f;
    constexpr float HIGH_PRICE_FACTOR = 1.05f;

    void CopyNickname(char* dest, char const* source)
    {
        strncpy(dest, source, NICKNAME_CHARS - 1);
        dest[NICKNAME_CHARS - 1] = '\0';
    }

    // An addon that is no equipment is left out.
    void ReadAddonLine(INIReader* reader, CGoodInfo* info, char const* goodNickname)
    {
        GameArchetypeID const addonArch = (GameArchetypeID)CreateID(reader->GetValueString(0));
        if (Archetype::g_EquipmentDB.Find(addonArch) == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Good] %s names addon %s, which is no equipment; "
                  "the addon is left out\n",
                  __FILE__, __LINE__, reader->GetFileName(), goodNickname,
                  reader->GetValueString(0));
            return;
        }
        CacheString hp;
        hp.Value = StringAlloc(reader->GetValueString(1), false);
        int count = reader->GetValueInt(2);
        if (count <= 0)
            count = 1;

        char slot[0x40];
        slot[0] = '\0';
        if (!reader->IsValueEmpty(3))
        {
            char const* const slotText = reader->GetValueString(3);
            if (slotText != nullptr)
            {
                size_t length = strlen(slotText);
                if (length >= sizeof(slot))
                    length = sizeof(slot) - 1;
                memcpy(slot, slotText, length);
                slot[length] = '\0';
            }
        }

        std::vector<EquipDesc>* target = &info->AddonLow;
        if (CallDacomStricmp(slot, "mid") == 0)
            target = &info->AddonMid;
        else if (CallDacomStricmp(slot, "high") == 0)
            target = &info->AddonHigh;
        target->push_back(EquipDesc());
        EquipDesc& addon = target->back();
        addon.SetArchID(addonArch);
        addon.SetCount(count);
        addon.SetStatus(1.0f);
        addon.SetEquipped(true);
        if (CallDacomStricmp(hp.Value, "internal") == 0)
            addon.MakeInternal();
        else
            addon.SetHardpoint(hp);
    }

    // The good takes the ids and strings that it lacks from its equipment.
    void InheritFromEquipment(CGoodInfo* info, Archetype::CEquipmentArchetype* equip)
    {
        if (info->IDsName == 0)
            info->IDsName = equip->IDsName;
        if (info->IDsInfo == 0)
            info->IDsInfo = equip->IDsInfo;
        if (equip->IsAttached())
        {
            if (info->AttachmentArchetype.Value[0] == '\0' && equip->DAArchetype.Value[0] != '\0')
                info->AttachmentArchetype = equip->DAArchetype;
            // Attached armor has no HPChild.
            if (equip->GetClassType() != Archetype::A_CLASS_ARMOR)
            {
                Archetype::CAttachedEquipmentArchetype* const attached = static_cast<Archetype::CAttachedEquipmentArchetype*>(equip);
                if (info->HPChild.Value[0] == '\0' && attached->HPChild.Value[0] != '\0')
                    info->HPChild = attached->HPChild;
            }
        }
    }
} // namespace

// Retail: 0x062fd560
void* GoodDesc::operator new(size_t size)
{
    return malloc(size);
}

// Retail: 0x062fd570
void GoodDesc::operator delete(void* ptr)
{
    free(ptr);
}

// Retail: 0x0627be30
CGoodDescList::CGoodDescList()
    : COwnerList<GoodDesc>()
{
}

// Retail: 0x0630e350
CGoodDescList::CGoodDescList(CGoodDescList const& other)
    : COwnerList<GoodDesc>()
{
    m_UseHeap = other.m_UseHeap;
    *this = other;
}

// Retail: 0x0630e450
CGoodDescList const& CGoodDescList::operator=(CGoodDescList const& other)
{
    MetaNode<GoodDesc>* node = nullptr;
    while (other.Traverse(node, true))
    {
        GoodDesc* copy = new GoodDesc;
        *copy = *node->Data;
        Append(copy);
    }
    return *this;
}

// Retail: 0x0630a9d0
COMMON_API int __cdecl AddGoodItem(TradeGoodID goodID, int count, float price, float unusedValue,
                                     bool combinable, CGoodDescList* list)
{
    GoodDesc* found = nullptr;
    MetaNode<GoodDesc>* node = nullptr;
    while (list->Traverse(node, true))
    {
        if (node->Data->GoodID == goodID)
            found = node->Data;
    }

    if (found != nullptr && combinable == true)
    {
        found->Count += count;
        return 1;
    }

    GoodDesc* item = new GoodDesc;
    item->GoodID = goodID;
    item->Count = count;
    item->Price = price;
    item->UnusedValue = unusedValue;
    list->Append(item);
    return 0;
}

// Retail: 0x0630aab0
COMMON_API int __cdecl RemoveGoodItem(TradeGoodID goodID, int count, CGoodDescList* list)
{
    GoodDesc* found = nullptr;
    MetaNode<GoodDesc>* foundNode = nullptr;
    MetaNode<GoodDesc>* node = nullptr;
    while (list->Traverse(node, true))
    {
        if (node->Data->GoodID == goodID)
        {
            found = node->Data;
            foundNode = node;
        }
    }
    if (found == nullptr)
        return -1;

    if (count == REMOVE_WHOLE_STACK)
        found->Count = 0;
    else
        found->Count -= count;

    if (found->Count != 0)
        return 1;

    delete foundNode->Data;
    foundNode->Data = nullptr;
    list->Remove(foundNode);
    return 0;
}

// Retail: 0x0630a990
COMMON_API GoodDesc* __cdecl FindGoodItem(CGoodDescList const* list, TradeGoodID goodID,
                                            MetaNode<GoodDesc>** outNode)
{
    MetaNode<GoodDesc>* found = nullptr;
    GoodDesc* result = nullptr;
    MetaNode<GoodDesc>* node = nullptr;
    while (list->Traverse(node, true))
    {
        if (node->Data->GoodID == goodID)
        {
            result = node->Data;
            found = node;
        }
    }
    if (outNode != nullptr)
        *outNode = found;
    return result;
}

// Retail: 0x0627c2b0
void TradeResponseInfo::Marshal(MarshalBuffer* buf) const
{
    buf->PutInt(UnusedInt1);
    buf->PutInt(UnusedInt2);
    buf->PutBool(UnusedFlag);
    buf->PutGoodDescList(OfferedGoods);
    buf->PutGoodDescList(RequestedGoods);
}

// Retail: 0x0627c310
void TradeResponseInfo::Unmarshal(MarshalBuffer* buf)
{
    UnusedInt1 = buf->GetInt();
    UnusedInt2 = buf->GetInt();
    UnusedFlag = buf->GetBool();
    OfferedGoods = buf->GetGoodDescList();
    RequestedGoods = buf->GetGoodDescList();
}

// Variables local to this file.
namespace
{
    GoodInfoList s_GoodInfoList;
} // namespace

CGoodInfo::CGoodInfo()
    : CCommReferrable()
    , ID((TradeGoodID)CreateID(nullptr))
    , Category(GOOD_CATEGORY_UNKNOWN)
    , ArchID(NO_ARCHETYPE_ID)
    , ShipArchID(NO_ARCHETYPE_ID)
    , Price(0.0f)
    , GoodBuyPrice(0.0f)
    , BadBuyPrice(0.0f)
    , GoodSellPrice(0.0f)
    , BadSellPrice(0.0f)
    , JumpDist(50)
    , Combinable(false)
    , IDsName(0)
    , IDsInfo(0)
    , HullGoodID(NO_GOOD_ID)
    , FreeAmmoArchID(NO_ARCHETYPE_ID)
    , FreeAmmoCount(0)
{
    ShopArchetype.Clear();
    ItemIcon.Clear();
    MaterialLibrary.Clear();
    HPChild.Clear();
    AttachmentArchetype.Clear();
}

CGoodInfo::~CGoodInfo()
{
}

// Retail: 0x06270250
GoodInfoList::GoodInfoList()
{
}

// Retail: 0x06270360
GoodInfoList::~GoodInfoList()
{
    Destroy();
}

// Retail: 0x062704a0
void GoodInfoList::Destroy()
{
    for (CGoodInfo* good : m_Goods)
        delete good;
    m_Goods.clear();
    m_ByID.clear();
    m_ByArch.clear();
}

// Retail: 0x062711d0
CGoodInfo const* GoodInfoList::FindByID(TradeGoodID id) const
{
    std::map<TradeGoodID, CGoodInfo*>::const_iterator found = m_ByID.find(id);
    if (found == m_ByID.end())
        return nullptr;
    return found->second;
}

// Retail: 0x06271290
CGoodInfo const* GoodInfoList::FindByName(char const* name) const
{
    return FindByID((TradeGoodID)CreateID(name));
}

// Retail: 0x06271230
CGoodInfo const* GoodInfoList::FindByArchetype(GameArchetypeID archID) const
{
    std::map<GameArchetypeID, CGoodInfo*>::const_iterator found = m_ByArch.find(archID);
    if (found == m_ByArch.end())
        return nullptr;
    return found->second;
}

// Retail: 0x06271300
CGoodInfo const* GoodInfoList::FindByShipArch(GameArchetypeID archID) const
{
    // The first good in the order of the files.
    for (CGoodInfo const* good : m_Goods)
    {
        if (good->ShipArchID == archID)
            return good;
    }
    return nullptr;
}

// Retail: 0x06261260
std::list<CGoodInfo*> const* GoodInfoList::GetList() const
{
    return &m_Goods;
}

// Helpers local to this file.
namespace
{
    // Sets Price, and the four buy and sell prices that are still 0.
    void SetPrice(CGoodInfo& info, int price)
    {
        double const exact = price;
        info.Price = (float)exact;
        if (info.GoodBuyPrice == 0.0f)
            info.GoodBuyPrice = (float)(LOW_PRICE_FACTOR * exact);
        if (info.BadBuyPrice == 0.0f)
            info.BadBuyPrice = (float)(HIGH_PRICE_FACTOR * exact);
        if (info.GoodSellPrice == 0.0f)
            info.GoodSellPrice = (float)(HIGH_PRICE_FACTOR * exact);
        if (info.BadSellPrice == 0.0f)
            info.BadSellPrice = (float)(exact * LOW_PRICE_FACTOR);
    }

    // Connects a good with its equipment. false and an error line without one.
    bool SetEquipment(INIReader const& reader, CGoodInfo& info, GameArchetypeID equipmentArch,
                      char const* nickname, char const* equipmentName)
    {
        info.ArchID = equipmentArch;
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(equipmentArch);
        if (equip != nullptr)
        {
            InheritFromEquipment(&info, equip);
            return true;
        }
        if (equipmentArch == NO_ARCHETYPE_ID)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Good] %s has no equipment line; the good is left out\n",
                  __FILE__, __LINE__, reader.GetFileName(), nickname);
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Good] %s names equipment %s, which does not exist; "
                  "the good is left out\n",
                  __FILE__, __LINE__, reader.GetFileName(), nickname, equipmentName);
        }
        return false;
    }
} // namespace

// Retail: 0x06270620
bool GoodInfoList::ReadGoodBlock(INIReader* reader, CGoodInfo* info)
{
    static Archetype::NamedValue const CATEGORIES[] = {
        {"Commodity", GOOD_CATEGORY_COMMODITY},
        {"Equipment", GOOD_CATEGORY_EQUIPMENT},
        {"ShipHull", GOOD_CATEGORY_SHIP_HULL},
        {"Ship", GOOD_CATEGORY_SHIP},
    };

    GameArchetypeID equipmentArch = NO_ARCHETYPE_ID;
    char nickname[NICKNAME_CHARS] = "";
    char equipmentName[NICKNAME_CHARS] = "";

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            char const* const name = reader->GetValueString();
            TradeGoodID const nicknameID = (TradeGoodID)CreateNicknameID(name);
            std::map<TradeGoodID, CGoodInfo*>::const_iterator found = m_ByID.find(nicknameID);
            if (found != m_ByID.end() && found->second != nullptr)
                return false;
            info->ID = nicknameID;
            CopyNickname(nickname, name);
        }
        else if (reader->IsValue("equipment"))
        {
            char const* const name = reader->GetValueString();
            equipmentArch = (GameArchetypeID)CreateID(name);
            CopyNickname(equipmentName, name);
        }
        else if (reader->IsValue("free_ammo"))
        {
            info->FreeAmmoArchID = (GameArchetypeID)CreateID(reader->GetValueString(0));
            info->FreeAmmoCount = reader->GetValueInt(1);
        }
        else if (reader->IsValue("ids_name") || reader->IsValue("name"))
        {
            info->IDsName = reader->GetValueInt(0);
        }
        else if (reader->IsValue("ids_info") || reader->IsValue("info_desc"))
        {
            info->IDsInfo = reader->GetValueInt(0);
        }
        else if (reader->IsValue("category"))
        {
            // An unknown category leaves the value as it is.
            Archetype::NamedValue const* const category =
                Archetype::FindNamedValue(CATEGORIES, reader->GetValueString());
            if (category != nullptr)
            {
                info->Category = category->Value;
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unknown value: category = %s",
                      __FILE__, __LINE__, reader->GetValueString());
            }
        }
        else if (reader->IsValue("ship"))
        {
            info->ShipArchID = (GameArchetypeID)CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("price"))
        {
            SetPrice(*info, reader->GetValueInt(0));
        }
        else if (reader->IsValue("good_buy_price"))
        {
            // A factor of Price, so the "price" key must come first.
            info->GoodBuyPrice = (float)(reader->ValueNum(0) * info->Price);
        }
        else if (reader->IsValue("bad_buy_price"))
        {
            info->BadBuyPrice = (float)(reader->ValueNum(0) * info->Price);
        }
        else if (reader->IsValue("good_sell_price"))
        {
            info->GoodSellPrice = (float)(reader->ValueNum(0) * info->Price);
        }
        else if (reader->IsValue("bad_sell_price"))
        {
            info->BadSellPrice = (float)(reader->ValueNum(0) * info->Price);
        }
        else if (reader->IsValue("jump_dist"))
        {
            info->JumpDist = reader->GetValueInt(0);
        }
        else if (reader->IsValue("shop_archetype"))
        {
            info->ShopArchetype.Value = StringAlloc(reader->GetValueString(), true);
        }
        else if (reader->IsValue("material_library"))
        {
            info->MaterialLibrary.Value = StringAlloc(reader->GetValueString(), true);
        }
        else if (reader->IsValue("item_icon"))
        {
            info->ItemIcon.Value = StringAlloc(reader->GetValueString(), true);
        }
        else if (reader->IsValue("HP_child"))
        {
            info->HPChild.Value = StringAlloc(reader->GetValueString(), false);
        }
        else if (reader->IsValue("attachment_archetype"))
        {
            info->AttachmentArchetype.Value = StringAlloc(reader->GetValueString(), true);
        }
        else if (reader->IsValue("hull"))
        {
            // The hull must be an earlier good.
            TradeGoodID const hullID = (TradeGoodID)CreateID(reader->GetValueString());
            std::map<TradeGoodID, CGoodInfo*>::const_iterator found = m_ByID.find(hullID);
            if (found == m_ByID.end())
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s: [Good] %s names hull %s, which is no earlier good; "
                      "the good is left out\n",
                      __FILE__, __LINE__, reader->GetFileName(), nickname,
                      reader->GetValueString());
                return false;
            }
            info->HullGoodID = found->second->ID;
        }
        else if (reader->IsValue("addon"))
        {
            ReadAddonLine(reader, info, nickname);
        }
        else if (reader->IsValue("combinable"))
        {
            info->Combinable = reader->GetValueBool(0);
        }
        else
        {
            // Reads msg_id_prefix.
            info->ReadCommINIData(*reader);
        }
    }

    // A commodity or equipment good needs its equipment.
    if (info->Category == GOOD_CATEGORY_COMMODITY || info->Category == GOOD_CATEGORY_EQUIPMENT)
    {
        if (!SetEquipment(*reader, *info, equipmentArch, nickname, equipmentName))
            return false;
    }
    else
    {
        info->ArchID = NO_ARCHETYPE_ID;
    }

    if (info->ShopArchetype.Value[0] == '\0' && info->AttachmentArchetype.Value[0] != '\0')
        info->ShopArchetype = info->AttachmentArchetype;
    return true;
}

// FindByArchetype gives the last good with an archetype.
// Retail: 0x06270e50
void GoodInfoList::Load(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open goods file %s\n", __FILE__, __LINE__, fullPath);
        return;
    }
    reader.WarnUnknownNames();

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Good"))
        {
            CGoodInfo* info = new CGoodInfo();
            if (!ReadGoodBlock(&reader, info))
            {
                delete info;
                continue;
            }
            m_Goods.push_back(info);
            if (info->ID != NO_GOOD_ID && info->ArchID != NO_ARCHETYPE_ID &&
                (unsigned int)info->ID != (unsigned int)info->ArchID)
            {
                IDString name;
                name.ID = (unsigned int)info->ID;
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Good (%s) nickname different from equipment",
                      __FILE__, __LINE__, name.GetLogString());
            }
            m_ByID[info->ID] = info;
            m_ByArch[info->ArchID] = info;
        }
        else if (reader.IsHeader("GoodType"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [GoodType] is obsolete in ini file %s\n",
                  __FILE__, __LINE__, relPath);
        }
    }
    reader.Close();
}

void __cdecl GoodListLoad(char const* relPath)
{
    s_GoodInfoList.Load(relPath);
}

void __cdecl GoodListDestroy()
{
    s_GoodInfoList.Destroy();
}

GoodInfoList* __cdecl GoodListGet()
{
    return &s_GoodInfoList;
}

// Retail: 0x06271490
CGoodInfo const* __cdecl GoodList::FindByID(TradeGoodID id)
{
    return s_GoodInfoList.FindByID(id);
}

// Retail: 0x062714f0
CGoodInfo const* __cdecl GoodList::FindByNickname(char const* name)
{
    return s_GoodInfoList.FindByName(name);
}

// Retail: 0x06271550
CGoodInfo const* __cdecl GoodList::FindByArchetype(GameArchetypeID archID)
{
    return s_GoodInfoList.FindByArchetype(archID);
}

GameArchetypeID __cdecl Good2Arch(TradeGoodID goodID)
{
    CGoodInfo const* info = s_GoodInfoList.FindByID(goodID);
    if (info == nullptr)
        return NO_ARCHETYPE_ID;
    return info->ArchID;
}

TradeGoodID __cdecl Arch2Good(GameArchetypeID archID)
{
    CGoodInfo const* info = s_GoodInfoList.FindByArchetype(archID);
    if (info == nullptr)
        return NO_GOOD_ID;
    return info->ID;
}

bool __cdecl ArchIsCombinable(GameArchetypeID archID)
{
    CGoodInfo const* info = s_GoodInfoList.FindByArchetype(archID);
    if (info == nullptr)
        return false;
    return info->Combinable;
}

// COwnerList<CargoDesc> of Pub.h, exported for the other modules.
OWNERLIST_CARGODESC_EXPORTS

// For the other modules, see GoodList.h.
template class COMMON_API CMetaList<GoodDesc>;
template class COMMON_API COwnerList<GoodDesc>;
