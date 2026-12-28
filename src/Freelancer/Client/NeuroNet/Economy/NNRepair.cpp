// The repair window: the list of the damage, its price and the request to the server.
//
// Retail: freelancer.exe, Client\nn\NN_Repair.cpp, class NN_Repair.

#include "NNRepair.h"

#include "Interface/Controls/CargoBarControl.h"
#include "Core/Player.h"
#include "BaseMarket.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Common/CliArch.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUDTarget.h"
#include "Interface/UISounds.h"
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "Decomp/TextBuffer.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/NNMessaging.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "InventoryShipModel.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"
#include "Resources/StringIDs.h"
#include "Decomp/BitCast.h"

#include <algorithm>
#include <list>
#include <stdio.h>
#include <wchar.h>
#include <windows.h>

namespace
{
    CWinfactory<CNNRepair> s_NNRepairFactory("NN_Repair");

    // Differ from every revision and health, so that the first Update builds the list.
    constexpr unsigned UNKNOWN_REVISION = 0xffffffff;
    constexpr float UNKNOWN_HEALTH_SCALE = -1.0f;
    constexpr uint32_t FULL_HEALTH_BITS = 0x3f800000;
} // namespace

namespace
{
    char const BACKGROUND_MESH[] = "Interface\\NeuroNet\\Inventory\\repair_bakgrnd.cmp";
    char const CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    char const CHECK_MESH[] = "Interface\\NeuroNet\\Inventory\\check.3db";
    char const BLACK_BOX_MESH[] = "Interface\\NeuroNet\\Inventory\\repairblackbox.3db";
    char const CHECK_TOGGLE_MESH[] = "Interface\\NeuroNet\\Inventory\\checktoggle.3db";
    char const SELECT_SOUND[] = "ui_select_item";
    wchar_t const COUNT_FORMAT[] = L"%d";

    VoiceLineID const NN_VOICE_REPAIR_COMPLETE_ID = (VoiceLineID)CreateID("repair_complete");

    // [Repair] equipment_cost_fraction: the part of the price that the repair of a destroyed item
    // costs.
    float s_EquipmentRepairFraction = 0.3f;
    // [Repair] list_unnamed_equipment.
    bool s_ListUnnamedEquipment = false;
    // [Repair] hull_cost_from_ship_price: the price of the hull replaces its hit points.
    bool s_HullCostFromShipPrice = false;

    const DecompExtended::Key REPAIR_KEYS[] = {
        DecompExtended::Bool("Repair", "hull_cost_from_ship_price", &s_HullCostFromShipPrice, false,
                           DecompExtended::SIDE_CLIENT,
                           "Hull repair costs damage times ship_repair_cost times the price of "
                           "the first good for the ship (normally its hull). Off, or without "
                           "such a good, the hull hit points replace the price. Multiplayer "
                           "advantage: another repair price, which only the client computes."),
        DecompExtended::Float("Repair", "equipment_cost_fraction", &s_EquipmentRepairFraction, 0.3f,
                            DecompExtended::SIDE_CLIENT, "fraction of the price",
                            "Repair cost equals market price times this fraction, "
                            "the damage fraction (1 - health) and the item count.")
            .AtLeast(0.0),
        DecompExtended::Bool("Repair", "list_unnamed_equipment", &s_ListUnnamedEquipment, false,
                           DecompExtended::SIDE_CLIENT,
                           "The repair list also shows damaged equipment whose archetype has no "
                           "ids_name, with an empty name."),
    };

    DecompExtended::Registration s_RepairKeysRegistration(REPAIR_KEYS);

    // Null when the archetype has no material path.
    char const* FirstMaterialPath(Archetype::CEquipmentArchetype const* equipment)
    {
        Archetype::ICliObj* const companion = equipment->Companion;
        if (companion == nullptr)
            return nullptr;
        std::vector<Archetype::CliMaterialPathPair> const* const paths =
            Archetype::CliObjMaterialPaths(companion);
        if (paths->empty())
            return nullptr;
        return paths->front().Path;
    }

