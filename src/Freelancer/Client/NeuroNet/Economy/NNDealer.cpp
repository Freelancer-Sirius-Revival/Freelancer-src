// The window of the dealers: its controls, the market list, the limits on buying and the ship
// purchase.
//
// Retail: freelancer.exe, class NN_Dealer.

#include "NNDealer.h"

#include "BaseMarket.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Core/Player.h"
#include "Interface/EventHandler.h"
#include "Interface/UISounds.h"
#include "Space/HUD/WeaponGroups.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"

#include "Common/Archetype.h"
#include "Common/Constants.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Common/RoomData.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/CmnMisc.h"
#include "Common/FixedString.h"
#include "Common/DecompExtended.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"
#include "Decomp/DecompStrings.h"

#include <climits>
#include <list>
#include <stdio.h>
#include <vector>
#include <wchar.h>
#include <windows.h>

CWinfactory<CNNDealer> g_NNDealerFactory("NN_Dealer");

bool g_DealerRankRequirement = true;
bool g_DealerRankRequirementInMultiplayer = false;
int g_ReputationTooLowIDs = IDS_ERR_REPUTATION_TOO_LOW_TO_BUY;
bool g_DealerShowsReputationRequirement = true;
unsigned int g_ClassesLeftOnOldShip =
    DEALER_CLASS_ENGINE | DEALER_CLASS_SCANNER | DEALER_CLASS_TRACTOR | DEALER_CLASS_POWER;

namespace
{
    // Including the terminator.
    constexpr int SORT_NAME_LENGTH = 0x40;
    // Without a known faction nothing is refused.
    constexpr float UNKNOWN_FACTION_FEELING = 1.0f;
} // namespace

namespace
{
    const DecompExtended::EnumName DEALER_CLASS_NAMES[] = {
        {"commodity", DEALER_CLASS_COMMODITY},
        {"power", DEALER_CLASS_POWER},
        {"engine", DEALER_CLASS_ENGINE},
        {"shield_generator", DEALER_CLASS_SHIELD_GENERATOR},
        {"thruster", DEALER_CLASS_THRUSTER},
        {"gun", DEALER_CLASS_GUN},
        {"mine_dropper", DEALER_CLASS_MINE_DROPPER},
        {"countermeasure_dropper", DEALER_CLASS_COUNTER_MEASURE_DROPPER},
        {"scanner", DEALER_CLASS_SCANNER},
        {"light", DEALER_CLASS_LIGHT},
        {"tractor", DEALER_CLASS_TRACTOR},
        {"attached_fx", DEALER_CLASS_ATTACHED_FX},
        {"internal_fx", DEALER_CLASS_INTERNAL_FX},
        {"repair_droid", DEALER_CLASS_REPAIR_DROID},
        {"repair_kit", DEALER_CLASS_REPAIR_KIT},
        {"shield_battery", DEALER_CLASS_SHIELD_BATTERY},
        {"cloaking_device", DEALER_CLASS_CLOAKING_DEVICE},
        {"munition", DEALER_CLASS_MUNITION},
        {"mine", DEALER_CLASS_MINE},
        {"countermeasure", DEALER_CLASS_COUNTER_MEASURE},
        {"armor", DEALER_CLASS_ARMOR},
    };

    // [Dealer] unsellable_classes and untransferable_classes: what a dealer does not buy and what
    // cannot move to a new ship.
    unsigned int s_UnsellableClasses = DEALER_CLASS_ENGINE;
    unsigned int s_UntransferableClasses = DEALER_CLASS_ENGINE;
    // [EquipmentDealer] require_capable_hardpoint and require_free_hardpoint.
    bool s_RequireCapableHardpoint = true;
    bool s_RequireFreeHardpoint = true;
    // [EquipmentDealer] mount_ignores_hold_space: what goes onto a free hardpoint needs no room in
    // the hold.
    bool s_MountIgnoresHoldSpace = true;

    const DecompExtended::Key DEALER_KEYS[] = {
        DecompExtended::Bool("Dealer", "rank_requirement", &g_DealerRankRequirement, true,
                           DecompExtended::SIDE_CLIENT,
                           "Equipment and ships whose market entry asks for a higher rank than "
                           "the player's cannot be bought (single player; multiplayer with "
                           "rank_requirement_in_multiplayer). The server does not check rank."),
        DecompExtended::Bool("Dealer", "rank_requirement_in_multiplayer",
                           &g_DealerRankRequirementInMultiplayer, false,
                           DecompExtended::SIDE_CLIENT,
                           "rank_requirement applies in multiplayer too; the client keeps the "
                           "rank the server reports for the player."),
        DecompExtended::Flags("Dealer", "unsellable_classes", &s_UnsellableClasses,
                            DEALER_CLASS_ENGINE, DEALER_CLASS_NAMES, DecompExtended::SIDE_CLIENT,
                            "Equipment classes the commodity and equipment dealers refuse to "
                            "buy from the player. The refusal shows the engine message for "
                            "every class. Without engine, an engine can be sold and the ship is "
                            "then without one; the server has no engine rule."),
        DecompExtended::Flags("Dealer", "untransferable_classes", &s_UntransferableClasses,
                            DEALER_CLASS_ENGINE, DEALER_CLASS_NAMES, DecompExtended::SIDE_CLIENT,
                            "Equipment classes the ship dealer refuses to move between the old "
                            "and the new ship. The refusal shows the engine message for every "
                            "class."),
        DecompExtended::Flags("ShipDealer", "classes_left_on_old_ship", &g_ClassesLeftOnOldShip,
                            DEALER_CLASS_ENGINE | DEALER_CLASS_SCANNER | DEALER_CLASS_TRACTOR |
                                DEALER_CLASS_POWER,
                            DEALER_CLASS_NAMES, DecompExtended::SIDE_CLIENT,
                            "Equipment classes of the old ship that do not move over to a new "
                            "ship the player buys; the rest moves to a free hardpoint of the new "
                            "ship, else into its hold."),
        DecompExtended::Int("Dealer", "reputation_too_low_ids", &g_ReputationTooLowIDs,
                            IDS_ERR_REPUTATION_TOO_LOW_TO_BUY,
                          DecompExtended::SIDE_CLIENT, "string id",
                          "Message the equipment and ship dealers show for a good or ship "
                          "whose required reputation the base does not meet.")
            .Range(0.0, 1048575.0),
        DecompExtended::Bool("Dealer", "show_reputation_requirement",
                           &g_DealerShowsReputationRequirement, true,
                           DecompExtended::SIDE_CLIENT,
                           "The equipment and ship dealers' message for a good or ship whose "
                           "required reputation the base does not meet names that reputation "
                           "(-100 to 100), in place of reputation_too_low_ids. The text is "
                           "English in every language version of the game."),
        DecompExtended::Bool("EquipmentDealer", "require_capable_hardpoint",
                           &s_RequireCapableHardpoint, true, DecompExtended::SIDE_CLIENT,
                           "Grey out and reject items without a compatible "
                           "hardpoint in the weapons and equipment tabs. If "
                           "disabled, require_free_hardpoint still applies. "
                           "Disable both to allow purchases into the cargo hold."),
        DecompExtended::Bool("EquipmentDealer", "require_free_hardpoint", &s_RequireFreeHardpoint,
                           true, DecompExtended::SIDE_CLIENT,
                           "Under the weapons and equipment filters a good whose hardpoints are "
                           "all taken (or that none takes) is refused; false sells it into the "
                           "cargo hold."),
        DecompExtended::Bool("EquipmentDealer", "mount_ignores_hold_space",
                           &s_MountIgnoresHoldSpace, true, DecompExtended::SIDE_CLIENT,
                           "A good bought onto a free hardpoint needs no room in the cargo "
                           "hold; false applies the hold-space limit to it too."),
    };

    DecompExtended::Registration s_DealerKeysRegistration(DEALER_KEYS);

    bool DealerRefusesClass(unsigned int classes, int classType)
    {
        return (classes & DealerClassBitOf(classType)) != 0;
    }
} // namespace

unsigned int DealerClassBitOf(int classType)
{
    int const shift = classType - Archetype::A_CLASS_COMMODITY;
    if (shift < 0 || classType > Archetype::A_CLASS_ARMOR)
        return 0;
    return 1u << shift;
}

bool DealerRankRequirementApplies()
{
    if (!g_DealerRankRequirement)
        return false;
    return SinglePlayer() || g_DealerRankRequirementInMultiplayer;
}

void SetReputationRequirementText(CWinControl* text, float feelingRequired)
{
    swprintf(g_NNTextScratchB, NN_TEXT_SCRATCH_CAPACITY,
             DecompStrings::Get(DecompStrings::DEALER_REPUTATION_TOO_LOW),
             (int)(feelingRequired * 100.0f));
    text->SetText(g_NNTextScratchB);
}

// Retail: 0x0047fbe0
CNNDealer::CNNDealer()
    : CNNInventory()
{
    ResetFields();

    m_ShipPackageGoodID = 0;
    m_WelcomeText = nullptr;
    m_WelcomeLine = nullptr;
    m_WelcomeHelp = nullptr;
    m_BuyText = nullptr;
    m_BuyArrow = nullptr;
    m_SellText = nullptr;
    m_SellArrow = nullptr;
    m_BuySellTradeButton = nullptr;
    m_QuantityPrompt = nullptr;
    m_QuantitySlider = nullptr;
    m_QuantityText = nullptr;
    m_QuantityPrice = nullptr;
    m_QuantityTotal = nullptr;
    m_QuantityTotalText = nullptr;
    m_QuantityEdit = nullptr;
    m_TransferItemQuantity = nullptr;
    m_ErrorHelp = nullptr;
    m_PlusMinus = nullptr;
    m_ContinueButton = nullptr;
    m_ContinueText = nullptr;
    m_ShipBuyProblem = nullptr;
    m_BackToShipDealer = nullptr;
    m_ShipDealerShipPrice = nullptr;
    m_PlayerShipTradeInValue = 0;

    TradeMode = TRADE_MODE_COMMODITY;
    m_DealerMode = true;
    Inventory = nullptr;
    Quantity = 1;
    m_TransferPanelHidden = true;
    m_PreviewingShip = false;
    m_ShipHullPrice = 0;
    m_ShownInfoArchID = 0;

    m_BaseFeeling = GetBaseFactionFeeling();

    // Asks for the rank of the player.
    if (SinglePlayer())
    {
        HUDMessageQueueRequestRankRefresh();
        return;
    }
    unsigned char data[4] = {0, 0, 0, 0};
    g_Server->RequestPlayerStats(GetPlayerConnectionID(), data, (int)sizeof(data));
}

