// The goods list: GoodDesc and CGoodDescList, CGoodInfo and GoodInfoList, and the Good2Arch /
// Arch2Good lookups.
//
// Also the good-item helpers (add / remove / find), TradeResponseInfo, the GoodList_* entry
// points, and the exported COwnerList<CargoDesc>, CMetaList<GoodDesc> and COwnerList<GoodDesc>
// instantiations. s_GoodInfoList is dynamically initialised: this file follows EquipDesc.cpp,
// Constants.cpp and Loadout.cpp in static-initialisation order.
//
// Retail: Common.dll, Common\GoodList.cpp.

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
    // ReadGoodBlock signals a duplicate nickname, missing hull or missing equipment here.
    // Load discards the rejected record before updating either index.
    // A missing addon alone leaves the rest of the package intact.
    bool s_GoodBlockRejected = false;

    // The longest nickname an error line quotes.
    constexpr size_t NICKNAME_CHARS = 0x80;

    // The factors of the price a "price" line gives the still-unset buy and sell prices: the
    // good buy and bad sell price get the low one, the bad buy and good sell price the high one.
    constexpr float LOW_PRICE_FACTOR = 0.95f;
    constexpr float HIGH_PRICE_FACTOR = 1.05f;

    // Copies an ini value for a later error line, cut to NICKNAME_CHARS - 1 characters.
    void CopyNickname(char* dest, char const* source)
    {
        strncpy(dest, source, NICKNAME_CHARS - 1);
        dest[NICKNAME_CHARS - 1] = '\0';
    }

    // One "addon" line of a [Good] block. A line that names no equipment is an error and adds
    // nothing.
    void ReadAddonLine(INIReader* reader, CGoodInfo* info, char const* goodNickname)
    {
        // Check the equipment first. Even the special "internal" hardpoint name goes
        // through StringAlloc for a valid addon.
        unsigned const addonArch = CreateID(reader->GetValueString(0));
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

        // value(3) into a 0x40-byte buffer, at most 0x3f chars.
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

        // A default EquipDesc is appended to the chosen list (AddonMid for "mid", AddonHigh
        // for "high", AddonLow otherwise) and then filled in place.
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

    // Gives the good the ids and, for attached equipment, the visual strings its block left
    // unset from its equipment archetype.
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
            // Armour that counts as attached ([Equipment] armor_is_attached) has no HP_child.
            if (equip->GetClassType() != Archetype::A_CLASS_ARMOR)
            {
                Archetype::CAttachedEquipmentArchetype* const attached = static_cast<Archetype::CAttachedEquipmentArchetype*>(equip);
                if (info->HPChild.Value[0] == '\0' && attached->HPChild.Value[0] != '\0')
                    info->HPChild = attached->HPChild;
            }
        }
    }
} // namespace

// ---------------------------------------------------------------------------
// GoodDesc / CGoodDescList. CGoodDescList is COwnerList<GoodDesc> plus its own copy members;
// the list operations are the CMetaList<T> / COwnerList<T> templates (MetaList.h).
// ---------------------------------------------------------------------------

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

// COwnerList<GoodDesc>() (m_UseHeap = 0), then m_UseHeap taken from other, then operator='s
// append loop.
// Retail: 0x0630e350
CGoodDescList::CGoodDescList(CGoodDescList const& other)
    : COwnerList<GoodDesc>()
{
    m_UseHeap = other.m_UseHeap;
    *this = other;
}

// Walks other forward and appends a default-constructed GoodDesc
// overwritten with each source element. This list is not cleared first, there is
// no self-assignment check, and m_UseHeap is left alone.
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

// The walk keeps the last element whose GoodID matches; with combinable it is combined into and
// 1 returned, otherwise a new GoodDesc is appended and 0 returned.
// Retail: 0x0630a9d0
COMMON_API int __cdecl AddGoodItem(unsigned int goodID, int count, float price, float param4,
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
    item->Field_0x0c = param4;
    list->Append(item);
    return 0;
}

