// The window with the ships that a base sells.
//
// Retail: freelancer.exe, class NN_ShipTrader.

#include "NNShipTrader.h"

#include "Core/Player.h"
#include "Core/PlayerReputation.h"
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
#include "NeuroNet/TextPane.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Resources/StringIDs.h"
#include "Common/FLIDMaker.h"

#include <algorithm>
#include <list>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

CWinfactory<CNNShipTrader> g_NNShipTraderFactory("NN_ShipTrader");

namespace
{
    // A ship_class outside of 0 to 3 is shown as class 0.
    constexpr int SHIP_CLASS_COUNT = 4;
    constexpr unsigned UNMARKED_DRAW_LAYER = 0;
    constexpr unsigned HOVERED_ROW_DRAW_LAYER = 1;
    constexpr unsigned SELECTED_ROW_DRAW_LAYER = 2;
} // namespace

namespace
{
    const char SHIP_TRADER_MESH[] = "Interface\\NeuroNet\\Inventory\\INV_biginforcard.cmp";
    const char SHIP_TRADER_CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\X.3db";
    const char WELCOME_LINE_MESH[] = "Interface\\NeuroNet\\Inventory\\partitionline.3db";

    // By ship_class.
    int s_ShipTraderClassIDs[SHIP_CLASS_COUNT] = {
        IDS_LIGHT_FIGHTER, IDS_HEAVY_FIGHTER, IDS_FREIGHTER, IDS_VERY_HEAVY_FIGHTER};

    // [ShipDealer] preview_spin_yaw, preview_spin_pitch and preview_spin_roll, in degrees per
    // second.
    float s_PreviewSpinYaw = 0.0f;
    float s_PreviewSpinPitch = 0.0f;
    float s_PreviewSpinRoll = 0.0f;
    // [ShipDealer] preview_yaw, preview_pitch and preview_roll, in degrees.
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

    void MakeMultiLine(CWinControl* control)
    {
        FontString* const text = static_cast<CNNTextControl*>(control)->GetFontString();
        text->EnableMultiLine();
    }

    // The hull with its first list of addons, in whole credits.
    int PackagePrice(const ClientMarket* market, const CGoodInfo& hull, const CGoodInfo& package)
    {
        int price = (int)ClientMarketGetPrice(market, hull.ID);
        for (const EquipDesc& addon : package.AddonLow)
        {
            const unsigned addonGood = Arch2Good(addon.ArchID);
            if (!IsSetID(addonGood))
                continue;
            const int unit =
                (int)((double)ClientMarketGetPrice(market, addonGood) * addon.Health);
            price += addon.Count * unit;
        }
        return price;
    }

    // A package without a hull good or ship archetype gives an offer without a name and a package.
    ShipOffer MakeShipOffer(const ClientMarket* market, unsigned goodID, int marketIndex)
    {
        ShipOffer offer = {};
        offer.GoodID = goodID;
        offer.MeshPath = "";
        offer.MarketIndex = marketIndex;

        const CGoodInfo* const package = GoodList::FindByID(goodID);
        if (package == nullptr)
            return offer;

        const CGoodInfo* const hull = GoodList::FindByID(package->HullGoodID);
        const Archetype::CShipArchetype* const ship =
            hull != nullptr ? Archetype::GetShip(hull->ShipArchID) : nullptr;
        if (ship == nullptr)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: ship package %u has no hull good or ship archetype; "
                  "the dealer row stays empty\n",
                  __FILE__, __LINE__, goodID);
            return offer;
        }

        offer.Package = package;
        offer.NameIDs = ship->IDsName;
        offer.Price = PackagePrice(market, *hull, *package);
        if (ship->ShipClass >= 0 && ship->ShipClass < SHIP_CLASS_COUNT)
            offer.ShipClass = ship->ShipClass;

        const GoodInfoList* const goods = GoodListGet();
        const CGoodInfo* const shipGood = goods != nullptr ? goods->FindByShipArch(hull->ShipArchID) : nullptr;
        if (shipGood != nullptr && shipGood->ItemIcon.Value != nullptr)
            offer.MeshPath = shipGood->ItemIcon.Value;
        return offer;
    }
} // namespace

