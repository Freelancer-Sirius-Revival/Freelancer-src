// The dealer window: building its controls, the update, the market list with its sorting, the
// buy limits and the ship purchase. See NNDealer.h.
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

// The window factory that makes "NN_Dealer".
CWinfactory<CNNDealer> g_NNDealerFactory("NN_Dealer");

bool g_DealerRankRequirement = true;
bool g_DealerRankRequirementInMultiplayer = false;
int g_ReputationTooLowIDs = IDS_ERR_REPUTATION_TOO_LOW_TO_BUY;
bool g_DealerShowsReputationRequirement = true;
unsigned int g_ClassesLeftOnOldShip =
    DEALER_CLASS_ENGINE | DEALER_CLASS_SCANNER | DEALER_CLASS_TRACTOR | DEALER_CLASS_POWER;

// Constants local to this file.
namespace
{
    // The low byte of ClientMarketGood::CanBuyFlags: CanBuyGood's result.
    constexpr unsigned int CAN_BUY_BYTE_MASK = 0xffu;
    // The characters of one name of SortMarketGoodsByName's name buffer, terminator included.
    constexpr int SORT_NAME_LENGTH = 0x40;
    // GetBaseFactionFeeling's result when the base's faction or the feeling is not found.
    constexpr float UNKNOWN_FACTION_FEELING = 1.0f;
} // namespace

// Helpers local to this file.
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

    // The classes the dealers refuse to buy ([Dealer] unsellable_classes) and the ship dealer
    // refuses to move between the ships ([Dealer] untransferable_classes).
    unsigned int s_UnsellableClasses = DEALER_CLASS_ENGINE;
    unsigned int s_UntransferableClasses = DEALER_CLASS_ENGINE;
    // The equipment dealer's hardpoint refusals ([EquipmentDealer] require_capable_hardpoint,
    // require_free_hardpoint).
    bool s_RequireCapableHardpoint = true;
    bool s_RequireFreeHardpoint = true;
    // A good bought onto a free hardpoint skips the hold-space cap ([EquipmentDealer]
    // mount_ignores_hold_space).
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

    // Whether the dealer refuses an item of classType: its class is in classes.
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
    text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
}

// Retail: 0x0047fbe0
CNNDealer::CNNDealer()
    : CNNInventory()
{
    // The base constructor already ran it; it runs a second time.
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
    m_DealerMode = 1;
    Inventory = nullptr;
    Quantity = 1;
    m_TransferPanelHidden = 1;
    m_PreviewingShip = 0;
    m_ShipHullPrice = 0;
    m_ShownInfoArchID = 0;

    m_BaseFeeling = GetBaseFactionFeeling();

    // Single player asks for the rank level, multiplayer
    // for the player stats (IServer::RequestPlayerStats) with a zeroed 4-byte block.
    if (SinglePlayer())
    {
        HUDMessageQueueRequestRankRefresh();
        return;
    }
    unsigned char data[4] = {0, 0, 0, 0};
    g_Server->RequestPlayerStats(GetPlayerConnectionID(), data, (int)sizeof(data));
}

// Helpers local to this file.
namespace
{
    // The text control step that follows several creations: the label's
    // FontString goes multi-line and drops its layout, unless it already is.
    void NNDealerMakeMultiLine(CWinControl* control)
    {
        FontString* const text = static_cast<CNNTextControl*>(control)->GetFontString();
        text->EnableMultiLine();
    }
} // namespace

