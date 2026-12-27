// Creates the controls of the inventory window and finds them by their names.
//
// Retail: freelancer.exe, class NN_Inventory.

#include "NNInventoryInternal.h"

#include "NNCommodityByBase.h"
#include "Core/Player.h"
#include "Network/LoginMgr.h"              // g_Server
#include "GameFlow/LocationController.h"
#include "NNDealer.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Interface/Controls/WireControls.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Common/DecompExtended.h"
#include "Decomp/TextBuffer.h"

#include "EngBase/EngBase.h"

#include "Common/Archetype.h"
#include "Common/GoodList.h"
#include "Common/Hierarchy.h"
#include "Common/INIReader.h"
#include "Resources/StringIDs.h"

namespace
{
    const char* const SHOW_SHIP_MESH = "Interface\\neuronet\\inventory\\gotoship.3db";
    const char* const SHOW_LIST_MESH = "Interface\\neuronet\\inventory\\gotoinven.3db";

    void CreateFilterButton(CNNInventory* window, const char* name, const char* mesh,
                            const Vector& filterBase, float x, int toolTipIDs)
    {
        const Vector position = filterBase + Vector{x, -0.463f, 0.0f};
        const Vector halfExtents = {0.017f, 0.017f, 0.0f};
        window->CreateButtonControl(BUTTON_FLAG_ACTION, name, mesh, nullptr, "ui_filter_select",
                                    nullptr, &position, nullptr, &halfExtents, toolTipIDs,
                                    NO_TOOL_TIP, NO_COMMAND);
    }
} // namespace