CNNShipTrader::CNNShipTrader()
{
}

// Retail: 0x004b9800
CNNShipTrader::~CNNShipTrader()
{
}

void CNNShipTrader::CreateShipRow(int index, const ShipOffer& offer)
{
    ShipRow& row = m_Rows[index];
    char name[64];
    {
        sprintf(name, "ShipTraderShipMesh%d", index);
        const Vector position = {
            0.277f,
            0.13f - (float)index * 0.068f,
            -1.288f};
        const Vector half = {0.036f, 0.041f, 0.0f};
        const Vector zero = {0.0f, 0.0f, 0.0f};
        row.Icon = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING |
            STATIC_FLAG_RENDER_TO_WINDOW | STATIC_FLAG_NO_CLEAR_RENDER,
            name, offer.MeshPath, &position, nullptr, &half, &zero, 0x50);
        row.Icon->Flags &= ~WIN3D_PICKABLE;
    }

    const float rowStep = (float)index * 0.068f;
    const float frameY = -0.2f - rowStep;
    {
        sprintf(name, "ShipTraderShipNameIconFrame%d", index);
        const Vector position = {0.916f, frameY, 0.0f};
        const Vector half = {0.035f, 0.0335f, 0.0f};
        row.IconFrame = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                &position, &half, NO_TOOL_TIP,
                                                NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    {
        sprintf(name, "ShipTraderShipNameFrame%d", index);
        const Vector position = {1.098f, frameY, 0.0f};
        const Vector half = {0.138f, 0.034f, 0.0f};
        row.Box = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                          &position, &half, NO_TOOL_TIP, NO_COMMAND,
                                          WIRE_EDGE_DEFAULT);
    }

    {
        sprintf(name, "ShipTraderShipName%d", index);
        const Vector position = {0.97f, -0.167f - rowStep, 0.0f};
        row.Name = CreateTextControl(name, "ItemName", &position, nullptr, 0.264f, 0.03f,
                                     (unsigned)offer.NameIDs, FONT_ALIGN_START, NO_TOOL_TIP,
                                     TEXT_ANCHOR_TOP_LEFT);
    }

    const float classY = -0.195f - rowStep;
    {
        sprintf(name, "ShipTraderShipClass%d", index);
        const Vector position = {0.97f, classY, 0.0f};
        row.Class = CreateTextControl(
            name, "ItemName", &position, nullptr, 0.15f, 0.03f,
            (unsigned)s_ShipTraderClassIDs[offer.ShipClass], FONT_ALIGN_START, NO_TOOL_TIP,
            TEXT_ANCHOR_TOP_LEFT);
    }

    {
        sprintf(name, "ShipTraderShipPrice%d", index);
        const Vector position = {1.078f, classY, 0.0f};
        row.Price = CreateTextControl(name, "ItemName", &position, nullptr, 0.153f, 0.03f,
                                      (unsigned)offer.NameIDs, FONT_ALIGN_END, NO_TOOL_TIP,
                                      TEXT_ANCHOR_TOP_LEFT);
        wchar_t priceText[0x100];
        FormatGroupedNumber(priceText, offer.Price, -1);
        row.Price->SetText(priceText);
    }
}

