// The window of the dealers for equipment, commodities and ships. It lists what the base sells; the
// CNNInventory next to it shows the player's items. The two windows point at each other (Inventory
// and Dealer).
//
// Retail: freelancer.exe, class NN_Dealer.

#pragma once

#include "NNInventory.h"
#include "Common/Archetype.h"

#include <list>
#include <vector>

class CUIScroll;
class CWireButtonControl;
struct ClientMarketGood;
namespace Reputation { struct Relation; }   // Common/Reputation.h

// Why nothing can be bought.
enum BuyLimitReason
{
    BUY_REASON_NONE = 0,
    BUY_REASON_HOLD_FULL = 1,
    BUY_REASON_NO_CREDITS = 2,
    BUY_REASON_NO_SHIP = 3,
    BUY_REASON_SHIP_HOLD_FULL = 4,       // the item does not fit into the new ship
    BUY_REASON_RANK_TOO_LOW = 5,
    BUY_REASON_FEELING_TOO_LOW = 6,
    BUY_REASON_NO_HARDPOINT = 7,
    BUY_REASON_NO_FREE_HARDPOINT = 8,
    BUY_REASON_NANOBOT_LIMIT = 9,
    BUY_REASON_SHIELD_BATTERY_LIMIT = 10,
    BUY_REASON_AMMO_LIMIT = 11,         // the player has Archetype::GetAmmoLimit already
    BUY_REASON_REPUTATION_PENDING = 12  // the server has not sent the reputations yet; no message
};

// [Dealer] rank_requirement and rank_requirement_in_multiplayer: the dealers refuse goods and ships
// above the player's rank.
extern bool g_DealerRankRequirement;
extern bool g_DealerRankRequirementInMultiplayer;

bool DealerRankRequirementApplies();

