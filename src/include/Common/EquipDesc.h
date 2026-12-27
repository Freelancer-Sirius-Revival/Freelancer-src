// EquipDesc, one piece of equipment or cargo of an object, and its lists.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "Archetype.h"
#include "WeightedVector.h"

#include <cstdlib>
#include <list>
#include <vector>

class INIReader;
class EquipDescList;

// The count that removes a whole stack.
constexpr int REMOVE_WHOLE_STACK = -1;

// One piece of equipment or cargo. Internal equipment and cargo have the hardpoint "BAY".
struct COMMON_API EquipDesc
{
    EquipDesc();
    static const CacheString CARGO_BAY_HP_NAME;

    bool operator==(const EquipDesc& other) const { return ID == other.ID; }
    bool operator!=(const EquipDesc& other) const { return ID != other.ID; }
    bool operator<(const EquipDesc& other) const { return ID < other.ID; }
    bool operator>(const EquipDesc& other) const { return ID > other.ID; }

    unsigned short GetID() const;  // retail: get_id
    const CacheString& GetHardpoint() const;  // retail: get_hardpoint
    GameArchetypeID GetArchID() const;  // retail: get_arch_id
    bool IsEquipped() const;  // retail: is_equipped
    int GetCount() const;  // retail: get_count
    void SetTemporary(bool on);  // retail: set_temporary
    int GetOwner() const;  // retail: get_owner
    void SetOwner(int newOwner);  // retail: set_owner
    void SetID(unsigned short newID);  // retail: set_id
    void SetArchID(GameArchetypeID arch);  // retail: set_arch_id
    void SetCount(int newCount);  // retail: set_count
    void SetHardpoint(const CacheString& hp);  // retail: set_hardpoint
    void SetEquipped(bool on);  // retail: set_equipped
    float GetStatus() const;  // retail: get_status
    void SetStatus(float healthValue);  // retail: set_status
    void MakeInternal();  // retail: make_internal
    bool IsInternal() const;  // retail: is_internal
    bool GetTemporary() const;  // retail: get_temporary
    // The volume of the items in the bay. Equipment on a hardpoint takes no space, unless [Cargo]
    // external_equipment_uses_hold is set.
    double GetCargoSpaceOccupied() const;  // retail: get_cargo_space_occupied

    // True if archetype, mission flag, owner and hardpoint are the same.
    bool IsSameStack(const EquipDesc& other) const;
    // Adds count and health of added.
    void AddToStack(const EquipDesc& added);

    // The selection mark of the client's trade screens.
    bool Selected;
    unsigned short ID;
    GameArchetypeID ArchID;
    CacheString Hardpoint;
    bool Equipped;
    float Health;                   // 0 to 1
    int Count;
    bool Mission;
    unsigned Owner;
};

// Exported by Common.dll (EquipDesc.cpp). This must come before the first use of the class.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<EquipDesc>;
#endif
// Exported by Common.dll (EquipDesc.cpp). This must come before the first use of the class.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<EquipDesc>;
#endif

// The equipment and cargo of an object in the order in which they are created, sent and saved.
// Adding an item can move the others in memory.
struct COMMON_API EquipDescVector
{
    EquipDescVector() = default;
    explicit EquipDescVector(const EquipDescList& other);

    void Append(const EquipDescVector& other);  // retail: append

    // With combinable an item of the same stack takes desc in, and the result is 1. Otherwise desc
    // is appended and the result is 0.
    int AddEquipmentItem(const EquipDesc& desc, bool combinable);  // retail: add_equipment_item

    // The first item with this archetype after prev, or the first one if prev is null. Null if
    // there is none.
    // retail: traverse_equipment_type
    EquipDesc* TraverseEquipmentType(GameArchetypeID type, const EquipDesc* prev);

    std::vector<EquipDesc>::iterator begin() { return m_Items.begin(); }
    std::vector<EquipDesc>::const_iterator begin() const { return m_Items.begin(); }
    std::vector<EquipDesc>::iterator end() { return m_Items.end(); }
    std::vector<EquipDesc>::const_iterator end() const { return m_Items.end(); }
    std::size_t Count() const { return m_Items.size(); }
    EquipDesc& Back() { return m_Items.back(); }
    void Add(const EquipDesc& desc) { m_Items.push_back(desc); }
    void Reserve(std::size_t count) { m_Items.reserve(count); }
    void Clear() { m_Items.clear(); }

private:
    std::vector<EquipDesc> m_Items;
};

// The same as a list. Items never move in memory: the trade screens of the client keep pointers to
// them while the list changes.
class COMMON_API EquipDescList
{
public:
    EquipDescList();
    ~EquipDescList();

    // As in EquipDescVector. desc keeps its id.
    int AddEquipmentItem(const EquipDesc& desc, bool combinable);  // retail: add_equipment_item

    EquipDesc* FindEquipmentItem(unsigned short id);  // retail: find_equipment_item
    const EquipDesc* FindEquipmentItem(unsigned short id) const;  // retail: find_equipment_item

    // Compares the pointers of the hardpoint names.
    EquipDesc* FindEquipmentItem(const CacheString& hp);  // retail: find_equipment_item
    const EquipDesc* FindEquipmentItem(const CacheString& hp) const;  // retail: find_equipment_item

    // retail: traverse_equipment_type
    EquipDesc* TraverseEquipmentType(GameArchetypeID type, const EquipDesc* prev);
    // retail: traverse_equipment_type
    const EquipDesc* TraverseEquipmentType(GameArchetypeID type, const EquipDesc* prev) const;

    // An item without the mission flag. For an archetype that stacks: the first one with at least
    // needCount units. For others: an item that is not mounted, with the smallest targetHealth -
    // Health.
    // retail: find_matching_cargo
    const EquipDesc* FindMatchingCargo(GameArchetypeID type, int needCount, float targetHealth) const;

    // REMOVE_WHOLE_STACK removes the item. A part of a stack leaves the rest with full health.
    // Returns -1 if there is no such item, 0 if it is gone and 1 if some are left.
    int RemoveEquipmentItem(unsigned short id, int countToRemove);  // retail: remove_equipment_item

    float GetCargoSpaceOccupied() const;  // retail: get_cargo_space_occupied

    void Append(const EquipDescList& other);  // retail: append

    explicit EquipDescList(const EquipDescVector& other);

    std::list<EquipDesc>::iterator begin() { return m_Items.begin(); }
    std::list<EquipDesc>::const_iterator begin() const { return m_Items.begin(); }
    std::list<EquipDesc>::iterator end() { return m_Items.end(); }
    std::list<EquipDesc>::const_iterator end() const { return m_Items.end(); }
    const std::list<EquipDesc>& GetItems() const { return m_Items; }
    std::size_t Count() const { return m_Items.size(); }
    EquipDesc& Front() { return m_Items.front(); }
    EquipDesc& Back() { return m_Items.back(); }
    void Add(const EquipDesc& desc) { m_Items.push_back(desc); }
    std::list<EquipDesc>::iterator Erase(std::list<EquipDesc>::const_iterator where) { return m_Items.erase(where); }
    // The item stays at its place in memory.
    void MoveToEnd(std::list<EquipDesc>::const_iterator where) { m_Items.splice(m_Items.end(), m_Items, where); }
    void Clear() { m_Items.clear(); }
    template <class Iterator>
    void Assign(Iterator first, Iterator last) { m_Items.assign(first, last); }

private:
    std::list<EquipDesc> m_Items;
};
