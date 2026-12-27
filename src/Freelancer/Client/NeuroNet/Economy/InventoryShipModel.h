// The ship of an inventory window with its loadout, and the resale values of loadouts and hulls.
//
// Retail: freelancer.exe (the source file name is not known).

#pragma once

#include "Common/EquipDesc.h"

class CShipViewControl;
class CWinControl;
enum NNItemFilter : int;

struct InventoryShipModel
{
    InventoryShipModel();
    // ShipView is not deleted.
    ~InventoryShipModel();

    void Clear();
    // Shows ShipArchID with a sorted copy of source. Every item gets this object as its owner.
    void LoadShip(const EquipDescList* source, bool newDPConnect);
    void GetCargoCapacityAndUsed(float* outCapacity, float* outUsed) const;
    // 0 takes the whole stack. False when desc is not an item of the loadout.
    bool RemoveItem(const EquipDesc* desc, int count);
    // A count of 0 adds the count of desc. The item is added unmounted.
    bool AddItem(EquipDesc* desc, int count, bool playSound);
    // A count of 0 mounts the count of desc. False when it does not fit or the hardpoint is
    // unknown.
    bool MountItem(EquipDesc* desc, const CacheString* hardpoint, int count, bool playSound);
    static void PlayMountSound(GameArchetypeID archID);
    // desc must be an item of the loadout.
    void SetItemHardpoint(EquipDesc* desc, const char* hardpoint);
    // Selects a mounted item in the view. Null and an item in the hold clear the selection. flag is
    // passed to the view.
    bool ShowItem(const EquipDesc* item, bool flag);
    void SortFrom(const EquipDescList* source);
    void RefreshView();

    CShipViewControl* ShipView;
    CWinControl* InfoText;
    GameArchetypeID ShipArchID;
    EquipDescList Loadout;
    // The view shows the ship as large as possible instead of at [ShipPreview] camera_distance.
    bool FitView;

private:
    bool HasRoomFor(const EquipDesc& desc, int count) const;

    InventoryShipModel(const InventoryShipModel&) = delete;
    InventoryShipModel& operator=(const InventoryShipModel&) = delete;
};

// Sorts items of the player's ship or of a trade in space: the pages of the inventory one after the
// other, each in the order of SortFrom. Credits come first. Pointers to the items stay valid.
void NNSortByInventoryPage(EquipDescList& items);

// Added to the price of used equipment before it is cut: rounds to the nearest credit, a half
// credit down.
constexpr double USED_PRICE_ROUNDING = 0.4999989867210388;

constexpr int FULL_HEALTH_PERCENT = 100;

// What the base pays for the items of list, with owner only for those that it owns. 0 when the
// player is not at a base with a market. saved decides which items count as used.
int NNLoadoutResaleValue(const EquipDescList* list, const InventoryShipModel* owner,
                         const EquipDescList* saved);
// In whole credits. applyCondition includes the damage of the player's ship and
// Resale::g_ShipFraction. 0 without a ship, a base or a good for the hull.
int NNShipResaleValue(GameArchetypeID shipArchID, bool applyCondition);