// The walk keeps the last node whose GoodID matches; none -> -1. A count of REMOVE_WHOLE_STACK
// zeroes the element. A non-zero result returns 1; at zero the element and its node are removed and 0
// returned.
// Retail: 0x0630aab0
COMMON_API int __cdecl RemoveGoodItem(unsigned int goodID, int count, CGoodDescList* list)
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

// Returns the last node / GoodDesc with a matching GoodID.
// Retail: 0x0630a990
COMMON_API GoodDesc* __cdecl FindGoodItem(CGoodDescList* list, unsigned int goodID,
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

// ---------------------------------------------------------------------------
// TradeResponseInfo -- a network message.
// ---------------------------------------------------------------------------

// Retail: 0x0627c2b0
void TradeResponseInfo::Marshal(MarshalBuffer* buf) const
{
    buf->PutInt(Field_0x00);
    buf->PutInt(Field_0x04);
    buf->PutBool(Field_0x08);
    buf->PutGoodDescList(OfferedGoods);
    buf->PutGoodDescList(RequestedGoods);
}

// Retail: 0x0627c310
void TradeResponseInfo::Unmarshal(MarshalBuffer* buf)
{
    Field_0x00 = buf->GetInt();
    Field_0x04 = buf->GetInt();
    Field_0x08 = buf->GetBool();
    OfferedGoods = buf->GetGoodDescList();
    RequestedGoods = buf->GetGoodDescList();
}
// ---------------------------------------------------------------------------
// CGoodInfo / GoodList
// ---------------------------------------------------------------------------

// Variables local to this file.
namespace
{
    GoodInfoList s_GoodInfoList;
} // namespace

CGoodInfo::CGoodInfo()
    : CCommReferrable()
    , ID(CreateID(nullptr))
    , Category(GOOD_CATEGORY_UNKNOWN)
    , ArchID(0)
    , ShipArchID(0)
    , Price(0.0f)
    , GoodBuyPrice(0.0f)
    , BadBuyPrice(0.0f)
    , GoodSellPrice(0.0f)
    , BadSellPrice(0.0f)
    , JumpDist(50)
    , Combinable(false)
    , IDsName(0)
    , IDsInfo(0)
    , HullGoodID(0)
    , FreeAmmoArchID(0)
    , FreeAmmoCount(0)
{
    // The five strings get the string pool's shared empty string, not a literal.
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
    std::list<CGoodInfo*>::iterator it = m_Goods.begin();
    for (; it != m_Goods.end(); ++it)
        delete *it;
    m_Goods.clear();
    m_ByID.clear();
    m_ByArch.clear();
}

// Retail: 0x062711d0
CGoodInfo const* GoodInfoList::FindByID(unsigned id) const
{
    std::map<unsigned, CGoodInfo*>::const_iterator found = m_ByID.find(id);
    if (found == m_ByID.end())
        return nullptr;
    return found->second;
}

// Retail: 0x06271290
CGoodInfo const* GoodInfoList::FindByName(char const* name) const
{
    return FindByID(CreateID(name));
}

// Retail: 0x06271230
CGoodInfo const* GoodInfoList::FindByArchetype(unsigned archID) const
{
    std::map<unsigned, CGoodInfo*>::const_iterator found = m_ByArch.find(archID);
    if (found == m_ByArch.end())
        return nullptr;
    return found->second;
}

// Retail: 0x06271300
CGoodInfo const* GoodInfoList::FindByShipArch(unsigned archID) const
{
    // The first match in insertion order.
    std::list<CGoodInfo*>::const_iterator it = m_Goods.begin();
    for (; it != m_Goods.end(); ++it)
    {
        if ((*it)->ShipArchID == archID)
            return *it;
    }
    return nullptr;
}

// Retail: 0x06261260
std::list<CGoodInfo*> const* GoodInfoList::GetList() const
{
    return &m_Goods;
}

// A missing hull or required equipment rejects the good. A missing addon drops only that addon.
// Retail: 0x06270620
void GoodInfoList::ReadGoodBlock(INIReader* reader, CGoodInfo* info)
{
    s_GoodBlockRejected = false;

    // {name, category} pairs, walked with DACOM stricmp.
    struct CategoryName
    {
        char const* Name;
        unsigned Category;
    };
    static CategoryName const CATEGORIES[] = {
        {"Commodity", GOOD_CATEGORY_COMMODITY},
        {"Equipment", GOOD_CATEGORY_EQUIPMENT},
        {"ShipHull", GOOD_CATEGORY_SHIP_HULL},
        {"Ship", GOOD_CATEGORY_SHIP},
    };

    unsigned equipmentArch = 0;
    char nickname[NICKNAME_CHARS] = "";
    char equipmentName[NICKNAME_CHARS] = "";

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            // A nickname already in this list's id map ends the whole function at once -- the
            // rest of the block and the post-loop equipment fix-up are skipped.
            char const* const name = reader->GetValueString();
            unsigned const nicknameID = CreateNicknameID(name);
            std::map<unsigned, CGoodInfo*>::const_iterator found = m_ByID.find(nicknameID);
            if (found != m_ByID.end() && found->second != nullptr)
            {
                s_GoodBlockRejected = true;
                return;
            }
            info->ID = nicknameID;
            CopyNickname(nickname, name);
        }
        else if (reader->IsValue("equipment"))
        {
            char const* const name = reader->GetValueString();
            equipmentArch = CreateID(name);
            CopyNickname(equipmentName, name);
        }
        else if (reader->IsValue("free_ammo"))
        {
            info->FreeAmmoArchID = CreateID(reader->GetValueString(0));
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
            // No match: an error, and Category keeps its value.
            char const* const text = reader->GetValueString();
            bool found = false;
            for (unsigned index = 0; index < sizeof(CATEGORIES) / sizeof(CATEGORIES[0]); ++index)
            {
                if (CallDacomStricmp(text, CATEGORIES[index].Name) == 0)
                {
                    info->Category = CATEGORIES[index].Category;
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unknown value: category = %s",
                      __FILE__, __LINE__, reader->GetValueString());
            }
        }
        else if (reader->IsValue("ship"))
        {
            info->ShipArchID = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("price"))
        {
            // Each still-zero bound becomes the exact integer price times LOW_PRICE_FACTOR or
            // HIGH_PRICE_FACTOR, rounded once. The double product is exact for any
            // |price| < 2^29.
            int const whole = reader->GetValueInt(0);
            double const exact = whole;
            info->Price = (float)exact;
            if (info->GoodBuyPrice == 0.0f)
                info->GoodBuyPrice = (float)(LOW_PRICE_FACTOR * exact);
            if (info->BadBuyPrice == 0.0f)
                info->BadBuyPrice = (float)(HIGH_PRICE_FACTOR * exact);
            if (info->GoodSellPrice == 0.0f)
                info->GoodSellPrice = (float)(HIGH_PRICE_FACTOR * exact);
            if (info->BadSellPrice == 0.0f)
                info->BadSellPrice = (float)(exact * LOW_PRICE_FACTOR);
        }
        else if (reader->IsValue("good_buy_price"))
        {
            // The unrounded value times Price, rounded once (also the three below).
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
            // The lookup goes to the global good list's id map, so the hull good must come
            // earlier in the goods files. A ship package whose hull good does not exist is left
            // out of the list.
            unsigned const hullID = CreateID(reader->GetValueString());
            std::map<unsigned, CGoodInfo*>::const_iterator found = s_GoodInfoList.m_ByID.find(hullID);
            if (found == s_GoodInfoList.m_ByID.end())
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s: [Good] %s names hull %s, which is no earlier good; "
                      "the good is left out\n",
                      __FILE__, __LINE__, reader->GetFileName(), nickname,
                      reader->GetValueString());
                s_GoodBlockRejected = true;
                return;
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
            // The last fallback takes "msg_id_prefix" and ignores every other key.
            info->ReadCommINIData(*reader);
        }
    }

    // Commodity and Equipment goods take their arch from "equipment" and inherit ids and, for
    // attached equipment, the visual strings from the archetype. A good whose equipment line is
    // missing or names no equipment archetype is left out of the list.
    if (info->Category == GOOD_CATEGORY_COMMODITY || info->Category == GOOD_CATEGORY_EQUIPMENT)
    {
        info->ArchID = equipmentArch;
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(equipmentArch);
        if (equip == nullptr)
        {
            if (equipmentArch == 0)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s: [Good] %s has no equipment line; the good is left out\n",
                      __FILE__, __LINE__, reader->GetFileName(), nickname);
            }
            else
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s: [Good] %s names equipment %s, which does not exist; "
                      "the good is left out\n",
                      __FILE__, __LINE__, reader->GetFileName(), nickname, equipmentName);
            }
            s_GoodBlockRejected = true;
            return;
        }
        InheritFromEquipment(info, equip);
    }
    else
    {
        info->ArchID = 0;
    }

    if (info->ShopArchetype.Value[0] == '\0' && info->AttachmentArchetype.Value[0] != '\0')
        info->ShopArchetype = info->AttachmentArchetype;
}

