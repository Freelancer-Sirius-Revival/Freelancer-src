// The item list of the inventory window: its rows, the filters and the selection.
//
// Retail: freelancer.exe, class NN_Inventory.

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
    constexpr int SPECIAL_CLASSES_PER_RUN = 10;

    constexpr unsigned IDS_TIP_GOOD_BUY_PRICE = 0x417;       // "This is rated a good buy price on this base."
    constexpr unsigned IDS_TIP_BAD_BUY_PRICE = 0x418;        // "This is rated a bad buy price on this base."
    constexpr unsigned IDS_TIP_AVERAGE_BUY_PRICE = 0x419;    // "This is rated an average buy price on this base."
    constexpr unsigned IDS_TIP_GOOD_SELL_PRICE = 0x41a;      // "This is rated a good sell price on this base."
    constexpr unsigned IDS_TIP_BAD_SELL_PRICE = 0x41b;       // "This is rated a bad sell price on this base."
    constexpr unsigned IDS_TIP_AVERAGE_SELL_PRICE = 0x41c;   // "This is rated an average sell price on this base."

    // [Inventory] class_in_item_name: weapons and equipment show " (Class n)".
    bool s_ClassInItemName = true;
    // [Inventory] mount_toggle.
    bool s_MountToggle = true;

    const DecompExtended::Key ITEM_LIST_KEYS[] = {
        DecompExtended::Bool("Inventory", "class_in_item_name", &s_ClassInItemName, true,
                           DecompExtended::SIDE_CLIENT,
                           "Weapon and equipment rows of the inventory and dealer lists add "
                           "\" (Class n)\" to the item's name, n from its hardpoint type."),
        DecompExtended::Bool("Inventory", "mount_toggle", &s_MountToggle, true,
                           DecompExtended::SIDE_CLIENT,
                           "Rows of the inventory list have a toggle that mounts or unmounts the "
                           "item; false hides it."),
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

    char const* const NN_GOOD_DEAL_ICONS[DEAL_ICON_COUNT] = {
        "Interface\\NeuroNet\\Inventory\\INV_green_circle.3db",
        "Interface\\NeuroNet\\Inventory\\INV_red_circle.3db",
        "Interface\\NeuroNet\\Inventory\\INV_yellow_circle.3db",
        "Interface\\NeuroNet\\Inventory\\INV_green_square.3db",
        "Interface\\NeuroNet\\Inventory\\INV_red_square.3db",
        "Interface\\NeuroNet\\Inventory\\INV_yellow_square.3db",
    };

    // The class from 1 to 10 of a hardpoint type for guns, turrets and shields, 0 for the other
    // types.
    int NNHPTypeClassNumber(int hpType)
    {
        unsigned const index = (unsigned)(hpType - HP_TYPE_GUN_SPECIAL1);
        if (index > HP_TYPE_FREIGHTER_SHIELD_SPECIAL10 - HP_TYPE_GUN_SPECIAL1)
            return 0;
        if (hpType == HP_TYPE_TORPEDO_SPECIAL2 || hpType == HP_TYPE_TORPEDO_SPECIAL1)
            return 0;
        if (hpType <= HP_TYPE_TURRET_SPECIAL10)
            return (hpType - HP_TYPE_GUN_SPECIAL1) % SPECIAL_CLASSES_PER_RUN + 1;
        return (hpType - HP_TYPE_FIGHTER_SHIELD_SPECIAL1) % SPECIAL_CLASSES_PER_RUN + 1;
    }
} // namespace

