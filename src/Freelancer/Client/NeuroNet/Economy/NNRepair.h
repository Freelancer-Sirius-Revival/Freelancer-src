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
    RepairItemKind Kind;
    unsigned short ID;          // of the collision group or the equipment, 0 for the hull
    int NameIDs;
    int Cost;                   // in credits
    int HealthPercent;
    const char* IconMesh;       // equipment only
    const char* IconMaterial;   // equipment only
    bool Selected;
};

const int REPAIR_ROWS = 9;

struct RepairRow : ListRow
{
    CWinControl* CheckBox = nullptr;
    CWinControl* CheckBoxFrame = nullptr;
    CWinControl* Icon = nullptr;
    CWinControl* Name = nullptr;
    CWinControl* Price = nullptr;
    CWinControl* Health = nullptr;         // the bar below the icon

    // Whether the row is highlighted while the mouse is over control.
    bool ReactsToMouse(const CWinControl* control) const
    {
        return HasFrame(control) || control == CheckBox || control == CheckBoxFrame;
    }
    // The control under the mouse highlights itself.
    void HighlightOthers(const CWinControl* underMouse, bool on);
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
    int m_ScrollOffset;                    // the entry in row 0
    CWinControl* m_OkButton;
    CWinControl* m_CancelButton;
    RepairRow m_Rows[REPAIR_ROWS];
    CUIScroll* m_Scroll;
    CWinControl* m_ToggleChecks;
    CWinControl* m_TotalCost;
    CWinControl* m_RepairText;
    CWinControl* m_PlayerCash;
    CWinControl* m_NotEnoughCash;
    int m_HoveredRow;
    unsigned m_EquipRevision;              // of the list that is shown
    unsigned m_CollisionRevision;          // of the list that is shown
    float m_HealthScale;                   // of the list that is shown

private:
    void PopulateList();
    // ship is null without a ship.
    void AddHullItem(const Archetype::CShipArchetype* ship, float health, float repairScale);
    void AddCollisionGroupItems(const Archetype::CShipArchetype* ship, float repairScale);
    void AddEquipmentItems();
    void RefreshRows();
    static void ShowItem(RepairRow& row, const RepairItem& item);
    static void ClearRow(RepairRow& row);
    // Does nothing when the player has too few credits.
    void DoRepair();
    // NO_ROW when sender is no frame, text area or check box of a row.
    int FindRow(const CWinControl* sender) const;
    // The controls of a row are highlighted together.
    void HighlightRowOf(const CWinControl* sender, bool highlighted);
    void SelectItem(int row, bool selected);
    void OnClick(const CWinControl* sender);
    int SelectedTotal() const;
    void ShowTotalCost();
    void ShowPlayerCash();

    CNNRepair(const CNNRepair&) = delete;
    CNNRepair& operator=(const CNNRepair&) = delete;
};