// One of the five item rows: row counts from 0, the control names from 1. priceX is the price
// column's x.
void CNNDealer::CreateItemRow(int row, float priceX)
{
    char name[0x100];
    int const number = row + 1;

    // "ItemButton%d". The product is exact in double; x87 subtracts the
    // double 0.131 from it before the float stores.
    sprintf(name, "ItemButton%d", number);
    double const rowOffset = (double)row * (double)(-0.068f);
    float const rowY = (float)rowOffset;
    float const buttonY = (float)(rowOffset - 0.131);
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

    // "ItemMesh%d" -- a static mesh placeholder.
    sprintf(name, "ItemMesh%d", number);
    {
        Vector const meshPosition = {
            0.903f,
            (float)((double)rowY - (double)0.131f),                 
            0.0f};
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
        Vector const namePosition = {
            1.092f,
            (float)((double)rowY - (double)0.118f),                 
            0.0f};
        CreateTextControl(name, "ItemName", &namePosition, nullptr, 0.27f, 0.04f, 1.5f, NO_TEXT,
                          FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    // "ItemQuantity0%d". Its y is kept for the "good deal" marker.
    sprintf(name, "ItemQuantity0%d", number);
    float const quantityY =
        (float)((double)rowY - (double)0.148f);
    {
        Vector const quantityPosition = {1.01f, quantityY, 0.0f};
        CreateTextControl(name, "ItemName", &quantityPosition, nullptr, 0.1f, 0.04f, 1.5f,
                          NO_TEXT, FONT_ALIGN_START, IDS_TIP_QUANTITY, TEXT_ANCHOR_CENTER);
    }

    sprintf(name, "ItemPrice0%d", number);
    {
        Vector const pricePosition = {
            priceX,
            (float)((double)rowY - (double)0.152f),                 
            0.0f};
        CreateTextControl(name, "ItemName", &pricePosition, nullptr, 0.12f, 0.04f, 1.5f,
                          IDS_UNIT_SELL_PRICE, FONT_ALIGN_END, IDS_UNIT_SELL_PRICE,
                          TEXT_ANCHOR_CENTER);
    }

    // "ItemGoodDeal0%d" -- the commodity dealer (trade mode 1) only.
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

// m_WelcomeText from the strid_name of the base the player is docked at; zero leaves it. With
// one, the text is title alone for the ship dealer; otherwise the base name (64 wchars, empty
// when the lookup fails) and title go through IDS_WELCOME_TO_THE_BASE (63 wchars) with swprintf
// into 256 wchars, upper-cased by CharUpperW.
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
    m_WelcomeText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(welcomeString), 0);
}

// The partner inventory's transfer panel, kept on this window: an item row with button,
// view, mesh, name, quantity, damage bar, price (at priceColumn + 0.728) and good-deal
// marker.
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
        Vector const namePosition = {0.691f, -0.15799999f, 0.0f}; // one ulp above -0.158f
        m_TransferItemName = CreateTextControl("TransferItemName", "ItemName", &namePosition,
                                               nullptr, 0.27f, 0.04f, 1.5f, NO_TEXT,
                                               FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    {
        Vector const quantityPosition = {0.60899997f, -0.188f, 0.0f}; // one ulp below 0.609f
        m_TransferItemQuantity = CreateTextControl(
            "TransferItemQuantity", "ItemName", &quantityPosition, nullptr, 0.1f, 0.04f, 1.5f,
            NO_TEXT, FONT_ALIGN_START, IDS_TIP_QUANTITY, TEXT_ANCHOR_CENTER);
    }
    {
        // A horizontal cargo bar with an empty mesh path and the green palette colour for both
        // states, then WIN_PROP_RENDER_FLAGS with RENDER_ARG_NO_WIRE_RENDER.
        Vector const damagePosition = {0.502f, -0.19800001f, 0.001f}; // one ulp below -0.198f
        Vector const damageHalfExtents = {0.03f, 0.003f, 0.0f};
        m_TransferItemDamage = CreateCargoBarControl(
            "TransferItemDamage", "", &damagePosition, nullptr, &damageHalfExtents, WIN_HORIZONTAL,
            IDS_TIP_ITEM_HEALTH, g_NNPaletteGreen, g_NNPaletteGreen);
        m_TransferItemDamage->SetProperty(WIN_PROP_RENDER_FLAGS, RENDER_ARG_NO_WIRE_RENDER, 0);
    }
    {
        // x = the price column + 0.728.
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
    // Every position is absolute (the dealer half of the screen); where x87 keeps
    // an intermediate at extended precision across two operations, the decomp carries it in
    // double. The results of the row controls are not kept: CNNInventory's BindControls finds
    // them by name.
    float priceColumn = 0.025f;
    if (TradeMode == TRADE_MODE_COMMODITY)
        priceColumn = 0.0f;

    // "PlayerTitle"; the result is not kept.
    {
        Vector const titlePosition = {1.0550001f, -0.039f, 0.0f}; // one ulp above 1.055f
        CreateTextControl("PlayerTitle", "PageHeader", &titlePosition, nullptr, 0.394f, 0.03f,
                          1.65f, IDS_DEALER, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    // The price column's x.
    float const priceX = priceColumn + 1.1290001f; // one ulp above 1.129f

    // The five item rows.
    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        CreateItemRow(row, priceX);

    // The info card. "InfoCard_Info" is not kept; the three panes start hidden and inactive.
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

    // "Inventory_Scroll"; the result is not kept.
    {
        Vector const scrollPosition = {1.2349f, -0.099f, 0.0f};
        CreateUIScroll("Inventory_Scroll", &scrollPosition, 0.019f, 0.335f, 0, 5, 5, WIN_VERTICAL);
    }

    // "Inventory_Close" -> m_CloseButton.
    {
        Vector const closePosition = {1.251f, -0.04f, 0.0f};
        Vector const closeHalfExtents = {0.02f, 0.02f, 0.0f};
        m_CloseButton = CreateButtonControl(
            BUTTON_FLAG_ACTION, "Inventory_Close", "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
            "ui_select_item", nullptr, &closePosition, nullptr, &closeHalfExtents, IDS_TIP_CLOSE,
            NO_TOOL_TIP, NO_COMMAND);
    }

    // "WelcomeText", multi-line.
    {
        Vector const welcomePosition = {0.645f, -0.05f, 0.0f};
        m_WelcomeText = CreateTextControl("WelcomeText", "SubHeader", &welcomePosition, nullptr,
                                          0.37f, 0.06f, 1.8f, NO_TEXT, FONT_ALIGN_CENTER,
                                          NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        NNDealerMakeMultiLine(m_WelcomeText);
    }

    // The ship dealer's welcome block sits higher.
    float helpY = -0.2f;
    float lineY = -0.143f;
    if (TradeMode == TRADE_MODE_SHIP)
    {
        helpY = -0.131f;
        lineY = -0.072f;
    }

    // "WelcomeLine".
    {
        Vector const linePosition = {0.643f, lineY, 0.0f};
        Vector const lineHalfExtents = {0.0f, 0.0f, 0.0f};
        Vector const lineStartYpr = {0.0f, 0.0f, 0.0f};
        m_WelcomeLine = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "WelcomeLine",
            "Interface\\NeuroNet\\Inventory\\partitionline.3db", &linePosition, nullptr,
            &lineHalfExtents, &lineStartYpr);
    }

    // The dealer's title (64 wchars) and the help ids.
    // GetIDsStringWWithRawFallback failures leave an empty title.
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

    // "WelcomeHelp", multi-line.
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

    // The partner inventory's transfer panel, kept on this window;
    // CNNInventory's SetProperty INV_PROP_OPEN copies them to the partner.
    CreateTransferPanel(priceColumn, zeroVector);

    // The quantity panel's rows; the ship dealer's sit higher.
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

    // "QuantitySlider".
    {
        Vector const sliderPosition = {0.494f, sliderY, 0.0f};
        m_QuantitySlider = CreateUIScroll("QuantitySlider", &sliderPosition, 0.314f, 0.019f, 0, 5,
                                          1, WIN_HORIZONTAL);
        m_QuantitySlider->SetStepMode(true);
        m_QuantitySlider->SetPageField(1.0f);
    }

    // "QuantityText", "QuantityPrice", "QuantityTotal".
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

    // "TransferPriceText" and "QuantityTotalText".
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

    // "ErrorHelp", multi-line, then WIN_PROP_COLOUR with opaque white.
    ColorRGBA8 const white = {0xff, 0xff, 0xff, 0xff};
    {
        Vector const errorPosition = {0.645f, -0.072f, 0.0f};
        m_ErrorHelp = CreateTextControl("ErrorHelp", "Normal", &errorPosition, nullptr, 0.352f,
                                        0.06f, 1.4f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                        TEXT_ANCHOR_CENTER);
        NNDealerMakeMultiLine(m_ErrorHelp);
        m_ErrorHelp->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&white), 1);
    }

    {
        Vector const plusMinusPosition = {0.677f, totalY, 0.0f};
        m_PlusMinus = CreateTextControl("PlusMinus", "Normal", &plusMinusPosition, nullptr, 0.05f,
                                        0.06f, 1.8f, IDS_PLUS_SIGN, FONT_ALIGN_START, NO_TOOL_TIP,
                                        TEXT_ANCHOR_CENTER);
    }

    // "QuantityEdit", then EDIT_PROP_EDITABLE and EDIT_PROP_DIGITS_ONLY.
    {
        Vector const editPosition = {0.864f, textY, 0.0f};
        m_QuantityEdit = CreateEditControl("QuantityEdit", "Normal", &editPosition, nullptr, 0.384f,
                                           0.06f, 1.6f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP);
        m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 1, QUANTITY_EDIT_MAX_LENGTH);
        m_QuantityEdit->SetProperty(EDIT_PROP_DIGITS_ONLY, 1, 0);
    }

    m_ContinueButton = nullptr;
    m_ContinueText = nullptr;
    m_ShipBuyProblem = nullptr;
    m_BackToShipDealer = nullptr;
    if (TradeMode != TRADE_MODE_SHIP)
        return;

    // The ship dealer's continue button.
    m_PreviewingShip = 1;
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

    // The rest only when the player owns a ship.
    if (GetPlayerShipArchetypeID() == 0)
        return;

    // "BackToShipDealer".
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

    // "ShipBuyProblem", multi-line, WIN_PROP_COLOUR with the same white.
    {
        Vector const problemPosition = {0.474f, -0.431f, 0.0f};
        m_ShipBuyProblem = CreateTextControl("ShipBuyProblem", "SubHeader", &problemPosition,
                                             nullptr, 0.36f, 0.06f, 1.6f, NO_TEXT, FONT_ALIGN_START,
                                             NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        NNDealerMakeMultiLine(m_ShipBuyProblem);
        m_ShipBuyProblem->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&white), 1);
    }
}

// The ship dealer's cap on maxCount: the selected item fits the partner's hold, and nanobots /
// shield batteries the new ship's limits. A hold or a limit that leaves nothing sets *outReason.
int CNNDealer::CapToPartnerShip(int maxCount, int* outReason)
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
                int const fit = (int)(((double)capacity - (double)used) / (double)volume); // ftol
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
        {
            bool const nanobots = archID == g_NanobotArchID;
            EquipDesc const* const carried =
                Inventory->GetShip().Loadout.FindMatchingCargo(archID, 0, 1.0f);
            int const carriedCount = carried != nullptr ? carried->Count : 0;
            int const limit = nanobots ? shipArch->NanobotLimit : shipArch->ShieldBatteryLimit;
            int const room = limit - carriedCount;
            if (maxCount > room && limit >= 0)
                maxCount = room;
            if (maxCount <= 0)
            {
                maxCount = 0;
                *outReason = nanobots ? BUY_REASON_NANOBOT_LIMIT : BUY_REASON_SHIELD_BATTERY_LIMIT;
            }
        }
    }
    return maxCount;
}