namespace
{
    void NNDealerMakeMultiLine(CWinControl* control)
    {
        FontString* const text = static_cast<CNNTextControl*>(control)->GetFontString();
        text->EnableMultiLine();
    }
} // namespace

// row counts from 0, the names of the controls from 1. priceX is the x of the price.
void CNNDealer::CreateItemRow(int row, float priceX)
{
    char name[0x100];
    int const number = row + 1;

    sprintf(name, "ItemButton%d", number);
    float const rowY = (float)row * -0.068f;
    float const buttonY = rowY - 0.131f;
    {
        Vector const buttonPosition = {0.903f, buttonY, 0.0f};
        Vector const buttonHalfExtents = {0.035f, 0.0335f, 0.0f};
        CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_item_select", &buttonPosition,
                                &buttonHalfExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    sprintf(name, "ItemView0%d", number);
    {
        Vector const viewPosition = {1.084f, buttonY, 0.0f};
        Vector const viewHalfExtents = {0.138f, 0.034f, 0.0f};
        CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_item_select", &viewPosition,
                                &viewHalfExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    sprintf(name, "ItemMesh%d", number);
    {
        Vector const meshPosition = {0.903f, buttonY, 0.0f};
        Vector const meshHalfExtents = {0.036f, 0.041f, 0.0f};
        Vector const meshStartYpr = {0.0f, 0.0f, 0.0f};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING |
            STATIC_FLAG_RENDER_TO_WINDOW | STATIC_FLAG_NO_CLEAR_RENDER,
            name, "equipment\\models\\weapons\\li_rad_launcher.cmp", &meshPosition, nullptr,
            &meshHalfExtents, &meshStartYpr, 0x50);
    }

    sprintf(name, "ItemName0%d", number);
    {
        Vector const namePosition = {1.092f, rowY - 0.118f, 0.0f};
        CreateTextControl(name, "ItemName", &namePosition, nullptr, 0.27f, 0.04f, 1.5f, NO_TEXT,
                          FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    sprintf(name, "ItemQuantity0%d", number);
    float const quantityY = rowY - 0.148f;
    {
        Vector const quantityPosition = {1.01f, quantityY, 0.0f};
        CreateTextControl(name, "ItemName", &quantityPosition, nullptr, 0.1f, 0.04f, 1.5f,
                          NO_TEXT, FONT_ALIGN_START, IDS_TIP_QUANTITY, TEXT_ANCHOR_CENTER);
    }

    sprintf(name, "ItemPrice0%d", number);
    {
        Vector const pricePosition = {priceX, rowY - 0.152f, 0.0f};
        CreateTextControl(name, "ItemName", &pricePosition, nullptr, 0.12f, 0.04f, 1.5f,
                          IDS_UNIT_SELL_PRICE, FONT_ALIGN_END, IDS_UNIT_SELL_PRICE,
                          TEXT_ANCHOR_CENTER);
    }

    if (TradeMode != TRADE_MODE_COMMODITY)
        return;

    sprintf(name, "ItemGoodDeal0%d", number);
    Vector const dealPosition = {1.201f, quantityY, 0.0001f};
    Vector const dealHalfExtents = {0.012f, 0.012f, 0.0f};
    Vector const dealStartYpr = {0.0f, 0.0f, 0.0f};
    CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, name,
                        "Interface\\NeuroNet\\Inventory\\INV_green_square.3db", &dealPosition,
                        nullptr, &dealHalfExtents, &dealStartYpr);
}

// The ship dealer shows only title, the others also the name of the base.
void CNNDealer::ShowWelcomeText(wchar_t const* title)
{
    int const baseIDs = GetClientCurrentBaseStridName();
    if (baseIDs == 0)
        return;

    wchar_t const* welcomeString = title;
    wchar_t baseName[0x40];
    wchar_t format[0x3f];
    wchar_t welcome[0x100];
    if (TradeMode != TRADE_MODE_SHIP)
    {
        if (GetIDsStringWWithRawFallback((unsigned)baseIDs, baseName, (int)_countof(baseName)) == 0)
            baseName[0] = 0;
        GetIDsStringWWithRawFallback(IDS_WELCOME_TO_THE_BASE, format, (int)_countof(format));
        _swprintf(welcome, format, baseName, title);
        CharUpperW(welcome);
        welcomeString = welcome;
    }
    m_WelcomeText->SetText(welcomeString);
}

// The panel of the item that is bought or sold.
void CNNDealer::CreateTransferPanel(float priceColumn, Vector const& zeroVector)
{
    {
        Vector const buttonPosition = {0.502f, -0.171f, 0.0f};
        Vector const buttonHalfExtents = {0.035f, 0.0335f, 0.0f};
        m_TransferItemButton = CreateWireStaticControl(WIRE_FLAGS_NONE, "TransferItemButton",
                                                       &buttonPosition, &buttonHalfExtents,
                                                       NO_TOOL_TIP, WIRE_EDGE_DEFAULT);
    }
    {
        Vector const viewPosition = {0.683f, -0.171f, 0.0f};
        Vector const viewHalfExtents = {0.138f, 0.034f, 0.0f};
        m_TransferItemView = CreateWireStaticControl(WIRE_FLAGS_NONE, "TransferItemView",
                                                     &viewPosition, &viewHalfExtents, NO_TOOL_TIP,
                                                     WIRE_EDGE_DEFAULT);
    }
    {
        Vector const meshPosition = {0.502f, -0.171f, 0.0f};
        Vector const meshHalfExtents = {0.036f, 0.041f, 0.0f};
        m_TransferItemMesh = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_RENDER_TO_WINDOW |
            STATIC_FLAG_NO_CLEAR_RENDER,
            "TransferItemMesh", "equipment\\models\\weapons\\li_rad_launcher.cmp", &meshPosition,
            nullptr, &meshHalfExtents, &zeroVector, 0x50);
    }
    {
        Vector const namePosition = {0.691f, -0.15799999f, 0.0f};
        m_TransferItemName = CreateTextControl("TransferItemName", "ItemName", &namePosition,
                                               nullptr, 0.27f, 0.04f, 1.5f, NO_TEXT,
                                               FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    {
        Vector const quantityPosition = {0.60899997f, -0.188f, 0.0f};
        m_TransferItemQuantity = CreateTextControl(
            "TransferItemQuantity", "ItemName", &quantityPosition, nullptr, 0.1f, 0.04f, 1.5f,
            NO_TEXT, FONT_ALIGN_START, IDS_TIP_QUANTITY, TEXT_ANCHOR_CENTER);
    }
    {
        Vector const damagePosition = {0.502f, -0.19800001f, 0.001f};
        Vector const damageHalfExtents = {0.03f, 0.003f, 0.0f};
        m_TransferItemDamage = CreateCargoBarControl(
            "TransferItemDamage", "", &damagePosition, nullptr, &damageHalfExtents, WIN_HORIZONTAL,
            IDS_TIP_ITEM_HEALTH, g_NNPaletteGreen, g_NNPaletteGreen);
        m_TransferItemDamage->SetRenderFlags(STATIC_FLAG_NO_WIRE_RENDER);
    }
    {
        Vector const pricePosition = {priceColumn + 0.72800004f, -0.192f, 0.0f};
        m_TransferItemPrice = CreateTextControl(
            "TransferItemPrice", "ItemName", &pricePosition, nullptr, 0.12f, 0.04f, 1.5f,
            IDS_UNIT_SELL_PRICE, FONT_ALIGN_END, IDS_UNIT_SELL_PRICE, TEXT_ANCHOR_CENTER);
    }
    {
        Vector const dealPosition = {0.8f, -0.188f, 0.001f};
        Vector const dealHalfExtents = {0.012f, 0.012f, 0.0f};
        m_TransferItemGoodDeal = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "TransferItemGoodDeal",
            "Interface\\NeuroNet\\Inventory\\INV_green_square.3db", &dealPosition, nullptr,
            &dealHalfExtents, &zeroVector);
        m_TransferItemGoodDeal->HitPriority = 100;
    }
}

// Retail: 0x00480d10
void CNNDealer::CreateControls()
{
    // BindControls of CNNInventory finds the controls of the rows by their names.
    float priceColumn = 0.025f;
    if (TradeMode == TRADE_MODE_COMMODITY)
        priceColumn = 0.0f;

    {
        Vector const titlePosition = {1.0550001f, -0.039f, 0.0f};
        CreateTextControl("PlayerTitle", "PageHeader", &titlePosition, nullptr, 0.394f, 0.03f,
                          1.65f, IDS_DEALER, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    float const priceX = priceColumn + 1.1290001f;

    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        CreateItemRow(row, priceX);

    {
        Vector const infoOffset = {0.09f, -0.537f, 0.0f};
        CreateRichTextWin("InfoCard_Info", 1.09f, 0.255f, &infoOffset, RICH_TEXT_AUTO_SCROLLBAR);
        m_InfoCardFacts = CreateRichTextWin("InfoCard_Facts", 0.5f, 0.265f, &infoOffset,
                                            RICH_TEXT_AUTO_SCROLLBAR);
        m_InfoCardFacts->HideAndDeactivate();
        Vector const statsOffset = {0.69f, -0.537f, 0.0f};
        m_InfoCardStats = CreateRichTextWin("InfoCard_Stats", 0.29f, 0.265f, &statsOffset,
                                            RICH_TEXT_AUTO_SCROLLBAR);
        m_InfoCardStats->HideAndDeactivate();
        Vector const valuesOffset = {0.99f, -0.537f, 0.0f};
        m_InfoCardValues = CreateRichTextWin("InfoCard_Values", 0.17f, 0.265f, &valuesOffset,
                                             RICH_TEXT_AUTO_SCROLLBAR);
        m_InfoCardValues->HideAndDeactivate();
    }

    {
        Vector const scrollPosition = {1.2349f, -0.099f, 0.0f};
        CreateUIScroll("Inventory_Scroll", &scrollPosition, 0.019f, 0.335f, 0, 5, 5, WIN_VERTICAL);
    }

    {
        Vector const closePosition = {1.251f, -0.04f, 0.0f};
        Vector const closeHalfExtents = {0.02f, 0.02f, 0.0f};
        m_CloseButton = CreateButtonControl(
            BUTTON_FLAG_ACTION, "Inventory_Close", "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
            "ui_select_item", nullptr, &closePosition, nullptr, &closeHalfExtents, IDS_TIP_CLOSE,
            NO_TOOL_TIP, NO_COMMAND);
    }

    {
        Vector const welcomePosition = {0.645f, -0.05f, 0.0f};
        m_WelcomeText = CreateTextControl("WelcomeText", "SubHeader", &welcomePosition, nullptr,
                                          0.37f, 0.06f, 1.8f, NO_TEXT, FONT_ALIGN_CENTER,
                                          NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        NNDealerMakeMultiLine(m_WelcomeText);
    }

    // The ship dealer shows these texts higher up.
    float helpY = -0.2f;
    float lineY = -0.143f;
    if (TradeMode == TRADE_MODE_SHIP)
    {
        helpY = -0.131f;
        lineY = -0.072f;
    }

    {
        Vector const linePosition = {0.643f, lineY, 0.0f};
        Vector const lineHalfExtents = {0.0f, 0.0f, 0.0f};
        Vector const lineStartYpr = {0.0f, 0.0f, 0.0f};
        m_WelcomeLine = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "WelcomeLine",
            "Interface\\NeuroNet\\Inventory\\partitionline.3db", &linePosition, nullptr,
            &lineHalfExtents, &lineStartYpr);
    }

    wchar_t title[0x40];
    title[0] = 0;
    unsigned helpIDs = 0;
    if (TradeMode == TRADE_MODE_COMMODITY)
    {
        if (GetIDsStringWWithRawFallback(IDS_COMMODITY_TRADER, title, (int)_countof(title)) == 0)
            title[0] = 0;
        helpIDs = IDS_HELP_COMMODITY_DEALER;
    }
    else if (TradeMode == TRADE_MODE_SHIP)
    {
        if (GetIDsStringWWithRawFallback(IDS_CARGO_TRANSFER, title, (int)_countof(title)) == 0)
            title[0] = 0;
        helpIDs = GetPlayerShipArchetypeID() != 0 ? IDS_HELP_SHIP_DEALER_FINAL_STAGE
                                                  : IDS_HELP_SHIP_DEALER_NO_CREDITS;
    }
    else if (TradeMode == TRADE_MODE_EQUIPMENT)
    {
        if (GetIDsStringWWithRawFallback(IDS_EQUIPMENT_DEALER, title, (int)_countof(title)) == 0)
            title[0] = 0;
        helpIDs = IDS_HELP_EQUIPMENT_DEALER;
    }

    {
        Vector const helpPosition = {0.657f, helpY, 0.0f};
        m_WelcomeHelp = CreateTextControl("WelcomeHelp", "Normal", &helpPosition, nullptr, 0.35f,
                                          0.06f, 1.4f, helpIDs, FONT_ALIGN_START, NO_TOOL_TIP,
                                          TEXT_ANCHOR_CENTER);
        NNDealerMakeMultiLine(m_WelcomeHelp);
    }

    ShowWelcomeText(title);

    Vector const zeroVector = {0.0f, 0.0f, 0.0f};
    {
        Vector const buyTextPosition = {0.683f, -0.081f, 0.0f};
        m_BuyText = CreateTextControl("BuyText", "ButtonText", &buyTextPosition, nullptr, 0.164f,
                                      0.06f, 2.0f, IDS_BUY, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                      TEXT_ANCHOR_CENTER);
    }

    {
        Vector const arrowPosition = {0.563f, -0.074f, 0.0f};
        m_BuyArrow = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                         "BuyArrow",
                                         "Interface\\NeuroNet\\Inventory\\INV_buyarrow.3db",
                                         &arrowPosition, nullptr, &zeroVector, &zeroVector);
    }

    {
        Vector const sellTextPosition = {0.601f, -0.081f, 0.0f};
        m_SellText = CreateTextControl("SellText", "ButtonText", &sellTextPosition, nullptr, 0.164f,
                                       0.06f, 2.0f, IDS_SELL, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                       TEXT_ANCHOR_CENTER);
    }

    {
        Vector const arrowPosition = {0.726f, -0.073f, 0.0f};
        m_SellArrow = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                          "SellArrow",
                                          "Interface\\NeuroNet\\Inventory\\INV_sellarrow.3db",
                                          &arrowPosition, nullptr, &zeroVector, &zeroVector);
    }

    {
        Vector const buttonPosition = {0.645f, -0.073f, 0.0f};
        Vector const buttonHalfExtents = {0.134f, 0.026f, 0.0f};
        m_BuySellTradeButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "BuySellTradeButton", "ui_item_select", &buttonPosition,
            &buttonHalfExtents, IDS_BUY, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    // CNNInventory also gives these controls to the partner (INV_PROP_OPEN).
    CreateTransferPanel(priceColumn, zeroVector);

    float promptY = -0.26f;
    float totalY = -0.461f;
    float textY = -0.359f;
    float sliderY = -0.28f;
    float priceY = -0.41f;
    if (TradeMode == TRADE_MODE_SHIP)
    {
        totalY = -0.424f;
        promptY = -0.247f;
        textY = -0.337f;
        sliderY = -0.263f;
        priceY = -0.382f;
    }

    {
        Vector const promptPosition = {0.648f, promptY, 0.0f};
        m_QuantityPrompt = CreateTextControl("QuantityPrompt", "Normal", &promptPosition, nullptr,
                                             0.384f, 0.06f, 1.8f, IDS_SELECT_QUANTITY,
                                             FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    {
        Vector const sliderPosition = {0.494f, sliderY, 0.0f};
        m_QuantitySlider = CreateUIScroll("QuantitySlider", &sliderPosition, 0.314f, 0.019f, 0, 5,
                                          1, WIN_HORIZONTAL);
        m_QuantitySlider->SetStepMode(true);
        m_QuantitySlider->SetPageField(1.0f);
    }

    {
        Vector const textPosition = {0.706f, textY, 0.0f};
        m_QuantityText = CreateTextControl("QuantityText", "Normal", &textPosition, nullptr, 0.384f,
                                           0.06f, 1.6f, IDS_QUANTITY, FONT_ALIGN_START, NO_TOOL_TIP,
                                           TEXT_ANCHOR_CENTER);
        Vector const pricePosition = {0.706f, priceY, 0.0f};
        m_QuantityPrice = CreateTextControl("QuantityPrice", "Normal", &pricePosition, nullptr,
                                            0.384f, 0.06f, 1.6f, IDS_PRICE, FONT_ALIGN_START,
                                            NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        Vector const totalPosition = {0.706f, totalY, 0.0f};
        m_QuantityTotal = CreateTextControl("QuantityTotal", "Normal", &totalPosition, nullptr,
                                            0.384f, 0.06f, 1.6f, IDS_TOTAL, FONT_ALIGN_START,
                                            NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    {
        Vector const pricePosition = {0.864f, priceY, 0.0f};
        m_TransferPriceText = CreateTextControl("TransferPriceText", "Normal", &pricePosition,
                                                nullptr, 0.384f, 0.06f, 1.6f, NO_TEXT,
                                                FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        Vector const totalPosition = {0.864f, totalY, 0.0f};
        m_QuantityTotalText = CreateTextControl("QuantityTotalText", "Normal", &totalPosition,
                                                nullptr, 0.384f, 0.06f, 1.6f, NO_TEXT,
                                                FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    ColorRGBA8 const white = {0xff, 0xff, 0xff, 0xff};
    {
        Vector const errorPosition = {0.645f, -0.072f, 0.0f};
        m_ErrorHelp = CreateTextControl("ErrorHelp", "Normal", &errorPosition, nullptr, 0.352f,
                                        0.06f, 1.4f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                        TEXT_ANCHOR_CENTER);
        NNDealerMakeMultiLine(m_ErrorHelp);
        m_ErrorHelp->SetColourOverride(white, true);
    }

    {
        Vector const plusMinusPosition = {0.677f, totalY, 0.0f};
        m_PlusMinus = CreateTextControl("PlusMinus", "Normal", &plusMinusPosition, nullptr, 0.05f,
                                        0.06f, 1.8f, IDS_PLUS_SIGN, FONT_ALIGN_START, NO_TOOL_TIP,
                                        TEXT_ANCHOR_CENTER);
    }

    {
        Vector const editPosition = {0.864f, textY, 0.0f};
        m_QuantityEdit = CreateEditControl("QuantityEdit", "Normal", &editPosition, nullptr, 0.384f,
                                           0.06f, 1.6f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP);
        m_QuantityEdit->AllowEditing(QUANTITY_EDIT_MAX_LENGTH);
        m_QuantityEdit->SetDigitsOnly(true);
    }

    m_ContinueButton = nullptr;
    m_ContinueText = nullptr;
    m_ShipBuyProblem = nullptr;
    m_BackToShipDealer = nullptr;
    if (TradeMode != TRADE_MODE_SHIP)
        return;

    m_PreviewingShip = true;
    {
        Vector const buttonPosition = {0.645f, -0.473f, 0.0f};
        Vector const buttonHalfExtents = {0.134f, 0.026f, 0.0f};
        m_ContinueButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "ContinueButton", "ui_item_select", &buttonPosition,
            &buttonHalfExtents, IDS_TIP_PROCEED_EQUIPMENT_TRANSFER, NO_COMMAND, WIRE_EDGE_DEFAULT);
        Vector const textPosition = {0.643f, -0.4816f, 0.0f};
        m_ContinueText = CreateTextControl("ContinueText", "ButtonText", &textPosition, nullptr,
                                           0.265f, 0.06f, 1.8f, IDS_DEALER_CONTINUE,
                                           FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    // The rest needs a ship to trade in.
    if (GetPlayerShipArchetypeID() == 0)
        return;

    {
        Vector const backPosition = {1.21f, -0.04f, 0.0f};
        Vector const backHalfExtents = {0.02f, 0.02f, 0.0f};
        m_BackToShipDealer = CreateButtonControl(
            BUTTON_FLAG_ACTION, "BackToShipDealer",
            "Interface\\neuronet\\inventory\\INV_goback.3db", nullptr, "ui_select_item", nullptr,
            &backPosition, nullptr, &backHalfExtents, IDS_TIP_GO_BACK_SELECT_SHIP_SCREEN,
            NO_TOOL_TIP, NO_COMMAND);
    }

    {
        Vector const pricePosition = {1.051f, -0.072f, 0.0f};
        m_ShipDealerShipPrice = CreateTextControl(
            "ShipDealerShipPrice", "SubHeader", &pricePosition, nullptr, 0.403f, 0.03f, 1.4f,
            IDS_SHIP_PRICE, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    {
        Vector const problemPosition = {0.474f, -0.431f, 0.0f};
        m_ShipBuyProblem = CreateTextControl("ShipBuyProblem", "SubHeader", &problemPosition,
                                             nullptr, 0.36f, 0.06f, 1.6f, NO_TEXT, FONT_ALIGN_START,
                                             NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        NNDealerMakeMultiLine(m_ShipBuyProblem);
        m_ShipBuyProblem->SetColourOverride(white, true);
    }
}

// Limits maxCount to the nanobots or shield batteries that the ship can still take. A negative
// limit means no limit. outReason is set when nothing fits.
int CNNDealer::CapToConsumableLimit(int maxCount, unsigned archID,
                                    Archetype::CShipArchetype const& ship,
                                    BuyLimitReason* outReason)
{
    bool const nanobots = archID == g_NanobotArchID;
    EquipDesc const* const carried = Inventory->GetShip().Loadout.FindMatchingCargo(archID, 0, 1.0f);
    int const carriedCount = carried != nullptr ? carried->Count : 0;
    int const limit = nanobots ? ship.NanobotLimit : ship.ShieldBatteryLimit;
    int const room = limit - carriedCount;
    if (maxCount > room && limit >= 0)
        maxCount = room;
    if (maxCount <= 0)
    {
        maxCount = 0;
        *outReason = nanobots ? BUY_REASON_NANOBOT_LIMIT : BUY_REASON_SHIELD_BATTERY_LIMIT;
    }
    return maxCount;
}

// Limits maxCount by the hold of the partner and the limits of the ship. outReason is set when
// nothing fits.
int CNNDealer::CapToPartnerShip(int maxCount, BuyLimitReason* outReason)
{
    EquipDesc* const item = GetSelectedItem();
    if (item == nullptr || Inventory == nullptr)
        return maxCount;

    if (item->ArchID != 0)
    {
        Archetype::CEquipmentArchetype* const equipment = Archetype::GetEquipment(item->ArchID);
        if (equipment != nullptr)
        {
            float const volume = equipment->Volume;
            if (volume > 0.0f)
            {
                float capacity = 0.0f;
                float used = 0.0f;
                Inventory->GetShip().GetCargoCapacityAndUsed(&capacity, &used);
                int const fit = (int)(((double)capacity - used) / volume);
                if (maxCount >= fit)
                    maxCount = fit;
                if (maxCount == 0)
                    *outReason = BUY_REASON_SHIP_HOLD_FULL;
            }
        }
    }

    unsigned const archID = item->ArchID;
    if (archID == g_NanobotArchID || archID == g_ShieldBatteryArchID)
    {
        Archetype::CShipArchetype const* const shipArch =
            Archetype::GetShip(Inventory->GetShip().ShipArchID);
        if (shipArch != nullptr)
            maxCount = CapToConsumableLimit(maxCount, archID, *shipArch, outReason);
    }
    return maxCount;
}

void CNNDealer::ShowBuyRefusal(BuyLimitReason reason, float rankRequired, float feelingRequired)
{
    switch (reason)
    {
    case BUY_REASON_HOLD_FULL: ShowErrorText(IDS_ERR_NO_CARGO_SPACE_TO_BUY, 0); break;
    case BUY_REASON_NO_CREDITS: ShowErrorText(IDS_ERR_NO_CREDITS_TO_BUY, 0); break;
    case BUY_REASON_NO_SHIP: ShowErrorText(IDS_ERR_MUST_OWN_SHIP_TO_BUY, 0); break;
    case BUY_REASON_SHIP_HOLD_FULL: ShowErrorText(IDS_ERR_NO_CARGO_SPACE_TO_MOVE, 0); break;
    case BUY_REASON_RANK_TOO_LOW: ShowErrorText(IDS_ERR_LEVEL_TOO_LOW_TO_BUY, (int)rankRequired); break;
    case BUY_REASON_FEELING_TOO_LOW:
        ShowErrorText((unsigned)g_ReputationTooLowIDs, 0);
        if (g_DealerShowsReputationRequirement)
            SetReputationRequirementText(m_ErrorHelp, feelingRequired);
        break;
    case BUY_REASON_NO_HARDPOINT: ShowErrorText(IDS_ERR_NO_CAPABLE_HARD_POINT, 0); break;
    case BUY_REASON_NO_FREE_HARDPOINT: ShowErrorText(IDS_ERR_NO_FREE_HARD_POINT, 0); break;
    case BUY_REASON_NANOBOT_LIMIT: ShowErrorText(IDS_ERR_NANOBOTS_FULL, 0); break;
    case BUY_REASON_SHIELD_BATTERY_LIMIT: ShowErrorText(IDS_ERR_SHIELD_BATTERIES_FULL, 0); break;
    case BUY_REASON_AMMO_LIMIT: ShowErrorText(IDS_ERR_AMMO_FULL, 0); break;
    default: break;
    }
}

// Without a ship to trade in, the window has no price line and no problem line.
void CNNDealer::UpdateShipDealerPrice()
{
    if (m_SelectedIndex == NO_ROW && Inventory->GetSelectedIndex() == NO_ROW)
        m_WelcomeHelp->ShowAndActivate();
    else
        m_WelcomeHelp->HideAndDeactivate();

    int const ownResale = NNLoadoutResaleValue(&m_Ship.Loadout, &m_Ship,
                                               &Inventory->GetSavedLoadout());
    int const partnerResale = NNLoadoutResaleValue(&Inventory->GetShip().Loadout, &Inventory->GetShip(),
                                                   &Inventory->GetSavedLoadout());
    int shipPrice = m_ShipHullPrice - ownResale + partnerResale;
    if (shipPrice < 0)
        shipPrice = 0;
    FormatGroupedNumber(m_TextScratch, shipPrice, IDS_SHIP_PRICE);
    if (m_ShipDealerShipPrice != nullptr)
        m_ShipDealerShipPrice->SetText(m_TextScratch);

    int const cost = m_ShipHullPrice - m_PlayerShipTradeInValue - ownResale + partnerResale;
    if (m_ShipBuyProblem != nullptr && cost > (int)GetPlayerCredits())
    {
        m_ContinueButton->Hide();
        m_ContinueText->Hide();
        FormatGroupedNumber(m_TextScratch, cost - (int)GetPlayerCredits(), -1);
        GetIDsStringWWithRawFallback(IDS_ERR_NEED_MORE_CREDITS_FOR_SHIP, g_NNTextScratchA, g_NNTextScratchCapacity);
        swprintf(g_NNTextScratchB, NN_TEXT_SCRATCH_CAPACITY, g_NNTextScratchA, m_TextScratch);
        m_ShipBuyProblem->SetText(g_NNTextScratchB);
    }
    else
    {
        m_ContinueButton->Show();
        m_ContinueText->Show();
        if (m_ShipBuyProblem != nullptr)
            m_ShipBuyProblem->SetTextIDs(NO_TEXT);
    }
}

void CNNDealer::ShowQuantityText()
{
    swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", Quantity);
    m_QuantityEdit->SetText(m_TextScratch);
}

void CNNDealer::SetQuantity(int count)
{
    Quantity = count;
    m_QuantitySlider->SetScrollValue(Quantity);
    ShowQuantityText();
}

// anySelection is false during the preview of a ship, even with a selected row.
void CNNDealer::ShowSelectionControls(bool ownSelection, bool partnerSelection, bool anySelection)
{
    m_WelcomeText->SetVisible(!anySelection);
    m_WelcomeLine->SetVisible(!anySelection);
    m_WelcomeHelp->SetVisible(!anySelection);
    m_BuyText->SetVisible(ownSelection);
    m_BuyArrow->SetVisible(ownSelection);
    m_SellText->SetVisible(partnerSelection);
    m_SellArrow->SetVisible(partnerSelection);
    m_BuySellTradeButton->SetVisible(anySelection);
    m_TransferItemButton->SetVisible(anySelection);
    m_TransferItemView->SetVisible(anySelection);
    m_TransferItemMesh->SetVisible(anySelection);
    m_TransferItemName->SetVisible(anySelection);
    m_TransferItemQuantity->SetVisible(anySelection);
    m_TransferItemDamage->SetVisible(partnerSelection);
    m_TransferItemPrice->SetVisible(anySelection);

    if (TradeMode != TRADE_MODE_COMMODITY)
    {
        m_TransferItemGoodDeal->HideAndDeactivate();
    }
    else
    {
        m_TransferItemGoodDeal->SetVisible(anySelection);
        m_BuySellTradeButton->SetSoundSlot(ownSelection ? UI_SOUND_BUY_COMMODITY : 0);
    }

    m_QuantityPrompt->SetVisible(anySelection);
    m_QuantitySlider->SetVisible(anySelection);
    m_QuantityText->SetVisible(anySelection);
    m_QuantityPrice->SetVisible(anySelection);
    m_QuantityTotal->SetVisible(anySelection);
    m_TransferPriceText->SetVisible(anySelection);
    m_QuantityTotalText->SetVisible(anySelection);
    m_QuantityEdit->SetVisible(anySelection);
    m_PlusMinus->SetVisible(anySelection);

    if (TradeMode == TRADE_MODE_SHIP)
        m_BuySellTradeButton->SetToolTipIDs(IDS_TIP_TRANSFER_ITEM);
    else
        m_BuySellTradeButton->SetToolTipIDs(ownSelection ? IDS_TIP_PURCHASE_ITEM : IDS_TIP_SELL_ITEM);
    m_PlusMinus->SetTextIDs(ownSelection ? IDS_MINUS_SIGN : IDS_PLUS_SIGN);
}

// BUY_REASON_NONE when nothing is against the purchase. maxCount is the number that could be
// bought. Without a market the two requirements stay unchanged.
BuyLimitReason CNNDealer::FindMarketRefusal(unsigned goodID, int maxCount, float* outRankRequired,
                                            float* outFeelingRequired)
{
    unsigned const baseID = GetClientLocationCurrentBase();
    ClientMarket* const market = baseID != 0 ? GetClientLocationBaseMarket(baseID) : nullptr;
    if (market == nullptr)
        return BUY_REASON_NONE;

    *outRankRequired = ClientMarketGetMinLevel(market, goodID);
    int const rank = GetPlayerRankLevel();
    *outFeelingRequired = ClientMarketGetMinRep(market, goodID);

    // Only a rank from 0 to 998 is tested.
    BuyLimitReason refusal = BUY_REASON_NONE;
    if (DealerRankRequirementApplies() && rank >= 0 && rank < 999 &&
        rank < *outRankRequired)
        refusal = BUY_REASON_RANK_TOO_LOW;
    else if (m_BaseFeeling < *outFeelingRequired)
        refusal = BUY_REASON_FEELING_TOO_LOW;

    // A missing hardpoint is the more important reason. A free one is only needed when something
    // can be bought.
    NNItemFilter const filter = Inventory->GetMode();
    if (filter == NN_FILTER_WEAPONS || filter == NN_FILTER_EQUIPMENT)
    {
        CShipViewControl* const view = Inventory->GetShip().ShipView;
        if (s_RequireCapableHardpoint && view->FindHardpointForGood(goodID, true) == nullptr)
            return BUY_REASON_NO_HARDPOINT;
        if (s_RequireFreeHardpoint && refusal == BUY_REASON_NONE && maxCount > 0 &&
            view->FindHardpointForGood(goodID, false) == nullptr)
            return BUY_REASON_NO_FREE_HARDPOINT;
    }
    return refusal;
}

// Returns how many can be bought or taken.
int CNNDealer::UpdateBuyPanel()
{
    int maxCount = m_TransferItemMaxCount;
    float rankRequired = 0.0f;
    float feelingRequired = 0.0f;
    BuyLimitReason reason = BUY_REASON_NONE;
    if (TradeMode != TRADE_MODE_SHIP)
    {
        unsigned const goodID = GetSelectedMarketGood();
        maxCount = GetMaxBuyCount(goodID, &reason);
        if (reason == BUY_REASON_NONE || reason == BUY_REASON_NO_CREDITS)
        {
            BuyLimitReason const refusal =
                FindMarketRefusal(goodID, maxCount, &rankRequired, &feelingRequired);
            if (refusal != BUY_REASON_NONE)
            {
                reason = refusal;
                maxCount = 0;
            }
        }
    }
    else
    {
        maxCount = CapToPartnerShip(maxCount, &reason);
    }

    if (maxCount != 0)
    {
        m_QuantitySlider->SetScrollRange(1, maxCount);
        if (Quantity > maxCount)
            SetQuantity(maxCount);
    }
    else
    {
        ShowBuyRefusal(reason, rankRequired, feelingRequired);
    }

    swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", maxCount);
    m_TransferItemQuantity->SetText(m_TextScratch);
    if (maxCount > 1)
    {
        m_QuantityEdit->AllowEditing(QUANTITY_EDIT_MAX_LENGTH);
        m_QuantityPrompt->Show();
    }
    else
    {
        m_QuantityEdit->StopEditing();
        m_QuantityPrompt->Hide();
    }
    Archetype::CEquipmentArchetype* const shown = Archetype::GetEquipment(m_TransferItemArchID);
    if (shown != nullptr &&
        DealerRefusesClass(s_UntransferableClasses, (int)shown->GetClassType()) &&
        TradeMode == TRADE_MODE_SHIP)
        ShowErrorText(IDS_ERR_ENGINES_NOT_TRANSFERABLE, 0);
    return maxCount;
}

void CNNDealer::UpdateSellPanel()
{
    m_QuantitySlider->SetScrollRange(1, m_TransferItemMaxCount);
    if ((TradeMode == TRADE_MODE_COMMODITY || TradeMode == TRADE_MODE_EQUIPMENT) && Inventory != nullptr)
    {
        EquipDesc* const partnerItem = Inventory->GetSelectedItem();
        if (partnerItem != nullptr && partnerItem->Mission)
            ShowErrorText(IDS_ERR_MISSION_CARGO_NOT_SELLABLE, 0);
    }
    Archetype::CEquipmentArchetype* const shown = Archetype::GetEquipment(m_TransferItemArchID);
    bool const shipDealer = TradeMode == TRADE_MODE_SHIP;
    unsigned int const refusedClasses =
        shipDealer ? s_UntransferableClasses : s_UnsellableClasses;
    if (shown != nullptr && DealerRefusesClass(refusedClasses, (int)shown->GetClassType()))
        ShowErrorText(shipDealer ? IDS_ERR_ENGINES_NOT_TRANSFERABLE
                                 : IDS_CANNOT_SELL_ENGINE,
                      0);
    swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", m_TransferItemMaxCount);
    m_TransferItemQuantity->SetText(m_TextScratch);
    if (m_TransferItemMaxCount > 1)
        m_QuantityEdit->AllowEditing(QUANTITY_EDIT_MAX_LENGTH);
    else
        m_QuantityEdit->StopEditing();
}

// The limits on buying are tested again in every frame.
// Retail: 0x0047fef0
void CNNDealer::Update()
{
    // The partner uses the info card of this window.
    if (Inventory != nullptr)
    {
        Flags = (unsigned char)((Flags & ~WIN3D_VISIBLE) | (Inventory->Flags & WIN3D_VISIBLE));
        if (Inventory->GetInfoCardFacts() == nullptr)
        {
            Inventory->SetInfoCardPanes(m_InfoCardFacts, m_InfoCardStats, m_InfoCardValues);
        }
    }

    // Update can delete the child, so the next one is read first.
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        if (child->HasFlag(WIN3D_ACTIVE))
            child->Update();
        else
            child->UpdateInactive();
        child = next;
    }

    if (!HasFlag(WIN3D_ACTIVE))
        return;

    if (TradeMode == TRADE_MODE_COMMODITY || TradeMode == TRADE_MODE_EQUIPMENT)
    {
        RefreshMarketList();
    }
    else if (TradeMode == TRADE_MODE_SHIP)
    {
        RefreshItemList(false);
        EquipDesc* const item = GetSelectedItem();
        if (item != nullptr)
            ShowInfoCard(item->ArchID, 0);
    }

    m_ErrorHelp->Hide();

    // In dealer mode a row is selected, otherwise an item. The preview of a ship counts as no
    // selection.
    bool const ownSelection =
        m_DealerMode ? m_SelectedIndex != NO_ROW : GetSelectedItem() != nullptr;
    bool partnerSelection = Inventory->GetDealerMode() ? Inventory->GetSelectedIndex() != NO_ROW
                                                         : Inventory->GetSelectedItem() != nullptr;
    bool anySelection = ownSelection || partnerSelection;
    if (m_PreviewingShip)
    {
        anySelection = false;
        partnerSelection = false;
    }

    ShowSelectionControls(ownSelection, partnerSelection, anySelection);

    // When the panel opens, the quantity starts with the selected stack of the partner.
    bool const hideTransfer = !anySelection;
    if (m_TransferPanelHidden != hideTransfer)
    {
        m_TransferPanelHidden = hideTransfer;
        EquipDesc* const partnerItem = Inventory->GetSelectedItem();
        SetQuantity(partnerItem != nullptr ? partnerItem->Count : 1);
    }

    int maxCount = 0;
    if (anySelection)
    {
        FormatGroupedNumber(m_TextScratch, m_TransferItemUnitPrice, -1);
        m_TransferPriceText->SetText(m_TextScratch);
        if (Quantity == 0)
        {
            Quantity = 1;
            ShowQuantityText();
        }

        if (m_SelectedIndex != NO_ROW)
            maxCount = UpdateBuyPanel();
        else
            UpdateSellPanel();

        FormatGroupedNumber(m_TextScratch, Quantity * m_TransferItemUnitPrice, -1);
        m_QuantityTotalText->SetText(m_TextScratch);
    }

    if (TradeMode == TRADE_MODE_SHIP)
        UpdateShipDealerPrice();

    if (Inventory->GetTradePending())
    {
        m_BuySellTradeButton->Hide();
        m_BuyText->Hide();
        m_BuyArrow->Hide();
        m_SellText->Hide();
        m_SellArrow->Hide();
    }

    if (Inventory->GetCheckStockAfterBuy() || Inventory->GetCheckHardpointAfterBuy())
        m_ErrorHelp->SetTextIDs(NO_TEXT);

    // The item that was just bought no longer fits: drop the selection when nothing more can be
    // bought.
    if (!Inventory->GetDeselectBoughtGoodIfEmpty())
        return;
    Inventory->SetDeselectBoughtGoodIfEmpty(false);
    if (m_SelectedIndex == NO_ROW || TradeMode == TRADE_MODE_SHIP)
        return;
    unsigned const selectedGood = GetSelectedMarketGood();
    if (maxCount != 0 || selectedGood != Inventory->GetPendingBuyGoodID())
        return;
    ClearSelection();
    m_ErrorHelp->SetTextIDs(NO_TEXT);
}

// Mounts the selected item of the partner on this ship, or moves the selected item of this ship to
// the hardpoint. Only for weapons and equipment that fit the hardpoint.
void CNNDealer::DropOnShipView(char const* name)
{
    CacheString hardpoint;
    hardpoint.Value = StringAlloc(name, false);
    if (Inventory != nullptr && Inventory->GetSelectedItem() != nullptr)
    {
        EquipDesc* const item = Inventory->GetSelectedItem();
        if (item == nullptr || !HardpointTakesItem(*item, hardpoint.Value))
            return;
        if (m_Ship.MountItem(item, &hardpoint, 0, true))
            Inventory->GetShip().RemoveItem(item, 0);
        ClearSelection();
        Inventory->ClearSelection();
        return;
    }

    EquipDesc* const item = GetSelectedItem();
    if (item == nullptr || !HardpointTakesItem(*item, hardpoint.Value))
        return;
    m_Ship.SetItemHardpoint(item, hardpoint.Value);
    ClearSelection();
    if (Inventory != nullptr)
        Inventory->ClearSelection();
}

// The ship dealer moves the item back into the ship of this window.
void CNNDealer::TakePartnerSelection()
{
    CNNInventory* const partner = Inventory;
    EquipDesc* const item = partner->GetSelectedItem();
    if (item == nullptr || partner->Dealer == nullptr || partner->Dealer->Quantity == 0)
        return;

    int const count = partner->Dealer->Quantity;
    item->SetEquipped(false);
    if (partner->Dealer->m_Ship.AddItem(item, count, true))
        partner->GetShip().RemoveItem(item, count);
    partner->ClearSelection();
    partner->ClearSelectedItem();
    partner->Dealer->ClearSelectedItem();
}

void CNNDealer::TradeSelection()
{
    if (TradeMode == TRADE_MODE_SHIP)
    {
        if (m_SelectedIndex != NO_ROW)
            Inventory->TakeDealerSelection();
        else
            TakePartnerSelection();
    }
    else if (m_SelectedIndex != NO_ROW)
    {
        Inventory->BuyFromDealer(Quantity);
        Inventory->ClearPendingMountHardpoint();
    }
    else
    {
        Inventory->SellSelected(Quantity);
    }

    SetQuantity(1);
}

// Retail: 0x004822a0
intptr_t CNNDealer::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    switch (msg)
    {
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
        return CNNInventory::SetProperty(msg, param2, param3);

    case WIN_NOTIFY_SHIP_VIEW_PICK:
        SelectHardpoint(m_Ship.ShipView->GetHardpointOfInstance((long)param2));
        return 0;

    case WIN_NOTIFY_SHIP_VIEW_DROP:
        DropOnShipView(reinterpret_cast<char const*>(param2));
        return 0;

    case WIN_NOTIFY_SCROLL_VALUE:
    {
        CWinControl* const slider = reinterpret_cast<CWinControl*>(param2);
        if (slider == m_InventoryScroll)
        {
            m_FirstRow = (int)param3;
            return 0;
        }
        if (slider != m_QuantitySlider)
            return 0;
        Quantity = (int)param3;
        if (Quantity < 0)
            Quantity = 0;
        ShowQuantityText();
        return 0;
    }

    case WIN_NOTIFY_EDIT_CHANGED:
    {
        wchar_t const* const text = reinterpret_cast<wchar_t const*>(param2);
        if (text == nullptr)
        {
            m_QuantitySlider->SetScrollValue(1);
            return 0;
        }
        int value = 1; // when the text has no number
        swscanf(text, L"%d", &value);
        if (value < 1)
            Quantity = 1;
        else if (value > m_TransferItemMaxCount)
            Quantity = m_TransferItemMaxCount;
        else
            Quantity = value;
        swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", Quantity);
        if (_wcsicmp(text, m_TextScratch) != 0)
            m_QuantityEdit->SetText(m_TextScratch);
        m_QuantitySlider->SetScrollValue(Quantity);
        return 0;
    }

    case WIN_NOTIFY_STATIC_CLICK:
    case WIN_NOTIFY_CLICK:
    {
        CWinControl* const control = reinterpret_cast<CWinControl*>(param2);
        if (control == m_CloseButton)
        {
            NNMainButtonOnModalOpen();
            return 1;
        }
        if (control == m_BackToShipDealer)
        {
            NNMainButtonOnModalOpen();
            CNavBar::OpenButton(HOTSPOT_START_SHIP_DEALER);
            return 1;
        }
        if (control == m_ContinueButton && Inventory != nullptr)
        {
            if (GetPlayerShipArchetypeID() == 0)
            {
                NNMainButtonOnModalOpen();
                return 1;
            }
            if (m_PreviewingShip)
                return 1;
            BuyShip();
            return 1;
        }
        if (control == m_BuySellTradeButton)
        {
            TradeSelection();
            return 1;
        }

        for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        {
            if (control != m_ItemButton[row] && control != m_ItemView[row] &&
                control != m_ItemGoodDeal[row])
                continue;
            SelectDealerRow(row, 1);
            m_ShowShipInfoCard = false;
            if (Inventory != nullptr)
                Inventory->ClearSelection();
        }

        NNItemFilter newMode = NN_FILTER_NONE;
        if (control == m_FilterCargoBay)
            newMode = NN_FILTER_CARGO_BAY;
        else if (control == m_FilterWeapons)
            newMode = NN_FILTER_WEAPONS;
        else if (control == m_FilterEquipment)
            newMode = NN_FILTER_EQUIPMENT;
        else if (control == m_FilterCommodity)
            newMode = NN_FILTER_COMMODITY;
        else if (control == m_FilterAmmo)
            newMode = NN_FILTER_AMMO;
        if (newMode != NN_FILTER_NONE)
        {
            SetMode(newMode, true);
            if (Inventory != nullptr)
                Inventory->SetMode(m_Mode, true);
            return 0;
        }
        if (control == m_Ship.InfoText)
        {
            SelectDealerRow(NO_ROW, 1);
            m_ShowShipInfoCard = true;
        }
        return 0;
    }

    default:
        return 0;
    }
}

// Retail: 0x0047fd50
void CNNDealer::ShowErrorText(unsigned ids, int formatValue)
{
    m_ErrorHelp->Show();

    m_BuyText->Hide();
    m_BuyArrow->Hide();
    m_SellText->Hide();
    m_SellArrow->Hide();
    m_BuySellTradeButton->Hide();
    m_QuantityPrompt->Hide();
    m_QuantitySlider->Hide();
    m_QuantityText->Hide();
    m_QuantityPrice->Hide();
    m_QuantityTotal->Hide();
    m_TransferPriceText->Hide();
    m_QuantityTotalText->Hide();
    m_QuantityEdit->Hide();
    m_PlusMinus->Hide();

    // Without a value the text has no format.
    if (formatValue == 0)
    {
        m_ErrorHelp->SetTextIDs(ids);
        return;
    }

    GetIDsStringWWithRawFallback(ids, g_NNTextScratchA, g_NNTextScratchCapacity);
    swprintf(g_NNTextScratchB, NN_TEXT_SCRATCH_CAPACITY, g_NNTextScratchA, formatValue);
    m_ErrorHelp->SetText(g_NNTextScratchB);
}

// Retail: 0x00482120
void CNNDealer::SelectDealerRow(int row, int /*param2*/)
{
    SelectRow(row);

    SetQuantity(1);

    bool const flag = TradeMode == TRADE_MODE_SHIP || TradeMode == TRADE_MODE_EQUIPMENT;
    EquipDesc* const item = GetSelectedItem();
    m_Ship.ShowItem(item, flag, item != nullptr ? NNItemFilterMode(item->ArchID) : NN_FILTER_NONE);

    if (Inventory != nullptr && TradeMode == TRADE_MODE_COMMODITY && Inventory->GetMode() != NN_FILTER_COMMODITY)
        Inventory->SetMode(NN_FILTER_COMMODITY, false);

    if (Inventory != nullptr)
        RefreshPartnerMountHardpoint();

    if (Inventory != nullptr)
        Inventory->ClearSelection();
}

// The purchase is sent before the loadout and the state of the new ship.
// Retail: 0x00483ae0
void CNNDealer::BuyShip()
{
    if (Inventory == nullptr)
        return;

    // The price of the hull, less the old ship, less what stays in this window, plus the value of
    // what moves to the new ship.
    int const ownResale = NNLoadoutResaleValue(&m_Ship.Loadout, &m_Ship,
                                               &Inventory->GetSavedLoadout());
    int const partnerResale = NNLoadoutResaleValue(&Inventory->GetShip().Loadout, &Inventory->GetShip(),
                                                   &Inventory->GetSavedLoadout());
    int const cost = m_ShipHullPrice - m_PlayerShipTradeInValue - ownResale + partnerResale;
    if ((int)GetPlayerCredits() < cost)
    {
        NNVoiceEnqueue(g_NNVoiceNotEnoughMoneyID, false);
        return;
    }

    ClientMarketRequestBuy(GetClientLocationCurrentBase(), (unsigned)m_ShipPackageGoodID, 1);

    // The partner shows the new ship with its loadout.
    EquipDescList newLoadout = Inventory->GetShip().Loadout;
    unsigned const shipArchID = m_Ship.ShipArchID;

    // The new ship is undamaged.
    std::list<CollisionGroupDesc> groups;
    std::list<CollisionGroupDesc> const& playerGroups = GetPlayerCollisionGroupList();
    groups.insert(groups.begin(), playerGroups.begin(), playerGroups.end());
    for (CollisionGroupDesc& group : groups)
        group.Health = 1.0f;
    ReqPlayerCollisionGroups(&groups);

    m_Ship.Clear();
    Inventory->GetShip().Clear();

    ReqPlayerCash((int)GetPlayerCredits() - cost);
    ReqPlayerEquipment(&newLoadout);
    ReqPlayerShipArch(shipArchID);
    ReqPlayerHullStatus(1.0f);

    CNavBar::RefreshBarRepairTab(true);

    g_WeaponGroups.Clear();
    HUDPostCommand(USER_INVENTORY_CLOSE, false);

    NNVoiceEnqueue(g_NNVoiceShipPurchaseCompleteID, false);
}

// The equipment dealer sorts by the filter of the item. The others list everything as a commodity,
// except goods with a price of 0.
NNItemFilter CNNDealer::MarketGoodFilter(unsigned archID) const
{
    if (TradeMode == TRADE_MODE_EQUIPMENT)
        return NNItemFilterMode(archID);

    unsigned const baseID = GetClientLocationCurrentBase();
    if (baseID == 0)
        return NN_FILTER_COMMODITY;
    ClientMarket* const market = GetClientLocationBaseMarket(baseID);
    if (market != nullptr && ClientMarketGetPrice(market, Arch2Good(archID)) == 0.0f)
        return NN_FILTER_NONE;
    return NN_FILTER_COMMODITY;
}

// Runs again when the number of rows has changed.
// Retail: 0x00482a90
void CNNDealer::RefreshMarketList()
{
    ++m_MarketRefreshDepth;

    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());

    unsigned category = GOOD_CATEGORY_COMMODITY;
    if (TradeMode == TRADE_MODE_COMMODITY)
        m_Mode = NN_FILTER_COMMODITY;
    else if (TradeMode == TRADE_MODE_EQUIPMENT)
        category = GOOD_CATEGORY_EQUIPMENT;

    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, category);
    if (TradeMode == TRADE_MODE_EQUIPMENT)
        SortEquipmentMarketGoods(&goods);
    else
        SortMarketGoodsByName(&goods);

    int counter = 0;
    ClientMarketGood const* selected = nullptr;
    for (ClientMarketGood const* const entry : goods)
    {
        if (entry->Stock <= 0)
            continue;
        int const stock = entry->Stock;

        unsigned const archID = Good2Arch(entry->Info.GoodID);
        NNItemFilter const filter = MarketGoodFilter(archID);

        int const price = GetMarketPackagePrice(entry->Info.GoodID);
        bool const rowSelected =
            FillItemRow(&counter, archID, filter, stock, price, 0, false, false, false, entry->CanBuy, 0, false);

        if (selected == nullptr && rowSelected)
            selected = entry;
    }

    // A purchase that has just emptied the stock keeps its info card (NoteBought).
    if (selected != nullptr && m_SoldOutCardRefreshes == 0)
        ShowInfoCard(Good2Arch(selected->Info.GoodID), 0);

    UpdateRowVisibility(counter);

    if (counter != m_LastRowCount)
    {
        if (m_InventoryScroll != nullptr)
            m_InventoryScroll->SetScrollRange(0, counter - 1);
        CloseScrollGap(counter);
        m_LastRowCount = counter;
        RefreshMarketList();
    }

    if (counter == 0)
        m_SelectedIndex = NO_ROW;
    if ((unsigned)m_SelectedIndex >= (unsigned)counter)
        m_SelectedIndex = NO_ROW;

    if (TradeMode == TRADE_MODE_EQUIPMENT)
    {
        unsigned const goodID = GetSelectedMarketGood();
        if (goodID != 0 && Inventory != nullptr)
            Inventory->GetShip().ShipView->SelectGood(goodID, true);
    }

    --m_MarketRefreshDepth;
    if (m_MarketRefreshDepth == 0 && m_SoldOutCardRefreshes > 0)
        --m_SoldOutCardRefreshes;
}

// Credits and free hardpoints are tested in Update.
// Retail: 0x00482e00
bool CNNDealer::CanBuyGood(unsigned goodID)
{
    if (TradeMode != TRADE_MODE_EQUIPMENT)
        return true;

    unsigned const baseID = GetClientLocationCurrentBase();
    if (baseID == 0)
        return false;
    ClientMarket* const market = GetClientLocationBaseMarket(baseID);
    if (market == nullptr)
        return false;

    float const rankRequired = ClientMarketGetMinLevel(market, goodID);
    int const rank = GetPlayerRankLevel();
    float const feelingRequired = ClientMarketGetMinRep(market, goodID);
    if (feelingRequired > m_BaseFeeling)
        return false;

    // Only ranks from 0 to 998 are tested.
    if (rank >= 0 && rank < 999 &&
        rank < rankRequired && DealerRankRequirementApplies())
        return false;

    NNItemFilter const filter = (Inventory != nullptr) ? Inventory->GetMode() : NN_FILTER_NONE;
    if (s_RequireCapableHardpoint && (filter == NN_FILTER_WEAPONS || filter == NN_FILTER_EQUIPMENT))
    {
        if (Inventory->GetShip().ShipView->FindHardpointForGood(goodID, true) == nullptr)
            return false;
    }

    if (Inventory != nullptr && Inventory->GetMode() == NN_FILTER_AMMO)
        return NNListHasLauncherFor(&Inventory->GetShip().Loadout, Good2Arch(goodID));
    return true;
}

namespace
{
    // The list holds const pointers to the entries of the market.
    void NNDealerSetCanBuy(ClientMarketGood const* entry, bool canBuy)
    {
        const_cast<ClientMarketGood*>(entry)->CanBuy = canBuy;
    }
} // namespace

struct NNDealerNameSortRecord
{
    ClientMarketGood const* Entry;
    int NameIndex;
};

// Retail: 0x00482f10
void CNNDealer::SortMarketGoodsByName(std::list<ClientMarketGood const*>* goods)
{
    int const count = (int)goods->size();
    std::vector<NNDealerNameSortRecord> records((size_t)count);
    std::vector<wchar_t> names((size_t)count * SORT_NAME_LENGTH);

    int index = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods->begin(); it != goods->end();
         ++it, ++index)
    {
        ClientMarketGood const* const entry = *it;
        records[index].Entry = entry;
        records[index].NameIndex = index;
        NNDealerSetCanBuy(entry, CanBuyGood(entry->Info.GoodID));
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->Info.GoodID));
        wchar_t* const name = &names[(size_t)index * SORT_NAME_LENGTH];
        if (equip == nullptr)
            name[0] = L'\0';
        else
            GetIDsStringWWithRawFallback((unsigned)equip->IDsName, name, SORT_NAME_LENGTH);
    }

    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < count - 1; ++pair)
        {
            NNDealerNameSortRecord& a = records[pair];
            NNDealerNameSortRecord& b = records[pair + 1];
            bool const canBuyA = a.Entry->CanBuy;
            bool const canBuyB = b.Entry->CanBuy;
            bool swap = false;
            if (!canBuyA && canBuyB)
                swap = true;
            else if (canBuyA == canBuyB &&
                     _wcsicmp(&names[(size_t)a.NameIndex * SORT_NAME_LENGTH],
                              &names[(size_t)b.NameIndex * SORT_NAME_LENGTH]) > 0)
                swap = true;
            if (!swap)
                continue;

            NNDealerNameSortRecord const saved = a;
            a = b;
            b = saved;
            sorted = false;
        }
    }

    goods->clear();
    for (int out = 0; out < count; ++out)
        goods->push_back(records[out].Entry);
}

struct NNDealerEquipSortRecord
{
    ClientMarketGood const* Entry;
    int ClassValue;                      // 0 without an archetype
    bool Special;
    float Price;
};

namespace
{
    // Auto turrets, guns that fire guided missiles, and torpedoes.
    bool IsSpecialEquipment(Archetype::CEquipmentArchetype const* equip, int classValue)
    {
        if (classValue == Archetype::A_CLASS_GUN)
        {
            Archetype::CGunArchetype const* const gun = static_cast<Archetype::CGunArchetype const*>(equip);
            if (gun->AutoTurret)
                return true;
            if (gun->ProjectileArchetype.IsEmpty())
                return false;
            Archetype::CEquipmentArchetype const* const projectile =
                Archetype::GetEquipmentByName(gun->ProjectileArchetype);
            return projectile != nullptr &&
                   projectile->GetClassType() == Archetype::A_CLASS_MUNITION &&
                   static_cast<Archetype::CMunitionArchetype const*>(projectile)->Seeker != 0;
        }
        if (classValue == Archetype::A_CLASS_MUNITION)
        {
            unsigned const hpType = static_cast<Archetype::CMunitionArchetype const*>(equip)->HPType;
            return hpType == HP_TYPE_TORPEDO || hpType == HP_TYPE_TORPEDO_SPECIAL2;
        }
        return false;
    }

    // Whether a is listed after b: what the player can buy first, then by class, special equipment
    // last in its class, then by price.
    bool IsListedAfter(NNDealerEquipSortRecord const& a, NNDealerEquipSortRecord const& b)
    {
        if (a.Entry->CanBuy != b.Entry->CanBuy)
            return b.Entry->CanBuy;
        if (a.ClassValue != b.ClassValue)
            return a.ClassValue > b.ClassValue;
        if (a.Special != b.Special)
            return a.Special;
        return a.Price > b.Price;
    }
} // namespace

// Retail: 0x00483230
void CNNDealer::SortEquipmentMarketGoods(std::list<ClientMarketGood const*>* goods)
{
    int const count = (int)goods->size();
    std::vector<NNDealerEquipSortRecord> records((size_t)count);

    int index = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods->begin(); it != goods->end();
         ++it, ++index)
    {
        ClientMarketGood const* const entry = *it;
        bool special = false;
        int classValue = 0;

        int const packagePrice = GetMarketPackagePrice(entry->Info.GoodID);
        float const price = (float)(unsigned)packagePrice;

        NNDealerSetCanBuy(entry, CanBuyGood(entry->Info.GoodID));

        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->Info.GoodID));
        if (equip != nullptr)
        {
            classValue = (int)equip->GetClassType();
            special = IsSpecialEquipment(equip, classValue);
        }

        records[index].Entry = entry;
        records[index].ClassValue = classValue;
        records[index].Special = special;
        records[index].Price = price;
    }

    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < count - 1; ++pair)
        {
            NNDealerEquipSortRecord& a = records[pair];
            NNDealerEquipSortRecord& b = records[pair + 1];
            if (!IsListedAfter(a, b))
                continue;

            NNDealerEquipSortRecord const saved = a;
            a = b;
            b = saved;
            sorted = false;
        }
    }

    goods->clear();
    for (int out = 0; out < count; ++out)
        goods->push_back(records[out].Entry);
}

// Finds the free hardpoint on the partner's ship for the selected good.
void CNNDealer::RefreshPartnerMountHardpoint()
{
    Inventory->ClearPendingMountHardpoint();
    unsigned const selected = GetSelectedMarketGood();
    if (selected == 0 || (m_Mode != NN_FILTER_WEAPONS && m_Mode != NN_FILTER_EQUIPMENT))
        return;
    char const* const hardpoint =
        Inventory->GetShip().ShipView->FindHardpointForGood(selected, false);
    if (hardpoint != nullptr)
        Inventory->SetPendingMountHardpointValue(StringAlloc(hardpoint, false));
}

// Retail: 0x004837a0
int CNNDealer::GetMaxBuyCount(unsigned goodID, BuyLimitReason* outReason)
{
    *outReason = BUY_REASON_NONE;
    if (GetPlayerShipArchetypeID() == 0)
    {
        *outReason = BUY_REASON_NO_SHIP;
        return 0;
    }
    if (goodID == 0)
        return 0;

    ClientMarketGood const* const entry =
        ClientMarketFindEntry(GetClientLocationBaseMarket(GetClientLocationCurrentBase()), goodID);
    if (entry == nullptr || entry->Stock <= 0)
        return 0;

    // A price of 0 sets no limit.
    unsigned const packagePrice =
        (unsigned)GetMarketPackagePrice(entry->Info.GoodID);
    int count = packagePrice != 0
                    ? (int)(GetPlayerCredits() / packagePrice)
                    : INT_MAX;
    if (count <= 0)
    {
        *outReason = BUY_REASON_NO_CREDITS;
        return 0;
    }

    // One item for the free hardpoint.
    if (Inventory != nullptr)
    {
        if (Inventory->GetPendingMountHardpoint().Value[0] == '\0')
            RefreshPartnerMountHardpoint();
        if (s_MountIgnoresHoldSpace && Inventory->GetPendingMountHardpoint().Value[0] != '\0')
        {
            int cap = entry->Stock;
            if (cap > 1)
                cap = 1;
            return count >= cap ? cap : count;
        }
    }

    // A good without a volume is only limited by the stock.
    unsigned const archID = Good2Arch(entry->Info.GoodID);
    double holdValue = entry->Stock;
    if (archID != 0)
    {
        Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(archID);
        if (equip != nullptr && equip->Volume != 0.0f)
        {
            float const holdSize = GetPlayerShipHoldSize();
            float const used =
                GetPlayerEquipDescList().GetCargoSpaceOccupied();
            holdValue = ((double)holdSize - used) / equip->Volume;
        }
    }
    int const holdCap = (int)holdValue;

    if (count >= holdCap)
        count = holdCap;
    if (count >= entry->Stock)
        count = entry->Stock;
    if (count < 0)
        count = 0;

    // One at a time, except nanobots and shield batteries, which are limited by the ship.
    NNItemFilter const partnerMode = (Inventory != nullptr) ? Inventory->GetMode() : NN_FILTER_NONE;
    if (partnerMode == NN_FILTER_WEAPONS || partnerMode == NN_FILTER_EQUIPMENT || partnerMode == NN_FILTER_CARGO_BAY)
    {
        bool const packedGood =
            partnerMode == NN_FILTER_CARGO_BAY && (archID == g_NanobotArchID || archID == g_ShieldBatteryArchID);
        if (packedGood)
        {
            Archetype::CShipArchetype const* const playerShipArch =
                Archetype::GetShip(GetPlayerShipArchetypeID());
            if (playerShipArch != nullptr)
                count = CapToConsumableLimit(count, archID, *playerShipArch, outReason);
        }
        else if (count > 1)
        {
            count = 1;
        }
    }

    if (Inventory != nullptr && Inventory->GetMode() == NN_FILTER_AMMO)
    {
        if (*outReason != BUY_REASON_NONE)
            return count;
        int room = g_MaxPlayerAmmo;
        EquipDesc const* const carried = Inventory->GetShip().Loadout.FindMatchingCargo(archID, 0, 1.0f);
        if (carried != nullptr)
            room -= carried->Count;
        if (count > room)
            count = room;
        if (count <= 0)
        {
            *outReason = BUY_REASON_AMMO_LIMIT;
            return 0;
        }
    }

    if (*outReason != BUY_REASON_NONE)
        return count;
    if (holdCap > 0)
        return count;
    *outReason = BUY_REASON_HOLD_FULL;
    return 0;
}

// Retail: 0x00482040
void CNNDealer::RestorePlayerShipView()
{
    m_PreviewingShip = false;
    if (Inventory == nullptr)
        return;

    m_ContinueText->SetTextIDs(IDS_BUY_SHIP);
    m_ContinueButton->SetToolTipIDs(IDS_TIP_BUY_SHIP);
    m_BuyText->SetTextIDs(IDS_TRANSFER);
    m_SellText->SetTextIDs(IDS_TRANSFER);

    m_PlayerShipTradeInValue = NNShipResaleValue(Inventory->GetShip().ShipArchID, true);

    Inventory->GetShip().ShipArchID = m_Ship.ShipArchID;
    Inventory->GetShip().LoadShip(&m_Ship.Loadout, true);
    Inventory->GetShip().ShipView->BuildHardpointList();

    Inventory->TransferEquipmentFromDealer();
}

// Retail: 0x00483d40
void CNNDealer::ShowShipPackage(unsigned goodID)
{
    if (TradeMode != TRADE_MODE_SHIP)
        return;

    m_Ship.ShipArchID = 0;
    m_Mode = Inventory->GetMode();
    CGoodInfo const* const package = GoodList::FindByID(goodID);
    if (package == nullptr)
        return;

    m_ShipPackageGoodID = (int)package->ID;
    CGoodInfo const* const hull = GoodList::FindByID(package->HullGoodID);
    m_Ship.ShipArchID = hull->ShipArchID;
    EquipDescList addons;
    addons.Assign(package->AddonLow.begin(), package->AddonLow.end());
    m_Ship.LoadShip(&addons, false);

    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    if (market != nullptr)
        m_ShipHullPrice = (int)ClientMarketGetPrice(market, hull->ID);
}

// The list is sorted as in RefreshMarketList, so that the row matches.
// Retail: 0x00483580
unsigned CNNDealer::GetSelectedMarketGood()
{
    if (m_SelectedIndex == NO_ROW)
        return 0;
    if (TradeMode != TRADE_MODE_COMMODITY && TradeMode != TRADE_MODE_EQUIPMENT)
        return 0;

    if (GetClientLocationCurrentRoom() == 0)
        return 0;

    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, TradeMode == TRADE_MODE_EQUIPMENT
                                                   ? GOOD_CATEGORY_EQUIPMENT : GOOD_CATEGORY_COMMODITY);
    if (TradeMode == TRADE_MODE_EQUIPMENT)
        SortEquipmentMarketGoods(&goods);
    else
        SortMarketGoodsByName(&goods);

    int row = 0;
    for (ClientMarketGood const* const entry : goods)
    {
        if (entry->Stock <= 0)
            continue;
        if (TradeMode == TRADE_MODE_EQUIPMENT && NNItemFilterMode(Good2Arch(entry->Info.GoodID)) != m_Mode)
            continue;
        if (row == m_SelectedIndex)
            return entry->Info.GoodID;
        ++row;
    }
    return 0;
}

