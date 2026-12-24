// The repair window of a base: the damaged hull, parts and equipment, each with a check box and a
// price.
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
    char const* IconMesh;       // equipment only
    char const* IconMaterial;   // equipment only
    bool Selected;
};

int const REPAIR_ROWS = 9;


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
    CWinControl* m_CheckBoxes[REPAIR_ROWS];
    CWinControl* m_CheckBoxFrames[REPAIR_ROWS];
    CWinControl* m_IconFrames[REPAIR_ROWS];
    CWinControl* m_SmallIcons[REPAIR_ROWS];
    CWinControl* m_TextAreas[REPAIR_ROWS];
    CWinControl* m_ItemNames[REPAIR_ROWS];
    CWinControl* m_ItemPrices[REPAIR_ROWS];
    CWinControl* m_ItemDamages[REPAIR_ROWS];
    CUIScroll* m_Scroll;
    CWinControl* m_ToggleChecks;
    CWinControl* m_TotalCost;
    CWinControl* m_RepairText;
    CWinControl* m_PlayerCash;
    CWinControl* m_NotEnoughCash;
    int m_Hovered;
    unsigned m_EquipRevision;              // of the list that is shown
    unsigned m_CollisionRevision;          // of the list that is shown
    float m_HealthScale;                   // of the list that is shown

private:
    void PopulateList();
    // ship is null without a ship.
    void AddHullItem(Archetype::CShipArchetype const* ship, float health, float repairScale);
    void AddCollisionGroupItems(Archetype::CShipArchetype const* ship, float repairScale);
    void AddEquipmentItems();
    void RefreshRows();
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