// Why nothing can be bought, in m_ErrorHelp: the text of reason (a BuyLimitReason), with the
// required rank or reputation where the reason names one.
void CNNDealer::ShowBuyRefusal(int reason, float rankRequired, float feelingRequired)
{
    switch (reason)
    {
    case BUY_REASON_HOLD_FULL: ShowErrorText(IDS_ERR_NO_CARGO_SPACE_TO_BUY, 0); break;
    case BUY_REASON_NO_CREDITS: ShowErrorText(IDS_ERR_NO_CREDITS_TO_BUY, 0); break;
    case BUY_REASON_NO_SHIP: ShowErrorText(IDS_ERR_MUST_OWN_SHIP_TO_BUY, 0); break;
    case BUY_REASON_SHIP_HOLD_FULL: ShowErrorText(IDS_ERR_NO_CARGO_SPACE_TO_MOVE, 0); break;
    case BUY_REASON_RANK_TOO_LOW: ShowErrorText(IDS_ERR_LEVEL_TOO_LOW_TO_BUY, (int)rankRequired); break; // ftol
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

// The ship dealer's help, price and "not enough credits" line. The partner is not null-tested.
// A player with no ship has no price and no problem line (Create makes them only with a ship);
// they are skipped then.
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
        m_ShipDealerShipPrice->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);

    int const cost = m_ShipHullPrice - m_PlayerShipTradeInValue - ownResale + partnerResale;
    if (m_ShipBuyProblem != nullptr && cost > (int)GetPlayerCredits())
    {
        m_ContinueButton->Hide();
        m_ContinueText->Hide();
        FormatGroupedNumber(m_TextScratch, cost - (int)GetPlayerCredits(), -1);
        GetIDsStringWWithRawFallback(IDS_ERR_NEED_MORE_CREDITS_FOR_SHIP, g_NNTextScratchA, g_NNTextScratchCapacity);
        swprintf(g_NNTextScratchB, NN_TEXT_SCRATCH_CAPACITY, g_NNTextScratchA, m_TextScratch);
        m_ShipBuyProblem->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    }
    else
    {
        m_ContinueButton->Show();
        m_ContinueText->Show();
        if (m_ShipBuyProblem != nullptr)
            m_ShipBuyProblem->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
    }
}

// Both selections drive the shared transfer panel. Recheck purchase limits while it is open.
// Retail: 0x0047fef0
void CNNDealer::Update()
{
    // The partner's WIN3D_VISIBLE bit and, while it has no panes of its own, this window's three
    // info card panes.
    if (Inventory != nullptr)
    {
        Flags = (unsigned char)((Flags & ~WIN3D_VISIBLE) | (Inventory->Flags & WIN3D_VISIBLE));
        if (Inventory->GetInfoCardFacts() == nullptr)
        {
            Inventory->SetInfoCardPanes(m_InfoCardFacts, m_InfoCardStats, m_InfoCardValues);
        }
    }

    // Every child -- Update when active, otherwise UpdateInactive; the next sibling is read
    // before the call.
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

    // The rest only while active.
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

    // A selection here and on the partner; a
    // window in dealer mode (m_DealerMode) tests its row, otherwise its item. The partner is not
    // null-tested. The ship purchase step (m_PreviewingShip) counts as no selection.
    bool const ownSelection =
        m_DealerMode != 0 ? m_SelectedIndex != NO_ROW : GetSelectedItem() != nullptr;
    bool partnerSelection = Inventory->GetDealerMode() != 0 ? Inventory->GetSelectedIndex() != NO_ROW
                                                         : Inventory->GetSelectedItem() != nullptr;
    bool anySelection = ownSelection || partnerSelection;
    if (m_PreviewingShip != 0)
    {
        anySelection = false;
        partnerSelection = false;
    }

    // WIN_PROP_HIDE on the welcome block with a selection, on the buy
    // side without one here, on the sell side without one on the partner, on the transfer panel
    // without any.
    uintptr_t const hideWelcome = anySelection ? 1 : 0;
    uintptr_t const hideBuy = ownSelection ? 0 : 1;
    uintptr_t const hideSell = partnerSelection ? 0 : 1;
    uintptr_t const hideTransfer = anySelection ? 0 : 1;
    m_WelcomeText->SetProperty(WIN_PROP_HIDE, hideWelcome, 0);
    m_WelcomeLine->SetProperty(WIN_PROP_HIDE, hideWelcome, 0);
    m_WelcomeHelp->SetProperty(WIN_PROP_HIDE, hideWelcome, 0);
    m_BuyText->SetProperty(WIN_PROP_HIDE, hideBuy, 0);
    m_BuyArrow->SetProperty(WIN_PROP_HIDE, hideBuy, 0);
    m_SellText->SetProperty(WIN_PROP_HIDE, hideSell, 0);
    m_SellArrow->SetProperty(WIN_PROP_HIDE, hideSell, 0);
    m_BuySellTradeButton->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_TransferItemButton->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_TransferItemView->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_TransferItemMesh->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_TransferItemName->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_TransferItemQuantity->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_TransferItemDamage->SetProperty(WIN_PROP_HIDE, hideSell, 0);
    m_TransferItemPrice->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);

    // The good-deal marker only for the commodity dealer, whose trade button
    // plays UI_SOUND_BUY_COMMODITY on a buy.
    if (TradeMode != TRADE_MODE_COMMODITY)
    {
        m_TransferItemGoodDeal->HideAndDeactivate();
    }
    else
    {
        m_TransferItemGoodDeal->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
        m_BuySellTradeButton->SetSoundSlot(ownSelection ? UI_SOUND_BUY_COMMODITY : 0);
    }

    m_QuantityPrompt->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantitySlider->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantityText->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantityPrice->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantityTotal->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_TransferPriceText->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantityTotalText->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_QuantityEdit->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);
    m_PlusMinus->SetProperty(WIN_PROP_HIDE, hideTransfer, 0);

    // The button's caption and the plus / minus sign.
    if (TradeMode == TRADE_MODE_SHIP)
        m_BuySellTradeButton->SetProperty(WIN_PROP_TOOL_TIP, IDS_TIP_TRANSFER_ITEM, 0);
    else
        m_BuySellTradeButton->SetProperty(
            WIN_PROP_TOOL_TIP, ownSelection ? IDS_TIP_PURCHASE_ITEM : IDS_TIP_SELL_ITEM, 0);
    m_PlusMinus->SetProperty(TEXT_PROP_SET_IDS, ownSelection ? IDS_MINUS_SIGN : IDS_PLUS_SIGN, 0);

    // The transfer panel appeared or went -- the quantity starts at the
    // partner's selected stack (1 without one). The partner is not null-tested.
    if (m_TransferPanelHidden != (unsigned char)hideTransfer)
    {
        m_TransferPanelHidden = (unsigned char)hideTransfer;
        Quantity = 1;
        EquipDesc* const partnerItem = Inventory->GetSelectedItem();
        if (partnerItem != nullptr)
            Quantity = partnerItem->Count;
        m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)Quantity, 0);
        swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", Quantity);
        m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
    }

    int maxCount = 0;
    if (anySelection)
    {
        // The unit price, and a quantity of at least 1.
        FormatGroupedNumber(m_TextScratch, m_TransferItemUnitPrice, -1);
        m_TransferPriceText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
        if (Quantity == 0)
        {
            Quantity = 1;
            swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", 1);
            m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
        }

        if (m_SelectedIndex != NO_ROW)
        {
            // How many can be bought / taken.
            maxCount = m_TransferItemMaxCount;
            float rankRequired = 0.0f;
            float feelingRequired = 0.0f;
            // GetMaxBuyCount writes it. On the ship dealer's path it stays at 0 (no message)
            // unless a cap below sets it.
            int reason = BUY_REASON_NONE;
            if (TradeMode != TRADE_MODE_SHIP)
            {
                unsigned const goodID = GetSelectedMarketGood();
                maxCount = GetMaxBuyCount(goodID, &reason);
                if (reason == BUY_REASON_NONE || reason == BUY_REASON_NO_CREDITS)
                {
                    // Docked at a base with a market (null-tested).
                    unsigned const baseID = GetClientLocationCurrentBase();
                    ClientMarket* const market =
                        baseID != 0 ? GetClientLocationBaseMarket(baseID) : nullptr;
                    if (market != nullptr)
                    {
                        // The good's required rank, the
                        // player's rank, the good's required feeling.
                        rankRequired = ClientMarketGetMinLevel(market, goodID);
                        int const rank = GetPlayerRankLevel();
                        feelingRequired = ClientMarketGetMinRep(market, goodID);

                        // Where the rank requirement applies (single player by default), a
                        // rank in 0..998 below the requirement (x87: only "less" is taken) --
                        // BUY_REASON_RANK_TOO_LOW; otherwise m_BaseFeeling below the good's --
                        // BUY_REASON_FEELING_TOO_LOW. Either leaves nothing to buy.
                        if (DealerRankRequirementApplies() && rank >= 0 && rank < 999 &&
                            (double)rank < (double)rankRequired)
                        {
                            reason = BUY_REASON_RANK_TOO_LOW;
                            maxCount = 0;
                        }
                        else if ((double)m_BaseFeeling <
                                 (double)feelingRequired)
                        {
                            reason = BUY_REASON_FEELING_TOO_LOW;
                            maxCount = 0;
                        }

                        // The partner's weapons / equipment filters (the partner is not
                        // null-tested): no hardpoint for the good at all --
                        // BUY_REASON_NO_HARDPOINT; with something to buy, no free one --
                        // BUY_REASON_NO_FREE_HARDPOINT.
                        int const filter = Inventory->GetMode();
                        if (filter == NN_FILTER_WEAPONS || filter == NN_FILTER_EQUIPMENT)
                        {
                            CShipViewControl* const view = Inventory->GetShip().ShipView;
                            if (s_RequireCapableHardpoint &&
                                view->FindHardpointForGood(goodID, true) == nullptr)
                            {
                                maxCount = 0;
                                reason = BUY_REASON_NO_HARDPOINT;
                            }
                            else if (s_RequireFreeHardpoint && maxCount > 0 &&
                                     view->FindHardpointForGood(goodID, false) == nullptr)
                            {
                                maxCount = 0;
                                reason = BUY_REASON_NO_FREE_HARDPOINT;
                            }
                        }
                    }
                }
            }
            else
            {
                // The ship dealer -- the selected item fits the partner's
                // hold, and nanobots / shield batteries the new ship's limits.
                maxCount = CapToPartnerShip(maxCount, &reason);
            }

            if (maxCount != 0)
            {
                // The slider's range, and the quantity capped by it.
                m_QuantitySlider->SetProperty(SCROLL_PROP_SET_RANGE, 1, (uintptr_t)maxCount);
                if (Quantity > maxCount)
                {
                    Quantity = maxCount;
                    m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)maxCount, 0);
                    swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", Quantity);
                    m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
                }
            }
            else
            {
                ShowBuyRefusal(reason, rankRequired, feelingRequired);
            }

            // The maximum, the edit box's limit, the prompt, and an engine
            // cannot be traded in at the ship dealer.
            swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", maxCount);
            m_TransferItemQuantity->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
            if (maxCount > 1)
            {
                m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 1, QUANTITY_EDIT_MAX_LENGTH);
                m_QuantityPrompt->Show();
            }
            else
            {
                m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 0, 0);
                m_QuantityPrompt->Hide();
            }
            Archetype::CEquipmentArchetype* const shown = Archetype::GetEquipment(m_TransferItemArchID);
            if (shown != nullptr &&
                DealerRefusesClass(s_UntransferableClasses, (int)shown->GetClassType()) &&
                TradeMode == TRADE_MODE_SHIP)
                ShowErrorText(IDS_ERR_ENGINES_NOT_TRANSFERABLE, 0);
        }
        else
        {
            // The partner's item is sold -- up to its whole stack.
            m_QuantitySlider->SetProperty(SCROLL_PROP_SET_RANGE, 1, (uintptr_t)m_TransferItemMaxCount);
            if ((TradeMode == TRADE_MODE_COMMODITY || TradeMode == TRADE_MODE_EQUIPMENT) && Inventory != nullptr)
            {
                EquipDesc* const partnerItem = Inventory->GetSelectedItem();
                if (partnerItem != nullptr && partnerItem->Mission)
                    ShowErrorText(IDS_ERR_MISSION_CARGO_NOT_SELLABLE, 0);
            }
            Archetype::CEquipmentArchetype* const shown = Archetype::GetEquipment(m_TransferItemArchID);
            // A refused class: at the ship dealer as not transferable, elsewhere as not
            // sellable.
            bool const shipDealer = TradeMode == TRADE_MODE_SHIP;
            unsigned int const refusedClasses =
                shipDealer ? s_UntransferableClasses : s_UnsellableClasses;
            if (shown != nullptr && DealerRefusesClass(refusedClasses, (int)shown->GetClassType()))
                ShowErrorText(shipDealer ? IDS_ERR_ENGINES_NOT_TRANSFERABLE
                                         : IDS_CANNOT_SELL_ENGINE,
                              0);
            swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", m_TransferItemMaxCount);
            m_TransferItemQuantity->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
            if (m_TransferItemMaxCount > 1)
                m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 1, QUANTITY_EDIT_MAX_LENGTH);
            else
                m_QuantityEdit->SetProperty(EDIT_PROP_EDITABLE, 0, 0);
        }

        FormatGroupedNumber(m_TextScratch, Quantity * m_TransferItemUnitPrice, -1);
        m_QuantityTotalText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
    }

    // The ship dealer's help, price and "not enough credits" line.
    if (TradeMode == TRADE_MODE_SHIP)
        UpdateShipDealerPrice();

    // The partner just traded -- the buy / sell controls hide.
    if (Inventory->GetTradePending() != 0)
    {
        m_BuySellTradeButton->Hide();
        m_BuyText->Hide();
        m_BuyArrow->Hide();
        m_SellText->Hide();
        m_SellArrow->Hide();
    }

    if (Inventory->GetCheckStockAfterBuy() != 0 || Inventory->GetCheckHardpointAfterBuy() != 0)
        m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, 0, 0);

    // The partner's pending good no longer fits -- drop the selection when
    // it is the one selected here and nothing can be bought.
    if (Inventory->GetDeselectBoughtGoodIfEmpty() == 0)
        return;
    Inventory->SetDeselectBoughtGoodIfEmpty(0);
    if (m_SelectedIndex == NO_ROW || TradeMode == TRADE_MODE_SHIP)
        return;
    unsigned const selectedGood = GetSelectedMarketGood();
    if (maxCount != 0 || selectedGood != Inventory->GetPendingBuyGoodID())
        return;
    ClearSelection();
    m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
}

