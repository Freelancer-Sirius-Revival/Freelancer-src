// The inventory window: the player's ship, five rows of items, the filters, the info card and the
// jettison button. CNNDealer and CNNScanner derive from it.
//
// Retail: freelancer.exe, class NN_Inventory.

#pragma once

#include "Interface/WinControl.h"
#include "InventoryShipModel.h"
#include "Common/CmnMisc.h"
#include "NeuroNet/ListRow.h"

#include <stddef.h>
#include <stdint.h>

struct CGoodInfo;
class CShipViewControl;
class CNNDealer;
class CRichTextWin;
class RenderDisplayList;
namespace Archetype { struct CShipArchetype; }   // Common/Archetype.h

enum NNTradeMode : int
{
    TRADE_MODE_NONE = 0,       // the dealer is closed
    TRADE_MODE_COMMODITY = 1,
    TRADE_MODE_SHIP = 2,
    TRADE_MODE_EQUIPMENT = 3,
};

// The filters of the item list.
enum NNItemFilter : int
{
    NN_FILTER_ALL = -1,       // used by the ship dealer
    NN_FILTER_WEAPONS = 0,
    NN_FILTER_AMMO = 1,
    NN_FILTER_EQUIPMENT = 2,
    NN_FILTER_CARGO_BAY = 3,
    NN_FILTER_COMMODITY = 4,
    NN_FILTER_NONE = 5,  // not shown by any filter
};

// result is false when the player has bought or sold something.
typedef void (*NNInventoryResultFn)(bool result, void* resultArg);

enum
{
    NN_INVENTORY_ROWS = 5
};

// The controls of a row of the item list. The windows do not create all of them; a missing one is
// null.
struct ItemRowControls : ListRow
{
    CWinControl* Icon = nullptr;
    CWinControl* Name = nullptr;
    CWinControl* Quantity = nullptr;
    CWinControl* MountToggle = nullptr;
    CWinControl* Health = nullptr;       // the bar below the icon
    CWinControl* Price = nullptr;
    CWinControl* DealIcon = nullptr;     // whether the price is good or bad
    CWinControl* MissionText = nullptr;  // marks mission cargo
};

// The property ids of the inventory windows.
enum NNInventoryProperty
{
    INV_PROP_SHOW_SHIP_PACKAGE = 0x13,   // value is the good id of the package
    INV_PROP_SET_TRADE_MODE = 0x47,      // value is an NNTradeMode
    // extra is the callback, value its argument.
    INV_PROP_OPEN = 0x48,
    // value is the EquipDescList of the scanned ship, extra its archetype id.
    INV_SCANNER_PROP_SET_CARGO = 0x49,
    INV_SCANNER_PROP_SHOW = 0x4a,
    INV_PROP_LOCATION_LEFT = 0x4b,         // the player left the location
};

class CNNInventory : public CWinControl
{
public:
    static constexpr int NO_ROW = -1;
    static constexpr int QUANTITY_EDIT_MAX_LENGTH = 8;

    CNNInventory();
    ~CNNInventory() override;

