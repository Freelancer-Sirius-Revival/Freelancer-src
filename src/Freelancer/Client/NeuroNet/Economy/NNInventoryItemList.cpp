// The item list of the inventory window: its rows, the filters and the selection.
//
// Retail: freelancer.exe, class NN_Inventory.

#include "DealerEquipStats.h"
#include "NNInventoryInternal.h"

#include "Interface/Controls/CargoBarControl.h"
#include "BaseMarket.h"
#include "NNCommodityByBase.h"
#include "Core/Player.h"
#include "GameFlow/ObjectShip.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"              // g_Server
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "NNDealer.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/Win3D.h"
#include "Interface/Controls/WireControls.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Common/DecompExtended.h"
#include "Common/ResaleFractions.h"
#include "Decomp/TextBuffer.h"

#include "EngBase/EngBase.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Server/Pub.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Resources/StringIDs.h"

#include <windows.h>

#include <stdio.h>
#include <wchar.h>

#include <algorithm>
#include <vector>

namespace
{

    constexpr unsigned IDS_TIP_GOOD_BUY_PRICE = 0x417;       // "This is rated a good buy price on this base."
    constexpr unsigned IDS_TIP_BAD_BUY_PRICE = 0x418;        // "This is rated a bad buy price on this base."
    constexpr unsigned IDS_TIP_AVERAGE_BUY_PRICE = 0x419;    // "This is rated an average buy price on this base."
    constexpr unsigned IDS_TIP_GOOD_SELL_PRICE = 0x41a;      // "This is rated a good sell price on this base."
    constexpr unsigned IDS_TIP_BAD_SELL_PRICE = 0x41b;       // "This is rated a bad sell price on this base."
    constexpr unsigned IDS_TIP_AVERAGE_SELL_PRICE = 0x41c;   // "This is rated an average sell price on this base."

    // [Inventory] class_in_item_name: item rows show the class text of the hp_type in brackets.
    bool s_ClassInItemName = true;
    // [Inventory] mount_toggle.
    bool s_MountToggle = true;

    const DecompExtended::Key ITEM_LIST_KEYS[] = {
        DecompExtended::Bool("Inventory", "class_in_item_name", &s_ClassInItemName, true,
                           DecompExtended::SIDE_CLIENT,
                           "Items in the inventory and at dealers show the class text of their "
                           "hp_type (hardpoint_types.ini) in brackets after the name."),
        DecompExtended::Bool("Inventory", "mount_toggle", &s_MountToggle, true,
                           DecompExtended::SIDE_CLIENT,
                           "Items in the inventory have a button that mounts or unmounts them. "
                           "false: no button."),
    };

    DecompExtended::Registration s_ItemListKeysRegistration(ITEM_LIST_KEYS);

    enum DealIcon
    {
        DEAL_GOOD_SELL,
        DEAL_BAD_SELL,
        DEAL_AVERAGE_SELL,
        DEAL_GOOD_BUY,
        DEAL_BAD_BUY,
        DEAL_AVERAGE_BUY,
        DEAL_ICON_COUNT
    };

    const char* const NN_GOOD_DEAL_ICONS[DEAL_ICON_COUNT] = {
        "Interface\\NeuroNet\\Inventory\\INV_green_circle.3db",
        "Interface\\NeuroNet\\Inventory\\INV_red_circle.3db",
        "Interface\\NeuroNet\\Inventory\\INV_yellow_circle.3db",
        "Interface\\NeuroNet\\Inventory\\INV_green_square.3db",
        "Interface\\NeuroNet\\Inventory\\INV_red_square.3db",
        "Interface\\NeuroNet\\Inventory\\INV_yellow_square.3db",
    };
} // namespace

void CNNInventory::SetItemName(unsigned row, GameArchetypeID archID, bool selected, bool transfer)
{
    CWinControl* const nameText = m_Rows[row].Name;
    if (nameText == nullptr)
        return;

    const Archetype::CEquipmentArchetype* const arch = archID != NO_ARCHETYPE_ID ? Archetype::GetEquipment(archID) : nullptr;
    if (archID == NO_ARCHETYPE_ID)
        nameText->SetTextIDs(IDS_INVENTORY_BLANK);
    else if (arch == nullptr)
        nameText->SetTextIDs(NO_TEXT);
    else
    {
        // The ship dealer's combined list shows plain names, as in the original.
        const int classIDs = s_ClassInItemName && m_Mode != NN_FILTER_ALL ? EquipmentClassIDs(*arch) : 0;
        if (classIDs != 0)
        {
            const std::wstring name = GetIDsText((unsigned)arch->IDsName) + L" (" + GetIDsText((unsigned)classIDs) + L")";
            nameText->SetText(name.c_str());
            if (transfer)
                m_TransferItemName->SetText(name.c_str());
        }
        else
        {
            nameText->SetTextIDs(arch->IDsName);
            if (transfer)
                m_TransferItemName->SetTextIDs(arch->IDsName);
        }
    }
    nameText->SetLit(selected);
}