// Handle both sides of the transfer, including drops from the partner inventory.
// Retail: 0x004822a0
intptr_t CNNDealer::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    switch (msg)
    {
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
        // The row hover goes to CNNInventory.
        return CNNInventory::SetProperty(msg, param2, param3);

    case WIN_NOTIFY_SHIP_VIEW_PICK:
        // The ship view picked an instance -- select the row of its hardpoint.
        SelectHardpoint(m_Ship.ShipView->GetHardpointOfInstance((long)param2));
        return 0;

    case WIN_NOTIFY_SHIP_VIEW_DROP:
    {
        // The ship view supplies the hardpoint name in A.
        CacheString hardpoint;
        hardpoint.Value = StringAlloc(reinterpret_cast<char const*>(param2), false);
        if (Inventory != nullptr && Inventory->GetSelectedItem() != nullptr)
        {
            // The partner's selected item, mounted on this window's ship.
            EquipDesc* const item = Inventory->GetSelectedItem();
            if (item == nullptr)
                return 0;
            m_Ship.ShipView->CollectHPTypes(hardpoint.Value);
            int const filter = NNItemFilterMode(item->ArchID);
            int group = 0;
            if (filter == NN_FILTER_WEAPONS)
                group = 0;
            else if (filter == NN_FILTER_EQUIPMENT)
                group = 1;
            else
                return 0;
            if (!m_Ship.ShipView->HasHPTypeGroup(group))
                return 0;
            if (m_Ship.MountItem(item, &hardpoint, 0, true))
                Inventory->GetShip().RemoveItem(item, 0);
            ClearSelection();
            Inventory->ClearSelection();
            return 0;
        }

        // This window's selected item moves to the hardpoint.
        if (GetSelectedItem() == nullptr)
            return 0;
        EquipDesc* const item = GetSelectedItem();
        if (item == nullptr)
            return 0;
        m_Ship.ShipView->CollectHPTypes(hardpoint.Value);
        int const filter = NNItemFilterMode(item->ArchID);
        int group = 0;
        if (filter == NN_FILTER_WEAPONS)
            group = 0;
        else if (filter == NN_FILTER_EQUIPMENT)
            group = 1;
        else
            return 0;
        if (!m_Ship.ShipView->HasHPTypeGroup(group))
            return 0;
        m_Ship.SetItemHardpoint(item, hardpoint.Value);
        ClearSelection();
        if (Inventory == nullptr)
            return 0;
        Inventory->ClearSelection();
        return 0;
    }

    case WIN_NOTIFY_SCROLL_VALUE:
    {
        // A slider moved -- the list scroll or the quantity slider.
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
        swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", Quantity);
        m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
        return 0;
    }

    case WIN_NOTIFY_EDIT_CHANGED:
    {
        // The quantity edit's text changed.
        wchar_t const* const text = reinterpret_cast<wchar_t const*>(param2);
        if (text == nullptr)
        {
            m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, 1, 0);
            return 0;
        }
        int value = 1; // Keep one if the edit text has no number.
        swscanf(text, L"%d", &value);
        if (value < 1)
            Quantity = 1;
        else if (value > m_TransferItemMaxCount)
            Quantity = m_TransferItemMaxCount;
        else
            Quantity = value;
        swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", Quantity);
        if (_wcsicmp(text, m_TextScratch) != 0)
            m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
        m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)Quantity, 0);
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
            // The NavBar activates its ship dealer tab.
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
            if (m_PreviewingShip != 0)
                return 1;
            BuyShip();
            return 1;
        }
        if (control == m_BuySellTradeButton)
        {
            if (TradeMode == TRADE_MODE_SHIP)
            {
                if (m_SelectedIndex != NO_ROW)
                {
                    // The partner is not null-tested.
                    Inventory->TakeDealerSelection();
                }
                else
                {
                    // The partner's selected item goes back into this
                    // (the partner's dealer's) model.
                    CNNInventory* const partner = Inventory;
                    EquipDesc* const item = partner->GetSelectedItem();
                    if (item != nullptr && partner->Dealer != nullptr &&
                        partner->Dealer->Quantity != 0)
                    {
                        int const count = partner->Dealer->Quantity;
                        item->SetEquipped(false);
                        if (partner->Dealer->m_Ship.AddItem(item, count, true))
                            partner->GetShip().RemoveItem(item, count);
                        partner->ClearSelection();
                        partner->ClearSelectedItem();
                        partner->Dealer->ClearSelectedItem();
                    }
                }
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

            // The quantity goes back to 1.
            Quantity = 1;
            m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, 1, 0);
            swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", Quantity);
            m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);
            return 1;
        }

        // A control of a row (every row is tested; the loop does not stop at the first match).
        for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        {
            if (control != m_ItemButton[row] && control != m_ItemView[row] &&
                control != m_ItemGoodDeal[row])
                continue;
            SelectDealerRow(row, 1);
            m_ShowShipInfoCard = 0;
            if (Inventory != nullptr)
                Inventory->ClearSelection();
        }

        // The filter buttons (the partner follows this window's mode) and
        // the ship view's info button.
        int newMode = -1;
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
        if (newMode != -1)
        {
            SetMode(newMode, true);
            if (Inventory != nullptr)
                Inventory->SetMode(m_Mode, true);
            return 0;
        }
        if (control == m_Ship.InfoText) // "ShipView_Info"
        {
            SelectDealerRow(NO_ROW, 1);
            m_ShowShipInfoCard = 1;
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
    // No control pointer is null-tested.
    m_ErrorHelp->Show();

    // Hide the rest.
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

    // No argument -- the ids goes to the control as is.
    if (formatValue == 0)
    {
        m_ErrorHelp->SetProperty(TEXT_PROP_SET_IDS, ids, 0);
        return;
    }

    // The ids' string (into g_NNTextScratchA) is the format of swprintf into g_NNTextScratchB.
    GetIDsStringWWithRawFallback(ids, g_NNTextScratchA, g_NNTextScratchCapacity);
    swprintf(g_NNTextScratchB, NN_TEXT_SCRATCH_CAPACITY, g_NNTextScratchA, formatValue);
    m_ErrorHelp->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
}

