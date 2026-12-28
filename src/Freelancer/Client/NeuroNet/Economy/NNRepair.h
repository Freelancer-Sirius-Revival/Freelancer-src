// The repair window of a base: the damaged hull, parts and equipment, each with a check box and a
// price.
//
// Retail: freelancer.exe, Client\nn\NN_Repair.cpp, class NN_Repair.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"
#include "NeuroNet/ListRow.h"

#include <stddef.h>
#include <stdint.h>
#include <vector>

class CUIScroll;
namespace Archetype { struct CShipArchetype; }   // Common/Archetype.h

enum RepairItemKind
{
    REPAIR_ITEM_HULL = 0,
    REPAIR_ITEM_COLLISION_GROUP = 1,
    REPAIR_ITEM_EQUIPMENT = 2
};

struct RepairItem
{
    RepairItemKind Kind = REPAIR_ITEM_HULL;
    unsigned short ID = 0;              // of the collision group or the equipment, 0 for the hull
    int NameIDs = 0;
    int Cost = 0;                       // in credits
    int HealthPercent = 0;
    char const* IconMesh = nullptr;     // equipment only
    char const* IconMaterial = nullptr; // equipment only
    bool Selected = false;
};

int const REPAIR_ROWS = 9;

struct RepairRow : ListRow
{
    CWinControl* CheckBox = nullptr;
    CWinControl* CheckBoxFrame = nullptr;
    CWinControl* Icon = nullptr;
    CWinControl* Name = nullptr;
    CWinControl* Price = nullptr;
    CWinControl* Health = nullptr;         // the bar below the icon

    // Whether the row is highlighted while the mouse is over control.
    bool ReactsToMouse(CWinControl const* control) const
    {
        return HasFrame(control) || control == CheckBox || control == CheckBoxFrame;
    }
    // The control under the mouse highlights itself.
    void HighlightOthers(CWinControl const* underMouse, bool on);
};

class CNNRepair : public CWinControl, public CEventHandler
{
public:
    static constexpr int NO_ROW = -1;

    CNNRepair();
    ~CNNRepair() override;

    // The list is filled in the first Update.
    bool Create(CWin3D* newParent, void* data) override;
    // Deletes this object when the player has left the base.
    void Update() override;
    void Draw() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;
    void CloseFromOutside() override;

    bool OnEvent(unsigned msgID) override;

    // Items without a hardpoint type do not count.
    static bool PlayerNeedsRepair();

private:
    std::vector<RepairItem> m_Items;
    int m_ScrollOffset = 0;                // the entry in row 0
    CWinControl* m_OkButton = nullptr;
    CWinControl* m_CancelButton = nullptr;
    RepairRow m_Rows[REPAIR_ROWS];
    CUIScroll* m_Scroll = nullptr;
    CWinControl* m_ToggleChecks = nullptr;
    CWinControl* m_TotalCost = nullptr;
    CWinControl* m_RepairText = nullptr;
    CWinControl* m_PlayerCash = nullptr;
    CWinControl* m_NotEnoughCash = nullptr;
    int m_HoveredRow = NO_ROW;
    // The state of the ship for which the list was filled. The first Update always fills it.
    unsigned m_EquipRevision = 0xffffffff;
    unsigned m_CollisionRevision = 0xffffffff;
    float m_HealthScale = -1.0f;

private:
    void CreateRow(int index);
    void PopulateList();
    // ship is null without a ship.
    void AddHullItem(Archetype::CShipArchetype const* ship, float health, float repairScale);
    void AddCollisionGroupItems(Archetype::CShipArchetype const* ship, float repairScale);
    void AddEquipmentItems();
    void RefreshRows();
    static void ShowItem(RepairRow& row, RepairItem const& item);
    static void ClearRow(RepairRow& row);
    // Does nothing when the player has too few credits.
    void DoRepair();
    // NO_ROW when sender is no frame, text area or check box of a row.
    int FindRow(CWinControl const* sender) const;
    // The controls of a row are highlighted together.
    void HighlightRowOf(CWinControl const* sender, bool highlighted);
    void SelectItem(int row, bool selected);
    void OnClick(CWinControl const* sender);
    int SelectedTotal() const;
    void ShowTotalCost();
    void ShowPlayerCash();

    CNNRepair(CNNRepair const&) = delete;
    CNNRepair& operator=(CNNRepair const&) = delete;
};
