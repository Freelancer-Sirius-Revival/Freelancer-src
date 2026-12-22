// The ship dealer window: Create, the ship rows and info panes, the update, drawing, key input
// and property handling. See NNShipTrader.h.
//
// Retail: freelancer.exe, class NN_ShipTrader.

#include "NNShipTrader.h"

#include "Core/Player.h"
#include "BaseMarket.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "NNDealer.h"
#include "GameFlow/NavBar.h"
#include "NNInventory.h"           // resale values
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Resources/StringIDs.h"
#include "Common/FLIDMaker.h"

#include <list>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

CWinfactory<CNNShipTrader> g_NNShipTraderFactory("NN_ShipTrader");

// Constants local to this file.
namespace
{
    // Archetype::CShipArchetype::ShipClass runs 0..SHIP_CLASS_COUNT-1; a class outside is shown
    // as class 0.
    constexpr int SHIP_CLASS_COUNT = 4;
    // The draw layers of the row frames in Draw: other controls, the hovered row's frames, the
    // selected row's frames.
    constexpr unsigned UNMARKED_DRAW_LAYER = 0;
    constexpr unsigned HOVERED_ROW_DRAW_LAYER = 1;
    constexpr unsigned SELECTED_ROW_DRAW_LAYER = 2;
} // namespace

// Helpers local to this file.
namespace
{
    char const SHIP_TRADER_MESH[] = "Interface\\NeuroNet\\Inventory\\INV_biginforcard.cmp";
    char const SHIP_TRADER_CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    char const WELCOME_LINE_MESH[] = "Interface\\NeuroNet\\Inventory\\partitionline.3db";

    // The class captions of Archetype::CShipArchetype::ShipClass; only this window reads them.
    int s_ShipTraderClassIDs[SHIP_CLASS_COUNT] = {
        IDS_LIGHT_FIGHTER, IDS_HEAVY_FIGHTER, IDS_FREIGHTER, IDS_VERY_HEAVY_FIGHTER};

    // The 3D view's spin, about the vertical, the side and the long axis ([ShipDealer]
    // preview_spin_yaw / _pitch / _roll).
    float s_PreviewSpinYaw = 0.0f;
    float s_PreviewSpinPitch = 0.0f;
    float s_PreviewSpinRoll = 0.0f;
    // The selected ship's orientation in the 3D view ([ShipDealer] preview_yaw / _pitch /
    // _roll).
    float s_PreviewYaw = 162.581f;
    float s_PreviewPitch = -71.6442f;
    float s_PreviewRoll = 0.0f;

    const DecompExtended::Key SHIP_DEALER_KEYS[] = {
        DecompExtended::Float("ShipDealer", "preview_spin_yaw", &s_PreviewSpinYaw, 0.0f,
                            DecompExtended::SIDE_CLIENT, "degrees per second",
                            "Turn rate of the ship in the ship dealer's view about its vertical "
                            "axis."),
        DecompExtended::Float("ShipDealer", "preview_spin_pitch", &s_PreviewSpinPitch, 0.0f,
                            DecompExtended::SIDE_CLIENT, "degrees per second",
                            "Turn rate of the ship in the ship dealer's view about its side "
                            "axis."),
        DecompExtended::Float("ShipDealer", "preview_spin_roll", &s_PreviewSpinRoll, 0.0f,
                            DecompExtended::SIDE_CLIENT, "degrees per second",
                            "Turn rate of the ship in the ship dealer's view about its long "
                            "axis."),
        DecompExtended::Float("ShipDealer", "preview_yaw", &s_PreviewYaw, 162.581f,
                            DecompExtended::SIDE_CLIENT, "degrees",
                            "Turn about the vertical axis of a ship selected in the ship "
                            "dealer's view."),
        DecompExtended::Float("ShipDealer", "preview_pitch", &s_PreviewPitch, -71.6442f,
                            DecompExtended::SIDE_CLIENT, "degrees",
                            "Turn about the side axis of a ship selected in the ship dealer's "
                            "view."),
        DecompExtended::Float("ShipDealer", "preview_roll", &s_PreviewRoll, 0.0f,
                            DecompExtended::SIDE_CLIENT, "degrees",
                            "Turn about the long axis of a ship selected in the ship dealer's "
                            "view."),
    };

    DecompExtended::Registration s_ShipDealerKeysRegistration(SHIP_DEALER_KEYS);

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    // Applied to m_WelcomeText / m_WelcomeHelp / m_ErrorHelp after they are created: the label's
    // font string goes multi-line and drops its layout, unless it already is.
    void MakeMultiLine(CWinControl* control)
    {
        FontString* const text = static_cast<CNNTextControl*>(control)->GetFontString();
        text->EnableMultiLine();
    }

    // A TEXT_STYLE_BODY style node and the ids text -- the three info panes of SelectRow.
    void BuildInfoText(RenderDisplayList& text, int ids)
    {
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        LoadIDsIntoRdl((unsigned)ids, text); // result not read
    }
} // namespace