void CNNInventory::SetItemPrice(unsigned row, int price, bool mission, bool selected, bool transfer)
{
    CWinControl* const priceText = m_Rows[row].Price;
    if (priceText == nullptr)
        return;

    if (price > 0 && !mission)
    {
        FormatGroupedNumber(m_TextScratch, price, -1);
        priceText->SetText(m_TextScratch);
        priceText->SetLit(selected);
        if (transfer)
        {
            m_TransferItemPrice->SetText(m_TextScratch);
            const CNNDealer* const dealer = m_DealerMode ? static_cast<CNNDealer*>(this) : Dealer;
            m_TransferItemGoodDeal->SetShown(dealer->TradeMode == TRADE_MODE_COMMODITY);
        }
        if (m_Rows[row].DealIcon != nullptr)
            m_Rows[row].DealIcon->Enable();
    }
    else
    {
        priceText->SetText(L"");
        if (m_Rows[row].DealIcon != nullptr)
            m_Rows[row].DealIcon->Disable();
        if (transfer)
        {
            m_TransferItemPrice->SetText(L"");
            m_TransferItemGoodDeal->Disable();
        }
    }
}

void CNNInventory::SetDealIcon(unsigned row, const CGoodInfo& good, GameArchetypeID archID, bool transfer)
{
    int iconIndex = DEAL_GOOD_SELL;
    unsigned ids = 0;
    const UniverseBaseID baseID = GetClientLocationCurrentBase();
    if (baseID != NO_BASE_ID)
    {
        const ClientMarket* const market = GetClientLocationBaseMarket(baseID);
        if (Dealer != nullptr)
        {
            // The price that the dealer pays.
            const double marketPrice = ClientMarketGetPrice(market, good.ID);
            if (marketPrice >= good.GoodSellPrice)
            {
                iconIndex = DEAL_GOOD_SELL;
                ids = IDS_TIP_GOOD_SELL_PRICE;
            }
            else if (marketPrice > good.BadSellPrice)
            {
                iconIndex = DEAL_AVERAGE_SELL;
                ids = IDS_TIP_AVERAGE_SELL_PRICE;
            }
            else
            {
                iconIndex = DEAL_BAD_SELL;
                ids = IDS_TIP_BAD_SELL_PRICE;
            }
        }
        else
        {
            // The price that the player pays.
            const double marketPrice = ClientMarketGetPrice(market, Arch2Good(archID));
            if (marketPrice <= good.GoodBuyPrice)
            {
                iconIndex = DEAL_GOOD_BUY;
                ids = IDS_TIP_GOOD_BUY_PRICE;
            }
            else if (marketPrice < good.BadBuyPrice)
            {
                iconIndex = DEAL_AVERAGE_BUY;
                ids = IDS_TIP_AVERAGE_BUY_PRICE;
            }
            else
            {
                iconIndex = DEAL_BAD_BUY;
                ids = IDS_TIP_BAD_BUY_PRICE;
            }
        }
    }
    m_Rows[row].DealIcon->SetMesh(NN_GOOD_DEAL_ICONS[iconIndex], nullptr);
    m_Rows[row].DealIcon->SetToolTipIDs(ids);
    if (transfer)
    {
        m_TransferItemGoodDeal->SetToolTipIDs(ids);
        m_TransferItemGoodDeal->SetMesh(NN_GOOD_DEAL_ICONS[iconIndex], nullptr);
    }
}

void CNNInventory::SetItemMesh(unsigned row, const CGoodInfo* good, bool selected, bool transfer)
{
    CWinControl* const mesh = m_Rows[row].Icon;
    CWinControl* const frame = m_Rows[row].IconFrame;
    if (mesh == nullptr || frame == nullptr)
        return;

    int nameIDs = 0;
    if (good != nullptr)
    {
        mesh->SetUserData((int)row);
        // An empty name, of a good without item_icon, removes the model.
        const char* const icon = good->ItemIcon.Value;
        mesh->SetMesh(icon, nullptr);
        if (transfer)
            m_TransferItemMesh->SetMesh(icon, nullptr);
        nameIDs = good->IDsName;
    }
    else
    {
        mesh->ClearMesh();
        // Mounted equipment without a good.
        if (transfer)
            m_TransferItemMesh->ClearMesh();
    }
    mesh->SetRenderFlags(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING);
    mesh->SetLit(selected);
    frame->SetLit(selected);
    frame->SetToolTipIDs(nameIDs);
}