    RepairItem MakeRepairItem(RepairItemKind kind, int nameIDs, int cost, float health)
    {
        RepairItem item = {};
        item.Kind = kind;
        item.NameIDs = nameIDs;
        item.Cost = cost;
        item.HealthPercent = (int)(health * 100.0);
        item.Selected = true;
        return item;
    }
} // namespace

void RepairRow::HighlightOthers(CWinControl const* underMouse, bool on)
{
    for (CWinControl* const control : {CheckBoxFrame, CheckBox, IconFrame, Box})
    {
        if (control != underMouse)
            control->SetHighlighted(on);
    }
}

CNNRepair::CNNRepair()
    : m_ScrollOffset(0)
    , m_OkButton(nullptr)
    , m_CancelButton(nullptr)
    , m_HoveredRow(NO_ROW)
    , m_EquipRevision(UNKNOWN_REVISION)
    , m_CollisionRevision(UNKNOWN_REVISION)
    , m_HealthScale(UNKNOWN_HEALTH_SCALE)
{
}

// Retail: 0x004b2c10
CNNRepair::~CNNRepair()
{
}

int CNNRepair::SelectedTotal() const
{
    int total = 0;
    for (RepairItem const& item : m_Items)
    {
        if (item.Selected)
            total += item.Cost;
    }
    return total;
}

void CNNRepair::ShowTotalCost()
{
    wchar_t buffer[0x100];
    swprintf(buffer, _countof(buffer), COUNT_FORMAT, SelectedTotal());
    m_TotalCost->SetText(buffer);
}

void CNNRepair::ShowPlayerCash()
{
    wchar_t buffer[0x100];
    FormatGroupedNumber(buffer, (int)GetPlayerCredits(), IDS_CREDITS_DOLLAR);
    m_PlayerCash->SetText(buffer);
}