void CNNShipTrader::CreateCurrentShipControls()
{
    const unsigned playerShipArchID = GetPlayerShipArchetypeID();
    if (playerShipArchID == 0)
        return;

    {
        const Vector position = {0.235f, -0.085f, 0.0f};
        CreateTextControl("ShipTraderCurrentShipText", "PageHeader", &position, nullptr, 0.41f,
                          0.03f, IDS_PLAYER_SHIP, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                          TEXT_ANCHOR_CENTER);
    }
    const Archetype::CShipArchetype* const ship = Archetype::GetShip(playerShipArchID);
    if (ship == nullptr)
        return;

    const GoodInfoList* const goods = GoodListGet();
    if (goods != nullptr)
    {
        const CGoodInfo* const shipGood = goods->FindByShipArch(playerShipArchID);
        if (shipGood != nullptr)
        {
            const Vector position = {-0.557f, 0.13f, -1.288f};
            const Vector half = {0.035f, 0.041f, 0.0f};
            const Vector zero = {0.0f, 0.0f, 0.0f};
            m_CurrentShipMesh = CreateStaticControl(
                STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING |
                STATIC_FLAG_RENDER_TO_WINDOW | STATIC_FLAG_NO_CLEAR_RENDER,
                "ShipTraderCurrentShipMesh", shipGood->ItemIcon.Value, &position, nullptr,
                &half, &zero, 0x50);
            m_CurrentShipMesh->Flags &= ~WIN3D_PICKABLE;
        }
    }

    {
        const Vector position = {0.082f, -0.2f, 0.0f};
        const Vector half = {0.035f, 0.0335f, 0.0f};
        m_CurrentShipRow.IconFrame = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "ShipTraderCurrentShip", "ui_item_select", &position, &half,
            NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }
    {
        const Vector position = {0.264f, -0.2f, 0.0f};
        const Vector half = {0.138f, 0.034f, 0.0f};
        m_CurrentShipRow.Box = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "ShipTraderCurrentShipFrame", "ui_item_select", &position,
            &half, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    {
        const Vector position = {0.135f, -0.167f, 0.0f};
        CreateTextControl("ShipTraderCurrentShipName", "ItemName", &position, nullptr, 0.26f, 0.03f,
                          (unsigned)ship->IDsName, FONT_ALIGN_START, NO_TOOL_TIP,
                          TEXT_ANCHOR_TOP_LEFT);
    }

    m_CurrentShipClass = ship->ShipClass;
    if (m_CurrentShipClass < 0 || m_CurrentShipClass >= SHIP_CLASS_COUNT)
        m_CurrentShipClass = 0;
    {
        const Vector position = {0.135f, -0.198f, 0.0f};
        CreateTextControl("ShipTraderCurrentShipClass", "ItemName", &position, nullptr, 0.146f,
                          0.03f, (unsigned)s_ShipTraderClassIDs[m_CurrentShipClass],
                          FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }

    const int shipValue = NNShipResaleValue(playerShipArchID, true);
    const Vector position = {0.258f, -0.198f, 0.0f};
    CWinControl* const priceControl = CreateTextControl(
        "ShipTraderCurrentShipPrice", "ItemName", &position, nullptr, 0.14f, 0.03f, IDS_BLANK,
        FONT_ALIGN_END, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    wchar_t valueText[0x100];
    FormatGroupedNumber(valueText, shipValue, -1);
    priceControl->SetText(valueText);
}

// The selected ship: its model, name and class, the button that buys it and its info card.
void CNNShipTrader::CreatePreviewControls()
{
    const Vector rotSpeed = {s_PreviewSpinYaw, s_PreviewSpinPitch, s_PreviewSpinRoll};
    const Vector viewOffset = {0.005f, 0.078f, -1.288f};
    const Vector ypr = {0.0f, 0.0f, 0.0f};
    const Vector viewSize = {0.18f, -0.162f, 0.0f};
    const ColorRGBA8 rectColor = {0x0c, 0xdc, 0xff, 0xff};
    const ColorRGBA8 wireColor = {0xff, 0xff, 0xff, 0xff};
    m_ShipView = CreateShipViewControl("ShipTrader3DShip", &rotSpeed, &viewOffset, &ypr, &viewSize,
                                       nullptr, false, false, rectColor, wireColor);

    const Vector namePosition = {0.647f, -0.031f, 0.0f};
    m_ViewName = CreateTextControl("ShipTraderViewName", "PageHeader", &namePosition, nullptr,
                                   0.367f, 0.03f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                   TEXT_ANCHOR_CENTER);
    const Vector classPosition = {0.647f, -0.07f, 0.0f};
    m_ViewClass = CreateTextControl("ShipTraderViewClass", "SubHeader", &classPosition, nullptr,
                                    0.367f, 0.03f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                    TEXT_ANCHOR_CENTER);

    const Vector buyPosition = {0.642f, -0.472f, 0.0f};
    const Vector buyHalf = {0.15f, 0.026f, 0.0f};
    m_BuyButton = CreateWireButtonControl(
        WIRE_FLAGS_NONE, "ShipTraderBuyButton", "ui_select_item", &buyPosition, &buyHalf,
        IDS_TIP_SELECT_SHIP_PURCHASE_PROCEED_EQUIPMENT, NO_COMMAND, WIRE_EDGE_DEFAULT);
    const Vector buyTextPosition = {0.64f, -0.465f, 0.0f};
    m_BuyText = CreateTextControl("ShipTraderBuytext", "ButtonText", &buyTextPosition, nullptr,
                                  0.198f, 0.03f, IDS_SELECT_SHIP, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                  TEXT_ANCHOR_CENTER);

    const Vector factsOffset = {-0.42f, -0.164f, -1.0f};
    m_InfoFacts = CreateRichTextWin("ShipInfoCard_Facts", 0.4f, 0.2f, &factsOffset,
                                    RICH_TEXT_AUTO_SCROLLBAR);
    const Vector statsOffset = {0.01f, -0.164f, -1.0f};
    m_InfoStats = CreateRichTextWin("ShipInfoCard_Stats", 0.24f, 0.2f, &statsOffset,
                                    RICH_TEXT_AUTO_SCROLLBAR);
    const Vector valuesOffset = {0.27f, -0.164f, -1.0f};
    m_InfoValues = CreateRichTextWin("ShipInfoCard_Values", 0.14f, 0.2f, &valuesOffset,
                                     RICH_TEXT_AUTO_SCROLLBAR);
    m_InfoStats->ShareScrollBarV(m_InfoValues);
}

void CNNShipTrader::CreateWelcomeControls()
{
    const Vector welcomePosition = {0.645f, -0.061f, 0.0f};
    m_WelcomeText = CreateTextControl("WelcomeText", "SubHeader", &welcomePosition, nullptr, 0.37f,
                                      0.06f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                      TEXT_ANCHOR_CENTER);
    MakeMultiLine(m_WelcomeText);

    const Vector linePosition = {0.0f, 0.159f, -1.288f};
    const Vector zero = {0.0f, 0.0f, 0.0f};
    m_WelcomeLine = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                        "WelcomeLine", WELCOME_LINE_MESH, &linePosition, nullptr,
                                        &zero, &zero);

    const Vector helpPosition = {0.657f, -0.217f, 0.0f};
    m_WelcomeHelp = CreateTextControl("WelcomeHelp", "Normal", &helpPosition, nullptr, 0.35f, 0.06f,
                                      IDS_SHIP_DEALER_BROWSE_HELP, FONT_ALIGN_START, NO_TOOL_TIP,
                                      TEXT_ANCHOR_CENTER);
    MakeMultiLine(m_WelcomeHelp);

    const int baseNameIDs = GetClientCurrentBaseStridName();
    if (baseNameIDs == 0)
        return;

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
    m_WelcomeText->SetText(title);
}

// At most three ships are shown. The player can pay with the old ship and its loadout too.
// Retail: 0x004b7440
bool CNNShipTrader::Create(CWin3D* newParent, void* data)
{
    const ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<const ClientMarketGood*> ships;
    if (ClientMarketCollectCategory(market, &ships, GOOD_CATEGORY_SHIP) == 0)
        return false;

    m_HoveredRow = NO_ROW;
    m_Selected = NO_ROW;
    m_DragStart = true;
    SetMesh(SHIP_TRADER_MESH, 0);
    HalfExtents = {0.66f, 0.64f, 0.0f};
    m_HitOffset = {0.64f, -0.27f, 0.0f};

    const Vector cancelPosition = {1.25f, -0.04f, 0.0f};
    const Vector cancelHalf = {0.02f, 0.02f, 0.0f};
    m_CancelButton = CreateButtonControl(BUTTON_FLAGS_NONE, "ShipTraderCancelButton",
                                         SHIP_TRADER_CLOSE_MESH, nullptr, "ui_select_item", nullptr,
                                         &cancelPosition, nullptr, &cancelHalf, IDS_DIALOG_CANCEL,
                                         NO_TOOL_TIP, NO_COMMAND);

    for (const ClientMarketGood* const good : ships)
    {
        const int row = (int)m_Offers.size();
        if (row == MAX_SHIP_ROWS)
            break;
        m_Offers.push_back(MakeShipOffer(market, good->Info.GoodID, row));
        CreateShipRow(row, m_Offers.back());
    }

    CreatePreviewControls();

    const Vector cashPosition = {0.23f, -0.137f, 0.0f};
    m_PlayerCash = CreateTextControl("PlayerCash", "Normal", &cashPosition, nullptr, 0.413f, 0.03f,
                                     NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    wchar_t cashText[0x100];
    FormatGroupedNumber(cashText, (int)GetPlayerCredits(), IDS_CREDITS_DOLLAR);
    m_PlayerCash->SetText(cashText);

    const Vector titlePosition = {1.07f, -0.085f, 0.0f};
    CreateTextControl("ShipTraderTitle", "PageHeader", &titlePosition, nullptr, 0.422f, 0.03f,
                      IDS_DEALER_SHIPS, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    CreateCurrentShipControls();

    m_ShipView->Hide();
    m_BuyButton->Hide();
    m_BuyText->Hide();
    m_ViewName->Hide();
    m_ViewClass->Hide();

    CreateWelcomeControls();

    const Vector errorPosition = {0.657f, -0.438f, 0.0f};
    m_ErrorHelp = CreateTextControl("ErrorHelp", "Normal", &errorPosition, nullptr, 0.37f, 0.06f,
                                    IDS_ERR_TRADE_IN_VALUE_TOO_LOW, FONT_ALIGN_START, NO_TOOL_TIP,
                                    TEXT_ANCHOR_CENTER);
    m_ErrorHelp->Hide();
    MakeMultiLine(m_ErrorHelp);
    const ColorRGBA8 white = {0xff, 0xff, 0xff, 0xff};
    m_ErrorHelp->SetColourOverride(white, true);

    // The credits and what the base pays for ship and loadout.
    m_PlayerWorth = (int)GetPlayerCredits();
    m_PlayerWorth += NNLoadoutResaleValue(&GetPlayerEquipDescList(), nullptr, nullptr);
    m_PlayerWorth += NNShipResaleValue(GetPlayerShipArchetypeID(), true);

    DrawLayer = NN_LAYER_PANEL;
    SetOffset(-0.64f, 0.33f, -1.288f);
    SetPosition(&Placement.translation);

    if (SinglePlayer())
        HUDMessageQueueRequestRankRefresh();
    else
        RequestPlayerReputations();
    RefreshRows();

    PushCancelHandler(0);
    return CWin3D::Create(newParent, data);
}

// Retail: 0x004b93f0
void CNNShipTrader::RefreshRows()
{
    const int level = GetPlayerRankLevel();
    m_RankLevel = level;
    m_ReputationRevision = GetPlayerReputationRevision();
    const float baseFeeling = CNNDealer::GetBaseFactionFeeling();
    const ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());

    for (ShipOffer& offer : m_Offers)
    {
        offer.Status = SHIP_OFFER_BUYABLE;
        const float minLevel = ClientMarketGetMinLevel(market, offer.GoodID);
        const float minRep = ClientMarketGetMinRep(market, offer.GoodID);
        offer.RequiredLevel = (int)minLevel;

        if (DealerRankRequirementApplies() && level >= 0 && level < 999 && level < minLevel)
            offer.Status = SHIP_OFFER_RANK_TOO_LOW;
        else if (!ArePlayerReputationsKnown())
            offer.Status = SHIP_OFFER_REPUTATION_PENDING;
        else if (minRep > baseFeeling)
            offer.Status = SHIP_OFFER_REPUTATION_TOO_LOW;
    }

    const int selectedIndex = m_Selected >= 0 ? m_Offers[m_Selected].MarketIndex : NO_ROW;

    // Ships that the player can buy come first, otherwise the order of the market list is kept.
    std::sort(m_Offers.begin(), m_Offers.end(), [](const ShipOffer& a, const ShipOffer& b)
              { return a.Status != b.Status ? a.Status < b.Status : a.MarketIndex < b.MarketIndex; });

    for (int row = 0; row < (int)m_Offers.size(); ++row)
        ShowOffer(m_Rows[row], m_Offers[row]);

    for (int row = 0; row < (int)m_Offers.size(); ++row)
    {
        if (m_Offers[row].MarketIndex == selectedIndex)
        {
            MarkSelectedRow(row);
            UpdateBuyControls();
        }
    }
}

void CNNShipTrader::ShowOffer(ShipRow& row, const ShipOffer& offer)
{
    row.Icon->SetMesh(offer.MeshPath, nullptr);
    row.Name->SetTextIDs(offer.NameIDs);
    row.Class->SetTextIDs(s_ShipTraderClassIDs[offer.ShipClass]);
    wchar_t priceText[0x100];
    FormatGroupedNumber(priceText, offer.Price, -1);
    row.Price->SetText(priceText);

    // Locked rows are darker.
    const bool locked = offer.Status != SHIP_OFFER_BUYABLE;
    const ColorRGBA8 frameColor = {0x80, 0x80, 0x80, 0xff};
    row.Box->SetColourOverride(frameColor, locked);
    row.IconFrame->SetColourOverride(frameColor, locked);
    const ColorRGBA8 textColor = {0xc0, 0xc0, 0xc0, 0xff};
    row.Name->SetColourOverride(textColor, locked);
    row.Class->SetColourOverride(textColor, locked);
    row.Price->SetColourOverride(textColor, locked);
}

// Retail: 0x004b93d0
void CNNShipTrader::Update()
{
    CWin3D::Update();
    RefreshPlayerReputations();
    if (GetPlayerRankLevel() != m_RankLevel || GetPlayerReputationRevision() != m_ReputationRevision)
        RefreshRows();
}

// Retail: 0x004b9260
void CNNShipTrader::Draw()
{
    // The selected row is drawn above the others, then the one under the cursor.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->DrawLayer = UNMARKED_DRAW_LAYER;
    if (m_HoveredRow >= 0)
        m_Rows[m_HoveredRow].SetDrawLayer(HOVERED_ROW_DRAW_LAYER);
    if (m_Selected >= 0)
        m_Rows[m_Selected].SetDrawLayer(SELECTED_ROW_DRAW_LAYER);

    CWireStaticControl::JoinColumn(m_Rows, (int)m_Offers.size(), &ShipRow::Box);
    CWireStaticControl::JoinColumn(m_Rows, (int)m_Offers.size(), &ShipRow::IconFrame);
    CWinControl::Draw();

    // A held mouse button turns the ship.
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

void CNNShipTrader::CloseWindow()
{
    CNavBar::CloseBarService(false);
    CNavBar::ShowDealerTab();
    CWin3D::DeleteTree(this);
}

// Retail: 0x004b89a0
bool CNNShipTrader::KeyEvent(unsigned key, const unsigned char* modifiers)
{
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0 && key == VK_ESCAPE)
    {
        CloseWindow();
    }
    return false;
}

int CNNShipTrader::FindRow(const CWinControl* sender) const
{
    for (int row = 0; row < (int)m_Offers.size(); ++row)
    {
        // A row without a ship cannot be selected or bought.
        if (m_Offers[row].Package != nullptr && m_Rows[row].HasFrame(sender))
            return row;
    }
    return NO_ROW;
}

// Retail: 0x004b85f0
intptr_t CNNShipTrader::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                        uintptr_t /*value*/)
{
    switch (event)
    {
    case WIN_NOTIFY_CLICK:
        OnClick(sender);
        return 0;
    case WIN_NOTIFY_DOUBLE_CLICK:
        return OnDoubleClick(sender) ? 1 : 0;
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
        HighlightRowOf(sender, event == WIN_NOTIFY_HIGHLIGHT);
        return 0;
    default:
        return 0;
    }
}

void CNNShipTrader::CloseFromOutside()
{
    CloseWindow();
}

void CNNShipTrader::OnClick(const CWinControl* sender)
{
    if (sender == m_CancelButton)
    {
        CloseWindow();
        return;
    }
    if (sender == m_BuyButton)
    {
        const int index = m_Offers[m_Selected].MarketIndex;
        CWin3D::DeleteTree(this);
        CNavBar::OpenDealer(index);
        return;
    }
    const int row = FindRow(sender);
    if (row != NO_ROW)
        SelectRow(row);
    else if (m_CurrentShipRow.HasFrame(sender))
        SelectRow(CURRENT_SHIP_ROW);
}

bool CNNShipTrader::OnDoubleClick(const CWinControl* sender)
{
    const int row = FindRow(sender);
    if (row == NO_ROW)
        return false;
    const ShipOffer& offer = m_Offers[row];
    if (offer.Price > m_PlayerWorth)
        return false;
    if (offer.Status != SHIP_OFFER_BUYABLE)
        return false;
    const int index = offer.MarketIndex;
    CloseWindow();
    CNavBar::OpenDealer(index);
    return true;
}

void CNNShipTrader::HighlightRowOf(const CWinControl* sender, bool highlighted)
{
    if (m_CurrentShipRow.HasFrame(sender))
    {
        m_CurrentShipRow.HighlightOther(sender, highlighted);
        return;
    }
    const int row = FindRow(sender);
    if (row == NO_ROW)
        return;
    m_Rows[row].HighlightOther(sender, highlighted);
    m_HoveredRow = highlighted ? row : NO_ROW;
}

// Retail: 0x004b9370
bool CNNShipTrader::OnEvent(unsigned msgID)
{
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    CloseWindow();
    return true;
}

void CNNShipTrader::ShowInfoPanes(int factsIDs, int statsIDs, int valuesIDs)
{
    SetPaneTextIDs(m_InfoFacts, (unsigned)factsIDs);
    SetPaneTextIDs(m_InfoStats, (unsigned)statsIDs);
    m_InfoStats->SetAutoScrollbar(false);
    // The original turns the scroll bar of the values off too, so longer stats cannot be read.
    SetPaneTextIDs(m_InfoValues, (unsigned)valuesIDs);
}

void CNNShipTrader::UpdateBuyControls()
{
    if (m_Selected == CURRENT_SHIP_ROW)
    {
        m_BuyButton->Hide();
        m_BuyText->Hide();
        m_ErrorHelp->Hide();
        return;
    }

    const ShipOffer& offer = m_Offers[m_Selected];
    if (offer.Status == SHIP_OFFER_RANK_TOO_LOW)
    {
        GetIDsStringWWithRawFallback(IDS_ERR_LEVEL_TOO_LOW_TO_BUY, g_NNTextScratchA, g_NNTextScratchCapacity);
        swprintf(g_NNTextScratchB, NN_TEXT_SCRATCH_CAPACITY, g_NNTextScratchA, offer.RequiredLevel);
        m_ErrorHelp->SetText(g_NNTextScratchB);
        m_ErrorHelp->Show();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else if (offer.Status == SHIP_OFFER_REPUTATION_PENDING)
    {
        // No message, the answer comes in a moment.
        m_ErrorHelp->Hide();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else if (offer.Status == SHIP_OFFER_REPUTATION_TOO_LOW)
    {
        if (g_DealerShowsReputationRequirement)
        {
            const ClientMarket* const market =
                GetClientLocationBaseMarket(GetClientLocationCurrentBase());
            SetReputationRequirementText(m_ErrorHelp, ClientMarketGetMinRep(market, offer.GoodID));
        }
        else
            m_ErrorHelp->SetTextIDs(g_ReputationTooLowIDs);
        m_ErrorHelp->Show();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else if (offer.Price > m_PlayerWorth)
    {
        m_ErrorHelp->SetTextIDs(IDS_ERR_TRADE_IN_VALUE_TOO_LOW);
        m_ErrorHelp->Show();
        m_BuyButton->Hide();
        m_BuyText->Hide();
    }
    else
    {
        m_ErrorHelp->Hide();
        m_BuyButton->Show();
        m_BuyText->Show();
    }
}

void CNNShipTrader::MarkSelectedRow(int row)
{
    m_Selected = row;

    for (int index = 0; index < (int)m_Offers.size(); ++index)
        m_Rows[index].SetLit(index == row);
    if (m_CurrentShipRow.Box != nullptr)
        m_CurrentShipRow.SetLit(row == CURRENT_SHIP_ROW);
}

// Retail: 0x004b8a00
void CNNShipTrader::SelectRow(int row)
{
    MarkSelectedRow(row);

    m_ShipView->Show();
    m_BuyButton->Show();
    m_BuyText->Show();
    m_ViewName->Show();
    m_ViewClass->Show();
    m_WelcomeText->Hide();
    m_WelcomeLine->Hide();
    m_WelcomeHelp->Hide();

    int factsIDs = 0;
    int statsIDs = 0;
    int valuesIDs = 0;
    if (m_Selected != CURRENT_SHIP_ROW)
    {
        const CGoodInfo* const package = m_Offers[row].Package;
        if (package != nullptr)
        {
            const CGoodInfo* const hull = GoodList::FindByID(package->HullGoodID);
            const Archetype::CShipArchetype* const ship = Archetype::GetShip(hull->ShipArchID);
            m_ShipView->LoadShip(&ship->Nickname, true, false);
            EquipDescList addons;
            addons.Assign(package->AddonLow.begin(), package->AddonLow.end());
            m_ShipView->LoadEquipment(&addons);
            m_ViewName->SetTextIDs(ship->IDsName);
            m_ViewClass->SetTextIDs(s_ShipTraderClassIDs[m_Offers[row].ShipClass]);
            factsIDs = ship->IDsInfo1;
            statsIDs = ship->IDsInfo2;
            valuesIDs = ship->IDsInfo3;
        }
    }
    else
    {
        const Archetype::CShipArchetype* const ship = Archetype::GetShip(GetPlayerShipArchetypeID());
        m_ShipView->LoadShip(&ship->Nickname, true, false);
        m_ShipView->LoadEquipment(&GetPlayerEquipDescList());
        m_ViewName->SetTextIDs(ship->IDsName);
        m_ViewClass->SetTextIDs(s_ShipTraderClassIDs[m_CurrentShipClass]);
        factsIDs = ship->IDsInfo1;
        statsIDs = ship->IDsInfo2;
        valuesIDs = ship->IDsInfo3;
    }

    ShowInfoPanes(factsIDs, statsIDs, valuesIDs);

    {
        const Vector ypr = {s_PreviewYaw, s_PreviewPitch, s_PreviewRoll};
        m_ShipView->SetObjectYpr(&ypr);
        m_ShipView->SetDragYpr(&ypr);
    }

    UpdateBuyControls();
}