// item.EmptyIDs replaces the number.
void CNNInventory::SetItemQuantity(unsigned row, const ItemRow& item, const CGoodInfo* good,
                                   bool selected)
{
    CWinControl* const quantityText = m_Rows[row].Quantity;
    if (quantityText == nullptr)
        return;

    int shown = item.Count;
    if (m_DealerMode && (!IsShipDealer() || (good != nullptr && !good->Combinable)))
        shown = 0;
    if (shown > 0 || item.AlwaysShowCount)
    {
        swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", shown);
        quantityText->SetText(m_TextScratch);
        quantityText->SetLit(selected);
        quantityText->Show();
    }
    else
    {
        quantityText->SetText(L"");
    }
    if (m_Mode == NN_FILTER_INTERNAL)
    {
        quantityText->SetVisible(item.ArchID == NANOBOT_ARCH_ID ||
                                 item.ArchID == SHIELD_BATTERY_ARCH_ID ||
                                 m_DealerMode);
    }
    if (item.EmptyIDs != 0)
    {
        quantityText->SetTextIDs(item.EmptyIDs);
        quantityText->Show();
        quantityText->SetLit(selected);
    }
    else if (!m_DealerMode && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
    {
        quantityText->Hide();
    }
}

// A weapon that is not mounted needs a free hardpoint.
void CNNInventory::SetItemMountToggle(unsigned row, const ItemRow& item, const CGoodInfo* good)
{
    CWinControl* const mountToggle = m_Rows[row].MountToggle;
    if (mountToggle == nullptr)
        return;

    const bool consumable = item.ArchID == NANOBOT_ARCH_ID || item.ArchID == SHIELD_BATTERY_ARCH_ID;
    bool toggle = item.ShowToggle && s_MountToggle && !consumable;
    if (toggle && !item.Equipped && (item.ArchID == NO_ARCHETYPE_ID || NNItemNeedsHardpoint(item.ArchID)))
    {
        toggle = good != nullptr
                 && m_Ship.ShipView->FindHardpointForGood(good->ID, false) != nullptr;
    }
    mountToggle->SetVisible(toggle);
    if (toggle)
        mountToggle->SetSecondState(item.Equipped);
}

// An item that the player cannot use is darker.
void CNNInventory::GreyItemRow(unsigned row, const ItemRow& item, bool selected)
{
    const ItemRowControls& controls = m_Rows[row];
    if (controls.IconFrame == nullptr || controls.Box == nullptr || controls.Name == nullptr ||
        controls.Price == nullptr || controls.Quantity == nullptr)
        return;

    bool grey = !item.Usable && !selected;
    const ColorRGBA8 dark = {0x80, 0x80, 0x80, 0xff};
    controls.IconFrame->SetColourOverride(dark, grey);
    controls.Box->SetColourOverride(dark, grey);
    const ColorRGBA8 light = {0xc0, 0xc0, 0xc0, 0xff};
    controls.Price->SetColourOverride(light, grey);
    if (item.ArchID == NO_ARCHETYPE_ID)
        grey = true;
    controls.Name->SetColourOverride(light, grey);
    if (item.EmptyIDs != 0)
        grey = true;
    controls.Quantity->SetColourOverride(light, grey);
}

// Rows outside of the page are only counted. Returns whether the row is the selected one.
// Retail: 0x0047c740
bool CNNInventory::FillItemRow(int* counter, const ItemRow& item)
{
    const GameArchetypeID archID = item.ArchID;
    if (archID == NO_ARCHETYPE_ID && item.EmptyIDs == 0)
        return false;

    if (item.Filter != m_Mode && item.Filter != NN_FILTER_ALL)
        return false;

    const bool selected = *counter == m_SelectedIndex;
    const bool transfer = selected && archID != NO_ARCHETYPE_ID && (m_DealerMode || Dealer != nullptr) &&
                          m_TransferItemMesh != nullptr && m_TransferItemName != nullptr &&
                          m_TransferItemDamage != nullptr && m_TransferItemPrice != nullptr &&
                          m_TransferItemGoodDeal != nullptr;

    // Both windows of a trade write to the transfer panel of the dealer.
    CNNInventory* const panel = Dealer != nullptr ? Dealer : this;
    if (selected && archID == NO_ARCHETYPE_ID)
        panel->m_TransferItemArchID = NO_ARCHETYPE_ID;
    else if (transfer)
    {
        panel->m_TransferItemArchID = archID;
        panel->m_TransferItemMaxCount = item.Count;
        panel->m_TransferItemUnitPrice = item.Price;
    }

    const CGoodInfo* good = nullptr;
    if (archID != NO_ARCHETYPE_ID)
        good = GoodList::FindByArchetype(archID);
    if (good == nullptr && item.EmptyIDs == 0)
        return false;

    const unsigned row = (unsigned)(*counter - m_FirstRow);
    if (row < NN_INVENTORY_ROWS)
    {
        ItemRowControls& controls = m_Rows[row];
        controls.Fixed = archID != NO_ARCHETYPE_ID && NNIsFixedEquipment(archID);
        SetItemName(row, archID, selected, transfer);

        SetItemQuantity(row, item, good, selected);
        SetItemPrice(row, item.Price, item.Mission, selected, transfer);

        if (controls.MissionText != nullptr)
        {
            if (item.Mission)
                controls.MissionText->SetTextIDs(IDS_MISSION_CARGO);
            else
                controls.MissionText->SetText(L"");
        }

        if (controls.Health != nullptr)
        {
            controls.Health->SetBarFill(FULL_HEALTH_PERCENT, item.Health);
            const ColorRGBA8 colour = CCargoBarControl::HealthColour(item.Health);
            controls.Health->SetBarColour(colour);
            if (transfer)
            {
                m_TransferItemDamage->SetBarFill(FULL_HEALTH_PERCENT, item.Health);
                m_TransferItemDamage->SetBarColour(colour);
            }
        }

        SetItemMountToggle(row, item, good);

        if (controls.DealIcon != nullptr && good != nullptr)
            SetDealIcon(row, *good, archID, transfer);

        if (controls.Box != nullptr)
            controls.Box->SetLit(selected);

        SetItemMesh(row, good, selected, transfer);

        GreyItemRow(row, item, selected);
    }

    ++*counter;
    return selected;
}

// A dealer always shows prices; the inventory only next to a dealer that trades the items of its
// filter.
bool CNNInventory::ShowsPrices() const
{
    if (Dealer != nullptr && !Dealer->HasFlag(WIN3D_VISIBLE))
        return false;
    if (m_DealerMode)
        return true;
    if (Dealer == nullptr)
        return false;

    switch (Dealer->TradeMode)
    {
    case TRADE_MODE_SHIP:
        return true;
    case TRADE_MODE_EQUIPMENT:
        return m_Mode != NN_FILTER_COMMODITY;
    case TRADE_MODE_COMMODITY:
        return m_Mode == NN_FILTER_COMMODITY;
    default:
        return false;
    }
}

// Retail: 0x0047f3e0
void CNNInventory::UpdateRowVisibility(int count)
{
    const bool previewsShip = m_DealerMode && static_cast<CNNDealer*>(this)->IsPreviewingShip();
    // The view of the own ship covers the boxes with the texts. The icons beside it stay.
    const bool showsTexts = !m_ShowShipView;

    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        const ItemRowControls& controls = m_Rows[row];
        const bool visible = (unsigned)(m_FirstRow + row) < (unsigned)count && !previewsShip;

        const bool priceVisible = visible && showsTexts && ShowsPrices();

        if (controls.Name != nullptr)
            controls.Name->SetVisible(visible && showsTexts);
        if (controls.Price != nullptr)
            controls.Price->SetVisible(priceVisible);
        if (controls.Quantity != nullptr && (!visible || !showsTexts))
            controls.Quantity->Hide();
        if (controls.DealIcon != nullptr)
            controls.DealIcon->SetVisible(priceVisible);
        if (controls.Health != nullptr)
            controls.Health->SetVisible(visible);
        if (controls.MissionText != nullptr)
            controls.MissionText->SetVisible(visible && showsTexts);

        if (controls.MountToggle != nullptr)
        {
            if (!visible || m_Mode == NN_FILTER_COMMODITY)
                controls.MountToggle->Hide();
            if (m_DealerMode)
            {
                if (!IsShipDealer())
                    controls.MountToggle->Disable();
            }
            else if (!IsPlayerDocked() || controls.Fixed)
            {
                controls.MountToggle->Disable();
            }
        }

        if (controls.Box == nullptr || controls.IconFrame == nullptr || controls.Icon == nullptr)
            continue;

        controls.IconFrame->Show();
        controls.Icon->SetVisible(visible);
        controls.Box->SetVisible(showsTexts);
        controls.Box->SetEnabled(visible && showsTexts);
        controls.IconFrame->SetEnabled(visible);
        if (!visible)
        {
            controls.Box->SetToolTipIDs(NO_TOOL_TIP);
            controls.IconFrame->SetToolTipIDs(NO_TOOL_TIP);
        }
    }

    UpdateTradeRouteButton();
}