void CNNInventory::SetItemName(unsigned row, GameArchetypeID archID, bool selected, bool transfer)
{
    CWinControl* const nameText = m_Rows[row].Name;
    if (nameText == nullptr)
        return;

    Archetype::CEquipmentArchetype const* const arch = archID != NO_ARCHETYPE_ID ? Archetype::GetEquipment(archID) : nullptr;
    if (archID == NO_ARCHETYPE_ID)
        nameText->SetTextIDs(IDS_INVENTORY_BLANK);
    else if (arch == nullptr)
        nameText->SetTextIDs(NO_TEXT);
    else
    {
        // A gun that fits several classes shows the highest one.
        int classNumber = 0;
        if (s_ClassInItemName && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
        {
            int hpType = (int)arch->GetHPType();
            if (arch->GetClassType() == Archetype::A_CLASS_GUN)
            {
                Archetype::CGunArchetype const* const gun = static_cast<Archetype::CGunArchetype const*>(arch);
                int const typeCount = gun->GetNumberOfHPTypes();
                for (int index = 0; index < typeCount; ++index)
                {
                    if ((int)gun->GetHPTypeByIndex(index) > hpType)
                        hpType = (int)gun->GetHPTypeByIndex(index);
                }
            }
            classNumber = NNHPTypeClassNumber(hpType);
        }
        if (classNumber != 0)
        {
            std::wstring const name = GetIDsText((unsigned)arch->IDsName) +
                                      GetIDsText(IDS_CLASS_OPEN) + std::to_wstring(classNumber) +
                                      GetIDsText(IDS_CLASS_CLOSE);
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
            m_TransferItemGoodDeal->ShowAndActivate();
            bool showDeal = true;
            if (m_DealerMode)
                showDeal = static_cast<CNNDealer*>(this)->TradeMode == TRADE_MODE_COMMODITY;
            else if (Dealer != nullptr)
                showDeal = Dealer->TradeMode == TRADE_MODE_COMMODITY;
            if (showDeal)
                m_TransferItemGoodDeal->ShowAndActivate();
            else
                m_TransferItemGoodDeal->HideAndDeactivate();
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

void CNNInventory::SetDealIcon(unsigned row, CGoodInfo const& good, GameArchetypeID archID, bool transfer)
{
    int iconIndex = DEAL_GOOD_SELL;
    unsigned ids = 0;
    UniverseBaseID const baseID = GetClientLocationCurrentBase();
    if (baseID != NO_BASE_ID)
    {
        ClientMarket const* const market = GetClientLocationBaseMarket(baseID);
        if (Dealer != nullptr)
        {
            // The price that the dealer pays.
            double const marketPrice = ClientMarketGetPrice(market, good.ID);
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
            double const marketPrice = ClientMarketGetPrice(market, Arch2Good(archID));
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

void CNNInventory::SetItemMesh(unsigned row, CGoodInfo const* good, bool selected, bool transfer)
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
        char const* const icon = good->ItemIcon.Value;
        mesh->SetMesh(icon, nullptr);
        if (transfer)
            m_TransferItemMesh->SetMesh(icon, nullptr);
        nameIDs = good->IDsName;
    }
    else
    {
        mesh->ClearMesh();
    }
    mesh->SetRenderFlags(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING);
    mesh->SetLit(selected);
    frame->SetLit(selected);
    frame->SetToolTipIDs(nameIDs);
}

// item.EmptyIDs replaces the number.
void CNNInventory::SetItemQuantity(unsigned row, ItemRow const& item, CGoodInfo const* good,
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
    if (m_Mode == NN_FILTER_CARGO_BAY)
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
void CNNInventory::SetItemMountToggle(unsigned row, ItemRow const& item, CGoodInfo const* good)
{
    CWinControl* const mountToggle = m_Rows[row].MountToggle;
    if (mountToggle == nullptr)
        return;

    bool const consumable = item.ArchID == NANOBOT_ARCH_ID || item.ArchID == SHIELD_BATTERY_ARCH_ID;
    bool toggle = item.ShowToggle && s_MountToggle && !consumable;
    if (toggle && !item.Equipped && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
    {
        toggle = good != nullptr
                 && m_Ship.ShipView->FindHardpointForGood(good->ID, false) != nullptr;
    }
    mountToggle->SetVisible(toggle);
    if (toggle)
        mountToggle->SetSecondState(item.Equipped);
}

// An item that the player cannot use is darker.
void CNNInventory::GreyItemRow(unsigned row, ItemRow const& item, bool selected)
{
    ItemRowControls const& controls = m_Rows[row];
    if (controls.IconFrame == nullptr || controls.Box == nullptr || controls.Name == nullptr ||
        controls.Price == nullptr || controls.Quantity == nullptr)
        return;

    bool grey = !item.Usable && !selected;
    ColorRGBA8 const dark = {0x80, 0x80, 0x80, 0xff};
    controls.IconFrame->SetColourOverride(dark, grey);
    controls.Box->SetColourOverride(dark, grey);
    ColorRGBA8 const light = {0xc0, 0xc0, 0xc0, 0xff};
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
bool CNNInventory::FillItemRow(int* counter, ItemRow const& item)
{
    GameArchetypeID const archID = item.ArchID;
    if (archID == NO_ARCHETYPE_ID && item.EmptyIDs == 0)
        return false;

    if (item.Filter != m_Mode && item.Filter != NN_FILTER_ALL)
        return false;

    bool const selected = *counter == m_SelectedIndex;
    bool const transfer = selected && archID != NO_ARCHETYPE_ID && (m_DealerMode || Dealer != nullptr) &&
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

    CGoodInfo const* good = nullptr;
    if (archID != NO_ARCHETYPE_ID)
        good = GoodList::FindByArchetype(archID);
    if (good == nullptr && item.EmptyIDs == 0)
        return false;

    unsigned const row = (unsigned)(*counter - m_FirstRow);
    if (row < NN_INVENTORY_ROWS)
    {
        ItemRowControls const& controls = m_Rows[row];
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
            ColorRGBA8 const colour = CCargoBarControl::HealthColour(item.Health);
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
    bool const previewsShip = m_DealerMode && static_cast<CNNDealer*>(this)->IsPreviewingShip();

    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        ItemRowControls const& controls = m_Rows[row];
        bool const visible = (unsigned)(m_FirstRow + row) < (unsigned)count && !previewsShip;

        bool const priceVisible = visible && ShowsPrices();

        if (controls.Name != nullptr)
            controls.Name->SetVisible(visible);
        if (controls.Price != nullptr)
            controls.Price->SetVisible(priceVisible);
        if (controls.Quantity != nullptr && !visible)
            controls.Quantity->Hide();
        if (controls.DealIcon != nullptr)
            controls.DealIcon->SetVisible(priceVisible);
        if (controls.Health != nullptr)
            controls.Health->SetVisible(visible);
        if (controls.MissionText != nullptr)
            controls.MissionText->SetVisible(visible);

        if (controls.MountToggle != nullptr)
        {
            if (!visible || m_Mode == NN_FILTER_COMMODITY || m_Mode == NN_FILTER_AMMO)
                controls.MountToggle->Hide();
            if (m_DealerMode)
            {
                if (!IsShipDealer())
                    controls.MountToggle->Disable();
            }
            else if (!IsPlayerDocked())
            {
                controls.MountToggle->Disable();
            }
        }

        if (controls.Box == nullptr || controls.IconFrame == nullptr || controls.Icon == nullptr)
            continue;

        controls.IconFrame->Show();
        controls.Icon->SetVisible(visible);
        controls.Box->Show();
        controls.Box->SetEnabled(visible);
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
    EquipDesc const* const selected = GetSelectedItem();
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
    // The info card of an empty hardpoint, by ShipViewHPEntry::ClassValue.
    unsigned const NN_HP_CLASS_INFO_IDS[10] = {
        IDS_HARDPOINT_GUN_MISSILE, IDS_HARDPOINT_TORPEDO, IDS_HARDPOINT_CRUISE_DISRUPTOR,
        IDS_HARDPOINT_MINE, IDS_HARDPOINT_TURRET, IDS_HARDPOINT_COUNTERMEASURE,
        IDS_HARDPOINT_FIGHTER_SHIELD, IDS_HARDPOINT_HEAVY_FIGHTER_SHIELD,
        IDS_HARDPOINT_FREIGHTER_SHIELD, IDS_HARDPOINT_THRUSTER};

    // The price that the trade pays for used equipment; the two dealers round it differently. Not
    // in Freelancer 1.1: there the list can show one credit more or less than is paid.
    int UsedItemPrice(float marketPrice, float health, bool shipTrade)
    {
        if (shipTrade)
        {
            int const unit = (int)((double)marketPrice * Resale::g_UsedEquipmentFraction +
                                   USED_PRICE_ROUNDING);
            return (int)((double)health * unit);
        }
        double const unit =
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

    EquipDesc const* const selected = GetSelectedItem();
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
            TradeGoodID const goodID = partner->GetSelectedMarketGood();
            if (goodID != NO_GOOD_ID && partner->Inventory->m_Ship.ShipView != nullptr &&
                (partner->m_Mode == NN_FILTER_WEAPONS || partner->m_Mode == NN_FILTER_EQUIPMENT))
            {
                char const* const hardpoint =
                    partner->Inventory->m_Ship.ShipView->FindHardpointForGood(goodID, false);
                if (hardpoint != nullptr)
                    partner->Inventory->m_PendingMountHardpoint.Value = StringAlloc(hardpoint, false);
            }
        }

        // After a purchase the selection is dropped when no hardpoint for the good is left.
        if (m_CheckHardpointAfterBuy)
        {
            TradeGoodID const pendingGood = m_PendingBuyGoodID;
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
        Archetype::CShipArchetype const* const shipArch = Archetype::GetShip(m_Ship.ShipArchID);
        if (shipArch != nullptr && m_Ship.ShipView != nullptr)
        {
            m_Ship.ShipView->LoadEquipment(nullptr);
            m_Ship.ShipView->SetInstance(-1, true);
            m_Ship.ShipView->LoadShip(&shipArch->Nickname, true, true);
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

// One pass of RefreshItemList. The items belong to the loadout.
struct CNNInventory::ItemListState
{
    ClientMarket* Market = nullptr;
    bool AllFilters = false;
    bool ShipTrade = false;
    int Count = 0;
    int FocusIndex = NO_ROW;
    int EmptySlotClass = NO_EMPTY_SLOT_CLASS;
    EquipDesc const* Selected = nullptr;
    CGoodInfo const* SelectedGood = nullptr;
    EquipDesc const* Hovered = nullptr;
    std::vector<GameArchetypeID> ListedAmmo;
};

// Used equipment keeps its price when it moves to the new ship.
int CNNInventory::ItemSalePrice(ItemListState const& rows, EquipDesc const& item, CGoodInfo const* good,
                                NNItemFilter filter)
{
    if (good == nullptr || rows.Market == nullptr)
        return 0;
    int const type = ClientMarketGetTransactionType(rows.Market, good->ID);
    if (type != TRANSACTION_BUY_AND_SELL && type != TRANSACTION_DEMAND_ONLY)
        return 0;

    float const price = ClientMarketGetPrice(rows.Market, good->ID);
    if (filter == NN_FILTER_COMMODITY)
        return (int)price;

    int const adjusted = (int)((double)price * item.Health);
    if (good->Combinable)
        return adjusted;
    if (type == TRANSACTION_BUY_AND_SELL && m_SavedLoadout.FindEquipmentItem(item.ID) != nullptr)
        return UsedItemPrice(price, item.Health, rows.ShipTrade);
    if (IsShipDealer())
    {
        CNNInventory const* const partner = static_cast<CNNDealer*>(this)->Inventory;
        if (partner != nullptr && partner->m_SavedLoadout.FindEquipmentItem(item.ID) != nullptr)
            return UsedItemPrice(price, item.Health, rows.ShipTrade);
    }
    return adjusted;
}

void CNNInventory::AddHardpointRows(ItemListState& rows)
{
    EquipDescList const* const list = &m_Ship.Loadout;
    int const hardpointCount = m_Ship.ShipView->GetHardpointListCount();
    for (int index = 0; index < hardpointCount; ++index)
    {
        ShipViewHPEntry const* const entry = m_Ship.ShipView->GetHardpointListEntry(index);
        if (entry == nullptr)
            continue;

        ItemRow row;
        row.Filter = (entry->Group == SHIP_VIEW_HP_EQUIPMENT) ? NN_FILTER_EQUIPMENT : NN_FILTER_WEAPONS;
        row.Count = 1;
        row.EmptyIDs = entry->IDs;

        CacheString hardpoint;
        hardpoint.Value = StringAlloc(entry->Name.c_str(), false);
        EquipDesc const* const item = list->FindEquipmentItem(hardpoint);
        CGoodInfo const* good = nullptr;
        if (item != nullptr)
        {
            row.ArchID = item->ArchID;
            row.Health = (int)(item->Health * 100.0);
            row.ShowToggle = true;
            row.Equipped = true;
            row.Mission = item->Mission;
            good = GoodList::FindByArchetype(row.ArchID);

            if ((row.Filter == m_Mode || rows.AllFilters) && rows.Count == m_HoverIndex && rows.Hovered == nullptr)
                rows.Hovered = item;

            row.Price = ItemSalePrice(rows, *item, good, row.Filter);
            if (m_FocusEquipID != SUBOBJ_ID_NONE && item->ID == m_FocusEquipID)
                rows.FocusIndex = rows.Count;
        }

        bool const selected = FillItemRow(&rows.Count, row);
        if (rows.Selected != nullptr || !selected)
            continue;

        rows.Selected = item;
        rows.SelectedGood = good;
        if (row.ArchID == NO_ARCHETYPE_ID)
            rows.EmptySlotClass = entry->ClassValue;
    }
}

void CNNInventory::AddLoadoutRows(ItemListState& rows)
{
    EquipDescList const* const list = &m_Ship.Loadout;
    for (EquipDesc const& item : *list)
    {
        CGoodInfo const* const good = GoodList::FindByArchetype(item.ArchID);
        ItemRow row;
        row.ArchID = item.ArchID;
        row.Filter = NNItemFilterMode(item.ArchID);
        row.Count = item.Count;
        row.Price = ItemSalePrice(rows, item, good, row.Filter);
        row.Health = (int)(item.Health * 100.0);
        row.Mission = item.Mission;
        if (good != nullptr && row.Filter != NN_FILTER_AMMO && row.Filter != NN_FILTER_COMMODITY)
        {
            row.ShowToggle = true;
            row.Equipped = item.Equipped;
        }

        if (rows.AllFilters)
            row.Filter = NN_FILTER_ALL;

        if ((row.Filter == NN_FILTER_WEAPONS || row.Filter == NN_FILTER_EQUIPMENT) && row.Equipped)
            continue;

        if (m_FocusEquipID != SUBOBJ_ID_NONE && item.ID == m_FocusEquipID)
            rows.FocusIndex = rows.Count;

        if (!row.Equipped && !m_DealerMode && good != nullptr &&
            (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
        {
            row.Usable = m_Ship.ShipView->FindHardpointForGood(good->ID, true) != nullptr;
        }
        else if (m_Mode == NN_FILTER_AMMO)
        {
            row.Usable = NNListHasLauncherFor(list, item.ArchID);
        }

        if ((row.Filter == m_Mode || rows.AllFilters) && rows.Count == m_HoverIndex && rows.Hovered == nullptr)
            rows.Hovered = &item;

        bool const selected = FillItemRow(&rows.Count, row);
        if (rows.Selected == nullptr && selected)
        {
            rows.Selected = &item;
            rows.SelectedGood = good;
        }
    }
}

// One row with the count 0 for each kind of ammo that a launcher needs and that is missing.
void CNNInventory::AddMissingAmmoRows(ItemListState& rows)
{
    EquipDescList const* const list = &m_Ship.Loadout;
    for (EquipDesc const& item : *list)
    {
        GameArchetypeID ammoID = NO_ARCHETYPE_ID;
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item.ArchID);
        if (arch != nullptr)
        {
            int const classValue = (int)arch->GetClassType();
            if (classValue == Archetype::A_CLASS_GUN || classValue == Archetype::A_CLASS_MINE_DROPPER ||
                classValue == Archetype::A_CLASS_COUNTER_MEASURE_DROPPER)
            {
                IDString const& projectile = static_cast<Archetype::CLauncherArchetype*>(arch)->ProjectileArchetype;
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
        if ((m_Mode == NN_FILTER_AMMO || rows.AllFilters) && rows.Count == m_HoverIndex && rows.Hovered == nullptr)
            rows.Hovered = &item;

        ItemRow row;
        row.ArchID = ammoID;
        row.Filter = NN_FILTER_AMMO;
        row.Health = FULL_HEALTH_PERCENT;
        row.Usable = false;
        row.AlwaysShowCount = true;
        bool const selected = FillItemRow(&rows.Count, row);

        rows.ListedAmmo.push_back(ammoID);

        if (rows.Selected == nullptr && selected)
        {
            m_EmptyAmmoStandIn.SetArchID(ammoID);
            rows.Selected = &m_EmptyAmmoStandIn;
            rows.SelectedGood = GoodList::FindByArchetype(ammoID);
        }
    }
}

void CNNInventory::UpdateSelectionControls(ItemListState const& rows)
{
    m_HoveredCargoVolume = 0;
    if (rows.Hovered != nullptr)
    {
        m_HoveredCargoVolume = (int)rows.Hovered->GetCargoSpaceOccupied();
        if ((m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT) && (m_DealerMode || rows.Hovered->Equipped))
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
            Archetype::CEquipmentArchetype const* const arch = Archetype::GetEquipment(rows.Selected->ArchID);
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

void CNNInventory::UpdateSelectionInfo(ItemListState const& rows, bool rebuilt)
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
        if (rows.EmptySlotClass != NO_EMPTY_SLOT_CLASS)
            ShowInfoCard(NO_ARCHETYPE_ID, NN_HP_CLASS_INFO_IDS[rows.EmptySlotClass]);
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

// Runs again when the number of rows has changed, because that can move the page, and when a new
// revision has moved the selected item to another row.
// Retail: 0x0047d2f0
void CNNInventory::RefreshItemList(bool resync)
{
    NNTradeMode const dealerTradeMode = (Dealer != nullptr) ? Dealer->TradeMode : TRADE_MODE_NONE;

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
    UniverseBaseID const baseID = GetClientLocationCurrentBase();
    if (baseID != NO_BASE_ID)
        rows.Market = GetClientLocationBaseMarket(baseID);

    // A ship dealer lists everything, and both of its windows show trade-in prices.
    rows.AllFilters = IsShipDealer();
    rows.ShipTrade = rows.AllFilters || dealerTradeMode == TRADE_MODE_SHIP;

    if (!m_DealerMode)
        AddHardpointRows(rows);
    AddLoadoutRows(rows);
    AddMissingAmmoRows(rows);
    UpdateSelectionControls(rows);

    bool const selectionMoved = keepSelection && rows.FocusIndex != m_SelectedIndex;
    bool const rebuild = rows.Count != m_LastRowCount || selectionMoved;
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
    Archetype::CEquipmentArchetype const* const arch = Archetype::GetEquipment(archID);
    if (arch == nullptr)
        return false;
    Archetype::AClassType const aClassType = arch->GetClassType();
    for (EquipDesc const& item : m_Ship.Loadout)
    {
        Archetype::CEquipmentArchetype const* const itemArch = Archetype::GetEquipment(item.ArchID);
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

    bool const allModes = IsShipDealer();

    int counter = 0;
    if (!m_DealerMode)
    {
        int const count = m_Ship.ShipView->GetHardpointListCount();
        for (int index = 0; index < count; ++index)
        {
            ShipViewHPEntry const* const entry = m_Ship.ShipView->GetHardpointListEntry(index);
            if (entry == nullptr)
                continue;
            NNItemFilter const rowMode =
                (entry->Group == SHIP_VIEW_HP_EQUIPMENT) ? NN_FILTER_EQUIPMENT : NN_FILTER_WEAPONS;
            if (!allModes && rowMode != m_Mode)
                continue;
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(entry->Name.c_str(), false);
            EquipDesc* const found = m_Ship.Loadout.FindEquipmentItem(hardpoint);
            if (allModes || rowMode == m_Mode)
            {
                if (counter == m_SelectedIndex)
                {
                    m_SelectedItem = found;
                    return found;
                }
            }
            ++counter;
        }
    }

    // Mounted weapons and equipment have been counted with the hardpoints.
    for (EquipDesc& item : m_Ship.Loadout)
    {
        NNItemFilter const filter = NNItemFilterMode(item.ArchID);
        if (filter == NN_FILTER_NONE)
            continue;
        if (!allModes && filter != m_Mode)
            continue;
        if (item.Equipped && (m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT))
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
