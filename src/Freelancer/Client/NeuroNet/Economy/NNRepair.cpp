// The repair window: building the repair list, Create, update, drawing and the OK handling. See
// NNRepair.h.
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

#include <list>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

CWinfactory<CNNRepair> g_NNRepairFactory("NN_Repair");

// Constants local to this file.
namespace
{
    // m_EquipRevision, m_CollisionRevision and m_HealthScale before the first Update: they differ
    // from every revision and health, so the first Update builds the list.
    constexpr unsigned UNKNOWN_REVISION = 0xffffffff;
    constexpr float UNKNOWN_HEALTH_SCALE = -1.0f;
    // The bits of the health 1.0f: an undamaged collision group.
    constexpr uint32_t FULL_HEALTH_BITS = 0x3f800000;
} // namespace

// Helpers local to this file.
namespace
{
    char const BACKGROUND_MESH[] = "Interface\\NeuroNet\\Inventory\\repair_bakgrnd.cmp";
    char const CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    char const CHECK_MESH[] = "Interface\\NeuroNet\\Inventory\\check.3db";
    char const BLACK_BOX_MESH[] = "Interface\\NeuroNet\\Inventory\\repairblackbox.3db";
    char const CHECK_TOGGLE_MESH[] = "Interface\\NeuroNet\\Inventory\\checktoggle.3db";
    char const SELECT_SOUND[] = "ui_select_item";
    wchar_t const COUNT_FORMAT[] = L"%d";

    // The voice line the OK button plays.
    unsigned const NN_VOICE_REPAIR_COMPLETE_ID = CreateID("repair_complete");

    // The part of the market price a fully damaged item costs to repair ([Repair]
    // equipment_cost_fraction).
    float s_EquipmentRepairFraction = 0.3f;
    // Equipment whose archetype has no name is listed ([Repair] list_unnamed_equipment).
    bool s_ListUnnamedEquipment = false;
    // The hull repair cost is based on the price of the ship's hull good instead of the hull's
    // hit points ([Repair] hull_cost_from_ship_price).
    bool s_HullCostFromShipPrice = false;