CNNShipTrader::CNNShipTrader()
{
    // Nothing is written before Create.
}

// Retail: 0x004b9800
CNNShipTrader::~CNNShipTrader()
{
    // The base destructors do all of it.
}

// Price the first three packages, including addons. The player can trade in both hull and loadout.
// Retail: 0x004b7440
bool CNNShipTrader::Create(CWin3D* newParent, void* data)
{
    // The ships (market category 3) of the player's base market.
    ClientMarket const* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> ships;
    m_RowCount = ClientMarketCollectCategory(market, &ships, GOOD_CATEGORY_SHIP);
    if (m_RowCount == 0)
        return false;

    m_Hovered = NO_ROW;
    m_Selected = NO_ROW;
    m_DragStart = true;
    SetMesh(SHIP_TRADER_MESH, 0);
    HalfExtents = {0.66f, 0.64f, 0.0f};
    m_HitOffset = {0.64f, -0.27f, 0.0f};

    {
        Vector const position = {1.25f, -0.04f, 0.0f};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_CancelButton = CreateButtonControl(BUTTON_FLAGS_NONE, "ShipTraderCancelButton",
                                             SHIP_TRADER_CLOSE_MESH, nullptr, "ui_select_item",
                                             nullptr, &position, nullptr, &half, IDS_DIALOG_CANCEL,
                                             NO_TOOL_TIP, NO_COMMAND);
    }

    // At most three rows.
    if (m_RowCount > MAX_SHIP_ROWS)
        m_RowCount = MAX_SHIP_ROWS;

    char name[64];
    wchar_t priceText[0x100];
    std::list<ClientMarketGood const*>::const_iterator node = ships.begin();
    for (int row = 0; row < m_RowCount; ++row)
    {
        int nameIDs = 0;
        int price = 0;
        unsigned const goodID = (*node)->Info.GoodID;
        m_RowGoodIDs[row] = goodID;
        CGoodInfo const* const package = GoodList::FindByID(goodID);
        m_RowPackages[row] = package;
        m_RowShipClasses[row] = 0;
        // A package whose hull good or ship archetype is missing gives a row without a ship, as
        // an unknown package does.
        CGoodInfo const* hull = nullptr;
        Archetype::CShipArchetype const* ship = nullptr;
        if (package != nullptr)
        {
            hull = GoodList::FindByID(package->HullGoodID);
            if (hull != nullptr)
                ship = Archetype::GetShip(hull->ShipArchID);
            if (ship == nullptr)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: ship package %u has no hull good or ship archetype; "
                      "the dealer row stays empty\n",
                      __FILE__, __LINE__, goodID);
                m_RowPackages[row] = nullptr;
            }
        }
        if (ship != nullptr)
        {
            m_RowShipClasses[row] = ship->ShipClass;
            if (m_RowShipClasses[row] < 0 || m_RowShipClasses[row] >= SHIP_CLASS_COUNT)
                m_RowShipClasses[row] = 0;

            nameIDs = ship->IDsName;
            price = (int)ClientMarketGetPrice(market, hull->ID);

            // Plus every addon of the package (AddonLow) that is a good:
            // (int)(price * health) * count.
            for (std::vector<EquipDesc>::const_iterator it = package->AddonLow.begin();
                 it != package->AddonLow.end(); ++it)
            {
                unsigned const addonGood = Arch2Good(it->ArchID);
                if ((addonGood & FLIDMaker::ID_VALUE_MASK) == 0)
                    continue;
                int const unit = (int)(
                    (double)ClientMarketGetPrice(market, addonGood) *
                    (double)it->Health);
                price += it->Count * unit;
            }

            GoodInfoList const* const goods = GoodListGet();
            CGoodInfo const* shipGood = nullptr;
            if (goods != nullptr)
                shipGood = goods->FindByShipArch(hull->ShipArchID);
            if (shipGood != nullptr)
            {
                sprintf(name, "ShipTraderShipMesh%d", row);
                Vector const position = {
                    0.277f,
                    (float)(0.13f - (double)row * 0.068f),                            
                    -1.288f};
                Vector const half = {0.036f, 0.041f, 0.0f};
                Vector const zero = {0.0f, 0.0f, 0.0f};
                m_ShipMeshes[row] = CreateStaticControl(
                    STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING |
                    STATIC_FLAG_RENDER_TO_WINDOW | STATIC_FLAG_NO_CLEAR_RENDER,
                    name, shipGood->ItemIcon.Value, &position, nullptr, &half, &zero, 0x50);
                m_ShipMeshes[row]->Flags &= ~WIN3D_PICKABLE;
                m_RowMeshPaths[row] = shipGood->ItemIcon.Value;
            }
        }

        // The row offset is stored as a float first.
        float const rowStep = (float)((double)row * 0.068f);
        float const frameY = (float)(-0.2f - (double)rowStep);
        {
            sprintf(name, "ShipTraderShipNameIconFrame%d", row);
            Vector const position = {0.916f, frameY, 0.0f};
            Vector const half = {0.035f, 0.0335f, 0.0f};
            m_NameIconFrames[row] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                            &position, &half, NO_TOOL_TIP,
                                                            NO_COMMAND, WIRE_EDGE_DEFAULT);
        }

        {
            sprintf(name, "ShipTraderShipNameFrame%d", row);
            Vector const position = {1.098f, frameY, 0.0f};
            Vector const half = {0.138f, 0.034f, 0.0f};
            m_NameFrames[row] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                        &position, &half, NO_TOOL_TIP, NO_COMMAND,
                                                        WIRE_EDGE_DEFAULT);
        }

        {
            sprintf(name, "ShipTraderShipName%d", row);
            Vector const position = {
                0.97f, (float)(-0.167f - (double)rowStep), 0.0f};
            m_ShipNames[row] = CreateTextControl(name, "ItemName", &position, nullptr, 0.264f,
                                                 0.03f, 1.6f, (unsigned)nameIDs, FONT_ALIGN_START,
                                                 NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
            m_RowNameIDs[row] = nameIDs;
        }

        // The class; its y is kept for the price.
        float const classY = (float)(-0.195f - (double)rowStep);
        {
            sprintf(name, "ShipTraderShipClass%d", row);
            Vector const position = {0.97f, classY, 0.0f};
            m_RowClassTexts[row] = CreateTextControl(
                name, "ItemName", &position, nullptr, 0.15f, 0.03f, 1.6f,
                (unsigned)s_ShipTraderClassIDs[m_RowShipClasses[row]], FONT_ALIGN_START,
                NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        }

        // The price is created with the name's ids, then given the formatted price.
        {
            sprintf(name, "ShipTraderShipPrice%d", row);
            Vector const position = {1.078f, classY, 0.0f};
            m_ShipPrices[row] = CreateTextControl(name, "ItemName", &position, nullptr, 0.153f,
                                                  0.03f, 1.6f, (unsigned)nameIDs, FONT_ALIGN_END,
                                                  NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
            FormatGroupedNumber(priceText, price, -1);
            m_ShipPrices[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(priceText), 0);
        }

        m_RowPrices[row] = price;
        ++node;
    }

    // The 3D view.
    {
        Vector const rotSpeed = {s_PreviewSpinYaw, s_PreviewSpinPitch, s_PreviewSpinRoll};
        Vector const viewOffset = {0.005f, 0.078f, -1.288f};
        Vector const ypr = {0.0f, 0.0f, 0.0f};
        Vector const viewSize = {0.18f, -0.162f, 0.0f};
        ColorRGBA8 const rectColor = {0x0c, 0xdc, 0xff, 0xff}; // light blue
        ColorRGBA8 const wireColor = {0xff, 0xff, 0xff, 0xff};
        m_ShipView = CreateShipViewControl(
            "ShipTrader3DShip", &rotSpeed, &viewOffset, &ypr, &viewSize, nullptr, false, false,
            rectColor, wireColor);
    }

    {
        Vector const position = {0.647f, -0.031f, 0.0f};
        m_ViewName = CreateTextControl("ShipTraderViewName", "PageHeader", &position, nullptr,
                                       0.367f, 0.03f, 1.6f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                       TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {0.647f, -0.07f, 0.0f};
        m_ViewClass = CreateTextControl("ShipTraderViewClass", "SubHeader", &position, nullptr,
                                        0.367f, 0.03f, 1.6f, NO_TEXT, FONT_ALIGN_CENTER,
                                        NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    {
        Vector const position = {0.642f, -0.472f, 0.0f};
        Vector const half = {0.15f, 0.026f, 0.0f};
        m_BuyButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "ShipTraderBuyButton", "ui_select_item", &position, &half,
            IDS_TIP_SELECT_SHIP_PURCHASE_PROCEED_EQUIPMENT, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }
    {
        Vector const position = {0.64f, -0.465f, 0.0f};
        m_BuyText = CreateTextControl("ShipTraderBuytext", "ButtonText", &position, nullptr, 0.198f,
                                      0.03f, 1.6f, IDS_SELECT_SHIP, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                      TEXT_ANCHOR_CENTER);
    }

    {
        Vector const offset = {-0.42f, -0.164f, -1.0f};
        m_InfoFacts = CreateRichTextWin("ShipInfoCard_Facts", 0.4f, 0.2f, &offset,
                                        RICH_TEXT_AUTO_SCROLLBAR);
    }
    {
        Vector const offset = {0.01f, -0.164f, -1.0f};
        m_InfoStats = CreateRichTextWin("ShipInfoCard_Stats", 0.24f, 0.2f, &offset,
                                        RICH_TEXT_AUTO_SCROLLBAR);
    }
    {
        Vector const offset = {0.27f, -0.164f, -1.0f};
        m_InfoValues = CreateRichTextWin("ShipInfoCard_Values", 0.14f, 0.2f, &offset,
                                         RICH_TEXT_AUTO_SCROLLBAR);
    }

    {
        Vector const position = {0.23f, -0.137f, 0.0f};
        m_PlayerCash = CreateTextControl("PlayerCash", "Normal", &position, nullptr, 0.413f, 0.03f,
                                         1.6f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                         TEXT_ANCHOR_CENTER);
        wchar_t cashText[0x100];
        FormatGroupedNumber(cashText, (int)GetPlayerCredits(), IDS_CREDITS_DOLLAR);
        m_PlayerCash->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(cashText), 0);
    }

    // The title (not kept).
    {
        Vector const position = {1.07f, -0.085f, 0.0f};
        CreateTextControl("ShipTraderTitle", "PageHeader", &position, nullptr, 0.422f, 0.03f, 1.6f,
                          IDS_DEALER_SHIPS, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    // The player's current ship.
    m_CurrentShipButton = nullptr;
    m_CurrentShipFrame = nullptr;
    unsigned const playerShipArchID = GetPlayerShipArchetypeID();
    if (playerShipArchID != 0)
    {
        {
            Vector const position = {0.235f, -0.085f, 0.0f};
            CreateTextControl("ShipTraderCurrentShipText", "PageHeader", &position, nullptr, 0.41f,
                              0.03f, 1.6f, IDS_PLAYER_SHIP, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                              TEXT_ANCHOR_CENTER);
        }
        Archetype::CShipArchetype const* const ship = Archetype::GetShip(playerShipArchID);
        if (ship != nullptr)
        {
            GoodInfoList const* const goods = GoodListGet();
            if (goods != nullptr)
            {
                CGoodInfo const* const shipGood = goods->FindByShipArch(playerShipArchID);
                if (shipGood != nullptr)
                {
                    Vector const position = {-0.557f, 0.13f, -1.288f};
                    Vector const half = {0.035f, 0.041f, 0.0f};
                    Vector const zero = {0.0f, 0.0f, 0.0f};
                    m_CurrentShipMesh = CreateStaticControl(
                        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING |
                        STATIC_FLAG_RENDER_TO_WINDOW | STATIC_FLAG_NO_CLEAR_RENDER,
                        "ShipTraderCurrentShipMesh", shipGood->ItemIcon.Value, &position, nullptr,
                        &half, &zero, 0x50);
                    m_CurrentShipMesh->Flags &= ~WIN3D_PICKABLE;
                }
            }

            {
                Vector const position = {0.082f, -0.2f, 0.0f};
                Vector const half = {0.035f, 0.0335f, 0.0f};
                m_CurrentShipButton = CreateWireButtonControl(
                    WIRE_FLAGS_NONE, "ShipTraderCurrentShip", "ui_item_select", &position, &half,
                    NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
            }
            {
                Vector const position = {0.264f, -0.2f, 0.0f};
                Vector const half = {0.138f, 0.034f, 0.0f};
                m_CurrentShipFrame = CreateWireButtonControl(
                    WIRE_FLAGS_NONE, "ShipTraderCurrentShipFrame", "ui_item_select", &position,
                    &half, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
            }

            // The name (not kept).
            {
                Vector const position = {0.135f, -0.167f, 0.0f};
                CreateTextControl("ShipTraderCurrentShipName", "ItemName", &position, nullptr,
                                  0.26f, 0.03f, 1.6f, (unsigned)ship->IDsName, FONT_ALIGN_START,
                                  NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
            }

            // The class (not kept).
            m_CurrentShipClass = ship->ShipClass;
            if (m_CurrentShipClass < 0 || m_CurrentShipClass >= SHIP_CLASS_COUNT)
                m_CurrentShipClass = 0;
            {
                Vector const position = {0.135f, -0.198f, 0.0f};
                CreateTextControl("ShipTraderCurrentShipClass", "ItemName", &position, nullptr,
                                  0.146f, 0.03f, 1.6f,
                                  (unsigned)s_ShipTraderClassIDs[m_CurrentShipClass],
                                  FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
            }

            // What the market pays for it.
            int const shipValue = NNShipResaleValue(playerShipArchID, true);
            Vector const position = {0.258f, -0.198f, 0.0f};
            CWinControl* const priceControl = CreateTextControl(
                "ShipTraderCurrentShipPrice", "ItemName", &position, nullptr, 0.14f, 0.03f, 1.6f,
                IDS_BLANK, FONT_ALIGN_END, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
            wchar_t valueText[0x100];
            FormatGroupedNumber(valueText, shipValue, -1);
            priceControl->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(valueText), 0);
        }
    }

    // The view and the buy controls start hidden.
    m_ShipView->Hide();
    m_BuyButton->Hide();
    m_BuyText->Hide();
    m_ViewName->Hide();
    m_ViewClass->Hide();

    {
        Vector const position = {0.645f, -0.061f, 0.0f};
        m_WelcomeText = CreateTextControl("WelcomeText", "SubHeader", &position, nullptr, 0.37f,
                                          0.06f, 1.6f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                          TEXT_ANCHOR_CENTER);
        MakeMultiLine(m_WelcomeText);
    }

    {
        Vector const position = {0.0f, 0.159f, -1.288f};
        Vector const zero = {0.0f, 0.0f, 0.0f};
        m_WelcomeLine = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "WelcomeLine",
            WELCOME_LINE_MESH, &position, nullptr, &zero, &zero);
    }

    {
        Vector const position = {0.657f, -0.217f, 0.0f};
        m_WelcomeHelp = CreateTextControl("WelcomeHelp", "Normal", &position, nullptr, 0.35f, 0.06f,
                                          1.4f, IDS_SHIP_DEALER_BROWSE_HELP, FONT_ALIGN_START,
                                          NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        MakeMultiLine(m_WelcomeHelp);
    }

    // With a base name, the title is swprintf(IDS_WELCOME_TO_THE_BASE, base name,
    // IDS_SHIP_DEALER) upper-cased.
    int const baseNameIDs = GetClientCurrentBaseStridName();
    if (baseNameIDs != 0)
    {
        wchar_t dealer[0x40];
        wchar_t baseName[0x40];
        wchar_t format[0x40] = {};
        wchar_t title[0x100];
        if (GetIDsStringWWithRawFallback(IDS_SHIP_DEALER, dealer, (int)_countof(dealer)) == 0)
            dealer[0] = 0;
        if (GetIDsStringWWithRawFallback((unsigned)baseNameIDs, baseName, (int)_countof(baseName)) == 0)
            baseName[0] = 0;
        GetIDsStringWWithRawFallback(IDS_WELCOME_TO_THE_BASE, format, (int)_countof(format) - 1);
        swprintf(title, _countof(title), format, baseName, dealer);
        CharUpperW(title);
        m_WelcomeText->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(title), 0);
    }

    {
        Vector const position = {0.657f, -0.438f, 0.0f};
        m_ErrorHelp = CreateTextControl("ErrorHelp", "Normal", &position, nullptr, 0.37f, 0.06f,
                                        1.4f, IDS_ERR_TRADE_IN_VALUE_TOO_LOW, FONT_ALIGN_START,
                                        NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        m_ErrorHelp->Hide();
        MakeMultiLine(m_ErrorHelp);
        unsigned char const white[4] = {0xff, 0xff, 0xff, 0xff};
        m_ErrorHelp->SetProperty(WIN_PROP_COLOUR, PointerArg(white), 1);
    }

    // What the player is worth: cash, loadout and ship at this market.
    m_PlayerWorth = (int)GetPlayerCredits();
    m_PlayerWorth += NNLoadoutResaleValue(&GetPlayerEquipDescList(), nullptr, nullptr);
    m_PlayerWorth += NNShipResaleValue(GetPlayerShipArchetypeID(), true);

    DrawLayer = NN_LAYER_PANEL;
    SetOffset(-0.64f, 0.33f, -1.288f);
    SetPosition(&Placement.translation);

    m_BaseFeeling = CNNDealer::GetBaseFactionFeeling();
    if (SinglePlayer())
        HUDMessageQueueRequestRankRefresh();
    RefreshRows();

    // The ship list goes either way.
    PushCancelHandler(0);
    return CWin3D::Create(newParent, data);
}

// Sort by eligibility and keep the pre-sort index of each ship for OpenDealer.
// Retail: 0x004b93f0
void CNNShipTrader::RefreshRows()
{
    int const level = GetPlayerRankLevel();
    m_RankLevel = level;
    ClientMarket const* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());

    for (int row = 0; row < m_RowCount; ++row)
    {
        unsigned const goodID = m_RowGoodIDs[row];
        m_RowIndices[row] = row;
        m_RowStatus[row] = SHIP_ROW_BUYABLE;
        float const minLevel = ClientMarketGetMinLevel(market, goodID);
        float const minRep = ClientMarketGetMinRep(market, goodID);
        m_RowRequiredLevels[row] = (int)minLevel;

        // With rank checks enabled, a low rank skips the reputation test even in
        // multiplayer when the rank alone does not lock the row.
        if (g_DealerRankRequirement && level >= 0 && level < 999 &&
            (double)level < (double)minLevel)
        {
            if (DealerRankRequirementApplies())
                m_RowStatus[row] = SHIP_ROW_RANK_TOO_LOW;
            continue;
        }

        // A requirement above the base feeling locks the row by reputation.
        if (minRep > m_BaseFeeling)
            m_RowStatus[row] = SHIP_ROW_REPUTATION_TOO_LOW;
    }

    // Bubble sort by status.
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int row = 0; row < m_RowCount - 1; ++row)
        {
            if (m_RowStatus[row] <= m_RowStatus[row + 1])
                continue;
            ShipTraderRowStatus const statusTemp = m_RowStatus[row];
            m_RowStatus[row] = m_RowStatus[row + 1];
            m_RowStatus[row + 1] = statusTemp;
            int const levelTemp = m_RowRequiredLevels[row];
            m_RowRequiredLevels[row] = m_RowRequiredLevels[row + 1];
            m_RowRequiredLevels[row + 1] = levelTemp;
            int const classTemp = m_RowShipClasses[row];
            m_RowShipClasses[row] = m_RowShipClasses[row + 1];
            m_RowShipClasses[row + 1] = classTemp;
            int const priceTemp = m_RowPrices[row];
            m_RowPrices[row] = m_RowPrices[row + 1];
            m_RowPrices[row + 1] = priceTemp;
            CGoodInfo const* const packageTemp = m_RowPackages[row];
            m_RowPackages[row] = m_RowPackages[row + 1];
            m_RowPackages[row + 1] = packageTemp;
            unsigned const goodTemp = m_RowGoodIDs[row];
            m_RowGoodIDs[row] = m_RowGoodIDs[row + 1];
            m_RowGoodIDs[row + 1] = goodTemp;
            char const* const meshTemp = m_RowMeshPaths[row];
            m_RowMeshPaths[row] = m_RowMeshPaths[row + 1];
            m_RowMeshPaths[row + 1] = meshTemp;
            int const nameTemp = m_RowNameIDs[row];
            m_RowNameIDs[row] = m_RowNameIDs[row + 1];
            m_RowNameIDs[row + 1] = nameTemp;
            int const indexTemp = m_RowIndices[row];
            m_RowIndices[row] = m_RowIndices[row + 1];
            m_RowIndices[row + 1] = indexTemp;
            sorted = false;
        }
    }

    // A locked row is drawn dimmed (WIN_PROP_COLOUR's b).
    wchar_t priceText[0x100];
    for (int row = 0; row < m_RowCount; ++row)
    {
        m_ShipMeshes[row]->SetProperty(WIN_PROP_MESH, PointerArg(m_RowMeshPaths[row]), 0);
        m_ShipNames[row]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)m_RowNameIDs[row], 0);
        m_RowClassTexts[row]->SetProperty(
            TEXT_PROP_SET_IDS, (uintptr_t)s_ShipTraderClassIDs[m_RowShipClasses[row]], 0);
        FormatGroupedNumber(priceText, m_RowPrices[row], -1);
        m_ShipPrices[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(priceText), 0);

        uintptr_t const locked = m_RowStatus[row] != SHIP_ROW_BUYABLE ? 1 : 0;
        unsigned char const frameColor[4] = {0x80, 0x80, 0x80, 0xff};
        m_NameFrames[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(frameColor), locked);
        m_NameIconFrames[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(frameColor), locked);
        unsigned char const textColor[4] = {0xc0, 0xc0, 0xc0, 0xff};
        m_ShipNames[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(textColor), locked);
        m_RowClassTexts[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(textColor), locked);
        m_ShipPrices[row]->SetProperty(WIN_PROP_COLOUR, PointerArg(textColor), locked);
    }
}

// Retail: 0x004b93d0
void CNNShipTrader::Update()
{
    // The children, then a refresh when the rank level moved.
    CWin3D::Update();
    if (GetPlayerRankLevel() != m_RankLevel)
        RefreshRows();
}

// Draw the selected frames last and rotate the preview while dragging over it.
// Retail: 0x004b9260
void CNNShipTrader::Draw()
{
    // Every child's layer: the hovered or the selected row's frames get their own layer (the
    // selected one wins).
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        child->DrawLayer = UNMARKED_DRAW_LAYER;
        if (m_Hovered >= 0)
        {
            CWinControl* const control = child->AsWinControl();
            if (control == m_NameFrames[m_Hovered] || control == m_NameIconFrames[m_Hovered])
                child->DrawLayer = HOVERED_ROW_DRAW_LAYER;
        }
        if (m_Selected >= 0)
        {
            CWinControl* const control = child->AsWinControl();
            if (control == m_NameFrames[m_Selected] || control == m_NameIconFrames[m_Selected])
                child->DrawLayer = SELECTED_ROW_DRAW_LAYER;
        }
    }

    CWireStaticControl::JoinColumn(m_NameFrames, m_RowCount);
    CWireStaticControl::JoinColumn(m_NameIconFrames, m_RowCount);
    CWinControl::Draw();

    // Under the mouse, a held button (GetClientMouseButtons() & 3) drags the ship round;
    // otherwise the next drag starts afresh.
    Vector ray;
    if (!m_ShipView->HitTest(Win3DGetMouseRay(&ray)))
        return;

    if ((GetClientMouseButtons() & 3) != 0)
    {
        m_ShipView->DragRotate(m_DragStart);
        m_DragStart = false;
    }
    else
    {
        m_DragStart = true;
    }
}

// Retail: 0x004b89a0
bool CNNShipTrader::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // A key press of Escape closes the window.
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0 && key == VK_ESCAPE)
    {
        CNavBar::CloseBarService(false);
        CNavBar::ShowDealerTab();
        CWin3D::DeleteTree(this);
    }
    return false;
}

// Retail: 0x004b85f0
intptr_t CNNShipTrader::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    // param3 is not read; nothing goes to CWinControl's SetProperty.
    (void)param3;
    CWinControl* const sender = reinterpret_cast<CWinControl*>(param2);
    switch (msg)
    {
    case WIN_NOTIFY_CLICK:
    {
        // A click.
        if (sender == m_CancelButton)
        {
            CNavBar::CloseBarService(false);
            CNavBar::ShowDealerTab();
            CWin3D::DeleteTree(this);
            return 1;
        }
        if (sender == m_BuyButton)
        {
            // The window closes and the NavBar opens the dealer with the selected row's order.
            int const index = m_RowIndices[m_Selected];
            CWin3D::DeleteTree(this);
            CNavBar::OpenDealer(index);
            return 1;
        }
        for (int row = 0; row < m_RowCount; ++row)
        {
            if (m_NameFrames[row] == sender || m_NameIconFrames[row] == sender)
            {
                SelectRow(row);
                return 1;
            }
        }
        if (sender == m_CurrentShipButton || sender == m_CurrentShipFrame)
        {
            SelectRow(CURRENT_SHIP_ROW);
            return 1;
        }
        return 0;
    }
    case WIN_NOTIFY_DOUBLE_CLICK:
    {
        // A double click opens the transfer window for an affordable, unlocked ship.
        int row = 0;
        for (; row < m_RowCount; ++row)
        {
            if (m_NameFrames[row] == sender || m_NameIconFrames[row] == sender)
                break;
        }
        if (row >= m_RowCount)
            return 0;
        if (m_RowPrices[row] > m_PlayerWorth)
            return 0;
        if (m_RowStatus[row] != SHIP_ROW_BUYABLE)
            return 0;
        int const index = m_RowIndices[row];
        CNavBar::CloseBarService(false);
        CNavBar::ShowDealerTab();
        CWin3D::DeleteTree(this);
        CNavBar::OpenDealer(index);
        return 1;
    }
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        // Hover in / out. The row's other frame (or the current ship's other frame) gets the
        // same message; a row updates m_Hovered (row / NO_ROW).
        int const property = msg;
        if (sender == m_CurrentShipButton)
        {
            m_CurrentShipFrame->SetProperty(property, 0, 0);
            return 0;
        }
        if (sender == m_CurrentShipFrame)
        {
            m_CurrentShipButton->SetProperty(property, 0, 0);
            return 0;
        }
        for (int row = 0; row < m_RowCount; ++row)
        {
            CWinControl* const frame = m_NameFrames[row];
            if (sender != frame && sender != m_NameIconFrames[row])
                continue;
            if (sender != frame)
                frame->SetProperty(property, 0, 0);
            if (sender != m_NameIconFrames[row])
                m_NameIconFrames[row]->SetProperty(property, 0, 0);
            m_Hovered = msg == WIN_NOTIFY_HIGHLIGHT ? row : NO_ROW;
        }
        return 0;
    }
    case WIN_PROP_CLOSE_FROM_OUTSIDE:
        // Close.
        CNavBar::CloseBarService(false);
        CNavBar::ShowDealerTab();
        CWin3D::DeleteTree(this);
        return 0;
    default:
        return 0;
    }
}