// Retail: 0x004b2c90
bool CNNRepair::Create(CWin3D* newParent, void* data)
{
    SetMesh(BACKGROUND_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    {
        Vector const position = {0.0f, -0.204f, 0.0f};
        Vector const half = {0.133f, 0.026f, 0.0f};
        m_OkButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "RepairOkButton", "ui_execute_transaction", &position, &half,
            IDS_TIP_REPAIR_THE_SELECTED_ITEMS, NO_COMMAND, WIRE_EDGE_DEFAULT);
        m_OkButton->Hide();
    }
    {
        Vector const position = {0.0f, -0.216f, 0.0f};
        m_RepairText = CreateTextControl("RepairText", "ButtonText", &position, nullptr, 0.265f,
                                         0.06f, IDS_REPAIR, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                         TEXT_ANCHOR_CENTER);
        m_RepairText->Hide();
    }
    {
        Vector const position = {0.22f, 0.231f, 0.0f};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_CancelButton = CreateButtonControl(BUTTON_FLAGS_NONE, "RepairCancelButton", CLOSE_MESH,
                                             nullptr, SELECT_SOUND, nullptr, &position, nullptr,
                                             &half, IDS_DIALOG_CANCEL, NO_TOOL_TIP, NO_COMMAND);
    }

    char name[0x100];
    for (int index = 0; index < REPAIR_ROWS; ++index)
    {
        RepairRow& row = m_Rows[index];
        float const step = (float)index * 0.0282f;
        float const checkY = 0.14f - step;
        float const rowY = 0.141f - step;
        float const damageY = 0.13f - step;
        Vector const smallObject = {0.014f, 0.014f, 0.0f};

        FormatToBuffer(name, "RepairCheckBox%d", index);
        {
            Vector const position = {-0.215f, checkY, 0.0f};
            row.CheckBox = CreateToggleButtonControl(
                BUTTON_FLAG_NO_COLOR_CHANGE, name, CHECK_MESH, BLACK_BOX_MESH, SELECT_SOUND,
                nullptr, &position, nullptr, &smallObject, IDS_TIP_SELECT_UNSELECT_FOR_REPAIR,
                NO_TOOL_TIP);
        }
        FormatToBuffer(name, "RepairCheckBoxFrame%d", index);
        {
            Vector const position = {-0.215f, checkY, 0.0f};
            row.CheckBoxFrame = CreateWireButtonControl(WIRE_FLAGS_NONE, name, SELECT_SOUND,
                                                        &position, &smallObject, NO_TOOL_TIP,
                                                        NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        FormatToBuffer(name, "RepairIconFrames%d", index);
        {
            Vector const position = {-0.176f, rowY, 0.0f};
            row.IconFrame = CreateWireButtonControl(WIRE_FLAGS_NONE, name, SELECT_SOUND,
                                                    &position, &smallObject, NO_TOOL_TIP,
                                                    NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        FormatToBuffer(name, "RepairSmallIcons%d", index);
        {
            Vector const position = {-0.176f, rowY, -1.1f};
            Vector const zero = {0.0f, 0.0f, 0.0f};
            row.Icon = CreateStaticControl(
                STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_RENDER_TO_WINDOW |
                STATIC_FLAG_NO_CLEAR_RENDER,
                name, BLACK_BOX_MESH, &position, nullptr, &smallObject, &zero, 0x6e);
            row.Icon->Flags &= ~WIN3D_PICKABLE;
        }
        FormatToBuffer(name, "RepairTextArea%d", index);
        {
            Vector const position = {0.02f, rowY, 0.0f};
            Vector const half = {0.171f, 0.014f, 0.0f};
            row.Box = CreateWireButtonControl(WIRE_FLAGS_NONE, name, SELECT_SOUND,
                                              &position, &half, NO_TOOL_TIP, NO_COMMAND,
                                              WIRE_EDGE_DEFAULT);
        }
        FormatToBuffer(name, "RepairItemName%d", index);
        {
            Vector const position = {-0.01f, rowY, 0.0f};
            row.Name = CreateTextControl(name, "ItemName", &position, nullptr, 0.27f,
                                         0.03f, IDS_NEURAL_NET, FONT_ALIGN_START,
                                         NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        }
        FormatToBuffer(name, "RepairItemPrice%d", index);
        {
            Vector const position = {0.136f, rowY, 0.0f};
            row.Price = CreateTextControl(name, "ItemName", &position, nullptr, 0.105f,
                                          0.03f, IDS_CHANGE_VIEW, FONT_ALIGN_END,
                                          NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        }
        FormatToBuffer(name, "RepairItemDamage%d", index);
        {
            Vector const position = {-0.176f, damageY, 0.001f};
            Vector const half = {0.014f, 0.002f, 0.0f};
            row.Health = CreateCargoBarControl(name, "", &position, nullptr, &half,
                                               WIN_HORIZONTAL, IDS_TIP_ITEM_HEALTH,
                                               NN_PALETTE_GREEN, NN_PALETTE_GREEN);
            row.Health->SetRenderFlags(STATIC_FLAG_NO_WIRE_RENDER);
        }
    }

    {
        Vector const position = {0.19f, 0.14f, -1.0f};
        m_Scroll = CreateUIScroll("RepairScroll", &position, 0.018f, 0.23f, 0, 5, REPAIR_ROWS, WIN_VERTICAL);
    }
    {
        Vector const position = {0.01f, 0.233f, 0.0f};
        CreateTextControl("RepairList", "PageHeader", &position, nullptr, 0.483f, 0.03f,
                          IDS_DAMAGED_ITEMS, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {-0.215f, -0.13f, 0.0f};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_ToggleChecks = CreateButtonControl(
            BUTTON_FLAGS_NONE, "RepairToggleChecks", CHECK_TOGGLE_MESH, nullptr, SELECT_SOUND,
            nullptr, &position, nullptr, &half, IDS_TIP_TOGGLE_ALL_REPAIR_SELECTIONS, NO_TOOL_TIP,
            NO_COMMAND);
    }
    {
        Vector const position = {0.005f, 0.192f, 0.0f};
        m_PlayerCash = CreateTextControl("RepairPlayerCash", "Normal", &position, nullptr, 0.488f,
                                         0.03f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                         TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {-0.067f, -0.13f, 0.0f};
        CreateTextControl("RepairTotalCostText", "Normal", &position, nullptr, 0.15f, 0.03f,
                          IDS_TOTAL_COST, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {0.12f, -0.13f, 0.0f};
        m_TotalCost = CreateTextControl("RepairTotalCost", "Normal", &position, nullptr, 0.15f,
                                        0.03f, NO_TEXT, FONT_ALIGN_END, NO_TOOL_TIP,
                                        TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {0.005f, -0.195f, 0.0f};
        m_NotEnoughCash = CreateTextControl("RepairNotEnoughCash", "Normal", &position, nullptr,
                                            0.488f, 0.03f, IDS_ERR_NO_CREDITS_TO_REPAIR,
                                            FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        m_NotEnoughCash->Hide();
    }

    ShowPlayerCash();
    PushCancelHandler(0);
    return CWin3D::Create(newParent, data);
}

// Retail: 0x004b3530
intptr_t CNNRepair::OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value)
{
    switch (event)
    {
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
        HighlightRowOf(sender, event == WIN_NOTIFY_HIGHLIGHT);
        break;
    case WIN_NOTIFY_TOGGLED:
        // The first state of a check box is the checked one.
        for (int row = 0; row < REPAIR_ROWS; ++row)
        {
            if (sender == m_Rows[row].CheckBox)
                SelectItem(row, value == 0);
        }
        break;
    case WIN_NOTIFY_SCROLL_VALUE:
        if (sender == m_Scroll)
        {
            // -1 without entries.
            m_ScrollOffset = std::max<int>((int)value, 0);
            RefreshRows();
        }
        break;
    case WIN_NOTIFY_CLICK:
        OnClick(sender);
        break;
    default:
        break;
    }
    return 0;
}

// The NavBar closes the service itself.
void CNNRepair::CloseFromOutside()
{
    HideAndDeactivate();
    CWin3D::Reparent(this, nullptr);
    CWin3D::DeleteTree(this);
}

int CNNRepair::FindRow(CWinControl const* sender) const
{
    for (int row = 0; row < REPAIR_ROWS; ++row)
    {
        if (m_Rows[row].ReactsToMouse(sender))
            return row;
    }
    return NO_ROW;
}

void CNNRepair::HighlightRowOf(CWinControl const* sender, bool highlighted)
{
    int const row = FindRow(sender);
    if (row == NO_ROW)
        return;
    if (highlighted)
        m_HoveredRow = row;
    else if (m_HoveredRow == row)
        m_HoveredRow = NO_ROW;
    m_Rows[row].HighlightOthers(sender, highlighted);
}

void CNNRepair::SelectItem(int row, bool selected)
{
    unsigned const index = (unsigned)(m_ScrollOffset + row);
    if (index < m_Items.size())
        m_Items[index].Selected = selected;
    ShowTotalCost();
}

void CNNRepair::OnClick(CWinControl const* sender)
{
    // A click on the icon or the text of a row toggles its check box.
    for (int row = 0; row < REPAIR_ROWS; ++row)
    {
        if (!m_Rows[row].HasFrame(sender))
            continue;
        CWinControl* const checkBox = m_Rows[row].CheckBox;
        bool const wasSelected = !checkBox->IsInSecondState();
        checkBox->SetSecondState(wasSelected);
        SelectItem(row, !wasSelected);
        return;
    }

    if (sender == m_OkButton)
    {
        DoRepair();
        NNVoiceEnqueue(NN_VOICE_REPAIR_COMPLETE_ID, false);
    }
    else if (sender == m_CancelButton)
    {
        HideAndDeactivate();
        CWin3D::Reparent(this, nullptr);
        CNavBar::CloseBarService(false);
        CWin3D::DeleteTree(this);
    }
    else if (sender == m_ToggleChecks)
    {
        for (RepairItem& item : m_Items)
            item.Selected = !item.Selected;
        RefreshRows();
        ShowTotalCost();
    }
}

void CNNRepair::AddHullItem(Archetype::CShipArchetype const* ship, float health, float repairScale)
{
    int hullCost = 0;
    if (ship != nullptr)
    {
        float hullValue = ship->HitPts;
        if (s_HullCostFromShipPrice)
        {
            CGoodInfo const* const good = GoodListGet()->FindByShipArch(GetPlayerShipArchetypeID());
            if (good != nullptr)
                hullValue = good->Price;
        }
        hullCost = (int)((1.0 - health) * hullValue * repairScale);
    }

    // The repair of a damaged hull costs at least one credit.
    if (health != 1.0f && hullCost == 0)
        hullCost = 1;
    if (hullCost > 0)
        m_Items.push_back(MakeRepairItem(REPAIR_ITEM_HULL, IDS_SHIP_HULL, hullCost, health));
}

void CNNRepair::AddCollisionGroupItems(Archetype::CShipArchetype const* ship, float repairScale)
{
    std::list<CollisionGroupDesc> const& groups = GetPlayerCollisionGroupList();
    for (CollisionGroupDesc const& desc : groups)
    {
        if (BitCast<uint32_t>(desc.Health) == FULL_HEALTH_BITS)
            continue;
        int nameIDs = IDS_SHIP_COMPONENT;
        int cost = 0;
        if (ship != nullptr)
        {
            // The save or the server can name a group that the ship does not have.
            Archetype::CollisionGroup const* const group = ship->GetGroupByID(desc.ID);
            if (group == nullptr)
                continue;
            nameIDs = (int)HUDCollisionGroupTypeIDs(group->Type);
            cost = (int)((1.0 - desc.Health) * group->HitPts * repairScale);
        }
        if (cost == 0)
            cost = 1;

        RepairItem item =
            MakeRepairItem(REPAIR_ITEM_COLLISION_GROUP, nameIDs, cost, desc.Health);
        item.ID = desc.ID;
        m_Items.push_back(item);
    }
}

void CNNRepair::AddEquipmentItems()
{
    EquipDescList const equipment(GetPlayerEquipDescList());
    ClientMarket const* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    for (EquipDesc const& desc : equipment)
    {
        // Items without a hardpoint type need no repair.
        Archetype::CEquipmentArchetype const* weapon = nullptr;
        Archetype::CEquipmentArchetype const* shield = nullptr;
        if (ShipViewEquipmentHPClass(desc.ArchID, &weapon, &shield) == HP_TYPE_COMMODITY)
            continue;

        TradeGoodID const goodID = Arch2Good(desc.ArchID);
        int const marketPrice = (int)ClientMarketGetPrice(market, goodID);
        int const unitRepairCost =
            (int)((double)(uint32_t)marketPrice * s_EquipmentRepairFraction);
        float const stackRepairCost =
            (float)((uint32_t)unitRepairCost * (1.0 - desc.Health) * desc.Count);

        Archetype::CEquipmentArchetype const* const arch = Archetype::GetEquipment(desc.ArchID);
        if (arch == nullptr)
            continue;
        int const idsName = arch->IDsName;
        if (idsName == 0 && !s_ListUnnamedEquipment)
            continue;
        if (desc.Health == 1.0f)
            continue;

        char const* mesh = nullptr;
        char const* material = nullptr;
        CGoodInfo const* const good = GoodList::FindByID(goodID);
        if (good != nullptr)
        {
            mesh = good->ItemIcon.Value;
            if (mesh == nullptr)
            {
                mesh = good->ShopArchetype.Value;
                material = FirstMaterialPath(arch);
            }
        }
        else
        {
            mesh = arch->DAArchetype.Value;
            material = FirstMaterialPath(arch);
        }

        int cost = (int)stackRepairCost;
        if (cost == 0)
            cost = 1;
        RepairItem item = MakeRepairItem(REPAIR_ITEM_EQUIPMENT, idsName, cost, desc.Health);
        item.ID = desc.ID;
        item.IconMesh = mesh;
        item.IconMaterial = material;
        m_Items.insert(m_Items.end(), 1, item);
    }
}

// Everything is selected for repair at first.
// Retail: 0x004b39b0
void CNNRepair::PopulateList()
{
    m_Items.clear();

    float const repairScale = GetClientCurrentLocationBaseData()->ShipRepairCost;
    float const health = GetPlayerHealthScale();
    GameArchetypeID const shipArchID = GetPlayerShipArchetypeID();
    Archetype::CShipArchetype const* const ship =
        shipArchID != NO_ARCHETYPE_ID ? Archetype::GetShip(shipArchID) : nullptr;

    AddHullItem(ship, health, repairScale);
    AddCollisionGroupItems(ship, repairScale);
    AddEquipmentItems();

    // The range moves the bar when the list has become shorter. The bar of an empty list is at -1.
    m_Scroll->SetScrollRange(0, (int)m_Items.size() - 1);
    m_ScrollOffset = std::max<int>((int)m_Scroll->GetValue(), 0);
}

// Retail: 0x004b3dd0
void CNNRepair::RefreshRows()
{
    for (int row = 0; row < REPAIR_ROWS; ++row)
    {
        int const index = m_ScrollOffset + row;
        if (index < (int)m_Items.size())
            ShowItem(m_Rows[row], m_Items[index]);
        else
            ClearRow(m_Rows[row]);
    }
}

void CNNRepair::ShowItem(RepairRow& row, RepairItem const& item)
{
    for (CWinControl* const control :
         {row.Name, row.Price, row.CheckBox, row.CheckBoxFrame, row.IconFrame, row.Box})
        control->Enable();
    row.Icon->Show();
    row.Health->Show();

    row.Name->SetTextIDs(item.NameIDs);
    wchar_t buffer[0x100];
    swprintf(buffer, _countof(buffer), COUNT_FORMAT, item.Cost);
    row.Price->SetText(buffer);
    row.CheckBox->SetSecondState(!item.Selected);

    if (item.IconMesh == nullptr)
        row.Icon->SetMesh(BLACK_BOX_MESH, nullptr);
    else
        row.Icon->SetMesh(item.IconMesh, item.IconMaterial);

    row.Health->SetBarFill(FULL_HEALTH_PERCENT, item.HealthPercent);
    row.Health->SetBarColour(CCargoBarControl::HealthColour(item.HealthPercent));
}

void CNNRepair::ClearRow(RepairRow& row)
{
    row.Name->SetTextIDs(NO_TEXT);
    row.Price->SetTextIDs(NO_TEXT);
    for (CWinControl* const control :
         {row.Name, row.Price, row.CheckBox, row.CheckBoxFrame, row.IconFrame, row.Box})
        control->Disable();
    row.Icon->Hide();
    row.Health->Hide();
    row.CheckBox->SetSecondState(true);
}

// Retail: 0x004b40d0
void CNNRepair::DoRepair()
{
    int const total = SelectedTotal();
    if ((int)GetPlayerCredits() < total)
        return;

    ReqPlayerSpendCash(total);
    std::list<CollisionGroupDesc> groups(GetPlayerCollisionGroupList());
    EquipDescList equipment(GetPlayerEquipDescList());

    bool groupsChanged = false;
    bool equipmentChanged = false;
    for (RepairItem const& item : m_Items)
    {
        if (!item.Selected)
            continue;
        switch (item.Kind)
        {
        case REPAIR_ITEM_HULL:
            ReqPlayerHullStatus(1.0f);
            break;
        case REPAIR_ITEM_COLLISION_GROUP:
            for (CollisionGroupDesc& group : groups)
            {
                if (group.ID == item.ID)
                {
                    group.Health = 1.0f;
                    groupsChanged = true;
                }
            }
            break;
        case REPAIR_ITEM_EQUIPMENT:
            for (EquipDesc& equip : equipment)
            {
                if (equip.ID == item.ID)
                {
                    equip.SetStatus(1.0f);
                    equipmentChanged = true;
                }
            }
            break;
        default:
            break;
        }
    }

    if (groupsChanged)
        ReqPlayerCollisionGroups(&groups);
    if (equipmentChanged)
        ReqPlayerEquipment(&equipment);
    ShowPlayerCash();
}

// Retail: 0x004b43b0
void CNNRepair::Draw()
{
    if (HUDIsMousePickBlocked())
        return;

    int const total = SelectedTotal();
    if (total == 0)
    {
        m_NotEnoughCash->Hide();
        m_OkButton->Hide();
        m_RepairText->Hide();
    }
    else
    {
        bool const over = total > (int)GetPlayerCredits();
        m_NotEnoughCash->SetVisible(over);
        m_OkButton->SetVisible(!over);
        m_RepairText->SetVisible(!over);
    }

    // The row under the cursor is drawn above the others.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->DrawLayer = NN_LAYER_PANEL;
    if (m_HoveredRow != NO_ROW)
    {
        RepairRow& row = m_Rows[m_HoveredRow];
        row.SetDrawLayer(NN_LAYER_HOVERED_ROW);
        row.CheckBoxFrame->DrawLayer = NN_LAYER_HOVERED_ROW;
    }

    CWireStaticControl::JoinColumn(m_Rows, REPAIR_ROWS, &RepairRow::IconFrame);
    CWireStaticControl::JoinColumn(m_Rows, REPAIR_ROWS, &RepairRow::Box);
    CWireStaticControl::JoinColumn(m_Rows, REPAIR_ROWS, &RepairRow::CheckBoxFrame);
    CWinControl::Draw();
}

// Also true for damaged equipment without a name, which the list can leave out.
// Retail: 0x004b4510
bool CNNRepair::PlayerNeedsRepair()
{
    if (GetPlayerHealthScale() != 1.0f)
        return true;

    std::list<CollisionGroupDesc> const& groups = GetPlayerCollisionGroupList();
    for (CollisionGroupDesc const& group : groups)
    {
        if (BitCast<uint32_t>(group.Health) != FULL_HEALTH_BITS)
            return true;
    }

    EquipDescList const equipment(GetPlayerEquipDescList());
    for (EquipDesc const& equip : equipment)
    {
        if (equip.Health == 1.0f)
            continue;
        Archetype::CEquipmentArchetype const* weapon = nullptr;
        Archetype::CEquipmentArchetype const* shield = nullptr;
        if (ShipViewEquipmentHPClass(equip.ArchID, &weapon, &shield) != HP_TYPE_COMMODITY)
            return true;
    }
    return false;
}

// Retail: 0x004b4670
void CNNRepair::Update()
{
    if (GetClientLocationCurrentBase() == NO_BASE_ID)
    {
        CWin3D::DeleteTree(this);
        return;
    }

    CWin3D::Update();
    if (m_EquipRevision == GetPlayerEquipRevision() &&
        m_CollisionRevision == GetPlayerCollisionRevision() &&
        GetPlayerHealthScale() == m_HealthScale)
        return;

    m_EquipRevision = GetPlayerEquipRevision();
    m_CollisionRevision = GetPlayerCollisionRevision();
    m_HealthScale = GetPlayerHealthScale();
    PopulateList();
    RefreshRows();
    ShowTotalCost();
    ShowPlayerCash();
}

// Retail: 0x004b47c0
bool CNNRepair::OnEvent(unsigned msgID)
{
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    HideAndDeactivate();
    CWin3D::Reparent(this, nullptr);
    CNavBar::CloseBarService(false);
    CWin3D::DeleteTree(this);
    return true;
}