// Reset the quantity and record where the partner could mount the selected good.
// Retail: 0x00482120
void CNNDealer::SelectDealerRow(int row, int /*param2*/)
{
    // The second argument is never read.
    SelectRow(row);

    // Quantity 1 on the slider and the edit box.
    Quantity = 1;
    m_QuantitySlider->SetProperty(SCROLL_PROP_SET_VALUE, 1, 0);
    swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", Quantity);
    m_QuantityEdit->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_TextScratch), 0);

    // The row's item on the ship model.
    bool const flag = TradeMode == TRADE_MODE_SHIP || TradeMode == TRADE_MODE_EQUIPMENT;
    EquipDesc* const item = GetSelectedItem();
    m_Ship.ShowItem(item, flag, item != nullptr ? NNItemFilterMode(item->ArchID) : NN_FILTER_NONE);

    // A commodity dealer puts its partner on the cargo filter.
    if (Inventory != nullptr && TradeMode == TRADE_MODE_COMMODITY && Inventory->GetMode() != NN_FILTER_COMMODITY)
        Inventory->SetMode(NN_FILTER_COMMODITY, false);

    // The partner's pending mount hardpoint names the hardpoint the selected good would go
    // on (this dealer's weapons / equipment filters).
    if (Inventory != nullptr)
    {
        Inventory->ClearPendingMountHardpoint();
        unsigned const goodID = GetSelectedMarketGood();
        if (goodID != 0 && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
        {
            char const* const hardpoint =
                Inventory->GetShip().ShipView->FindHardpointForGood(goodID, false);
            if (hardpoint != nullptr)
                Inventory->SetPendingMountHardpointValue(StringAlloc(hardpoint, false));
        }
    }

    // The partner's selection is cleared, its dealer's included.
    if (Inventory != nullptr)
        Inventory->ClearSelection();
}

// Buy the package before sending the replacement loadout and ship state to the server.
// Retail: 0x00483ae0
void CNNDealer::BuyShip()
{
    // A missing partner window leaves without a purchase, as RestorePlayerShipView does.
    if (Inventory == nullptr)
        return;

    // Purchase cost equals the package's price less the old ship's trade-in, less what the
    // market pays for this window's loadout, plus what it pays for the partner's.
    int const ownResale = NNLoadoutResaleValue(&m_Ship.Loadout, &m_Ship,
                                               &Inventory->GetSavedLoadout());
    int const partnerResale = NNLoadoutResaleValue(&Inventory->GetShip().Loadout, &Inventory->GetShip(),
                                                   &Inventory->GetSavedLoadout());
    int const cost = m_ShipHullPrice - m_PlayerShipTradeInValue - ownResale + partnerResale;
    if ((int)GetPlayerCredits() < cost) // signed
    {
        // The "not_enough_money" voice.
        NNVoiceEnqueue(g_NNVoiceNotEnoughMoneyID, false);
        return;
    }

    // The market is not null-tested; the server is asked to sell the player the package.
    {
        unsigned const baseID = GetClientLocationCurrentBase();
        ClientMarketRequestBuy(GetClientLocationBaseMarket(baseID), baseID,
                               (unsigned)m_ShipPackageGoodID, 1);
    }

    // The new loadout is the partner's (it shows the new ship); the ship
    // archetype is this window's.
    EquipDescList newLoadout = Inventory->GetShip().Loadout; // std::list copy ctor
    unsigned const shipArchID = m_Ship.ShipArchID;

    // The player's collision groups, every one at full health.
    std::list<CollisionGroupDesc> groups;
    std::list<CollisionGroupDesc> const& playerGroups = GetPlayerCollisionGroupList();
    groups.insert(groups.begin(), playerGroups.begin(), playerGroups.end());
    for (std::list<CollisionGroupDesc>::iterator it = groups.begin(); it != groups.end(); ++it)
        it->Health = 1.0f;
    ReqPlayerCollisionGroups(&groups);

    m_Ship.Clear();
    Inventory->GetShip().Clear();

    ReqPlayerCash((int)GetPlayerCredits() - cost);
    ReqPlayerEquipment(&newLoadout);
    ReqPlayerShipArch(shipArchID);
    ReqPlayerHullStatus(1.0f);

    // The NavBar's repair tab disabled (the new ship is undamaged).
    CNavBar::RefreshBarRepairTab(true);

    g_WeaponGroups.Clear();
    HUDPostCommand(USER_INVENTORY_CLOSE, 0);

    // The "ship_purchase_complete" voice.
    NNVoiceEnqueue(g_NNVoiceShipPurchaseCompleteID, false);
}