// The button needs a selected commodity that is no mission cargo. It shares its place with the
// quantity controls.
void CNNInventory::UpdateTradeRouteButton()
{
    if (m_TradeRouteButton == nullptr || m_TradeRouteText == nullptr)
        return;

    bool mission = false;
    const EquipDesc* const selected = GetSelectedItem();
    if (selected != nullptr && selected->Mission)
        mission = true;

    if (m_Mode == NN_FILTER_COMMODITY && m_SelectedIndex != NO_ROW && !mission && !IsScanner() &&
        (m_QuantityControl[JETTISON_TITLE] == nullptr || !m_QuantityControl[JETTISON_TITLE]->HasFlag(WIN3D_VISIBLE)))
    {
        m_TradeRouteButton->ShowAndActivate();
        m_TradeRouteText->ShowAndActivate();
        return;
    }

    m_TradeRouteButton->HideAndDeactivate();
    m_TradeRouteText->HideAndDeactivate();
}

namespace
{
    // The price that the trade pays for used equipment; the two dealers round it differently. Not
    // in Freelancer 1.1: there the list can show one credit more or less than is paid.
    int UsedItemPrice(float marketPrice, float health, bool shipTrade)
    {
        if (shipTrade)
        {
            const int unit = (int)((double)marketPrice * Resale::g_UsedEquipmentFraction +
                                   USED_PRICE_ROUNDING);
            return (int)((double)health * unit);
        }
        const double unit =
            (double)marketPrice * Resale::g_UsedEquipmentFraction + USED_PRICE_ROUNDING;
        return (int)(health * unit);
    }
} // namespace

// Remembers the selected item in m_FocusEquipID before a new revision replaces the items of the loadout.
// Returns false without one. The windows of a dealer choose the item themselves.
// Decomp-only.
bool CNNInventory::KeepSelectionForResync()
{
    if (Dealer != nullptr || m_DealerMode || m_Ship.ShipView == nullptr)
        return false;
    if (m_LastEquipRevision == (int)GetPlayerEquipRevision() &&
        m_LastCollisionRevision == (int)GetPlayerCollisionRevision())
        return false;

    const EquipDesc* const selected = GetSelectedItem();
    if (selected == nullptr)
        return false;
    m_FocusEquipID = selected->ID;
    return true;
}

