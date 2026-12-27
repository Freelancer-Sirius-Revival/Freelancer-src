// The goods of the goods files and the lists of goods in a trade.
//
// Retail: Common.dll, Common\GoodList.cpp.

#pragma once

#include "Exports.h"
#include "Archetype.h"
#include "MetaList.h"
#include "Watchable.h"
#include "MarshalBuffer.h"
#include "EquipDesc.h"

#include <list>
#include <map>
#include <vector>

class INIReader;
struct CGoodDescList;

// One good of a trade.
struct COMMON_API GoodDesc
{
    GoodDesc() : GoodID(NO_GOOD_ID), Count(-1), Price(1.0f), UnusedValue(1.0f) {}

    static void* operator new(size_t size);
    static void operator delete(void* ptr);

    TradeGoodID GoodID;
    int Count;
    float Price;
    // Sent, but nothing reads it.
    float UnusedValue;
};

// The list deletes its elements with GoodDesc's operator delete.
template <>
inline void OwnerListDeleteData<GoodDesc>(GoodDesc* data)
{
    delete data;
}

// Exported by Common.dll (GoodList.cpp).
#ifndef COMMON_EXPORTS
extern template class COMMON_API CMetaList<GoodDesc>;
extern template class COMMON_API COwnerList<GoodDesc>;
#endif

struct COMMON_API CGoodDescList : public COwnerList<GoodDesc>  // retail: GoodDescList
{
    CGoodDescList();

    CGoodDescList(CGoodDescList const& other);

    // Appends copies of the elements of other. It does not clear the list first.
    CGoodDescList const& operator=(CGoodDescList const& other);
};

// Adds a good. If combinable is set and the list has the good, only its count grows and the result
// is 1, otherwise 0. unusedValue goes into GoodDesc::UnusedValue.
// retail: add_good_item
COMMON_API int __cdecl AddGoodItem(TradeGoodID goodID, int count, float price, float unusedValue,
                                     bool combinable, CGoodDescList* list);
// Takes count items away, or all of them for a count of -1. Returns -1 if the list does not have
// the good, 1 if some are left and 0 if the entry was removed.
// retail: remove_good_item
COMMON_API int __cdecl RemoveGoodItem(TradeGoodID goodID, int count, CGoodDescList* list);

// The last entry of the good, or null. outNode can be null.
// retail: find_good_item
COMMON_API GoodDesc* __cdecl FindGoodItem(CGoodDescList const* list, TradeGoodID goodID,
                                            MetaNode<GoodDesc>** outNode);

// The two sides of a trade, sent over the network. The Unused members are sent, but nothing reads
// them.
class COMMON_API TradeResponseInfo
{
public:
    TradeResponseInfo() : UnusedInt1(0), UnusedFlag(false) {}
    TradeResponseInfo(TradeResponseInfo const& other) = default;
    ~TradeResponseInfo() { Destroy(); }

    TradeResponseInfo& operator=(TradeResponseInfo const& other)
    {
        Destroy();
        UnusedInt1 = other.UnusedInt1;
        UnusedInt2 = other.UnusedInt2;
        UnusedFlag = other.UnusedFlag;
        OfferedGoods = other.OfferedGoods;
        RequestedGoods = other.RequestedGoods;
        return *this;
    }

    // Keeps the goods.
    void Clear()  // retail: clear
    {
        UnusedInt1 = 0;
        UnusedFlag = false;
    }

    void Destroy()  // retail: destroy
    {
        OfferedGoods.Free();
        RequestedGoods.Free();
        Clear();
    }

    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal

    int UnusedInt1;
    int UnusedInt2;                 // not set by the constructor
    bool UnusedFlag;
    CGoodDescList OfferedGoods;
    CGoodDescList RequestedGoods;
};

enum GoodCategory
{
    GOOD_CATEGORY_COMMODITY = 0,
    GOOD_CATEGORY_EQUIPMENT = 1,
    GOOD_CATEGORY_SHIP_HULL = 2,
    GOOD_CATEGORY_SHIP = 3,
    GOOD_CATEGORY_UNKNOWN = 0xFFFFFFFF,
};

// One [Good] section. CCommReferrable reads its msg_id_prefix key.
struct COMMON_API CGoodInfo : public CCommReferrable  // retail: GoodInfo
{
    CGoodInfo();
    ~CGoodInfo();

    // retail: has_visual_attachment
    bool HasVisualAttachment() const { return AttachmentArchetype.Value[0] != '\0'; }

    TradeGoodID ID;
    unsigned Category;              // GoodCategory
    GameArchetypeID ArchID;         // the equipment or the hull
    GameArchetypeID ShipArchID;
    float Price;
    float GoodBuyPrice;
    float BadBuyPrice;
    float GoodSellPrice;
    float BadSellPrice;
    int JumpDist;
    bool Combinable;
    CacheString ShopArchetype;
    CacheString ItemIcon;
    CacheString MaterialLibrary;
    CacheString HPChild;
    CacheString AttachmentArchetype;
    int IDsName;
    int IDsInfo;
    TradeGoodID HullGoodID;
    // The "addon" lines by their fourth value: none, "mid" or "high".
    std::vector<EquipDesc> AddonLow;
    std::vector<EquipDesc> AddonMid;
    std::vector<EquipDesc> AddonHigh;
    GameArchetypeID FreeAmmoArchID;
    int FreeAmmoCount;
};

// The goods in the order of the files. The list owns them.
class COMMON_API GoodInfoList
{
public:
    GoodInfoList();
    ~GoodInfoList();

    void Load(char const* relPath);  // retail: load
    void Destroy();  // retail: destroy

    CGoodInfo const* FindByID(TradeGoodID id) const;  // retail: find_by_id
    CGoodInfo const* FindByName(char const* name) const;  // retail: find_by_name
    CGoodInfo const* FindByArchetype(GameArchetypeID archID) const;  // retail: find_by_archetype
    CGoodInfo const* FindByShipArch(GameArchetypeID archID) const;  // retail: find_by_ship_arch

    // In the order of the files.
    std::list<CGoodInfo*> const* GetList() const;  // retail: get_list

private:
    // False for a good that must not enter the list: a duplicate, or one without its hull or its
    // equipment.
    bool ReadGoodBlock(INIReader* reader, CGoodInfo* info);  // retail: read_Good_block

    std::list<CGoodInfo*> m_Goods;
    std::map<TradeGoodID, CGoodInfo*> m_ByID;
    std::map<GameArchetypeID, CGoodInfo*> m_ByArch;
};

COMMON_API void __cdecl GoodListLoad(char const* relPath);  // retail: GoodList_load
COMMON_API void __cdecl GoodListDestroy();  // retail: GoodList_destroy
COMMON_API GoodInfoList* __cdecl GoodListGet();  // retail: GoodList_get

namespace GoodList
{
    COMMON_API CGoodInfo const* __cdecl FindByID(TradeGoodID id);  // retail: find_by_id
    // retail: find_by_nickname
    COMMON_API CGoodInfo const* __cdecl FindByNickname(char const* name);
    // retail: find_by_archetype
    COMMON_API CGoodInfo const* __cdecl FindByArchetype(GameArchetypeID archID);
}

COMMON_API GameArchetypeID __cdecl Good2Arch(TradeGoodID goodID);
COMMON_API TradeGoodID __cdecl Arch2Good(GameArchetypeID archID);
COMMON_API bool __cdecl ArchIsCombinable(GameArchetypeID archID);  // retail: arch_is_combinable
