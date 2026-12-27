// The inventory window: the player's ship, five rows of items, the filters, the info card and the
// jettison button. CNNDealer and CNNScanner derive from it.
//
// Retail: freelancer.exe, class NN_Inventory.

#pragma once

#include "Interface/WinControl.h"
#include "InventoryShipModel.h"
#include "Common/CmnMisc.h"
#include "NeuroNet/ListRow.h"

#include "Common/HardpointTypes.h"

#include <stddef.h>
#include <stdint.h>

struct CGoodInfo;
struct EquipDesc;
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
    NN_FILTER_INTERNAL = 3,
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
    bool Fixed = false;                  // the row shows fixed equipment, see NNIsFixedEquipment
};

class CNNInventory : public CWinControl
{
public:
    static constexpr int NO_ROW = -1;
    static constexpr int QUANTITY_EDIT_MAX_LENGTH = 8;

    CNNInventory();
    ~CNNInventory() override;

    void SetPosition(const Vector* newPosition) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    // resultFn is called once with resultArg when the window closes.
    void Open(void* resultArg, NNInventoryResultFn resultFn);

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
    // Changes the filter when needed. Without an item on the hardpoint the selection stays.
    void SelectHardpoint(const char* name);
    // A single item is jettisoned at once, a stack asks for the quantity.
    void JettisonSelected();
    // state is true for an equipped item, which is then unequipped. Equipping an internal item
    // unequips the others of its class. Fixed equipment of the class is equipped in its place.
    void ToggleEquip(EquipDesc* item, bool state);
    // NN_FILTER_NONE without desc.
    static NNItemFilter GetItemFilterMode(const EquipDesc* desc);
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
    bool FillItemRow(int* counter, const ItemRow& item);

    NNItemFilter GetMode() const { return m_Mode; }
    const InventoryShipModel& GetShip() const { return m_Ship; }
    InventoryShipModel& GetShip() { return m_Ship; }
    bool GetDealerMode() const { return m_DealerMode; }
    const CacheString& GetPendingMountHardpoint() const { return m_PendingMountHardpoint; }
    void ClearPendingMountHardpoint() { m_PendingMountHardpoint.Clear(); }
    void SetPendingMountHardpointValue(const char* value) { m_PendingMountHardpoint.Value = value; }
    CRichTextWin* GetInfoCardFacts() const { return m_InfoCardFacts; }
    void SetInfoCardPanes(CRichTextWin* facts, CRichTextWin* stats, CRichTextWin* values);
    int GetSelectedIndex() const { return m_SelectedIndex; }
    const EquipDescList& GetSavedLoadout() const { return m_SavedLoadout; }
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
    // The view of the player's ship in place of the texts of the rows. Null in windows without it.
    CWinControl* m_ShipViewToggle = nullptr;
    CWinControl* m_ShipViewFrame = nullptr;
    CWinControl* m_ShipViewName = nullptr;
    CCargoBarControl* m_ShipViewHull = nullptr; // the bar with the health of the hull
    bool m_ShowShipView = false;

    bool HardpointTakesItem(const EquipDesc& item, const char* hardpoint);
    void CloseScrollGap(int rowCount);
    // For a new number of rows. Selects the row focusIndex, or none, and keeps the last page full.
    void AdjustItemScroll(int rowCount, int focusIndex);

private:
    // The parts of CreateControls. base and filterBase move the controls into the own window.
    void CreateTitle(const Vector& base, bool ownWindow);
    void CreateItemRow(int row, const Vector& base, float priceX);
    void CreateFilterButtons(const Vector& filterBase);
    void CreateTradeRouteButton(const Vector& base);
    void CreateCargoBar(const Vector& filterBase);
    void CreateShipView(const Vector& base, bool ownWindow);
    void CreateShipViewControls(const Vector& base, bool ownWindow);
    void CreateShipInfoControls(bool ownWindow);
    void CreateJettisonControls(const Vector& base);

    // The parts of OnControlNotify.
    void HighlightRowOf(const CWinControl* control, bool highlighted);
    void ReadJettisonQuantity(const wchar_t* text);
    void SetJettisonQuantity(int quantity);
    bool HandleWindowButton(const CWinControl* control);
    void OpenTradeRoutes();
    void HandleRowClick(const CWinControl* control);
    void HandleToolClick(const CWinControl* control);