// A new equipment revision reloads the equipment, a new collision revision the hull.
void CNNInventory::ResyncWithPlayerLoadout(NNTradeMode dealerTradeMode)
{
    if (m_LastEquipRevision != (int)GetPlayerEquipRevision())
    {
        m_TradePending = false;
        m_LastEquipRevision = (int)GetPlayerEquipRevision();
        if (m_Ship.ShipView != nullptr)
            m_Ship.ShipView->LoadEquipment(&GetPlayerEquipDescList());
        m_Ship.SortFrom(&GetPlayerEquipDescList());
        m_SelectedItem = nullptr;

        CNNDealer* const partner = Dealer;
        if (partner != nullptr && partner->TradeMode == TRADE_MODE_EQUIPMENT && partner->Inventory != nullptr)
        {
            partner->Inventory->m_PendingMountHardpoint.Clear();
            const TradeGoodID goodID = partner->GetSelectedMarketGood();
            if (goodID != NO_GOOD_ID && partner->Inventory->m_Ship.ShipView != nullptr &&
                NNItemNeedsHardpoint(Good2Arch(goodID)))
            {
                const char* const hardpoint =
                    partner->Inventory->m_Ship.ShipView->FindHardpointForGood(goodID, false);
                if (hardpoint != nullptr)
                    partner->Inventory->m_PendingMountHardpoint.Value = StringAlloc(hardpoint, false);
            }
        }

        // After a purchase the selection is dropped when no hardpoint for the good is left.
        if (m_CheckHardpointAfterBuy)
        {
            const TradeGoodID pendingGood = m_PendingBuyGoodID;
            m_CheckHardpointAfterBuy = false;
            if (m_Ship.ShipView != nullptr &&
                m_Ship.ShipView->FindHardpointForGood(pendingGood, false) == nullptr &&
                Dealer != nullptr)
                Dealer->ClearSelection();
        }

        if (m_CheckStockAfterBuy)
        {
            m_CheckStockAfterBuy = false;
            m_DeselectBoughtGoodIfEmpty = true;
        }
    }

    if (m_LastCollisionRevision != (int)GetPlayerCollisionRevision())
    {
        m_LastCollisionRevision = (int)GetPlayerCollisionRevision();
        const Archetype::CShipArchetype* const shipArch = Archetype::GetShip(m_Ship.ShipArchID);
        if (shipArch != nullptr && m_Ship.ShipView != nullptr)
        {
            m_Ship.ShipView->LoadEquipment(nullptr);
            m_Ship.ShipView->SetInstance(-1, true);
            m_Ship.ShipView->LoadShip(&shipArch->Nickname, !m_Ship.FitView, true);
        }

        if (m_Ship.ShipView != nullptr)
            m_Ship.ShipView->LoadEquipment(&GetPlayerEquipDescList());
        m_Ship.SortFrom(&GetPlayerEquipDescList());
        m_SelectedItem = nullptr;

        if (dealerTradeMode == TRADE_MODE_EQUIPMENT)
        {
            CObjectShip* const gfShip = GFObjectShip();
            if (gfShip != nullptr)
            {
                gfShip->SetEquipment(&m_Ship.Loadout);
                gfShip->RebuildModel();
            }
        }
    }
}

const EquipDesc* FindItemOnHardpoint(const EquipDescList& list, const char* hardpoint)
{
    for (const EquipDesc& item : list)
    {
        // Mounted items of older savegames can have no hardpoint name.
        if (item.Hardpoint.Value != nullptr && _stricmp(item.Hardpoint.Value, hardpoint) == 0 &&
            NNItemNeedsHardpoint(item.ArchID))
            return &item;
    }
    return nullptr;
}

// One pass of RefreshItemList. The items belong to the loadout.
struct CNNInventory::ItemListState
{
    ClientMarket* Market = nullptr;
    bool AllFilters = false;
    bool ShipTrade = false;
    int Count = 0;
    int FocusIndex = NO_ROW;
    bool EmptySlot = false;
    int EmptySlotInfoIDs = 0;
    const EquipDesc* Selected = nullptr;
    const EquipDesc* Hovered = nullptr;
    std::vector<GameArchetypeID> ListedAmmo;
};

// Used equipment keeps its price when it moves to the new ship.
int CNNInventory::ItemSalePrice(const ItemListState& rows, const EquipDesc& item, const CGoodInfo* good,
                                NNItemFilter filter)
{
    if (good == nullptr || rows.Market == nullptr)
        return 0;
    const int type = ClientMarketGetTransactionType(rows.Market, good->ID);
    if (type != TRANSACTION_BUY_AND_SELL && type != TRANSACTION_DEMAND_ONLY)
        return 0;

    const float price = ClientMarketGetPrice(rows.Market, good->ID);
    if (filter == NN_FILTER_COMMODITY)
        return (int)price;

    const int adjusted = (int)((double)price * item.Health);
    if (good->Combinable)
        return adjusted;
    if (type == TRANSACTION_BUY_AND_SELL && m_SavedLoadout.FindEquipmentItem(item.ID) != nullptr)
        return UsedItemPrice(price, item.Health, rows.ShipTrade);
    if (IsShipDealer())
    {
        const CNNInventory* const partner = static_cast<CNNDealer*>(this)->Inventory;
        if (partner != nullptr && partner->m_SavedLoadout.FindEquipmentItem(item.ID) != nullptr)
            return UsedItemPrice(price, item.Health, rows.ShipTrade);
    }
    return adjusted;
}

void CNNInventory::AddHardpointRows(ItemListState& rows)
{
    const EquipDescList* const list = &m_Ship.Loadout;
    const int hardpointCount = m_Ship.ShipView->GetHardpointListCount();
    for (int index = 0; index < hardpointCount; ++index)
    {
        const ShipViewHPEntry* const entry = m_Ship.ShipView->GetHardpointListEntry(index);
        if (entry == nullptr)
            continue;

        ItemRow row;
        row.Filter = NNFilterOfHardpoint(entry->Filter);
        row.Count = 1;
        row.EmptyIDs = entry->IDs;

        const EquipDesc* const item = FindItemOnHardpoint(*list, entry->Name.c_str());
        const CGoodInfo* good = nullptr;
        if (item != nullptr)
        {
            row.ArchID = item->ArchID;
            row.Health = (int)(item->Health * 100.0);
            row.Equipped = true;
            row.Mission = item->Mission;
            good = GoodList::FindByArchetype(row.ArchID);
            // Without a good the inventory could not list the item once it is unmounted.
            row.ShowToggle = good != nullptr;

            if ((row.Filter == m_Mode || rows.AllFilters) && rows.Count == m_HoverIndex && rows.Hovered == nullptr)
                rows.Hovered = item;

            row.Price = ItemSalePrice(rows, *item, good, row.Filter);
            if (m_FocusEquipID != SUBOBJ_ID_NONE && item->ID == m_FocusEquipID)
                rows.FocusIndex = rows.Count;
        }

        const bool selected = FillItemRow(&rows.Count, row);
        if (rows.Selected != nullptr || !selected)
            continue;

        rows.Selected = item;
        if (row.ArchID == NO_ARCHETYPE_ID)
        {
            rows.EmptySlot = true;
            rows.EmptySlotInfoIDs = entry->IDsInfo;
        }
    }
}