    const DecompExtended::Key REPAIR_KEYS[] = {
        DecompExtended::Bool("Repair", "hull_cost_from_ship_price", &s_HullCostFromShipPrice, false,
                           DecompExtended::SIDE_CLIENT,
                           "Hull repair costs the ship's price (the first good whose ship is the "
                           "player's ship, normally the hull) times the damage times the base's "
                           "ship_repair_cost, instead of the hull hit points times the damage "
                           "times ship_repair_cost. A ship without such a good keeps the hit "
                           "points. "
                           "In multiplayer this gives the player another hull repair price, which "
                           "the client computes; servers that forbid it need their own check."),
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

    // The original has three floats here (-0.6, -0.6, 0.6), this file's copies of a header
    // constant that nothing reads.

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    // The first material path of an equipment archetype's companion, null when it has none.
    char const* FirstMaterialPath(Archetype::CEquipmentArchetype const* equipment)
    {
        Archetype::ICliObj* const companion = equipment->Companion;
        if (companion == nullptr)
            return nullptr;
        Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const* const paths =
            Archetype::CliObjMaterialPaths(companion);
        if (paths->Begin == nullptr || paths->End - paths->Begin == 0)
            return nullptr;
        return paths->Begin->Path;
    }
} // namespace

CNNRepair::CNNRepair()
    : m_ScrollOffset(0)
    , m_OkButton(nullptr)
    , m_CancelButton(nullptr)
    , m_Hovered(NO_ROW)
    , m_EquipRevision(UNKNOWN_REVISION)
    , m_CollisionRevision(UNKNOWN_REVISION)
    , m_HealthScale(UNKNOWN_HEALTH_SCALE)
{
    // The control arrays are not written.
}

// Retail: 0x004b2c10
CNNRepair::~CNNRepair()
{
}

int CNNRepair::SelectedTotal() const
{
    int total = 0;
    for (size_t index = 0; index < m_Items.size(); ++index)
    {
        if (m_Items[index].Selected != 0)
            total += m_Items[index].Cost;
    }
    return total;
}

void CNNRepair::ShowTotalCost()
{
    wchar_t buffer[0x100];
    swprintf(buffer, _countof(buffer), COUNT_FORMAT, SelectedTotal());
    m_TotalCost->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
}

void CNNRepair::ShowPlayerCash()
{
    wchar_t buffer[0x100];
    FormatGroupedNumber(buffer, (int)GetPlayerCredits(), IDS_CREDITS_DOLLAR);
    m_PlayerCash->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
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
                                         0.06f, 1.5f, IDS_REPAIR, FONT_ALIGN_CENTER, NO_TOOL_TIP,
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

    // Nine rows, 0.0282 apart, all in float (the item-name row's 0.141 is a double holding
    // 0.141f widened, so it is the same value).
    char name[0x100];
    for (int index = 0; index < REPAIR_ROWS; ++index)
    {
        float const step = (float)index * 0.0282f;
        float const checkY = 0.14f - step;
        float const rowY = 0.141f - step;
        float const damageY = 0.13f - step;
        Vector const smallObject = {0.014f, 0.014f, 0.0f};

        sprintf(name, "RepairCheckBox%d", index);
        {
            Vector const position = {-0.215f, checkY, 0.0f};
            m_CheckBoxes[index] = CreateToggleButtonControl(
                BUTTON_FLAG_NO_COLOR_CHANGE, name, CHECK_MESH, BLACK_BOX_MESH, SELECT_SOUND,
                nullptr, &position, nullptr, &smallObject, IDS_TIP_SELECT_UNSELECT_FOR_REPAIR,
                NO_TOOL_TIP);
        }
        sprintf(name, "RepairCheckBoxFrame%d", index);
        {
            Vector const position = {-0.215f, checkY, 0.0f};
            m_CheckBoxFrames[index] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, SELECT_SOUND,
                                                              &position, &smallObject, NO_TOOL_TIP,
                                                              NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        sprintf(name, "RepairIconFrames%d", index);
        {
            Vector const position = {-0.176f, rowY, 0.0f};
            m_IconFrames[index] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, SELECT_SOUND,
                                                          &position, &smallObject, NO_TOOL_TIP,
                                                          NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        sprintf(name, "RepairSmallIcons%d", index);
        {
            Vector const position = {-0.176f, rowY, -1.1f};
            Vector const zero = {0.0f, 0.0f, 0.0f};
            m_SmallIcons[index] = CreateStaticControl(
                STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_RENDER_TO_WINDOW |
                STATIC_FLAG_NO_CLEAR_RENDER,
                name, BLACK_BOX_MESH, &position, nullptr, &smallObject, &zero, 0x6e);
            // Not pickable.
            m_SmallIcons[index]->Flags &= ~WIN3D_PICKABLE;
        }
        sprintf(name, "RepairTextArea%d", index);
        {
            Vector const position = {0.02f, rowY, 0.0f};
            Vector const half = {0.171f, 0.014f, 0.0f};
            m_TextAreas[index] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, SELECT_SOUND,
                                                         &position, &half, NO_TOOL_TIP, NO_COMMAND,
                                                         WIRE_EDGE_DEFAULT);
        }
        sprintf(name, "RepairItemName%d", index);
        {
            Vector const position = {-0.01f, rowY, 0.0f};
            m_ItemNames[index] = CreateTextControl(name, "ItemName", &position, nullptr, 0.27f,
                                                   0.03f, 1.2f, IDS_NEURAL_NET, FONT_ALIGN_START,
                                                   NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        }
        sprintf(name, "RepairItemPrice%d", index);
        {
            Vector const position = {0.136f, rowY, 0.0f};
            m_ItemPrices[index] = CreateTextControl(name, "ItemName", &position, nullptr, 0.105f,
                                                    0.03f, 1.2f, IDS_CHANGE_VIEW, FONT_ALIGN_END,
                                                    NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        }
        sprintf(name, "RepairItemDamage%d", index);
        {
            Vector const position = {-0.176f, damageY, 0.001f};
            Vector const half = {0.014f, 0.002f, 0.0f};
            m_ItemDamages[index] = CreateCargoBarControl(name, "", &position, nullptr, &half,
                                                         WIN_HORIZONTAL, IDS_TIP_ITEM_HEALTH,
                                                         g_NNPaletteGreen, g_NNPaletteGreen);
            m_ItemDamages[index]->SetProperty(WIN_PROP_RENDER_FLAGS, RENDER_ARG_NO_WIRE_RENDER, 0);
        }
    }

    {
        Vector const position = {0.19f, 0.14f, -1.0f};
        m_Scroll = CreateUIScroll("RepairScroll", &position, 0.018f, 0.23f, 0, 5, REPAIR_ROWS, WIN_VERTICAL);
    }
    {
        Vector const position = {0.01f, 0.233f, 0.0f};
        CreateTextControl("RepairList", "PageHeader", &position, nullptr, 0.483f, 0.03f, 1.7f,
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
                                         0.03f, 1.4f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                         TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {-0.067f, -0.13f, 0.0f};
        CreateTextControl("RepairTotalCostText", "Normal", &position, nullptr, 0.15f, 0.03f, 1.2f,
                          IDS_TOTAL_COST, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {0.12f, -0.13f, 0.0f};
        m_TotalCost = CreateTextControl("RepairTotalCost", "Normal", &position, nullptr, 0.15f,
                                        0.03f, 1.2f, NO_TEXT, FONT_ALIGN_END, NO_TOOL_TIP,
                                        TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {0.005f, -0.195f, 0.0f};
        m_NotEnoughCash = CreateTextControl("RepairNotEnoughCash", "Normal", &position, nullptr,
                                            0.488f, 0.03f, 1.2f, IDS_ERR_NO_CREDITS_TO_REPAIR,
                                            FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        m_NotEnoughCash->Hide();
    }

    ShowPlayerCash();
    PushCancelHandler(0);
    return CWin3D::Create(newParent, data);
}

// A click on the icon or text toggles the same selection as a click on the check box.
// Retail: 0x004b3530
intptr_t CNNRepair::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    // Every path returns 0.
    switch (msg)
    {
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        int row = 0;
        for (; row < REPAIR_ROWS; ++row)
        {
            if (param2 == PointerArg(m_CheckBoxFrames[row]) ||
                param2 == PointerArg(m_IconFrames[row]) ||
                param2 == PointerArg(m_TextAreas[row]) || param2 == PointerArg(m_CheckBoxes[row]))
                break;
        }
        if (row == REPAIR_ROWS)
            return 0;
        if (msg == WIN_NOTIFY_HIGHLIGHT)
            m_Hovered = row;
        else if (m_Hovered == row)
            m_Hovered = NO_ROW;
        // The row's other controls get the same message.
        if (param2 != PointerArg(m_CheckBoxFrames[row]))
            m_CheckBoxFrames[row]->SetProperty(msg, 0, 0);
        if (param2 != PointerArg(m_CheckBoxes[row]))
            m_CheckBoxes[row]->SetProperty(msg, 0, 0);
        if (param2 != PointerArg(m_IconFrames[row]))
            m_IconFrames[row]->SetProperty(msg, 0, 0);
        if (param2 != PointerArg(m_TextAreas[row]))
            m_TextAreas[row]->SetProperty(msg, 0, 0);
        return 0;
    }
    case WIN_PROP_CLOSE_FROM_OUTSIDE:
    {
        // Closed from outside: no NavBar.
        HideAndDeactivate();
        CWin3D::Reparent(this, nullptr);
        CWin3D::DeleteTree(this);
        return 0;
    }
    case WIN_NOTIFY_TOGGLED:
    {
        // A check box changed; param3 == 0 checks its item. Every row is tested (no break); an item
        // index past the list is ignored (unsigned compare).
        for (int row = 0; row < REPAIR_ROWS; ++row)
        {
            if (param2 != PointerArg(m_CheckBoxes[row]))
                continue;
            unsigned const index = (unsigned)(m_ScrollOffset + row);
            if (index < m_Items.size())
                m_Items[index].Selected = (param3 == 0) ? 1 : 0;
        }
        ShowTotalCost();
        return 0;
    }
    case WIN_NOTIFY_SCROLL_VALUE:
    {
        if (param2 != PointerArg(m_Scroll))
            return 0;
        m_ScrollOffset = (int)param3;
        RefreshRows();
        return 0;
    }
    case WIN_PROP_PLACE_AT_OFFSET:
    {
        Vector const& target = *reinterpret_cast<Vector const*>(param2);
        SetOffset(target.x, target.y, target.z);
        SetPosition(&Placement.translation);
        PlayOrRewindUISoundSlot(UI_SOUND_WINDOW_OPEN);
        return 0;
    }
    case WIN_NOTIFY_CLICK:
    {
        // An icon frame or a text area toggles its row's check box: BUTTON_TOGGLE_PROP_SET_STATE
        // flips on its argument, so writing the state read back is the toggle.
        for (int row = 0; row < REPAIR_ROWS; ++row)
        {
            if (param2 != PointerArg(m_IconFrames[row]) && param2 != PointerArg(m_TextAreas[row]))
                continue;
            int state = 0;
            m_CheckBoxes[row]->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, PointerArg(&state), 0);
            m_CheckBoxes[row]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, (uintptr_t)state, 0);
            SetProperty(WIN_NOTIFY_TOGGLED, PointerArg(m_CheckBoxes[row]), (state != 0) ? 0u : 1u);
            return 0;
        }
        if (param2 == PointerArg(m_OkButton))
        {
            DoRepair();
            NNVoiceEnqueue(NN_VOICE_REPAIR_COMPLETE_ID, false);
            return 0;
        }
        if (param2 == PointerArg(m_CancelButton))
        {
            HideAndDeactivate();
            CWin3D::Reparent(this, nullptr);
            CNavBar::CloseBarService(false);
            CWin3D::DeleteTree(this);
            return 0;
        }
        if (param2 != PointerArg(m_ToggleChecks))
            return 0;

        for (size_t index = 0; index < m_Items.size(); ++index)
            m_Items[index].Selected = (m_Items[index].Selected == 0) ? 1 : 0;
        RefreshRows();
        ShowTotalCost();
        return 0;
    }
    default:
        return 0;
    }
}

// Rebuild the list in hull, collision group and equipment order, with every repair selected.
// Retail: 0x004b39b0
void CNNRepair::PopulateList()
{
    m_Items.clear();

    // The base's repair scale (BaseData::ShipRepairCost).
    float const repairScale = GetClientCurrentLocationBaseData()->ShipRepairCost;
    float const health = GetPlayerHealthScale();
    Archetype::CShipArchetype const* ship = nullptr;
    int hullCost = 0;
    unsigned const shipArchID = GetPlayerShipArchetypeID();
    if (shipArchID != 0)
    {
        ship = Archetype::GetShip(shipArchID);
        if (ship != nullptr)
        {
            float hullValue = ship->HitPts;
            if (s_HullCostFromShipPrice)
            {
                CGoodInfo const* const good = GoodListGet()->FindByShipArch(shipArchID);
                if (good != nullptr)
                    hullValue = good->Price;
            }
            hullCost = (int)((1.0 - (double)health) *
                                        (double)hullValue *
                                        (double)repairScale);
        }
    }

    // A damaged hull is listed with at least 1 (a negative cost is dropped); an undamaged one
    // only for a positive cost.
    bool addHull = false;
    if (health != 1.0f)
    {
        if (hullCost == 0)
        {
            hullCost = 1;
            addHull = true;
        }
        else
        {
            addHull = hullCost > 0;
        }
    }
    else
    {
        addHull = hullCost > 0;
    }
    if (addHull)
    {
        RepairItem item;
        memset(&item, 0, sizeof(item));
        item.Kind = REPAIR_ITEM_HULL;
        item.ID = 0;
        item.NameIDs = IDS_SHIP_HULL;
        item.Cost = hullCost;
        item.HealthPercent = (int)((double)health * 100.0);
        item.IconMesh = nullptr;
        item.IconMaterial = nullptr;
        item.Selected = 1;
        m_Items.push_back(item);
    }

    // Every collision group whose health is not exactly 1.0, cost at least 1. A group the ship
    // archetype does not have is left out.
    std::list<CollisionGroupDesc> const& groups = GetPlayerCollisionGroupList();
    for (std::list<CollisionGroupDesc>::const_iterator it = groups.begin(); it != groups.end(); ++it)
    {
        CollisionGroupDesc const& desc = *it;
        // The bits of the health are compared with those of 1.0f, not the value.
        if (BitCast<uint32_t>(desc.Health) == FULL_HEALTH_BITS)
            continue;
        int nameIDs = IDS_SHIP_COMPONENT;
        int cost = 0;
        if (ship != nullptr)
        {
            Archetype::CollisionGroup const* const group = ship->GetGroupByID(desc.ID);
            // When the ship archetype has no group with this id, the entry is left out of the
            // list, as GFShipApplyCollisionDamage leaves such a group out.
            if (group == nullptr)
                continue;
            nameIDs = (int)HUDCollisionGroupTypeIDs(group->Type);
            cost = (int)((1.0 - (double)desc.Health) *
                                    (double)group->HitPts *
                                    (double)repairScale);
        }
        if (cost == 0)
            cost = 1;

        RepairItem item;
        memset(&item, 0, sizeof(item));
        item.Kind = REPAIR_ITEM_COLLISION_GROUP;
        item.ID = desc.ID;
        item.NameIDs = nameIDs;
        item.Cost = cost;
        item.HealthPercent = (int)((double)desc.Health * 100.0);
        item.IconMesh = nullptr;
        item.IconMaterial = nullptr;
        item.Selected = 1;
        m_Items.push_back(item);
    }

    // A copy of the player's equipment, priced at the market of the base the player is in.
    EquipDescList const equipment(GetPlayerEquipDescList());
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    for (std::list<EquipDesc>::const_iterator it = equipment.begin(); it != equipment.end();
         ++it)
    {
        EquipDesc const& desc = *it;

        // Items without a hp type (HP_TYPE_COMMODITY) are never repaired.
        Archetype::CEquipmentArchetype const* weapon = nullptr;
        Archetype::CEquipmentArchetype const* shield = nullptr;
        if (ShipViewEquipmentHPClass(desc.ArchID, &weapon, &shield) == HP_TYPE_COMMODITY)
            continue;

        // A fraction of the market price, scaled by the damage and the count. Both prices are
        // widened as unsigned values; the cost is stored as float.
        unsigned const goodID = Arch2Good(desc.ArchID);
        int const marketPrice = (int)ClientMarketGetPrice(market, goodID);
        int const unitRepairCost = (int)(
            (double)(uint32_t)marketPrice * (double)s_EquipmentRepairFraction);
        float const stackRepairCost = (float)(
            (double)(uint32_t)unitRepairCost *
            (1.0 - (double)desc.Health) * (double)desc.Count);

        // Only list damaged equipment. Unnamed items are optional.
        Archetype::CEquipmentArchetype const* const arch = Archetype::GetEquipment(desc.ArchID);
        if (arch == nullptr)
            continue;
        int const idsName = arch->IDsName;
        if (idsName == 0 && !s_ListUnnamedEquipment)
            continue;
        if (desc.Health == 1.0f)
            continue;

        // Prefer the good's item icon, then its shop model with the companion's first
        // material; without a good the archetype's model with that material.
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
        RepairItem item;
        memset(&item, 0, sizeof(item));
        item.Kind = REPAIR_ITEM_EQUIPMENT;
        item.ID = desc.ID;
        item.NameIDs = idsName;
        item.Cost = cost;
        item.HealthPercent = (int)((double)desc.Health * 100.0);
        item.IconMesh = mesh;
        item.IconMaterial = material;
        item.Selected = 1;
        m_Items.insert(m_Items.end(), 1, item);
    }

    // -1 for an empty list.
    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)((int)m_Items.size() - 1));
}

// Retail: 0x004b3dd0
void CNNRepair::RefreshRows()
{
    wchar_t buffer[0x100];
    int row = 0;
    for (int index = m_ScrollOffset; (unsigned)index < m_Items.size(); ++index)
    {
        RepairItem const& item = m_Items[(unsigned)index];

        m_ItemNames[row]->Enable();
        m_ItemPrices[row]->Enable();
        m_CheckBoxes[row]->Enable();
        m_CheckBoxFrames[row]->Enable();
        m_IconFrames[row]->Enable();
        m_SmallIcons[row]->Show();
        m_TextAreas[row]->Enable();
        m_ItemDamages[row]->Show();

        m_ItemNames[row]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)item.NameIDs, 0);
        swprintf(buffer, _countof(buffer), COUNT_FORMAT, item.Cost);
        m_ItemPrices[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
        m_CheckBoxes[row]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, item.Selected, 0);

        if (item.IconMesh == nullptr)
            m_SmallIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(BLACK_BOX_MESH), 0);
        else
            m_SmallIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(item.IconMesh), PointerArg(item.IconMaterial));

        int const percent = item.HealthPercent;
        m_ItemDamages[row]->SetProperty(BAR_PROP_FILL, FULL_HEALTH_PERCENT, (uintptr_t)percent);
        m_ItemDamages[row]->SetProperty(BAR_PROP_COLOUR, PackRGBA(CCargoBarControl::HealthColour(percent)), 0);

        ++row;
        if (row >= REPAIR_ROWS)
            return;
    }

    // The rows past the list.
    for (; row < REPAIR_ROWS; ++row)
    {
        m_ItemNames[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_ItemNames[row]->Disable();
        m_ItemPrices[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_ItemPrices[row]->Disable();
        m_CheckBoxes[row]->Disable();
        m_CheckBoxFrames[row]->Disable();
        m_IconFrames[row]->Disable();
        m_TextAreas[row]->Disable();
        m_ItemDamages[row]->Hide();
        m_CheckBoxes[row]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, 0, 0);
        m_SmallIcons[row]->Hide();
    }
}