// row counts from 0, the names of the controls from 1. priceX is the x of the price.
void CNNInventory::CreateItemRow(int row, const Vector& base, float priceX)
{
    char name[0x100];
    const int number = row + 1;

    FormatToBuffer(name, "ItemButton%d", number);
    const float rowY = (float)row * -0.068f;
    const float buttonY = rowY - 0.131f;
    {
        const Vector buttonPosition = base + Vector{0.067f, buttonY, 0.0f};
        const Vector buttonHalfExtents = {0.035f, 0.0335f, 0.0f};
        CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_item_select", &buttonPosition,
                                &buttonHalfExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    FormatToBuffer(name, "ItemView0%d", number);
    {
        const Vector viewPosition = base + Vector{0.248f, buttonY, 0.0f};
        const Vector viewHalfExtents = {0.138f, 0.034f, 0.0f};
        CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_item_select", &viewPosition,
                                &viewHalfExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    FormatToBuffer(name, "ItemMesh%d", number);
    {
        const Vector meshPosition = base + Vector{0.066999994f, buttonY, 0.0f};
        const Vector meshHalfExtents = {0.036f, 0.041f, 0.0f};
        const Vector meshStartYpr = {0.0f, 0.0f, 0.0f};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING |
            STATIC_FLAG_RENDER_TO_WINDOW | STATIC_FLAG_NO_CLEAR_RENDER,
            name, nullptr, &meshPosition, nullptr,
            &meshHalfExtents, &meshStartYpr, 0x50);
    }

    FormatToBuffer(name, "ItemName0%d", number);
    {
        const Vector namePosition = base + Vector{0.256f, rowY - 0.118f, 0.0f};
        CreateTextControl(name, "ItemName", &namePosition, nullptr, 0.27f, 0.04f, NO_TEXT,
                          FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    FormatToBuffer(name, "ItemQuantity0%d", number);
    const float quantityY = rowY - 0.148f;
    {
        const Vector quantityPosition = base + Vector{0.171f, quantityY, 0.0f};
        CreateTextControl(name, "ItemName", &quantityPosition, nullptr, 0.1f, 0.04f, NO_TEXT,
                          FONT_ALIGN_START, IDS_TIP_QUANTITY, TEXT_ANCHOR_CENTER);
    }

    FormatToBuffer(name, "EquipToggle%d", number);
    {
        const Vector togglePosition = base + Vector{0.047000002f, rowY - 0.11f, 0.001f};
        const Vector toggleHalfExtents = {0.012f, 0.012f, 0.0f};
        CreateToggleButtonControl(
            BUTTON_FLAGS_NONE, name, "Interface\\neuronet\\inventory\\unmount.3db",
            "Interface\\neuronet\\inventory\\mount.3db", nullptr, nullptr, &togglePosition,
            nullptr, &toggleHalfExtents, IDS_TIP_ITEM_IS_UNMOUNTED, IDS_TIP_ITEM_IS_MOUNTED);
    }

    // A bar without a mesh.
    FormatToBuffer(name, "ItemDamage%d", number);
    {
        const Vector damagePosition = base + Vector{0.066999994f, rowY - 0.158f, 0.001f};
        const Vector damageHalfExtents = {0.03f, 0.003f, 0.0f};
        CreateCargoBarControl(name, "", &damagePosition, nullptr, &damageHalfExtents,
                              WIN_HORIZONTAL, IDS_TIP_ITEM_HEALTH, NN_PALETTE_GREEN,
                              NN_PALETTE_GREEN);
    }

    FormatToBuffer(name, "ItemPrice0%d", number);
    {
        const Vector pricePosition = base + Vector{priceX, rowY - 0.152f, 0.0f};
        CreateTextControl(name, "ItemName", &pricePosition, nullptr, 0.12f, 0.04f,
                          IDS_UNIT_SELL_PRICE, FONT_ALIGN_END, IDS_UNIT_SELL_PRICE,
                          TEXT_ANCHOR_CENTER);
    }

    if (Dealer != nullptr && Dealer->TradeMode == TRADE_MODE_COMMODITY)
    {
        FormatToBuffer(name, "ItemGoodDeal0%d", number);
        const Vector dealPosition = base + Vector{0.365f, quantityY, 0.001f};
        const Vector dealHalfExtents = {0.012f, 0.012f, 0.0f};
        const Vector dealStartYpr = {0.0f, 0.0f, 0.0f};
        CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, name,
                            "Interface\\NeuroNet\\Inventory\\INV_green_square.3db",
                            &dealPosition, nullptr, &dealHalfExtents, &dealStartYpr);
    }

    FormatToBuffer(name, "CargoMissionText%d", number);
    {
        const Vector missionPosition = base + Vector{0.183f, buttonY, 0.0f};
        m_Rows[row].MissionText = CreateTextControl(name, "ItemName", &missionPosition, nullptr,
                                                    0.17f, 0.04f, NO_TEXT, FONT_ALIGN_END,
                                                    NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
}

void CNNInventory::CreateJettisonControls(const Vector& base)
{
    {
        const Vector jettisonPosition = base + Vector{0.42f, -0.076f, 0.0f};
        const Vector jettisonHalfExtents = {0.014f, 0.014f, 0.0f};
        CreateButtonControl(BUTTON_FLAG_ACTION, "JettisonButton",
                            "Interface\\NeuroNet\\Inventory\\INV_dump.3db", nullptr,
                            "ui_item_select", nullptr, &jettisonPosition, nullptr,
                            &jettisonHalfExtents, IDS_TIP_JETTISON_CARGO, NO_TOOL_TIP, NO_COMMAND);
    }

    {
        const Vector titlePosition = base + Vector{0.62f, -0.121f, 0.0f};
        m_QuantityControl[JETTISON_TITLE] = CreateTextControl(
            "Inv_Jettison_Title", "SubHeader", &titlePosition, nullptr, 0.26f, 0.016f,
            IDS_JETTISON_HOW_MANY, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    {
        const Vector sliderPosition = base + Vector{0.494f, -0.182f, 0.0f};
        CUIScroll* const slider = CreateUIScroll("JettisonQuantitySlider", &sliderPosition, 0.253f,
                                                 0.019f, 0, 5, 1, WIN_HORIZONTAL);
        m_QuantityControl[JETTISON_SLIDER] = slider;
        slider->SetStepMode(true);
        slider->SetPageField(1.0f);
    }
    {
        const Vector textPosition = base + Vector{0.706f, -0.258f, 0.0f};
        m_QuantityControl[JETTISON_LABEL] = CreateTextControl(
            "JettisonQuantityText", "Normal", &textPosition, nullptr, 0.384f, 0.06f, IDS_QUANTITY,
            FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    {
        const Vector editPosition = base + Vector{0.864f, -0.258f, 0.0f};
        m_QuantityControl[JETTISON_EDIT] = CreateEditControl(
            "JettisonQuantityEdit", "Normal", &editPosition, nullptr, 0.384f, 0.06f, NO_TEXT,
            FONT_ALIGN_START, NO_TOOL_TIP);
        m_QuantityControl[JETTISON_EDIT]->AllowEditing(QUANTITY_EDIT_MAX_LENGTH);
        m_QuantityControl[JETTISON_EDIT]->SetDigitsOnly(true);
    }
    const Vector jettisonButtonHalfExtents = {0.104f, 0.026f, 0.0f};
    {
        const Vector cancelPosition = base + Vector{0.621f, -0.319f, 0.0f};
        m_QuantityControl[JETTISON_CANCEL_BUTTON] = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "JettisonCancelButton", "ui_item_select", &cancelPosition,
            &jettisonButtonHalfExtents, IDS_TIP_DONT_JETTISON_THIS_ITEM, NO_COMMAND,
            WIRE_EDGE_DEFAULT);
        const Vector cancelTextPosition = base + Vector{0.52f, -0.297f, 0.0f};
        m_QuantityControl[JETTISON_CANCEL_TEXT] = CreateTextControl(
            "JettisonCancelText", "ButtonText", &cancelTextPosition, nullptr, 0.201f, 0.06f,
            IDS_DIALOG_CANCEL, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        const Vector acceptPosition = base + Vector{0.621f, -0.391f, 0.0f};
        m_QuantityControl[JETTISON_ACCEPT_BUTTON] = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "JettisonAcceptButton", "ui_item_select", &acceptPosition,
            &jettisonButtonHalfExtents, IDS_TIP_JETTISON_THIS_ITEM, NO_COMMAND, WIRE_EDGE_DEFAULT);
        const Vector acceptTextPosition = base + Vector{0.52f, -0.369f, 0.0f};
        m_QuantityControl[JETTISON_ACCEPT_TEXT] = CreateTextControl(
            "JettisonAcceptText", "ButtonText", &acceptTextPosition, nullptr, 0.201f, 0.06f,
            IDS_JETTISON, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    m_JettisonQuantity = 1;
    m_JettisonMaxQuantity = 100;
    ShowQuantityControls(false);
}

// Retail: 0x00478100
void CNNInventory::CreateControls()
{
    const bool ownWindow = Dealer == nullptr && !m_DealerMode;
    Vector base = {0.0f, 0.0f, 0.0f};
    Vector filterBase = {0.0f, 0.0f, 0.0f};
    if (Dealer != nullptr)
    {
        SetMesh("Interface\\NeuroNet\\Inventory\\INV_biginforcard.cmp", 0);
        HalfExtents = {0.66f, 0.397f, 0.0f};
        m_HitOffset = {0.64f, -0.398f, 0.0f};
    }
    else if (ownWindow)
    {
        SetMesh("Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp", 0);
        const Vector closePosition = {0.401f, 0.237f, 0.0f};
        const Vector closeHalfExtents = {0.02f, 0.02f, 0.0f};
        m_CloseButton = CreateButtonControl(
            BUTTON_FLAG_ACTION, "Inventory_Close", "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
            "ui_select_item", nullptr, &closePosition, nullptr, &closeHalfExtents, IDS_TIP_CLOSE,
            NO_TOOL_TIP, NO_COMMAND);
        WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);
        base = {-0.43f, 0.258f, 0.0f};
        filterBase = {-0.43f, 0.244f, 0.0f};
    }

    CreateTitle(base, ownWindow);

    const bool commodityDealer = Dealer != nullptr && Dealer->TradeMode == TRADE_MODE_COMMODITY;
    const float priceX = (commodityDealer ? 0.0f : 0.025f) + 0.293f;
    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        CreateItemRow(row, base, priceX);

    if (ownWindow)
    {
        const Vector infoOffset = {0.027f, 0.151f, 0.0f};
        CreateRichTextWin("InfoCard_Info", 0.36f, 0.31f, &infoOffset, RICH_TEXT_AUTO_SCROLLBAR);
    }

    const Vector scrollPosition = base + Vector{0.3989f, -0.099f, 0.0f};
    CreateUIScroll("Inventory_Scroll", &scrollPosition, 0.019f, 0.335f, 0, 5, 5, WIN_VERTICAL);

    CreateFilterButtons(filterBase);
    if (ownWindow)
        CreateTradeRouteButton(base);
    if (GetPlayerShipArchetypeID() != NO_ARCHETYPE_ID)
        CreateCargoBar(filterBase);
    CreateShipView(base, ownWindow);
    if (GetPlayerShipArchetypeID() != NO_ARCHETYPE_ID)
        CreateShipInfoControls(ownWindow);

    // Nothing can be jettisoned at a base.
    if (GetClientLocationCurrentBase() == NO_BASE_ID)
        CreateJettisonControls(base);
}

void CNNInventory::CreateTitle(const Vector& base, bool ownWindow)
{
    if (ownWindow)
    {
        const Vector titlePosition = {-0.42f, 0.261f, 0.0f};
        CreateTextControl("PlayerTitle", "PageHeader", &titlePosition, nullptr, 0.839f, 0.03f,
                          IDS_INVENTORY, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    else
    {
        const Vector titlePosition = base + Vector{0.219f, -0.039f, 0.0f};
        CreateTextControl("PlayerTitle", "PageHeader", &titlePosition, nullptr, 0.394f, 0.03f,
                          IDS_INVENTORY, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    const Vector cashPosition = base + Vector{0.219f, -0.072f, 0.0f};
    CreateTextControl("PlayerCash", "SubHeader", &cashPosition, nullptr, 0.394f, 0.03f, NO_TEXT,
                      FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
}

// The commodity dealer has no filters and the equipment dealer none for commodities. Without a
// ship the player's own inventory has none either.
void CNNInventory::CreateFilterButtons(const Vector& filterBase)
{
    bool showFilters = GetPlayerShipArchetypeID() != NO_ARCHETYPE_ID;
    bool showCommodity = showFilters;
    if (Dealer != nullptr)
    {
        showFilters = Dealer->TradeMode != TRADE_MODE_COMMODITY;
        showCommodity = showFilters && Dealer->TradeMode != TRADE_MODE_EQUIPMENT;
    }

    if (showFilters)
    {
        CreateFilterButton(this, "Filter_Weapons",
                           "Interface\\NeuroNet\\Inventory\\weaponsicon.3db", filterBase, 0.226f,
                           IDS_TIP_WEAPONS);
        CreateFilterButton(this, "Filter_Ammo", "Interface\\NeuroNet\\Inventory\\ammo.3db",
                           filterBase, 0.26f, IDS_TIP_AMMUNITION);
        CreateFilterButton(this, "Filter_Equipment",
                           "Interface\\NeuroNet\\Inventory\\equipmenticon.3db", filterBase, 0.294f,
                           IDS_TIP_EXTERNAL_EQUIPMENT);
        CreateFilterButton(this, "Filter_CargoBay",
                           "Interface\\NeuroNet\\Inventory\\cargobay.3db", filterBase, 0.33f,
                           IDS_TIP_INTERNAL_EQUIPMENT);
    }
    if (showCommodity)
        CreateFilterButton(this, "Filter_Commodity",
                           "Interface\\NeuroNet\\Inventory\\commodities.3db", filterBase, 0.364f,
                           IDS_TIP_COMMODITIES);
}

void CNNInventory::CreateTradeRouteButton(const Vector& base)
{
    const Vector position = base + Vector{0.641f, -0.455f, 0.0f};
    const Vector halfExtents = {0.146f, 0.026f, 0.0f};
    m_TradeRouteButton = CreateWireButtonControl(
        WIRE_FLAGS_NONE, "TradeRouteButton", "ui_item_select", &position, &halfExtents,
        IDS_TIP_DISPLAY_KNOWN_TRADE_ROUTES, NO_COMMAND, WIRE_EDGE_DEFAULT);
    const Vector textPosition = base + Vector{0.54f, -0.433f, 0.0f};
    m_TradeRouteText = CreateTextControl("TradeRouteText", "ButtonText", &textPosition, nullptr,
                                         0.201f, 0.06f, IDS_TRADE_ROUTES, FONT_ALIGN_CENTER,
                                         NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
}

// DrawCargoBar draws the hidden bars over parts of the full one.
void CNNInventory::CreateCargoBar(const Vector& filterBase)
{
    const Vector barPosition = filterBase + Vector{0.0984f, -0.453f, 0.0f};
    const Vector fullHalfExtents = {0.06f, 0.014f, 0.0f};
    const Vector zeroVector = {0.0f, 0.0f, 0.0f};
    m_FullCargoBar = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "Full_Cargobar",
        "Interface\\NeuroNet\\Inventory\\cargofull.3db", &barPosition, nullptr, &fullHalfExtents,
        &zeroVector);
    m_FullCargoBar->SetToolTipIDs(IDS_CARGO_SPACE);
    m_EmptyCargoBar = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "Empty_Cargobar",
        "Interface\\NeuroNet\\Inventory\\cargoempty.3db", &barPosition, nullptr, &zeroVector,
        &zeroVector);
    m_EmptyCargoBar->Hide();
    m_SelectedCargoBar = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "SelectedCargobar",
        "Interface\\NeuroNet\\Inventory\\cargoselected.3db", &barPosition, nullptr, &zeroVector,
        &zeroVector);
    m_SelectedCargoBar->Hide();

    const Vector labelPosition = filterBase + Vector{0.166f, -0.489f, 0.0f};
    m_CargoLabel = CreateTextControl("CargoLabel", "Normal", &labelPosition, nullptr, 0.26f, 0.06f,
                                     IDS_CARGO_SPACE, FONT_ALIGN_START, NO_TOOL_TIP,
                                     TEXT_ANCHOR_CENTER);
}

void CNNInventory::CreateShipView(const Vector& base, bool ownWindow)
{
    const Vector viewPosition = base + Vector{0.25f, -0.245f, 0.0f};
    const Vector viewSize = {0.13f, -0.147f, 0.0f};
    const Vector zeroVector = {0.0f, 0.0f, 0.0f};
    CWinControl* const view = CreateShipViewControl(
        "ShipView_Control", &zeroVector, &viewPosition, &zeroVector, &viewSize, nullptr);
    view->HideAndDeactivate();

    // The scanner shows the cargo of another ship, and a commodity dealer has nothing to mount.
    if (GetPlayerShipArchetypeID() != NO_ARCHETYPE_ID && !IsScanner() &&
        (Dealer == nullptr || Dealer->TradeMode != TRADE_MODE_COMMODITY))
        CreateShipViewControls(base, ownWindow);
}

// The original has the texts and meshes for these controls but does not create them. The frame is as
// large as the five boxes of the rows, which it replaces.
void CNNInventory::CreateShipViewControls(const Vector& base, bool ownWindow)
{
    m_Ship.FitView = true;

    const Vector framePosition = base + Vector{0.248f, -0.267f, 0.0f};
    const Vector frameHalfExtents = {0.138f, 0.17f, 0.0f};
    m_ShipViewFrame = CreateWireStaticControl(WIRE_FLAGS_NONE, "ShipView_Frame", &framePosition,
                                              &frameHalfExtents, NO_TOOL_TIP, WIRE_EDGE_DEFAULT);
    const Vector hullPosition = base + Vector{0.248f, -0.433f, 0.0f};
    const Vector hullHalfExtents = {0.137f, 0.005f, 0.0f};
    m_ShipViewHull = CreateCargoBarControl("ShipView_DamageBar", "", &hullPosition, nullptr,
                                           &hullHalfExtents, WIN_HORIZONTAL, IDS_TIP_SHIP_HULL_HEALTH,
                                           NN_PALETTE_GREEN, NN_PALETTE_GREEN);
    const Vector namePosition = base + Vector{0.248f, -0.403f, 0.0f};
    m_ShipViewName = CreateTextControl("ShipView_Name", "SubHeader", &namePosition, nullptr, 0.252f,
                                       0.016f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                       TEXT_ANCHOR_CENTER);

    const Vector togglePosition =
        base + (ownWindow ? Vector{0.797f, -0.073f, 0.0f} : Vector{0.3989f, -0.072f, 0.0f});
    const Vector toolHalfExtents = {0.012f, 0.012f, 0.0f};
    m_ShipViewToggle = CreateToggleButtonControl(
        BUTTON_FLAGS_NONE, "ShipView_Toggle", SHOW_SHIP_MESH, SHOW_LIST_MESH,
        "ui_shipview_select", nullptr, &togglePosition, nullptr, &toolHalfExtents, IDS_TIP_SHIP_VIEW,
        IDS_TIP_SHIP_INVENTORY);

    if (!ownWindow)
        return;
    const Vector infoPosition = base + Vector{0.8275f, -0.073f, 0.0f};
    CreateButtonControl(
        BUTTON_FLAG_ACTION, "ShipView_Info", "Interface\\NeuroNet\\Inventory\\question.3db",
        nullptr, "ui_open_infocard", nullptr, &infoPosition, nullptr, &toolHalfExtents,
        IDS_TIP_VIEW_SHIP_INFOCARD, NO_TOOL_TIP, NO_COMMAND);
}

// The own window has a title above the info card, the ship and equipment dealer a button that opens
// the card.
void CNNInventory::CreateShipInfoControls(bool ownWindow)
{
    if (ownWindow)
    {
        const Vector titlePosition = {0.027f, 0.202f, 0.0f};
        m_InfoCardTitle = CreateTextControl(
            "Infocard_Title", "SubHeader", &titlePosition, nullptr, 0.364f, 0.016f,
            IDS_SHIP_INFOCARD, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    else if (Dealer != nullptr && Dealer->TradeMode != TRADE_MODE_COMMODITY)
    {
        const Vector infoPosition = {0.478f, -0.424f, 0.388f};
        const Vector infoHalfExtents = {0.012f, 0.012f, 0.0f};
        CreateButtonControl(
            BUTTON_FLAG_ACTION, "ShipView_Info", "Interface\\NeuroNet\\Inventory\\question.3db",
            nullptr, "ui_open_infocard", nullptr, &infoPosition, nullptr, &infoHalfExtents,
            IDS_TIP_VIEW_SHIP_INFOCARD, NO_TOOL_TIP, NO_COMMAND);
    }
}

// The controls of the rows are found by their names.
// Retail: 0x0047b410
void CNNInventory::BindControls()
{
    m_NeedBind = false;
    CreateControls();

    m_InventoryScroll = FindChild("Inventory_Scroll");
    m_PlayerCash = FindChild("PlayerCash");
    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        const auto findControl = [this, row](const char* format)
        {
            char name[0x20];
            FormatToBuffer(name, format, row + 1);
            return FindChild(name);
        };
        ItemRowControls& controls = m_Rows[row];
        controls.IconFrame = findControl("ItemButton%d");
        controls.Box = findControl("ItemView0%d");
        controls.Icon = findControl("ItemMesh%d");
        controls.Name = findControl("ItemName0%d");
        controls.Quantity = findControl("ItemQuantity0%d");
        controls.MountToggle = findControl("EquipToggle%d");
        controls.Health = findControl("ItemDamage%d");
        controls.Price = findControl("ItemPrice0%d");
        controls.DealIcon = findControl("ItemGoodDeal0%d");

        if (controls.DealIcon != nullptr)
            controls.DealIcon->HitPriority = 100;
        if (controls.MissionText != nullptr)
            controls.MissionText->HitPriority = 100;
        if (controls.Health != nullptr)
            controls.Health->SetRenderFlags(STATIC_FLAG_NO_WIRE_RENDER);
        if (controls.MountToggle != nullptr)
        {
            controls.MountToggle->HitPriority = 100;
            controls.MountToggle->SetDrawInactive(true);
        }
        if (controls.IconFrame != nullptr)
            controls.IconFrame->SetGlow(true);
    }

    m_InfoCardInfo = static_cast<CRichTextWin*>(FindChild("InfoCard_Info"));

    m_FilterWeapons = FindChild("Filter_Weapons");
    m_FilterCargoBay = FindChild("Filter_CargoBay");
    m_FilterEquipment = FindChild("Filter_Equipment");
    m_FilterCommodity = FindChild("Filter_Commodity");
    m_FilterAmmo = FindChild("Filter_Ammo");

    m_Ship.InfoText = FindChild("ShipView_Info");
    m_Ship.ShipView = static_cast<CShipViewControl*>(FindChild("ShipView_Control"));

    SetMode(g_NNInventoryLastMode, true);

    m_JettisonButton = FindChild("JettisonButton");
    m_Ship.ShipArchID = GetPlayerShipArchetypeID();
    m_Ship.LoadShip(&GetPlayerEquipDescList(), true);
    if (!m_DealerMode)
        m_Ship.ShipView->BuildHardpointList();
    RefreshItemList(true);

    m_PlayerTitle = FindChild("PlayerTitle");
    if (!m_DealerMode && Dealer == nullptr)
        m_ShowShipInfoCard = true;
}