// Append accepted goods in file order. The archetype index keeps the last good for each key.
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

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Good"))
        {
            CGoodInfo* info = new CGoodInfo();
            ReadGoodBlock(&reader, info);
            // A good whose ReadGoodBlock stopped at a duplicate nickname is dropped; the first
            // good with that nickname stays. The original kept it as a good with ID 0 in the list
            // and in m_ByID[0] / m_ByArch[0]. A good without its equipment is dropped too.
            if (s_GoodBlockRejected)
            {
                delete info;
                continue;
            }
            // Unconditional.
            m_Goods.push_back(info);
            if (info->ID != 0 && info->ArchID != 0 && info->ID != info->ArchID)
            {
                IDString name;
                name.ID = info->ID;
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Good (%s) nickname different from equipment",
                      __FILE__, __LINE__, name.GetLogString());
            }
            // No zero-key test: a later good with the same key overwrites the earlier one.
            m_ByID[info->ID] = info;
            m_ByArch[info->ArchID] = info;
        }
        else if (reader.IsHeader("GoodType"))
        {
            // The argument is the relative path passed in, not the reader's name.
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
CGoodInfo const* __cdecl GoodList::FindByID(unsigned id)
{
    return s_GoodInfoList.FindByID(id);
}

// Retail: 0x062714f0
CGoodInfo const* __cdecl GoodList::FindByNickname(char const* name)
{
    return s_GoodInfoList.FindByName(name);
}

// Retail: 0x06271550
CGoodInfo const* __cdecl GoodList::FindByArchetype(unsigned archID)
{
    return s_GoodInfoList.FindByArchetype(archID);
}

unsigned int __cdecl Good2Arch(unsigned int goodID)
{
    CGoodInfo const* info = s_GoodInfoList.FindByID(goodID);
    if (info == nullptr)
        return 0;
    return info->ArchID;
}

unsigned int __cdecl Arch2Good(unsigned int archID)
{
    CGoodInfo const* info = s_GoodInfoList.FindByArchetype(archID);
    if (info == nullptr)
        return 0;
    return info->ID;
}

bool __cdecl ArchIsCombinable(unsigned int archID)
{
    CGoodInfo const* info = s_GoodInfoList.FindByArchetype(archID);
    if (info == nullptr)
        return false;
    return info->Combinable;
}

// ===========================================================================
// COwnerList<pub::SpaceObj::CargoDesc> -- template defined in src/include/Pub.h. This explicit
// instantiation makes Common.dll emit and export its members: the two constructors, the
// destructor, operator= and Free. Server.dll and freelancer.exe carry the same instantiation.
// ===========================================================================
// Member-level export (Pub.h); the vtable is not exported.
OWNERLIST_CARGODESC_EXPORTS

// CMetaList<GoodDesc> and COwnerList<GoodDesc>: Common.dll exports every member of both.
// The importing declarations are in GoodList.h.
template class COMMON_API CMetaList<GoodDesc>;
template class COMMON_API COwnerList<GoodDesc>;
