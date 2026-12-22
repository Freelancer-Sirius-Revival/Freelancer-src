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
    void LoadShip(EquipDescList const* source, bool newDPConnect);
    void GetCargoCapacityAndUsed(float* outCapacity, float* outUsed) const;
    // 0 takes the whole stack. False when desc is not an item of the loadout.
    bool RemoveItem(EquipDesc const* desc, int count);
    // A count of 0 adds the count of desc. The item is added unmounted.
    bool AddItem(EquipDesc* desc, int count, bool playSound);
    // A count of 0 mounts the count of desc. False when it does not fit or the hardpoint is
    // unknown.
    bool MountItem(EquipDesc* desc, CacheString const* hardpoint, int count, bool playSound);
    static void PlayMountSound(unsigned archID);
    // desc must be an item of the loadout.
    void SetItemHardpoint(EquipDesc* desc, char const* hardpoint);
    // Null clears the selection. In the weapon and equipment filters an unmounted item marks the
    // hardpoints of its class. flag is passed to the select functions of the view.
    bool ShowItem(EquipDesc const* item, bool flag, NNItemFilter mode);
    void SortFrom(EquipDescList const* source);
    void RefreshView();

    CShipViewControl* ShipView;
    CWinControl* InfoText;
    unsigned ShipArchID;
    EquipDescList Loadout;

private:
    bool HasRoomFor(EquipDesc const& desc, int count) const;

    InventoryShipModel(InventoryShipModel const&) = delete;
    InventoryShipModel& operator=(InventoryShipModel const&) = delete;
};

// Added to the price of used equipment before it is cut: rounds to the nearest credit, a half
// credit down.
constexpr double USED_PRICE_ROUNDING = 0.4999989867210388;

constexpr int FULL_HEALTH_PERCENT = 100;

extern unsigned g_NNInsufficientCargoSpaceID;

// What the base pays for the items of list, with owner only for those that it owns. 0 when the
// player is not at a base with a market. saved decides which items count as used.
int NNLoadoutResaleValue(EquipDescList const* list, InventoryShipModel const* owner,
                         EquipDescList* saved);
// In whole credits. applyCondition includes the damage of the player's ship and
// Resale::g_ShipFraction. 0 without a ship, a base or a good for the hull.
int NNShipResaleValue(unsigned shipArchID, bool applyCondition);