// A change in row count triggers a second pass. Count only the outer pass after a sellout.
// Retail: 0x00482a90
void CNNDealer::RefreshMarketList()
{
    ++m_MarketRefreshDepth;

    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());

    // The commodity dealer lists the cargo filter and collects category 0, the equipment dealer
    // category 1. Any other mode collects category 0.
    unsigned category = GOOD_CATEGORY_COMMODITY;
    if (TradeMode == TRADE_MODE_COMMODITY)
        m_Mode = NN_FILTER_COMMODITY;
    else if (TradeMode == TRADE_MODE_EQUIPMENT)
        category = GOOD_CATEGORY_EQUIPMENT;

    // The market's goods of that category into a local list, then SortEquipmentMarketGoods
    // (equipment dealer) or SortMarketGoodsByName orders it.
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, category);
    if (TradeMode == TRADE_MODE_EQUIPMENT)
        SortEquipmentMarketGoods(&goods);
    else
        SortMarketGoodsByName(&goods);

    // One row per entry in stock (Stock > 0; the signed clamp
    // is then always taken).
    int counter = 0;
    ClientMarketGood const* selected = nullptr;
    for (std::list<ClientMarketGood const*>::iterator it = goods.begin(); it != goods.end(); ++it)
    {
        ClientMarketGood const* const entry = *it;
        if (entry->Stock <= 0)
            continue;
        int const stock = entry->Stock;

        // The filter -- the archetype's own for the equipment dealer, otherwise
        // NN_FILTER_COMMODITY, or NN_FILTER_NONE while docked at a base whose market prices the
        // good at exactly 0.0.
        unsigned const archID = Good2Arch(entry->Info.GoodID);
        int filter = NN_FILTER_COMMODITY;
        if (TradeMode == TRADE_MODE_EQUIPMENT)
            filter = NNItemFilterMode(archID);
        else
        {
            unsigned const baseID = GetClientLocationCurrentBase();
            if (baseID != 0)
            {
                ClientMarket* const baseMarket = GetClientLocationBaseMarket(baseID);
                if (baseMarket != nullptr &&
                    (double)ClientMarketGetPrice(baseMarket, Arch2Good(archID)) ==
                        0.0)
                    filter = NN_FILTER_NONE;
            }
        }

        // FillItemRow(&counter, arch, filter, stock, package price, 0, 0,
        // 0, 0, the CanBuyGood byte, 0, 0).
        int const price = GetMarketPackagePrice(entry->Info.GoodID);
        unsigned char const canBuy = (unsigned char)(entry->CanBuyFlags & CAN_BUY_BYTE_MASK);
        bool const rowSelected =
            FillItemRow(&counter, archID, filter, stock, price, 0, 0, 0, 0, canBuy, 0, 0);

        // The first entry FillItemRow reports as the selected row.
        if (selected == nullptr && rowSelected)
            selected = entry;
    }

    // That entry's archetype on the info card, unless a purchase has just sold a good out
    // (NoteBought).
    if (selected != nullptr && m_SoldOutCardRefreshes == 0)
        ShowInfoCard(Good2Arch(selected->Info.GoodID), 0);

    UpdateRowVisibility(counter);

    // The row count changed -- rescale the scroll bar, keep no gap below the
    // last row, build the list again.
    if (counter != m_LastRowCount)
    {
        if (m_InventoryScroll != nullptr)
            m_InventoryScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(counter - 1));
        if (m_FirstRow != 0 &&
            (unsigned)(m_FirstRow + NN_INVENTORY_ROWS) > (unsigned)counter)
        {
            if ((unsigned)counter > NN_INVENTORY_ROWS)
                m_FirstRow = counter - NN_INVENTORY_ROWS;
            else
                m_FirstRow = 0;
            if (m_InventoryScroll != nullptr)
                m_InventoryScroll->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_FirstRow, 0);
        }
        m_LastRowCount = counter;
        RefreshMarketList();
    }

    // Unsigned compare.
    if (counter == 0)
        m_SelectedIndex = NO_ROW;
    if ((unsigned)m_SelectedIndex >= (unsigned)counter)
        m_SelectedIndex = NO_ROW;

    // The equipment dealer points the partner's ship view at the good.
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

// Classify goods for display. Update checks credits and free hardpoints separately.
// Retail: 0x00482e00
bool CNNDealer::CanBuyGood(unsigned goodID)
{
    if (TradeMode != TRADE_MODE_EQUIPMENT)
        return true;

    // Not docked, or no market (null-tested) -- false.
    unsigned const baseID = GetClientLocationCurrentBase();
    if (baseID == 0)
        return false;
    ClientMarket* const market = GetClientLocationBaseMarket(baseID);
    if (market == nullptr)
        return false;

    // The good's required rank, the player's rank, then the required feeling against m_BaseFeeling:
    // x87 goes on when the requirement is below or equal (or unordered); above the base's
    // feeling -- false.
    float const rankRequired = ClientMarketGetMinLevel(market, goodID);
    int const rank = GetPlayerRankLevel();
    float const feelingRequired = ClientMarketGetMinRep(market, goodID);
    if ((double)feelingRequired > (double)m_BaseFeeling)
        return false;

    // A rank in 0..998 below the requirement (x87: only "less"), where the rank requirement
    // applies (tested last) -- false.
    if (rank >= 0 && rank < 999 &&
        (double)rank < (double)rankRequired && DealerRankRequirementApplies())
        return false;

    // The partner's weapons / equipment filters: no hardpoint for the good at all -- false. A
    // missing partner counts as one with no filter.
    int const filter = (Inventory != nullptr) ? Inventory->GetMode() : NN_FILTER_NONE;
    if (s_RequireCapableHardpoint && (filter == NN_FILTER_WEAPONS || filter == NN_FILTER_EQUIPMENT))
    {
        if (Inventory->GetShip().ShipView->FindHardpointForGood(goodID, true) == nullptr)
            return false;
    }

    // The ammo filter needs a launcher for it in the partner's loadout
    // (NNListHasLauncherFor); every other case -- true.
    if (Inventory != nullptr && Inventory->GetMode() == NN_FILTER_AMMO)
        return NNListHasLauncherFor(&Inventory->GetShip().Loadout, Good2Arch(goodID));
    return true;
}

// Helpers local to this file.
namespace
{
    // The CanBuyGood byte the two sorts keep in the low byte of the market entry's CanBuyFlags.
    // The store writes through the list's entry pointer into the market itself; the list holds
    // const pointers (ClientMarketCollectCategory), so the store casts the const away.
    void NNDealerSetCanBuyByte(ClientMarketGood const* entry, bool canBuy)
    {
        ClientMarketGood* const writable = const_cast<ClientMarketGood*>(entry);
        writable->CanBuyFlags = (writable->CanBuyFlags & ~CAN_BUY_BYTE_MASK) | (canBuy ? 1u : 0u);
    }

    unsigned char NNDealerCanBuyByte(ClientMarketGood const* entry)
    {
        return (unsigned char)(entry->CanBuyFlags & CAN_BUY_BYTE_MASK);
    }
} // namespace