// The classes in the class lists of [Dealer] and [ShipDealer], one bit each.
enum DealerClassBit : unsigned int
{
    DEALER_CLASS_COMMODITY = 1u << (Archetype::A_CLASS_COMMODITY - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_POWER = 1u << (Archetype::A_CLASS_POWER - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_ENGINE = 1u << (Archetype::A_CLASS_ENGINE - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_SHIELD_GENERATOR =
        1u << (Archetype::A_CLASS_SHIELD_GENERATOR - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_THRUSTER = 1u << (Archetype::A_CLASS_THRUSTER - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_GUN = 1u << (Archetype::A_CLASS_GUN - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_MINE_DROPPER =
        1u << (Archetype::A_CLASS_MINE_DROPPER - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_COUNTER_MEASURE_DROPPER =
        1u << (Archetype::A_CLASS_COUNTER_MEASURE_DROPPER - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_SCANNER = 1u << (Archetype::A_CLASS_SCANNER - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_LIGHT = 1u << (Archetype::A_CLASS_LIGHT - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_TRACTOR = 1u << (Archetype::A_CLASS_TRACTOR - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_ATTACHED_FX =
        1u << (Archetype::A_CLASS_ATTACHED_FX - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_INTERNAL_FX =
        1u << (Archetype::A_CLASS_INTERNAL_FX - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_REPAIR_DROID =
        1u << (Archetype::A_CLASS_REPAIR_DROID - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_REPAIR_KIT =
        1u << (Archetype::A_CLASS_REPAIR_KIT - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_SHIELD_BATTERY =
        1u << (Archetype::A_CLASS_SHIELD_BATTERY - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_CLOAKING_DEVICE =
        1u << (Archetype::A_CLASS_CLOAKING_DEVICE - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_MUNITION = 1u << (Archetype::A_CLASS_MUNITION - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_MINE = 1u << (Archetype::A_CLASS_MINE - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_COUNTER_MEASURE =
        1u << (Archetype::A_CLASS_COUNTER_MEASURE - Archetype::A_CLASS_COMMODITY),
    DEALER_CLASS_ARMOR = 1u << (Archetype::A_CLASS_ARMOR - Archetype::A_CLASS_COMMODITY),
};

// 0 for a class without a bit.
unsigned int DealerClassBitOf(int classType);

// [ShipDealer] classes_left_on_old_ship: DealerClassBit values.
extern unsigned int g_ClassesLeftOnOldShip;

// [Dealer] reputation_too_low_ids.
extern int g_ReputationTooLowIDs;

// [Dealer] show_reputation_requirement: the message names the required reputation and replaces
// g_ReputationTooLowIDs.
extern bool g_DealerShowsReputationRequirement;

// feelingRequired from -1 to 1 is shown as -100 to 100.
void SetReputationRequirementText(CWinControl* text, float feelingRequired);

class CNNDealer : public CNNInventory
{
public:
    // Asks the server for the rank and reputation of the player.
    CNNDealer();

    void CreateControls() override;
    bool IsShipDealer() const override { return TradeMode == TRADE_MODE_SHIP; }

    void Update() override;

    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    void SetQuantity(int count);

    // Hides the controls for buying and selling. With a formatValue the string is a format with one
    // %d.
    void ShowErrorText(unsigned ids, int formatValue);

    // Resets the quantity and the selection of the partner.
    void SelectDealerRow(int row);

    // The client computes the new credits and sends the loadout and state of the new ship.
    void BuyShip();

    void RefreshMarketList();

    // Tests rank, reputation and hardpoint or launcher for the equipment dealer; the other dealers
    // accept all. False without a market.
    bool CanBuyGood(unsigned goodID) const;

    // What the player can buy comes first. Also updates CanBuy of the entries.
    void SortMarketGoodsByName(std::list<const ClientMarketGood*>* goods);

    // By CanBuy, class, special equipment and price. Also updates CanBuy of the entries.
    void SortEquipmentMarketGoods(std::list<const ClientMarketGood*>* goods);

    // outReason is BUY_REASON_NONE unless nothing can be bought.
    int GetMaxBuyCount(unsigned goodID, BuyLimitReason* outReason);

    // Ends the preview: the partner gets the ship that this window shows.
    void RestorePlayerShipView();

    // Shows the hull of the package with its first list of addons.
    void ShowShipPackage(unsigned goodID);

    // 0 without a selection, in the ship dealer or without a loaded room.
    unsigned GetSelectedMarketGood();

    // The reputation of the player with the faction of the base, 1.0 when it is unknown.
    static float GetBaseFactionFeeling();

    // Reads the reputation again. The rows are sorted by what can be bought, so the selection moves
    // with its good. Does nothing without an open dealer.
    static void RefreshBaseFeeling();

    static constexpr int SOLD_OUT_CARD_REFRESHES = 2;
    // After the last unit is sold, two refreshes keep the info card, because the next good has
    // moved into the selected row.
    void NoteBought(bool soldOut) { m_SoldOutCardRefreshes = soldOut ? SOLD_OUT_CARD_REFRESHES : 0; }

    bool IsPreviewingShip() const { return m_PreviewingShip; }
    CUIScroll* GetQuantitySlider() const { return m_QuantitySlider; }

    CNNInventory* Inventory;         // the inventory this dealer sits next to
    NNTradeMode TradeMode;
private:
    int m_ShipPackageGoodID;
public:
    int Quantity;
private:
    bool m_PreviewingShip;
    float m_BaseFeeling;
    bool m_BaseFeelingKnown;                // ArePlayerReputationsKnown when m_BaseFeeling was read
    // Each control has the name of its member without "m_".
    CWinControl* m_WelcomeText;
    CWinControl* m_WelcomeLine;
    CWinControl* m_WelcomeHelp;
    CWinControl* m_BuyText;
    CWinControl* m_BuyArrow;
    CWinControl* m_SellText;
    CWinControl* m_SellArrow;
    CWireButtonControl* m_BuySellTradeButton;
    CWinControl* m_QuantityPrompt;
    CUIScroll* m_QuantitySlider;
    CWinControl* m_QuantityText;
    CWinControl* m_QuantityPrice;
    CWinControl* m_QuantityTotal;
    CWinControl* m_QuantityTotalText;
    CWinControl* m_QuantityEdit;
    CWinControl* m_TransferItemQuantity;
    CWinControl* m_ErrorHelp;
    CWinControl* m_PlusMinus;
    CWinControl* m_ContinueButton;      // ship dealer only
    CWinControl* m_ContinueText;        // ship dealer only
    CWinControl* m_ShipBuyProblem;      // ship dealer only, with a ship
    CWinControl* m_BackToShipDealer;    // ship dealer only, with a ship
    CWinControl* m_ShipDealerShipPrice; // ship dealer only, with a ship
    bool m_TransferPanelHidden;
    int m_ShipHullPrice;
    int m_PlayerShipTradeInValue;
    int m_SoldOutCardRefreshes = 0;
    int m_MarketRefreshDepth = 0;

    void CreateItemRow(int row, float priceX);
    void ShowWelcomeText(const wchar_t* title);
    // The parts of CreateControls.
    void CreateInfoCards();
    void CreateWelcomeControls();
    void CreateBuySellButton();
    void CreateTransferPanel(float priceColumn);
    void CreateQuantityControls();
    void CreateShipDealerControls();
    int CapToConsumableLimit(int maxCount, unsigned archID, const Archetype::CShipArchetype& ship,
                             BuyLimitReason* outReason);
    int CapToPartnerShip(int maxCount, BuyLimitReason* outReason);
    void ShowBuyRefusal(BuyLimitReason reason, float rankRequired, float feelingRequired);
    void UpdateShipDealerPrice();
    void ShowQuantityText();
    void ShowSelectionControls(bool ownSelection, bool partnerSelection, bool anySelection);
    BuyLimitReason FindMarketRefusal(unsigned goodID, int maxCount, float* outRankRequired,
                                     float* outFeelingRequired);
    int UpdateBuyPanel();
    void UpdateSellPanel();
    void DropOnShipView(const char* name);
    void TakePartnerSelection();
    void TradeSelection();
    // text is null when the field is empty. A number outside of the limits is corrected in the
    // field.
    void ReadQuantity(const wchar_t* text);
    void OnClick(const CWinControl* sender);
    NNItemFilter MarketGoodFilter(unsigned archID) const;
    void RefreshPartnerMountHardpoint();
    // Appends the goods of the market list in the order of its rows.
    void CollectMarketRows(std::vector<unsigned>* rows);

    CNNDealer(const CNNDealer&) = delete;
    CNNDealer& operator=(const CNNDealer&) = delete;
};