// Under the filters for weapons and equipment, mounted items have the rows of AddHardpointRows. The
// ship dealer lists every item with a good.
bool CNNInventory::HasLoadoutRow(const EquipDesc& item) const
{
    if (GoodList::FindByArchetype(item.ArchID) == nullptr)
        return false;
    if (IsShipDealer())
        return true;
    if (NNItemFilterMode(item.ArchID) != m_Mode)
        return false;
    // Items mounted on hardpoints are on the hardpoint rows, or their hardpoint is hidden.
    return !NNIsMountedOnHardpoint(item);
}

void CNNInventory::AddLoadoutRows(ItemListState& rows)
{
    const EquipDescList* const list = &m_Ship.Loadout;
    for (const EquipDesc& item : *list)
    {
        if (!HasLoadoutRow(item))
            continue;

        const CGoodInfo* const good = GoodList::FindByArchetype(item.ArchID);
        ItemRow row;
        row.ArchID = item.ArchID;
        row.Filter = NNItemFilterMode(item.ArchID);
        row.Count = item.Count;
        row.Price = ItemSalePrice(rows, item, good, row.Filter);
        row.Health = (int)(item.Health * 100.0);
        row.Mission = item.Mission;
        const bool needsHardpoint = NNItemNeedsHardpoint(item.ArchID);
        if ((row.Filter != NN_FILTER_AMMO && row.Filter != NN_FILTER_COMMODITY) || needsHardpoint)
        {
            row.ShowToggle = true;
            row.Equipped = item.Equipped;
        }

        if (rows.AllFilters)
            row.Filter = NN_FILTER_ALL;

        if (m_FocusEquipID != SUBOBJ_ID_NONE && item.ID == m_FocusEquipID)
            rows.FocusIndex = rows.Count;

        if (!row.Equipped && !m_DealerMode && needsHardpoint)
        {
            row.Usable = m_Ship.ShipView->FindHardpointForGood(good->ID, true) != nullptr;
        }
        else if (m_Mode == NN_FILTER_AMMO)
        {
            row.Usable = NNListHasLauncherFor(list, item.ArchID);
        }

        if (rows.Count == m_HoverIndex && rows.Hovered == nullptr)
            rows.Hovered = &item;

        const bool selected = FillItemRow(&rows.Count, row);
        if (rows.Selected == nullptr && selected)
            rows.Selected = &item;
    }
}

// One row with the count 0 for each kind of ammo that a launcher needs and that is missing.
void CNNInventory::AddMissingAmmoRows(ItemListState& rows)
{
    const EquipDescList* const list = &m_Ship.Loadout;
    for (const EquipDesc& item : *list)
    {
        GameArchetypeID ammoID = NO_ARCHETYPE_ID;
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item.ArchID);
        if (arch != nullptr)
        {
            const int classValue = (int)arch->GetClassType();
            if (classValue == Archetype::A_CLASS_GUN || classValue == Archetype::A_CLASS_MINE_DROPPER ||
                classValue == Archetype::A_CLASS_COUNTER_MEASURE_DROPPER)
            {
                const IDString& projectile = static_cast<Archetype::CLauncherArchetype*>(arch)->ProjectileArchetype;
                if (!projectile.IsEmpty())
                    ammoID = (GameArchetypeID)projectile.ID;
            }
        }
        if (ammoID == NO_ARCHETYPE_ID)
            continue;

        if (list->FindMatchingCargo(ammoID, 0, 1.0f) != nullptr)
            continue;

        if (std::find(rows.ListedAmmo.begin(), rows.ListedAmmo.end(), ammoID) != rows.ListedAmmo.end())
            continue;

        // Under the mouse this row adds nothing to the cargo bar.
        ItemRow row;
        row.ArchID = ammoID;
        row.Filter = NN_FILTER_AMMO;
        row.Health = FULL_HEALTH_PERCENT;
        row.Usable = false;
        row.AlwaysShowCount = true;
        const bool selected = FillItemRow(&rows.Count, row);

        rows.ListedAmmo.push_back(ammoID);

        if (rows.Selected == nullptr && selected)
        {
            m_EmptyAmmoStandIn.SetArchID(ammoID);
            rows.Selected = &m_EmptyAmmoStandIn;
        }
    }
}

void CNNInventory::UpdateSelectionControls(const ItemListState& rows)
{
    m_HoveredCargoVolume = 0;
    if (rows.Hovered != nullptr)
    {
        m_HoveredCargoVolume = (int)rows.Hovered->GetCargoSpaceOccupied();
        if (NNItemNeedsHardpoint(rows.Hovered->ArchID) && (m_DealerMode || rows.Hovered->Equipped))
            m_HoveredCargoVolume = 0;
    }

    UpdateRowVisibility(rows.Count);

    if (m_JettisonButton != nullptr)
    {
        bool mission = false;
        bool lootable = false;
        bool equipped = false;
        if (rows.Selected != nullptr)
        {
            mission = rows.Selected->Mission;
            equipped = rows.Selected->Equipped;
            const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(rows.Selected->ArchID);
            if (arch != nullptr)
                lootable = arch->Lootable;
        }
        m_JettisonButton->SetEnabled(m_SelectedIndex != NO_ROW && !equipped &&
                                     m_JettisonCooldown <= 0.0f && !mission && lootable &&
                                     rows.Selected != &m_EmptyAmmoStandIn);
    }
}