// Retail: 0x004b9370
bool CNNShipTrader::OnEvent(unsigned msgID)
{
    // USER_STACKABLE_CANCEL closes the window.
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    CNavBar::CloseBarService(false);
    CNavBar::ShowDealerTab();
    CWin3D::DeleteTree(this);
    return true;
}

// Preview either a package or the current loadout. Only eligible packages show the buy button.
// Retail: 0x004b8a00
void CNNShipTrader::SelectRow(int row)
{
    m_Selected = row;

    // Only row's frames are lit (WIN_PROP_LIT).
    for (int index = 0; index < m_RowCount; ++index)
    {
        uintptr_t const checked = index == row ? 1 : 0;
        m_NameFrames[index]->SetProperty(WIN_PROP_LIT, checked, 0);
        m_NameIconFrames[index]->SetProperty(WIN_PROP_LIT, checked, 0);
    }

    // The current ship row assumes both frames exist.
    if (m_Selected == CURRENT_SHIP_ROW)
    {
        m_CurrentShipButton->SetProperty(WIN_PROP_LIT, 1, 0);
        m_CurrentShipFrame->SetProperty(WIN_PROP_LIT, 1, 0);
    }
    else if (m_CurrentShipButton != nullptr)
    {
        m_CurrentShipButton->SetProperty(WIN_PROP_LIT, 0, 0);
        m_CurrentShipFrame->SetProperty(WIN_PROP_LIT, 0, 0);
    }

    m_ShipView->Show();
    m_BuyButton->Show();
    m_BuyText->Show();
    m_ViewName->Show();
    m_ViewClass->Show();
    m_WelcomeText->Hide();
    m_WelcomeLine->Hide();
    m_WelcomeHelp->Hide();

    // The ship in the view and its three info ids.
    int factsIDs = 0;
    int statsIDs = 0;
    int valuesIDs = 0;
    if (m_Selected != CURRENT_SHIP_ROW)
    {
        CGoodInfo const* const package = m_RowPackages[row];
        if (package != nullptr)
        {
            CGoodInfo const* const hull = GoodList::FindByID(package->HullGoodID);
            Archetype::CShipArchetype const* const ship = Archetype::GetShip(hull->ShipArchID);
            m_ShipView->LoadShip(&ship->Nickname, true, false);
            // CGoodInfo keeps the addons in a vector, so they go through an EquipDescList;
            // LoadEquipment copies it.
            EquipDescList addons;
            addons.Assign(package->AddonLow.begin(), package->AddonLow.end());
            m_ShipView->LoadEquipment(&addons);
            m_ViewName->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)ship->IDsName, 0);
            m_ViewClass->SetProperty(
                TEXT_PROP_SET_IDS, (uintptr_t)s_ShipTraderClassIDs[m_RowShipClasses[row]], 0);
            factsIDs = ship->IDsInfo1;
            statsIDs = ship->IDsInfo2;
            valuesIDs = ship->IDsInfo3;
        }
    }
    else
    {
        Archetype::CShipArchetype const* const ship = Archetype::GetShip(GetPlayerShipArchetypeID());
        m_ShipView->LoadShip(&ship->Nickname, true, false);
        m_ShipView->LoadEquipment(&GetPlayerEquipDescList());
        m_ViewName->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)ship->IDsName, 0);
        m_ViewClass->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)s_ShipTraderClassIDs[m_CurrentShipClass],
                               0);
        factsIDs = ship->IDsInfo1;
        statsIDs = ship->IDsInfo2;
        valuesIDs = ship->IDsInfo3;
    }

    {
        RenderDisplayList text;
        BuildInfoText(text, factsIDs);
        m_InfoFacts->SetScrollOrigin(0, 0);
        m_InfoFacts->ClearContent();
        m_InfoFacts->AppendContent(text);
    }
    {
        RenderDisplayList text;
        BuildInfoText(text, statsIDs);
        m_InfoStats->SetScrollOrigin(0, 0);
        m_InfoStats->ClearContent();
        m_InfoStats->AppendContent(text);
        m_InfoStats->SetAutoScrollbar(false);
    }
    {
        RenderDisplayList text;
        BuildInfoText(text, valuesIDs);
        m_InfoValues->SetScrollOrigin(0, 0);
        m_InfoValues->ClearContent();
        m_InfoValues->AppendContent(text);
        m_InfoValues->SetAutoScrollbar(false);
    }

    {
        Vector const ypr = {s_PreviewYaw, s_PreviewPitch, s_PreviewRoll};
        m_ShipView->SetObjectYpr(&ypr);
        m_ShipView->SetDragYpr(&ypr);
    }

    // The current ship cannot be bought.
    if (m_Selected == CURRENT_SHIP_ROW)
    {
        m_BuyButton->Hide();
        m_BuyText->Hide();
        m_ErrorHelp->Hide();
        return;
    }

    // Why the row cannot be bought, or the buy controls.
    ShipTraderRowStatus const status = m_RowStatus[m_Selected];
    if (status == SHIP_ROW_RANK_TOO_LOW)
    {
        // IDS_ERR_LEVEL_TOO_LOW_TO_BUY with the required rank level.
        GetIDsStringWWithRawFallback(IDS_ERR_LEVEL_TOO_LOW_TO_BUY, g_NNTextScratchA, g_NNTextScratchCapacity);
        swprintf(g_NNTextScratchB, NN_TEXT_SCRATCH_CAPACITY, g_NNTextScratchA, m_RowRequiredLevels[m_Selected]);
        m_ErrorHelp->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(g_NNTextScratchB), 0);
        m_ErrorHelp->Show();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else if (status == SHIP_ROW_REPUTATION_TOO_LOW)
    {
        if (g_DealerShowsReputationRequirement)
        {
            ClientMarket const* const market =
                GetClientLocationBaseMarket(GetClientLocationCurrentBase());
            SetReputationRequirementText(m_ErrorHelp,
                                         ClientMarketGetMinRep(market, m_RowGoodIDs[m_Selected]));
        }
        else
            m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, (unsigned)g_ReputationTooLowIDs, 0);
        m_ErrorHelp->Show();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else if (m_RowPrices[m_Selected] > m_PlayerWorth)
    {
        // Too expensive.
        m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, IDS_ERR_TRADE_IN_VALUE_TOO_LOW, 0);
        m_ErrorHelp->Show();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else
    {
        // Buyable.
        m_ErrorHelp->Hide();
        m_BuyButton->Show();
        m_BuyText->Show();
    }
}