// Charge once, request hull repairs immediately and send each changed list as a whole.
// Retail: 0x004b40d0
void CNNRepair::DoRepair()
{
    // The credits are compared signed.
    int const total = SelectedTotal();
    if ((int)GetPlayerCredits() < total)
        return;

    ReqPlayerSpendCash(total);
    std::list<CollisionGroupDesc> groups(GetPlayerCollisionGroupList());
    EquipDescList equipment(GetPlayerEquipDescList());

    // The hull goes through the server at once; every group / item of the item's id is set to
    // 1.0 in the copies (no break).
    bool groupsChanged = false;
    bool equipmentChanged = false;
    for (size_t index = 0; index < m_Items.size(); ++index)
    {
        RepairItem const& item = m_Items[index];
        if (item.Selected == 0)
            continue;
        switch (item.Kind)
        {
        case REPAIR_ITEM_HULL:
            ReqPlayerHullStatus(1.0f);
            break;
        case REPAIR_ITEM_COLLISION_GROUP:
            for (std::list<CollisionGroupDesc>::iterator it = groups.begin(); it != groups.end(); ++it)
            {
                if (it->ID == item.ID)
                {
                    it->Health = 1.0f;
                    groupsChanged = true;
                }
            }
            break;
        case REPAIR_ITEM_EQUIPMENT:
            for (std::list<EquipDesc>::iterator it = equipment.begin();
                 it != equipment.end(); ++it)
            {
                if (it->ID == item.ID)
                {
                    it->SetStatus(1.0f);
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

    // With something checked, "not enough cash" shows exactly when the total is over the
    // credits (signed), and the OK button and caption when it is not.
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
        m_NotEnoughCash->SetProperty(WIN_PROP_HIDE, over ? 0u : 1u, 0);
        m_OkButton->SetProperty(WIN_PROP_HIDE, over ? 1u : 0u, 0);
        m_RepairText->SetProperty(WIN_PROP_HIDE, over ? 1u : 0u, 0);
    }

    // Draw the hovered frames above the other rows.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        child->DrawLayer = NN_LAYER_PANEL;
        if (m_Hovered < 0)
            continue;
        CWinControl* const control = child->AsWinControl();
        if (control == m_CheckBoxFrames[m_Hovered] || control == m_IconFrames[m_Hovered] ||
            control == m_TextAreas[m_Hovered])
            child->DrawLayer = NN_LAYER_HOVERED_ROW;
    }

    CWireStaticControl::JoinColumn(m_IconFrames, REPAIR_ROWS);
    CWireStaticControl::JoinColumn(m_TextAreas, REPAIR_ROWS);
    CWireStaticControl::JoinColumn(m_CheckBoxFrames, REPAIR_ROWS);
    CWinControl::Draw();
}

// The NavBar checks for damage even on unnamed equipment that the repair list may omit.
// Retail: 0x004b4510
bool CNNRepair::PlayerNeedsRepair()
{
    if (GetPlayerHealthScale() != 1.0f)
        return true;

    std::list<CollisionGroupDesc> const& groups = GetPlayerCollisionGroupList();
    for (std::list<CollisionGroupDesc>::const_iterator it = groups.begin(); it != groups.end(); ++it)
    {
        // The bits of the health are compared with those of 1.0f, not the value.
        if (BitCast<uint32_t>(it->Health) != FULL_HEALTH_BITS)
            return true;
    }

    // In a copy of the equipment, a damaged item with a hp type (not HP_TYPE_COMMODITY).
    EquipDescList const equipment(GetPlayerEquipDescList());
    for (std::list<EquipDesc>::const_iterator it = equipment.begin(); it != equipment.end();
         ++it)
    {
        if (it->Health == 1.0f)
            continue;
        Archetype::CEquipmentArchetype const* weapon = nullptr;
        Archetype::CEquipmentArchetype const* shield = nullptr;
        if (ShipViewEquipmentHPClass(it->ArchID, &weapon, &shield) != HP_TYPE_COMMODITY)
            return true;
    }
    return false;
}

// Rebuild on a change in hull health or either revision. Leaving the base destroys the window.
// Retail: 0x004b4670
void CNNRepair::Update()
{
    // Out of the base the window takes itself apart (no NavBar).
    if (GetClientLocationCurrentBase() == 0)
    {
        CWin3D::DeleteTree(this);
        return;
    }

    // Rebuild only when the equipment / collision revisions or the hull health changed.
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
    // USER_STACKABLE_CANCEL closes the window like the cancel button.
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    HideAndDeactivate();
    CWin3D::Reparent(this, nullptr);
    CNavBar::CloseBarService(false);
    CWin3D::DeleteTree(this);
    return true;
}