void CNNInventory::CloseScrollGap(int rowCount)
{
    if (m_FirstRow == 0 ||
        (unsigned)(m_FirstRow + NN_INVENTORY_ROWS) <= (unsigned)rowCount)
        return;

    if ((unsigned)rowCount > NN_INVENTORY_ROWS)
        m_FirstRow = rowCount - NN_INVENTORY_ROWS;
    else
        m_FirstRow = 0;
    if (m_InventoryScroll != nullptr)
        m_InventoryScroll->SetScrollValue(m_FirstRow);
}

void CNNInventory::AdjustItemScroll(int rowCount, int focusIndex)
{
    m_SelectedIndex = focusIndex;
    // The trade routes button and the ship view have already asked for the item of the old row.
    m_SelectedItem = nullptr;
    if (m_InventoryScroll != nullptr)
        m_InventoryScroll->SetScrollRange(0, rowCount - 1);

    if (focusIndex != NO_ROW)
    {
        if ((unsigned)focusIndex > (unsigned)(m_FirstRow + (NN_INVENTORY_ROWS - 1)))
            m_FirstRow = focusIndex - (NN_INVENTORY_ROWS - 1);
        if ((unsigned)m_FirstRow > (unsigned)focusIndex)
            m_FirstRow = focusIndex;
        if (m_InventoryScroll != nullptr)
            m_InventoryScroll->SetScrollValue(m_FirstRow);
    }

    CloseScrollGap(rowCount);

    m_LastRowCount = rowCount;
}

void CNNInventory::UpdateSelectionInfo(const ItemListState& rows, bool rebuilt)
{
    if (m_SelectedIndex != NO_ROW || (Dealer != nullptr && Dealer->m_SelectedIndex != NO_ROW))
    {
        m_ShowShipInfoCard = false;
        if (Dealer != nullptr)
            Dealer->m_ShowShipInfoCard = false;
        if (m_DealerMode)
            static_cast<CNNDealer*>(this)->Inventory->m_ShowShipInfoCard = false;
    }
    if (!m_DealerMode && Dealer == nullptr && m_SelectedIndex == NO_ROW)
        m_ShowShipInfoCard = true;

    if (rebuilt)
        return;

    if (m_ShowShipInfoCard)
    {
        ShowInfoCard(m_Ship.ShipArchID, 0);
    }
    else if (!rows.AllFilters && m_SelectedIndex != NO_ROW)
    {
        if (rows.EmptySlot)
            ShowInfoCard(NO_ARCHETYPE_ID, (unsigned)rows.EmptySlotInfoIDs);
        else if (rows.Selected != nullptr)
            ShowInfoCard(rows.Selected->ArchID, 0);
        else
            ShowInfoCard(NO_ARCHETYPE_ID, 0);
    }
    else if (m_SelectedIndex == NO_ROW && Dealer != nullptr && Dealer->m_SelectedIndex == NO_ROW)
    {
        if (Dealer->TradeMode == TRADE_MODE_SHIP)
            ShowInfoCard(NO_ARCHETYPE_ID, IDS_SHIP_DEALER_TRANSFER_HELP);
        else
            ClearInfoCard();
    }
}

namespace
{
    // The reverse of NNFilterOfHardpoint. False for the page of the commodities.
    bool HardpointFilterOfPage(NNItemFilter page, HardpointFilter& outFilter)
    {
        for (const HardpointFilter filter : {HARDPOINT_FILTER_WEAPONS, HARDPOINT_FILTER_EQUIPMENT,
                                             HARDPOINT_FILTER_AMMO, HARDPOINT_FILTER_INTERNAL})
        {
            if (NNFilterOfHardpoint(filter) != page)
                continue;
            outFilter = filter;
            return true;
        }
        return false;
    }
} // namespace

void CNNInventory::UpdateShipView()
{
    if (m_ShipViewToggle == nullptr)
        return;
    m_ShowShipView = m_ShipViewToggle->IsInSecondState();
    m_Ship.ShipView->SetShown(m_ShowShipView);
    m_ShipViewFrame->SetShown(m_ShowShipView);
    m_ShipViewName->SetShown(m_ShowShipView);
    m_ShipViewHull->SetShown(m_ShowShipView);
    if (!m_ShowShipView)
        return;

    const Archetype::CShipArchetype* const shipArch = Archetype::GetShip(m_Ship.ShipArchID);
    m_ShipViewName->SetTextIDs(shipArch != nullptr ? (unsigned)shipArch->IDsName : NO_TEXT);

    // The ship that a ship dealer offers is undamaged.
    const bool newShip =
        Dealer != nullptr && Dealer->TradeMode == TRADE_MODE_SHIP && !Dealer->IsPreviewingShip();
    const int hull = newShip ? FULL_HEALTH_PERCENT
                             : (int)(GetPlayerHealthScale() * (float)FULL_HEALTH_PERCENT);
    m_ShipViewHull->SetBarFill(FULL_HEALTH_PERCENT, hull);
    m_ShipViewHull->SetBarColour(CCargoBarControl::HealthColour(hull));

    MarkShipViewHardpoints();
}