    void SetPosition(Vector const* newPosition) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t SetProperty(int msg, uintptr_t value, uintptr_t extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    void SetTradeMode(NNTradeMode mode) { SetProperty(INV_PROP_SET_TRADE_MODE, (uintptr_t)mode, 0); }
    // resultFn is called once with resultArg when the window closes.
    void OpenWindow(void const* resultArg, NNInventoryResultFn resultFn)
    {
        SetProperty(INV_PROP_OPEN, reinterpret_cast<uintptr_t>(resultArg),
                    reinterpret_cast<uintptr_t>(resultFn));
    }
    void OfferShipPackage(TradeGoodID goodID) { SetProperty(INV_PROP_SHOW_SHIP_PACKAGE, (uintptr_t)goodID, 0); }
    void LocationLeft() { SetProperty(INV_PROP_LOCATION_LEFT, 0, 0); }

    virtual void CreateControls();
    virtual bool IsScanner() const;
    virtual bool IsShipDealer() const { return false; }

    // Shows the player's loadout on the ship again, calls the result callback and deletes this
    // object.
    void Close();
    // Runs in the first Update.
    void BindControls();
    // The quantity controls take the place of the info card.
    void ShowQuantityControls(bool show);
    void ClearSelection();
    void UpdateFilterButtons();
    // propagate also changes the filter of the partner dealer.
    void SetMode(NNItemFilter newMode, bool propagate);
    // resync takes over the player's loadout; a dealer keeps the one that it shows.
    void RefreshItemList(bool resync);
    // Puts the player's loadout into the dealer window and moves what fits onto the new ship, the
    // most expensive items first.
    void TransferEquipmentFromDealer();
    // Moves the dealer's selected item onto this ship: onto a free hardpoint, else into the hold.
    void TakeDealerSelection();
    void BuyFromDealer(int count);
    // Also takes the item out of its weapon group.
    void SellSelected(int count);
    // In credits, with the ammo that comes with a gun. 0 without a market.
    int GetMarketPackagePrice(TradeGoodID goodID);
    bool HasEquippedOfClass(GameArchetypeID archID) const;
    // Null for an empty hardpoint and without a selection. m_SelectedItem caches the item.
    EquipDesc* GetSelectedItem();
    // row counts from the top of the page. NO_ROW selects nothing and scrolls to the top.
    void SelectRow(int row);
    // Changes the filter when needed. When no item is on the hardpoint, the old filter and the
    // first row return.
    void SelectHardpoint(char const* name);
    // A single item is jettisoned at once, a stack asks for the quantity.
    void JettisonSelected();
    // state is true for an equipped item, which is then unequipped. Equipping an internal item
    // unequips the others of its class.
    void ToggleEquip(EquipDesc* item, bool state);
    // NN_FILTER_NONE without desc.
    static NNItemFilter GetItemFilterMode(EquipDesc const* desc);
    // Clears the shared info card of both windows of a trade.
    void ClearInfoCard();
    // archID is an equipment, or a ship while m_ShowShipInfoCard is set. With archID 0 the text ids
    // is shown. Does nothing while the quantity controls are shown.
    void ShowInfoCard(GameArchetypeID archID, unsigned ids);
    // count is the number of entries of the list.
    void UpdateRowVisibility(int count);
    struct ItemRow
    {
        GameArchetypeID ArchID = NO_ARCHETYPE_ID;   // 0 for an empty hardpoint
        NNItemFilter Filter = NN_FILTER_NONE;
        int Count = 0;
        int Price = 0;
        int Health = 0;                             // in percent
        bool ShowToggle = false;
        bool Equipped = false;
        bool Mission = false;
        bool Usable = true;                         // else the row is grey
        int EmptyIDs = 0;                           // the text of an empty hardpoint
        bool AlwaysShowCount = false;               // also a count of 0
    };
    // Counts an entry of the list and fills its row when the page shows it. Returns whether it is
    // selected.
    bool FillItemRow(int* counter, ItemRow const& item);

    NNItemFilter GetMode() const { return m_Mode; }
    InventoryShipModel const& GetShip() const { return m_Ship; }
    InventoryShipModel& GetShip() { return m_Ship; }
    bool GetDealerMode() const { return m_DealerMode; }
    CacheString const& GetPendingMountHardpoint() const { return m_PendingMountHardpoint; }
    void ClearPendingMountHardpoint() { m_PendingMountHardpoint.Clear(); }
    void SetPendingMountHardpointValue(char const* value) { m_PendingMountHardpoint.Value = value; }
    CRichTextWin* GetInfoCardFacts() const { return m_InfoCardFacts; }
    void SetInfoCardPanes(CRichTextWin* facts, CRichTextWin* stats, CRichTextWin* values);
    int GetSelectedIndex() const { return m_SelectedIndex; }
    EquipDescList const& GetSavedLoadout() const { return m_SavedLoadout; }
    EquipDescList& GetSavedLoadout() { return m_SavedLoadout; }
    bool GetTradePending() const { return m_TradePending; }
    bool GetCheckHardpointAfterBuy() const { return m_CheckHardpointAfterBuy; }
    TradeGoodID GetPendingBuyGoodID() const { return m_PendingBuyGoodID; }
    bool GetCheckStockAfterBuy() const { return m_CheckStockAfterBuy; }
    bool GetDeselectBoughtGoodIfEmpty() const { return m_DeselectBoughtGoodIfEmpty; }
    void SetDeselectBoughtGoodIfEmpty(bool value) { m_DeselectBoughtGoodIfEmpty = value; }
    void ClearSelectedItem() { m_SelectedItem = nullptr; }

protected:
    NNItemFilter m_Mode = NN_FILTER_WEAPONS;
    InventoryShipModel m_Ship;
    bool m_DealerMode = false;         // true for CNNDealer

public:
    CNNDealer* Dealer = nullptr;       // null when there is no dealer next to this window

protected:
    // The panel of the item that is traded. It belongs to the dealer; the inventory gets the same
    // pointers.
    CWinControl* m_TransferItemButton = nullptr;
    CWinControl* m_TransferItemView = nullptr;
    CWinControl* m_TransferItemMesh = nullptr;
    CWinControl* m_TransferItemName = nullptr;
    CWinControl* m_TransferItemDamage = nullptr;
    CWinControl* m_TransferItemPrice = nullptr;
    CWinControl* m_TransferItemGoodDeal = nullptr;
    CWinControl* m_TransferPriceText = nullptr;
    CWinControl* m_PlayerTitle = nullptr;
    int m_TransferItemUnitPrice = 0;
    int m_TransferItemMaxCount = 0;
    GameArchetypeID m_TransferItemArchID = NO_ARCHETYPE_ID;
    CacheString m_PendingMountHardpoint;

    // The three panes of the dealer's info card. The inventory gets the same pointers.
    CRichTextWin* m_InfoCardFacts = nullptr;
    CRichTextWin* m_InfoCardStats = nullptr;
    CRichTextWin* m_InfoCardValues = nullptr;
    int m_SelectedIndex = NO_ROW;
    EquipDescList m_SavedLoadout;       // the player's loadout when the window opened
    CWinControl* m_PlayerCash = nullptr;
    bool m_TradePending = false;
    bool m_CheckHardpointAfterBuy = false;
    // The good that was bought last.
    TradeGoodID m_PendingBuyGoodID = NO_GOOD_ID;
    bool m_CheckStockAfterBuy = false;
    bool m_DeselectBoughtGoodIfEmpty = false;
    int m_FirstRow = 0;                 // the entry in row 0
    int m_LastRowCount = -1;            // -1 before the first list
    int m_HoverIndex = NO_ROW;
    CWinControl* m_InventoryScroll = nullptr;
    CWinControl* m_FilterWeapons = nullptr;
    CWinControl* m_FilterCargoBay = nullptr;
    CWinControl* m_FilterEquipment = nullptr;
    CWinControl* m_FilterCommodity = nullptr;
    CWinControl* m_FilterAmmo = nullptr;
    ItemRowControls m_Rows[NN_INVENTORY_ROWS];
    CWinControl* m_JettisonButton = nullptr;
    CRichTextWin* m_InfoCardInfo = nullptr;
    CWinControl* m_EmptyCargoBar = nullptr;
    CWinControl* m_FullCargoBar = nullptr;
    CWinControl* m_SelectedCargoBar = nullptr;
    CWinControl* m_CloseButton = nullptr;
    CWinControl* m_CargoLabel = nullptr;
    bool m_ShowShipInfoCard = false;
    // The result for the callback: false after a purchase or a sale.
    bool m_NoTransaction = false;
    bool m_NeedBind = false;                // the controls are created in the first Update
    GameArchetypeID m_ShownInfoArchID = NO_ARCHETYPE_ID;
    unsigned m_ShownInfoIDs = 0;
    EquipDesc* m_SelectedItem = nullptr;    // cache of GetSelectedItem, can be null
    NNInventoryResultFn m_ResultFn = nullptr;
    void* m_ResultArg = nullptr;
    wchar_t m_TextScratch[0xff] = {};
    wchar_t m_ToolTipFormat[0xff] = {};
    int m_LastEquipRevision = -1;           // -1 before the first list
    int m_LastCollisionRevision = -1;       // -1 before the first list
    int m_HoveredCargoVolume = 0;
    float m_JettisonCooldown = 0.0f;        // in seconds
    enum JettisonControl : int
    {
        JETTISON_TITLE,
        JETTISON_SLIDER,
        JETTISON_LABEL,
        JETTISON_EDIT,
        JETTISON_CANCEL_BUTTON,
        JETTISON_CANCEL_TEXT,
        JETTISON_ACCEPT_BUTTON,
        JETTISON_ACCEPT_TEXT,
        JETTISON_CONTROL_COUNT,
    };
    CWinControl* m_QuantityControl[JETTISON_CONTROL_COUNT] = {};
    int m_JettisonQuantity = 1;
    int m_JettisonMaxQuantity = 1;
    CWinControl* m_InfoCardTitle = nullptr;
    unsigned short m_FocusEquipID = SUBOBJ_ID_NONE; // selected again when the list changes
    EquipDesc m_EmptyAmmoStandIn;
    CWinControl* m_TradeRouteText = nullptr;
    CWinControl* m_TradeRouteButton = nullptr;

    bool HardpointTakesItem(EquipDesc const& item, char const* hardpoint);
    void CloseScrollGap(int rowCount);

private:
    // The parts of CreateControls. base and filterBase move the controls into the own window.
    void CreateTitle(Vector const& base, bool ownWindow);
    void CreateItemRow(int row, Vector const& base, float priceX);
    void CreateFilterButtons(Vector const& filterBase);
    void CreateTradeRouteButton(Vector const& base);
    void CreateCargoBar(Vector const& filterBase);
    void CreateShipView(Vector const& base);
    void CreateShipInfoControls(bool ownWindow);
    void CreateJettisonControls(Vector const& base);

    // The parts of OnControlNotify.
    void HighlightRowOf(CWinControl const* control, bool highlighted);
    void ReadJettisonQuantity(wchar_t const* text);
    void SetJettisonQuantity(int quantity);
    bool HandleWindowButton(CWinControl const* control);
    void OpenTradeRoutes();
    void HandleRowClick(CWinControl const* control);
    void HandleToolClick(CWinControl const* control);
    void MarkSelectionOnDealerShip();

    struct ItemListState;
    bool KeepSelectionForResync();
    void ResyncWithPlayerLoadout(NNTradeMode dealerTradeMode);
    int ItemSalePrice(ItemListState const& rows, EquipDesc const& item, CGoodInfo const* good,
                      NNItemFilter filter);
    void AddHardpointRows(ItemListState& rows);
    bool HasLoadoutRow(EquipDesc const& item) const;
    void AddLoadoutRows(ItemListState& rows);
    void AddMissingAmmoRows(ItemListState& rows);
    void UpdateSelectionControls(ItemListState const& rows);
    void SetItemName(unsigned row, GameArchetypeID archID, bool selected, bool transfer);
    void SetItemPrice(unsigned row, int price, bool mission, bool selected, bool transfer);
    void SetItemQuantity(unsigned row, ItemRow const& item, CGoodInfo const* good, bool selected);
    void SetItemMountToggle(unsigned row, ItemRow const& item, CGoodInfo const* good);
    void GreyItemRow(unsigned row, ItemRow const& item, bool selected);
    void SetDealIcon(unsigned row, CGoodInfo const& good, GameArchetypeID archID, bool transfer);
    void SetItemMesh(unsigned row, CGoodInfo const* good, bool selected, bool transfer);
    void AdjustItemScroll(int rowCount, int focusIndex);
    void UpdateSelectionInfo(ItemListState const& rows, bool rebuilt);
    void SendLoadout();
    void DropOnHardpoint(char const* name);
    void Open(void* resultArg, NNInventoryResultFn resultFn);
    void JettisonChosenQuantity();
    void MoveDealerItem(EquipDesc* desc, Archetype::CShipArchetype const& shipArch);
    bool AddPurchase(GameArchetypeID archID, int count);
    int VisibleRow(int listIndex) const;
    bool IsRowControl(int row, CWinControl const* control) const;
    int UpdateCargoVolumeChange();
    void DrawCargoBar();
    void ShowCargoBarToolTip();
    bool ShowItemToolTip(CWinControl const* control);
    void SetItemEquipped(EquipDesc* item, bool equipped);
    void ToggleInternalItem(EquipDesc* item, bool state);
    void ClearPartnerShownInfo();
    void ShowSingleInfoCard(unsigned titleIDs);
    void ShowInfoCardPanes();
    void ShowTextInfoCard(unsigned ids);
    void ShowShipPanes(Archetype::CShipArchetype const& shipArch);
    void ShowEquipmentPanes(GameArchetypeID archID, RenderDisplayList const& info);
    bool ShowsPrices() const;
    void UpdateTradeRouteButton();

    CNNInventory(CNNInventory const&) = delete;
    CNNInventory& operator=(CNNInventory const&) = delete;
};

extern GameArchetypeID const NANOBOT_ARCH_ID;
extern GameArchetypeID const SHIELD_BATTERY_ARCH_ID;
extern VoiceLineID const NN_VOICE_INSUFFICIENT_CARGO_SPACE_ID;

NNItemFilter NNItemFilterMode(GameArchetypeID archID);

// Whether list has a launcher for the ammo. It need not be mounted.
bool NNListHasLauncherFor(EquipDescList const* list, GameArchetypeID ammoArchID);

// Opens the inventory with a dealer next to it. Does nothing while a dealer is open.
void NNInventoryOpenDealer(NNTradeMode tradeMode, NNInventoryResultFn resultFn, void const* resultArg,
                           TradeGoodID shipPackage);

// index counts the ships that the base sells; an invalid one opens the first ship. Does nothing
// when the base sells none.
void NNInventoryOpenShipDealer(int index, NNInventoryResultFn resultFn, void const* resultArg);