// SortMarketGoodsByName's record: the entry and its index into the name buffer.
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

    // Per node, in list order: the record {entry, index}, the entry's CanBuyGood byte, and the
    // name (IDsName, SORT_NAME_LENGTH wchars) of GetEquipment(Good2Arch(good)), or an empty string without
    // one.
    int index = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods->begin(); it != goods->end();
         ++it, ++index)
    {
        ClientMarketGood const* const entry = *it;
        records[index].Entry = entry;
        records[index].NameIndex = index;
        NNDealerSetCanBuyByte(entry, CanBuyGood(entry->Info.GoodID));
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->Info.GoodID));
        wchar_t* const name = &names[(size_t)index * SORT_NAME_LENGTH];
        if (equip == nullptr)
            name[0] = L'\0';
        else
            GetIDsStringWWithRawFallback((unsigned)equip->IDsName, name, SORT_NAME_LENGTH);
    }

    // Bubble passes until one makes no swap. A pair swaps when the first cannot be bought and
    // the second can, or both bytes are equal and _wcsicmp(first name, second name) > 0.
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < count - 1; ++pair)
        {
            NNDealerNameSortRecord& a = records[pair];
            NNDealerNameSortRecord& b = records[pair + 1];
            unsigned char const canBuyA = NNDealerCanBuyByte(a.Entry);
            unsigned char const canBuyB = NNDealerCanBuyByte(b.Entry);
            bool swap = false;
            if (canBuyA == 0 && canBuyB != 0)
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

    // Every node erased, then one node per record appended
    // in order; the two buffers freed.
    goods->clear();
    for (int out = 0; out < count; ++out)
        goods->push_back(records[out].Entry);
}

// SortEquipmentMarketGoods's record.
struct NNDealerEquipSortRecord
{
    ClientMarketGood const* Entry;
    int ClassValue;                      // GetClassType(), 0 without an archetype
    int Special;                   // the special flag, 0 or 1
    float Price;
};

// Retail: 0x00483230
void CNNDealer::SortEquipmentMarketGoods(std::list<ClientMarketGood const*>* goods)
{
    int const count = (int)goods->size();
    std::vector<NNDealerEquipSortRecord> records((size_t)count);

    // Per node, in list order.
    int index = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods->begin(); it != goods->end();
         ++it, ++index)
    {
        ClientMarketGood const* const entry = *it;
        bool special = false;
        int classValue = 0;

        // The price as an unsigned 32-bit value, rounded to float.
        int const packagePrice = GetMarketPackagePrice(entry->Info.GoodID);
        float const price = (float)(unsigned)packagePrice;

        NNDealerSetCanBuyByte(entry, CanBuyGood(entry->Info.GoodID));

        // The class and the flag.
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->Info.GoodID));
        if (equip != nullptr)
        {
            classValue = (int)equip->GetClassType();
            if (classValue == Archetype::A_CLASS_GUN)
            {
                // A gun is special when it is an auto turret, or when its projectile is a
                // munition with a seeker.
                Archetype::CGunArchetype const* const gun = static_cast<Archetype::CGunArchetype const*>(equip);
                if (gun->AutoTurret)
                    special = true;
                else if (!gun->ProjectileArchetype.IsEmpty())
                {
                    Archetype::CEquipmentArchetype const* const projectile =
                        Archetype::GetEquipmentByName(gun->ProjectileArchetype);
                    if (projectile != nullptr &&
                        projectile->GetClassType() == Archetype::A_CLASS_MUNITION &&
                        static_cast<Archetype::CMunitionArchetype const*>(projectile)->Seeker != 0)
                        special = true;
                }
            }
            else if (classValue == Archetype::A_CLASS_MUNITION)
            {
                // A munition is special when its HPType is HP_TYPE_TORPEDO or
                // HP_TYPE_TORPEDO_SPECIAL2.
                unsigned const hpType = static_cast<Archetype::CMunitionArchetype const*>(equip)->HPType;
                if (hpType == HP_TYPE_TORPEDO || hpType == HP_TYPE_TORPEDO_SPECIAL2)
                    special = true;
            }
        }

        records[index].Entry = entry;
        records[index].ClassValue = classValue;
        records[index].Special = special ? 1 : 0;
        records[index].Price = price;
    }

    // Bubble passes until one makes no swap. A pair swaps when the first cannot be bought and
    // the second can; with equal bytes, when the first's class is greater, or with equal
    // classes its flag is greater, or with equal flags its price is greater (x87: less, equal
    // and unordered keep the order).
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < count - 1; ++pair)
        {
            NNDealerEquipSortRecord& a = records[pair];
            NNDealerEquipSortRecord& b = records[pair + 1];
            unsigned char const canBuyA = NNDealerCanBuyByte(a.Entry);
            unsigned char const canBuyB = NNDealerCanBuyByte(b.Entry);
            bool swap = false;
            if (canBuyA == 0 && canBuyB != 0)
                swap = true;
            else if (canBuyA == canBuyB)
            {
                if (a.ClassValue > b.ClassValue)
                    swap = true;
                else if (a.ClassValue == b.ClassValue)
                {
                    if (a.Special > b.Special)
                        swap = true;
                    else if (a.Special == b.Special &&
                             (double)a.Price > (double)b.Price)
                        swap = true;
                }
            }
            if (!swap)
                continue;

            NNDealerEquipSortRecord const saved = a;
            a = b;
            b = saved;
            sorted = false;
        }
    }

    // Every node unlinked and freed, one node per record appended in order;
    // the record buffer freed.
    goods->clear();
    for (int out = 0; out < count; ++out)
        goods->push_back(records[out].Entry);
}

// The partner's pending mount hardpoint, cleared, then for this window's weapons / equipment
// filters the free hardpoint FindHardpointForGood finds for the selected good.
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

