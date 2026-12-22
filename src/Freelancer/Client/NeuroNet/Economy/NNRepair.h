// The repair window of a base: nine rows over what the player can have repaired (the hull, the
// damaged collision groups and the damaged equipment), each with a check box, icon, name, price
// and health bar; the OK button charges the checked rows' total.
//
// Retail: freelancer.exe, Client\nn\NN_Repair.cpp, class NN_Repair.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>
#include <vector>

class CUIScroll;
namespace Archetype { struct CShipArchetype; }   // Common/Archetype.h

// RepairItem::Kind.
enum RepairItemKind
{
    REPAIR_ITEM_HULL = 0,
    REPAIR_ITEM_COLLISION_GROUP = 1,
    REPAIR_ITEM_EQUIPMENT = 2
};

// One entry of the repair list; PopulateList builds it on the stack.
struct RepairItem
{
    RepairItemKind Kind;
    unsigned short ID;          // CollisionGroupDesc::ID / EquipDesc::ID (0 for the hull)
    int NameIDs;
    int Cost;                   // credits
    int HealthPercent;          // (int)(health * 100)
    char const* IconMesh;       // equipment only
    char const* IconMaterial;   // equipment only
    bool Selected;
};

int const REPAIR_ROWS = 9;


class CNNRepair : public CWinControl, public CEventHandler
{
public:
    // m_Hovered with no row under the mouse.
    static constexpr int NO_ROW = -1;

    CNNRepair();
    ~CNNRepair() override;

    // Every control, then CWin3D's Create. The list is filled by
    // the first Update (the revisions start at -1).
    bool Create(CWin3D* newParent, void* data) override;
    // Closes without a base; otherwise CWin3D's Update and, when the
    // player's equipment, collision groups or hull changed, the list rebuilt.
    void Update() override;
    // The OK button against the credits, the row layers and the three
    // frame columns, then CWinControl's Draw.
    void Draw() override;
    // Clicks (WIN_NOTIFY_CLICK), hover (WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT), a check
    // box (WIN_NOTIFY_TOGGLED), scroll (WIN_NOTIFY_SCROLL_VALUE), a move
    // (WIN_PROP_PLACE_AT_OFFSET), close (WIN_PROP_CLOSE_FROM_OUTSIDE); returns 0.
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // USER_STACKABLE_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

    // Whether anything of the player's ship is damaged: the hull, a collision group, or an item
    // (other than hp class 1) whose health is not 1. Called by the NavBar.
    static bool PlayerNeedsRepair();

private:
    std::vector<RepairItem> m_Items;
    int m_ScrollOffset;                    // first item in row 0
    CWinControl* m_OkButton;                // "RepairOkButton"
    CWinControl* m_CancelButton;            // "RepairCancelButton"
    CWinControl* m_CheckBoxes[REPAIR_ROWS];           // "RepairCheckBox%d"
    CWinControl* m_CheckBoxFrames[REPAIR_ROWS];       // "RepairCheckBoxFrame%d"
    CWinControl* m_IconFrames[REPAIR_ROWS];           // "RepairIconFrames%d"
    CWinControl* m_SmallIcons[REPAIR_ROWS];           // "RepairSmallIcons%d"
    CWinControl* m_TextAreas[REPAIR_ROWS];            // "RepairTextArea%d"
    CWinControl* m_ItemNames[REPAIR_ROWS];            // "RepairItemName%d"
    CWinControl* m_ItemPrices[REPAIR_ROWS];           // "RepairItemPrice%d"
    CWinControl* m_ItemDamages[REPAIR_ROWS];          // "RepairItemDamage%d"
    CUIScroll* m_Scroll;                    // "RepairScroll"
    CWinControl* m_ToggleChecks;            // "RepairToggleChecks"
    CWinControl* m_TotalCost;               // "RepairTotalCost"
    CWinControl* m_RepairText;              // "RepairText"
    CWinControl* m_PlayerCash;              // "RepairPlayerCash"
    CWinControl* m_NotEnoughCash;           // "RepairNotEnoughCash"
    int m_Hovered;                         // row under the mouse, NO_ROW none
    unsigned m_EquipRevision;              // GetPlayerEquipRevision() when the list was built
    unsigned m_CollisionRevision;          // GetPlayerCollisionRevision() when the list was built
    float m_HealthScale;                   // GetPlayerHealthScale() when the list was built

private:
    // The list rebuilt from the player's hull, collision groups and equipment,
    // and the scroll range.
    void PopulateList();
    // The steps of PopulateList. ship is the player's, null without one.
    void AddHullItem(Archetype::CShipArchetype const* ship, float health, float repairScale);
    void AddCollisionGroupItems(Archetype::CShipArchetype const* ship, float repairScale);
    void AddEquipmentItems();
    // The nine rows filled from m_ScrollOffset.
    void RefreshRows();
    // Pay for the checked items and ask the server to repair them.
    void DoRepair();
    // The checked items' cost.
    int SelectedTotal() const;
    // SelectedTotal() into m_TotalCost.
    void ShowTotalCost();
    // The player's credits into m_PlayerCash.
    void ShowPlayerCash();

    CNNRepair(CNNRepair const&) = delete;
    CNNRepair& operator=(CNNRepair const&) = delete;
};