    struct ItemListState;
    bool KeepSelectionForResync();
    void ResyncWithPlayerLoadout(NNTradeMode dealerTradeMode);
    int ItemSalePrice(const ItemListState& rows, const EquipDesc& item, const CGoodInfo* good,
                      NNItemFilter filter);
    void AddHardpointRows(ItemListState& rows);
    bool HasLoadoutRow(const EquipDesc& item) const;
    void AddLoadoutRows(ItemListState& rows);
    void AddMissingAmmoRows(ItemListState& rows);
    void UpdateSelectionControls(const ItemListState& rows);
    void SetItemName(unsigned row, GameArchetypeID archID, bool selected, bool transfer);
    void SetItemPrice(unsigned row, int price, bool mission, bool selected, bool transfer);
    void SetItemQuantity(unsigned row, const ItemRow& item, const CGoodInfo* good, bool selected);
    void SetItemMountToggle(unsigned row, const ItemRow& item, const CGoodInfo* good);
    void GreyItemRow(unsigned row, const ItemRow& item, bool selected);
    void SetDealIcon(unsigned row, const CGoodInfo& good, GameArchetypeID archID, bool transfer);
    void SetItemMesh(unsigned row, const CGoodInfo* good, bool selected, bool transfer);
    void UpdateSelectionInfo(const ItemListState& rows, bool rebuilt);
    void SendLoadout();
    void DropOnHardpoint(const char* name);
    void MoveToHardpoint(EquipDesc& item, const char* name);
    void UpdateShipView();
    void MarkShipViewHardpoints();
    void JettisonChosenQuantity();
    void MoveDealerItem(EquipDesc* desc, const Archetype::CShipArchetype& shipArch);
    bool AddPurchase(GameArchetypeID archID, int count);
    int VisibleRow(int listIndex) const;
    bool IsRowControl(int row, const CWinControl* control) const;
    int UpdateCargoVolumeChange();
    void DrawCargoBar();
    void ShowCargoBarToolTip();
    bool ShowItemToolTip(const CWinControl* control);
    void SetItemEquipped(EquipDesc* item, bool equipped);
    void ToggleInternalItem(EquipDesc* item, bool state);
    void ClearPartnerShownInfo();
    void ShowSingleInfoCard(unsigned titleIDs);
    void ShowInfoCardPanes();
    void ShowTextInfoCard(unsigned ids);
    void ShowShipPanes(const Archetype::CShipArchetype& shipArch);
    void ShowEquipmentPanes(GameArchetypeID archID, const RenderDisplayList& info);
    bool ShowsPrices() const;
    void UpdateTradeRouteButton();

    CNNInventory(const CNNInventory&) = delete;
    CNNInventory& operator=(const CNNInventory&) = delete;
};

extern const GameArchetypeID NANOBOT_ARCH_ID;
extern const GameArchetypeID SHIELD_BATTERY_ARCH_ID;
extern const VoiceLineID NN_VOICE_INSUFFICIENT_CARGO_SPACE_ID;

// The page of the item: the one of its hardpoint type, else the one of its class.
NNItemFilter NNItemFilterMode(GameArchetypeID archID);
NNItemFilter NNFilterOfHardpoint(HardpointFilter filter);
// CEquipmentArchetype::NeedsHardpoint of an archetype id, false for an unknown one. Not in the
// original.
bool NNItemNeedsHardpoint(GameArchetypeID archID);
// Whether such an item is mounted on one. The hardpoint rows show it.
bool NNIsMountedOnHardpoint(const EquipDesc& item);
// Equipment whose good has a price of 0 belongs to the ship: the player cannot unmount, sell or
// transfer it.
bool NNIsFixedEquipment(GameArchetypeID archID);

// Whether list has a launcher for the ammo. It need not be mounted.
bool NNListHasLauncherFor(const EquipDescList* list, GameArchetypeID ammoArchID);

// Opens the inventory with a dealer next to it. Does nothing while a dealer is open.
void NNInventoryOpenDealer(NNTradeMode tradeMode, NNInventoryResultFn resultFn, void* resultArg,
                           TradeGoodID shipPackage);

// index counts the ships that the base sells; an invalid one opens the first ship. Does nothing
// when the base sells none.
void NNInventoryOpenShipDealer(int index, NNInventoryResultFn resultFn, void* resultArg);