// Limit the purchase by credits, stock and ship capacity. Also refresh the pending mount point.
// Retail: 0x004837a0
int CNNDealer::GetMaxBuyCount(unsigned goodID, int* outReason)
{
    *outReason = BUY_REASON_NONE;
    if (GetPlayerShipArchetypeID() == 0)
    {
        *outReason = BUY_REASON_NO_SHIP;
        return 0;
    }
    if (goodID == 0)
        return 0;

    // The market (not null-tested) and its entry of goodID; no entry, or none in stock -- 0.
    ClientMarketGood const* const entry =
        ClientMarketFindEntry(GetClientLocationBaseMarket(GetClientLocationCurrentBase()), goodID);
    if (entry == nullptr || entry->Stock <= 0)
        return 0;

    // n = credits / the package price (unsigned); n <= 0 (signed) -- BUY_REASON_NO_CREDITS. A
    // price of 0 reads as "no credit limit" (INT_MAX), so the hold, the stock and the other caps
    // below decide.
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

    // With a partner, refresh its pending mount hardpoint when it is empty: clear it, then for
    // this window's weapons / equipment filters the free hardpoint FindHardpointForGood finds
    // for the selected good. A named hardpoint means one at a time: min(n, min(stock, 1)); with
    // mount_ignores_hold_space false the hold cap below applies as well.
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

    // The hold cap -- (hold size - used) / the good's Volume when Good2Arch and GetEquipment
    // answer and the volume is not 0.0 (x87: only "equal" takes the stock branch); otherwise the
    // stock. ftol either way.
    unsigned const archID = Good2Arch(entry->Info.GoodID);
    double holdValue = (double)entry->Stock;
    if (archID != 0)
    {
        Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(archID);
        if (equip != nullptr && (double)equip->Volume != 0.0)
        {
            float const holdSize = GetPlayerShipHoldSize();
            float const used =
                GetPlayerEquipDescList().GetCargoSpaceOccupied();
            holdValue = ((double)holdSize - (double)used) /
                        (double)equip->Volume;
        }
    }
    int const holdCap = (int)holdValue; // ftol

    // n = min(n, hold cap, stock), at least 0.
    if (count >= holdCap)
        count = holdCap;
    if (count >= entry->Stock)
        count = entry->Stock;
    if (count < 0)
        count = 0;

    // The partner's weapons / equipment / cargo filters take one at a time (a missing partner
    // caps nothing), except the nanobots and shield batteries under the cargo filter, which are
    // capped by the player ship's NanobotLimit / ShieldBatteryLimit (a negative limit caps
    // nothing) less the count already carried (FindMatchingCargo(arch, 0, 1.0f) on the partner's
    // loadout); none left -- BUY_REASON_NANOBOT_LIMIT / BUY_REASON_SHIELD_BATTERY_LIMIT and n = 0.
    int const partnerMode = (Inventory != nullptr) ? Inventory->GetMode() : NN_FILTER_NONE;
    if (partnerMode == NN_FILTER_WEAPONS || partnerMode == NN_FILTER_EQUIPMENT || partnerMode == NN_FILTER_CARGO_BAY)
    {
        bool const packedGood =
            partnerMode == NN_FILTER_CARGO_BAY && (archID == g_NanobotArchID || archID == g_ShieldBatteryArchID);
        if (!packedGood && count > 1)
            count = 1;

        if (packedGood)
        {
            Archetype::CShipArchetype const* const playerShipArch =
                Archetype::GetShip(GetPlayerShipArchetypeID());
            if (playerShipArch != nullptr)
            {
                if (archID == g_NanobotArchID)
                {
                    EquipDesc const* const carried =
                        Inventory->GetShip().Loadout.FindMatchingCargo(g_NanobotArchID, 0, 1.0f);
                    int const carriedCount = carried != nullptr ? carried->Count : 0;
                    int const limit = playerShipArch->NanobotLimit;
                    int const room = limit - carriedCount;
                    if (count > room && limit >= 0)
                        count = room;
                    if (count <= 0)
                    {
                        *outReason = BUY_REASON_NANOBOT_LIMIT;
                        count = 0;
                    }
                }
                else if (archID == g_ShieldBatteryArchID)
                {
                    EquipDesc const* const carried =
                        Inventory->GetShip().Loadout.FindMatchingCargo(g_ShieldBatteryArchID, 0, 1.0f);
                    int const carriedCount = carried != nullptr ? carried->Count : 0;
                    int const limit = playerShipArch->ShieldBatteryLimit;
                    int const room = limit - carriedCount;
                    if (count > room && limit >= 0)
                        count = room;
                    if (count <= 0)
                    {
                        *outReason = BUY_REASON_SHIELD_BATTERY_LIMIT;
                        count = 0;
                    }
                }
            }
        }
    }

    // The partner's ammo filter, with no reason yet: capped by g_MaxPlayerAmmo less the count
    // carried; none left -- BUY_REASON_AMMO_LIMIT, 0. A reason already set returns n as it
    // stands.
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

    // A reason, or a positive hold cap, returns n; otherwise BUY_REASON_HOLD_FULL, 0.
    if (*outReason != BUY_REASON_NONE)
        return count;
    if (holdCap > 0)
        return count;
    *outReason = BUY_REASON_HOLD_FULL;
    return 0;
}

// End the preview and move the package into the partner view after valuing the old hull.
// Retail: 0x00482040
void CNNDealer::RestorePlayerShipView()
{
    m_PreviewingShip = 0;
    if (Inventory == nullptr)
        return;

    m_ContinueText->SetProperty(TEXT_PROP_SET_IDS, IDS_BUY_SHIP, 0);
    m_ContinueButton->SetProperty(WIN_PROP_TOOL_TIP, IDS_TIP_BUY_SHIP, 0);
    m_BuyText->SetProperty(TEXT_PROP_SET_IDS, IDS_TRANSFER, 0);
    m_SellText->SetProperty(TEXT_PROP_SET_IDS, IDS_TRANSFER, 0);

    // The value of the partner's ship, with its condition, at this base.
    m_PlayerShipTradeInValue = NNShipResaleValue(Inventory->GetShip().ShipArchID, true);

    // The partner shows this dealer's ship and loadout.
    Inventory->GetShip().ShipArchID = m_Ship.ShipArchID;
    Inventory->GetShip().LoadShip(&m_Ship.Loadout, 1);
    Inventory->GetShip().ShipView->BuildHardpointList();

    Inventory->TransferEquipmentFromDealer();
}

// Retail: 0x00483d40
void CNNDealer::ShowShipPackage(unsigned goodID)
{
    // Only the ship dealer shows packages.
    if (TradeMode != TRADE_MODE_SHIP)
        return;

    // No ship until the package resolves; the partner's filter mode.
    m_Ship.ShipArchID = 0;
    m_Mode = Inventory->GetMode();
    CGoodInfo const* const package = GoodList::FindByID(goodID);
    if (package == nullptr)
        return;

    // Remember the package, show its hull (the hull good is not
    // null-tested) with the package's first addon list (AddonLow).
    m_ShipPackageGoodID = (int)package->ID;
    CGoodInfo const* const hull = GoodList::FindByID(package->HullGoodID);
    m_Ship.ShipArchID = hull->ShipArchID;
    // CGoodInfo keeps the addons in a vector (GoodList.h), so they are copied into an
    // EquipDescList first.
    EquipDescList addons;
    addons.Assign(package->AddonLow.begin(), package->AddonLow.end());
    m_Ship.LoadShip(&addons, 0);

    // m_ShipHullPrice = ftol(the hull's price in the market of the base the player is at); the
    // market is null-tested.
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    if (market != nullptr)
        m_ShipHullPrice = (int)ClientMarketGetPrice(market, hull->ID);
}

// Rebuild the sorted market list so the selection follows the same order as RefreshMarketList.
// Retail: 0x00483580
unsigned CNNDealer::GetSelectedMarketGood()
{
    // A selection, and a commodity or equipment dealer.
    if (m_SelectedIndex == NO_ROW)
        return 0;
    if (TradeMode != TRADE_MODE_COMMODITY && TradeMode != TRADE_MODE_EQUIPMENT)
        return 0;

    // No room loaded -- 0.
    if (GetClientLocationCurrentRoom() == 0)
        return 0;

    // The market (not null-tested); its goods of category TradeMode == TRADE_MODE_EQUIPMENT into
    // a local list, ordered by SortEquipmentMarketGoods (equipment dealer) or
    // SortMarketGoodsByName -- the same list RefreshMarketList shows.
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, TradeMode == TRADE_MODE_EQUIPMENT
                                                   ? GOOD_CATEGORY_EQUIPMENT : GOOD_CATEGORY_COMMODITY);
    if (TradeMode == TRADE_MODE_EQUIPMENT)
        SortEquipmentMarketGoods(&goods);
    else
        SortMarketGoodsByName(&goods);

    // Count the entries in stock (Stock > 0) -- for the equipment dealer only those whose
    // NNItemFilterMode(Good2Arch(good)) is this window's m_Mode -- and return the good
    // id of the m_SelectedIndex-th; 0 when the list runs out.
    int row = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods.begin(); it != goods.end(); ++it)
    {
        ClientMarketGood const* const entry = *it;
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

    // The system object the player's base docks with.
    unsigned const baseID = GetPlayerBaseID();
    Universe::SystemObject object;
    unsigned const count = (unsigned)system->GetObjectCount();
    for (unsigned index = 0; index < count; ++index)
    {
        if (!system->GetSystemObject(index, &object))
            continue;
        if (object.DockWith != baseID)
            continue;

        // The feeling of the player's group towards the object's
        // reputation group; a non-zero result means none, UNKNOWN_FACTION_FEELING.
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

    // The first system object whose DockWith is the player's base; an index GetSystemObject
    // refuses is passed over. The count is unsigned.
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

    // The nickname's length is clamped to 15.
    FixedString<16> groupName;
    groupName = object.Reputation.Data;
    // -1 ends the call.
    unsigned const group = Reputation::GetID(groupName);
    if (group == NO_AFFILIATION)
        return;

    // The first entry with that group id (signed count) hands
    // its value to the dealer's m_BaseFeeling.
    for (int entry = 0; entry < count; ++entry)
    {
        if (table[entry].GroupID == group)
        {
            dealer->m_BaseFeeling = table[entry].Feeling;
            return;
        }
    }
}