// The hardpoints of the page, for the item that a click on one of them would mount.
void CNNInventory::MarkShipViewHardpoints()
{
    GameArchetypeID mountArchID = NO_ARCHETYPE_ID;
    const char* hardpoint = nullptr;
    const EquipDesc* const item = GetSelectedItem();
    if (item != nullptr)
    {
        if (NNIsMountedOnHardpoint(*item))
            hardpoint = item->Hardpoint.Value;
        mountArchID = item->ArchID;
    }
    else if (Dealer != nullptr && Dealer->TradeMode == TRADE_MODE_SHIP)
    {
        const EquipDesc* const offered = Dealer->GetSelectedItem();
        if (offered != nullptr)
            mountArchID = offered->ArchID;
    }
    else if (Dealer != nullptr && Dealer->TradeMode == TRADE_MODE_EQUIPMENT)
    {
        const TradeGoodID goodID = Dealer->GetSelectedMarketGood();
        if (goodID != NO_GOOD_ID)
        {
            mountArchID = Good2Arch(goodID);
            hardpoint = m_PendingMountHardpoint.Value;
        }
    }
    if (!IsPlayerDocked() || !NNItemNeedsHardpoint(mountArchID) || NNIsFixedEquipment(mountArchID))
        mountArchID = NO_ARCHETYPE_ID;

    HardpointFilter filter = HARDPOINT_FILTER_WEAPONS;
    const bool hasFilter = HardpointFilterOfPage(m_Mode, filter);
    m_Ship.ShipView->ShowHardpoints(hasFilter ? &filter : nullptr, mountArchID, hardpoint);
}

// Runs again when the number of rows has changed, because that can move the page, and when a new
// revision has moved the selected item to another row.
// Retail: 0x0047d2f0
void CNNInventory::RefreshItemList(bool resync)
{
    const NNTradeMode dealerTradeMode = (Dealer != nullptr) ? Dealer->TradeMode : TRADE_MODE_NONE;

    bool keepSelection = false;
    if (resync && GetPlayerShipArchetypeID() != NO_ARCHETYPE_ID)
    {
        keepSelection = KeepSelectionForResync();
        ResyncWithPlayerLoadout(dealerTradeMode);
    }

    if (m_PlayerCash != nullptr)
    {
        FormatGroupedNumber(m_TextScratch, (int)GetPlayerCredits(), IDS_CREDITS_DOLLAR);
        m_PlayerCash->SetText(m_TextScratch);
    }

    ItemListState rows;
    const UniverseBaseID baseID = GetClientLocationCurrentBase();
    if (baseID != NO_BASE_ID)
        rows.Market = GetClientLocationBaseMarket(baseID);

    // A ship dealer lists everything, and both of its windows show trade-in prices.
    rows.AllFilters = IsShipDealer();
    rows.ShipTrade = rows.AllFilters || dealerTradeMode == TRADE_MODE_SHIP;

    if (!m_DealerMode)
        AddHardpointRows(rows);
    AddLoadoutRows(rows);
    AddMissingAmmoRows(rows);
    UpdateShipView();
    UpdateSelectionControls(rows);

    const bool selectionMoved = keepSelection && rows.FocusIndex != m_SelectedIndex;
    const bool rebuild = rows.Count != m_LastRowCount || selectionMoved;
    if (rebuild)
    {
        // The jettison quantity belongs to an item that is gone.
        if (selectionMoved && rows.FocusIndex == NO_ROW)
            ShowQuantityControls(false);
        AdjustItemScroll(rows.Count, rows.FocusIndex);
        RefreshItemList(resync);
    }

    UpdateSelectionInfo(rows, rebuild);
    m_FocusEquipID = SUBOBJ_ID_NONE;
}

// Retail: 0x0047fb40
bool CNNInventory::HasEquippedOfClass(GameArchetypeID archID) const
{
    const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(archID);
    if (arch == nullptr)
        return false;
    const Archetype::AClassType aClassType = arch->GetClassType();
    for (const EquipDesc& item : m_Ship.Loadout)
    {
        const Archetype::CEquipmentArchetype* const itemArch = Archetype::GetEquipment(item.ArchID);
        if (itemArch == nullptr)
            continue;
        if (itemArch->GetClassType() == aClassType && item.Equipped)
            return true;
    }
    return false;
}

// Counts the rows in the order of RefreshItemList. An empty hardpoint is a row without an item.
// Retail: 0x0047e790
EquipDesc* CNNInventory::GetSelectedItem()
{
    if (m_SelectedIndex == NO_ROW)
    {
        m_SelectedItem = nullptr;
        return nullptr;
    }
    if (m_SelectedItem != nullptr)
        return m_SelectedItem;

    int counter = 0;
    if (!m_DealerMode)
    {
        const int count = m_Ship.ShipView->GetHardpointListCount();
        for (int index = 0; index < count; ++index)
        {
            const ShipViewHPEntry* const entry = m_Ship.ShipView->GetHardpointListEntry(index);
            if (entry == nullptr)
                continue;
            const NNItemFilter rowMode = NNFilterOfHardpoint(entry->Filter);
            if (rowMode != m_Mode)
                continue;
            if (counter == m_SelectedIndex)
            {
                m_SelectedItem = const_cast<EquipDesc*>(FindItemOnHardpoint(m_Ship.Loadout, entry->Name.c_str()));
                return m_SelectedItem;
            }
            ++counter;
        }
    }

    for (EquipDesc& item : m_Ship.Loadout)
    {
        if (!HasLoadoutRow(item))
            continue;
        if (counter == m_SelectedIndex)
        {
            m_SelectedItem = &item;
            return &item;
        }
        ++counter;
    }
    return m_SelectedItem;
}