// Retail: 0x00483df0
float CNNDealer::GetBaseFactionFeeling()
{
    Universe::ISystem const* const system =
        Universe::GetSystem(GetPlayerStarSystemID());
    if (system == nullptr)
        return UNKNOWN_FACTION_FEELING;

    // The object in space that the player docks with to reach the base.
    unsigned const baseID = GetPlayerBaseID();
    Universe::SystemObject object;
    unsigned const count = (unsigned)system->GetObjectCount();
    for (unsigned index = 0; index < count; ++index)
    {
        if (!system->GetSystemObject(index, &object))
            continue;
        if (object.DockWith != baseID)
            continue;

        int const playerGroup = GetPlayerRepVibe();
        FixedString<16> groupName;
        groupName = object.Reputation.Data;
        unsigned const group = Reputation::GetID(groupName);
        float feeling = 0.0f;
        if (Reputation::Vibe::GetGroupFeelingsTowards(playerGroup, group, feeling) != VIBE_RESULT_OK)
            return UNKNOWN_FACTION_FEELING;
        return feeling;
    }
    return UNKNOWN_FACTION_FEELING;
}

// Retail: 0x00483f30
void CNNDealer::ApplyPlayerStatsFeeling(int count, Reputation::Relation const* table)
{
    CNNDealer* const dealer = static_cast<CNNDealer*>(Win3DFindByName("NN_Dealer"));
    if (dealer == nullptr)
        return;
    Universe::ISystem const* const system =
        Universe::GetSystem(GetPlayerStarSystemID());
    if (system == nullptr)
        return;

    unsigned const baseID = GetPlayerBaseID();
    Universe::SystemObject object;
    unsigned const objectCount = (unsigned)system->GetObjectCount();
    unsigned index = 0;
    for (;;)
    {
        if (index >= objectCount)
            return;
        if (system->GetSystemObject(index, &object) && object.DockWith == baseID)
            break;
        ++index;
    }

    FixedString<16> groupName;
    groupName = object.Reputation.Data;
    unsigned const group = Reputation::GetID(groupName);
    if (group == NO_AFFILIATION)
        return;

    for (int entry = 0; entry < count; ++entry)
    {
        if (table[entry].GroupID == group)
        {
            dealer->m_BaseFeeling = table[entry].Feeling;
            return;
        }
    }
}
