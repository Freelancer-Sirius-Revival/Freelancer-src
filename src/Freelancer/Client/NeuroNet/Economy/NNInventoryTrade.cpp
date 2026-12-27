// Buying and selling between the inventory window and the dealer.
//
// Retail: freelancer.exe, class NN_Inventory.

#include "NNInventoryInternal.h"

#include "BaseMarket.h"
#include "NNCommodityByBase.h"
#include "Core/Player.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/WeaponGroups.h"
#include "Network/LoginMgr.h"              // g_Server
#include "GameFlow/LocationController.h"
#include "GameFlow/NavBar.h"
#include "NNDealer.h"
#include "NeuroNet/NNMainButton.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"              // NNMainButtonSetPanelOrigin, NNMainButtonClosePanel
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Common/DecompExtended.h"
#include "Common/ResaleFractions.h"
#include "Decomp/TextBuffer.h"

#include "EngBase/EngBase.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/Constants.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Server/Pub.h"
#include "Common/INIReader.h"

#include <algorithm>
#include <vector>

namespace
{
    // Items without a price move to the new ship first.
    constexpr float UNPRICED_TRANSFER_PRICE = 100000000.0f;

    // [EquipmentDealer] mount_internal_on_buy: a bought internal item is mounted when none of its
    // class is.
    bool s_MountInternalOnBuy = true;

    const DecompExtended::Key TRADE_KEYS[] = {
        DecompExtended::Bool("EquipmentDealer", "mount_internal_on_buy", &s_MountInternalOnBuy,
                           true, DecompExtended::SIDE_CLIENT,
                           "Single cargo bay item that needs no hardpoint is mounted when bought "
                           "if no item of its class is mounted. Nanobots and shield batteries "
                           "are excluded. false: it goes into the cargo hold."),
    };

    DecompExtended::Registration s_TradeKeysRegistration(TRADE_KEYS);

    const VoiceLineID NN_VOICE_LOADED_INTO_CARGO_HOLD_ID = (VoiceLineID)CreateID("loaded_into_cargo_hold");

    struct TransferRecord
    {
        unsigned short ID;
        float Price;
    };
} // namespace

// Moves desc to the ship of this window: onto a free hardpoint, else into the hold. Of a stack that
// does not fit, as much moves as the hold takes.
void CNNInventory::MoveDealerItem(EquipDesc* desc, const Archetype::CShipArchetype& shipArch)
{
    CacheString hardpoint;
    hardpoint.Value = StringAlloc(m_Ship.ShipView->FindHardpointForEquipDesc(desc, false), false);
    if (hardpoint.Value[0] == '\0')
        hardpoint.Value = EquipDesc::CARGO_BAY_HP_NAME.Value;

    // A negative limit is no limit.
    int mount = desc->Count;
    int limit = 0;
    bool limited = false;
    if (desc->ArchID == NANOBOT_ARCH_ID)
    {
        limit = shipArch.NanobotLimit;
        limited = true;
    }
    else if (desc->ArchID == SHIELD_BATTERY_ARCH_ID)
    {
        limit = shipArch.ShieldBatteryLimit;
        limited = true;
    }
    if (limited && mount > limit && limit >= 0)
        mount = limit;

    if (m_Ship.MountItem(desc, &hardpoint, mount, false))
    {
        Dealer->m_Ship.RemoveItem(desc, mount);
        return;
    }

    if (desc->Count <= 1)
        return;
    float capacity = 0.0f;
    float used = 0.0f;
    m_Ship.GetCargoCapacityAndUsed(&capacity, &used);
    const float free = capacity - used;
    if (desc->ArchID == NO_ARCHETYPE_ID)
        return;
    const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc->ArchID);
    if (arch == nullptr)
        return;
    if (arch->Volume <= 0.0f)
        return;
    int fit = (int)((double)free / arch->Volume);
    if (fit > mount)
        fit = mount;
    if (fit <= 0)
        return;
    if (m_Ship.MountItem(desc, &hardpoint, fit, false))
        Dealer->m_Ship.RemoveItem(desc, fit);
}

// Expensive items get their place on the new ship first.
// Retail: 0x0047af30
void CNNInventory::TransferEquipmentFromDealer()
{
    if (Dealer == nullptr)
        return;
    const Archetype::CShipArchetype* const shipArch = Archetype::GetShip(m_Ship.ShipArchID);
    if (shipArch == nullptr)
        return;

    Dealer->m_Ship.LoadShip(&GetPlayerEquipDescList(), false);

    EquipDescList& source = Dealer->m_Ship.Loadout;
    const int count = (int)source.Count();
    std::vector<TransferRecord> records((size_t)(count < 0 ? 0 : count));
    const ClientMarket* market = nullptr;
    const UniverseBaseID baseID = GetClientLocationCurrentBase();
    if (baseID != NO_BASE_ID)
        market = GetClientLocationBaseMarket(baseID);

    // An ID of 0 leaves the item on the old ship, such as fixed equipment.
    std::list<EquipDesc>::const_iterator sourceIt = source.begin();
    for (int index = 0; index < count; ++index, ++sourceIt)
    {
        TransferRecord& record = records[(size_t)index];
        record.ID = sourceIt->ID;
        if (market == nullptr)
        {
            record.Price = UNPRICED_TRANSFER_PRICE;
            continue;
        }
        const TradeGoodID goodID = Arch2Good(sourceIt->ArchID);
        const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(sourceIt->ArchID);
        if (goodID == NO_GOOD_ID || arch == nullptr
            || DealerClassStaysOnOldShip((int)arch->GetClassType()) || NNIsFixedEquipment(sourceIt->ArchID))
        {
            record.ID = 0;
            record.Price = 0.0f;
            continue;
        }
        const float price = ClientMarketGetPrice(market, goodID);
        record.Price = price == 0.0f ? UNPRICED_TRANSFER_PRICE : price;
    }

    std::stable_sort(records.begin(), records.end(),
                     [](const TransferRecord& a, const TransferRecord& b) { return a.Price > b.Price; });

    for (int index = 0; index < count; ++index)
    {
        const unsigned short id = records[(size_t)index].ID;
        if (id == 0)
            continue;
        EquipDesc* const desc = source.FindEquipmentItem(id);
        if (desc != nullptr)
            MoveDealerItem(desc, *shipArch);
    }

    CNNDealer* const partner = Dealer;
    partner->m_SelectedItem = nullptr;
    ClearSelection();
    partner->ClearSelection();
}

// Retail: 0x0047e920
void CNNInventory::TakeDealerSelection()
{
    if (Dealer == nullptr)
        return;
    EquipDesc* const item = Dealer->GetSelectedItem();
    if (item == nullptr)
        return;
    const int count = Dealer->Quantity;
    if (count == 0)
        return;

    item->MakeInternal();
    item->SetEquipped(false);
    const char* hardpoint = m_Ship.ShipView->FindHardpointForEquipDesc(item, false);
    if (hardpoint == nullptr)
        hardpoint = EquipDesc::CARGO_BAY_HP_NAME.Value;
    CacheString hardpointName;
    hardpointName.Value = StringAlloc(hardpoint, false);

    if (m_Ship.MountItem(item, &hardpointName, count, true))
        Dealer->m_Ship.RemoveItem(item, count);

    m_SelectedItem = nullptr;
    Dealer->m_SelectedItem = nullptr;
}

// Sends the bought items to the server: the equipment dealer mounts them where possible, the others
// put them into the hold. False when the item went onto a hardpoint and takes no room in the hold.
bool CNNInventory::AddPurchase(GameArchetypeID archID, int count)
{
    if (Dealer->TradeMode != TRADE_MODE_EQUIPMENT)
    {
        ReqAddPlayerCargo(archID, count, 1.0f);
        return true;
    }

    if (m_PendingMountHardpoint.Value[0] != '\0')
    {
        ReqAddPlayerItemOnHardpoint(archID, &m_PendingMountHardpoint, 1.0f);
        JoinFirstWeaponGroup(archID, m_PendingMountHardpoint.Value);
        NNVoiceEnqueue(NN_VOICE_MOUNTED_ID, false);
        InventoryShipModel::PlayMountSound(archID);
        return false;
    }

    if (s_MountInternalOnBuy && NNItemFilterMode(archID) == NN_FILTER_INTERNAL && count == 1 &&
        !NNItemNeedsHardpoint(archID) && archID != NANOBOT_ARCH_ID && archID != SHIELD_BATTERY_ARCH_ID &&
        !HasEquippedOfClass(archID))
    {
        ReqAddPlayerMountedCargo(archID, 1.0f);
        NNVoiceEnqueue(NN_VOICE_MOUNTED_ID, false);
        return true;
    }

    ReqAddPlayerCargo(archID, count, 1.0f);
    NNVoiceEnqueue(NN_VOICE_LOADED_INTO_CARGO_HOLD_ID, false);
    return true;
}

namespace
{
    // Buys the ammo that comes with a gun and adds what the hold and the ammo limit allow.
    // gunsInHold is the number of the guns just bought that went into the hold, loadout the ammo
    // that the player has already.
    void BuyFreeAmmo(const CGoodInfo& good, ClientMarket* market, const EquipDescList& loadout,
                     int gunsInHold)
    {
        float gunVolume = 0.0f;
        const Archetype::CEquipmentArchetype* const gun = Archetype::GetEquipment(good.ArchID);
        if (gun != nullptr)
            gunVolume = gun->Volume;

        float ammoVolume = 0.0f;
        int ammoCount = good.FreeAmmoCount;
        const Archetype::CEquipmentArchetype* const ammo = Archetype::GetEquipment(good.FreeAmmoArchID);
        if (ammo != nullptr)
        {
            ammoVolume = ammo->Volume;
            const TradeGoodID ammoGood = Arch2Good(good.FreeAmmoArchID);
            ClientMarketGood* const ammoEntry = ClientMarketFindEntry(market, ammoGood);
            if (ammoEntry != nullptr && ammoEntry->Stock > 0)
            {
                if (ammoEntry->Stock < ammoCount)
                    ammoCount = ammoEntry->Stock;
                ammoEntry->Stock -= ammoCount;
                ClientMarketRequestBuy(GetClientLocationCurrentBase(), ammoGood, ammoCount);
            }
            else
                ammoCount = 0;
        }

        // free can be negative.
        const float holdSize = GetPlayerShipHoldSize();
        const float used = GetPlayerEquipDescList().GetCargoSpaceOccupied();
        const double free =
            (double)holdSize - used - (double)(unsigned)gunsInHold * gunVolume;
        int take = ammoCount;
        if (ammoVolume != 0.0f)
        {
            take = (int)(free / ammoVolume);
            if (take > ammoCount)
                take = ammoCount;
        }

        int room = Archetype::GetAmmoLimit(good.FreeAmmoArchID);
        const EquipDesc* const carried = loadout.FindMatchingCargo(good.FreeAmmoArchID, 0, 1.0f);
        if (carried != nullptr)
            room -= carried->Count;
        if (take > room)
            take = room;
        if (take > 0)
            ReqAddPlayerCargo(good.FreeAmmoArchID, take, 1.0f);
    }
} // namespace

// Retail: 0x0047eab0
void CNNInventory::BuyFromDealer(int count)
{
    if (count == 0)
        return;
    if (Dealer == nullptr)
        return;
    const TradeGoodID goodID = Dealer->GetSelectedMarketGood();
    const CGoodInfo* const good = GoodList::FindByID(goodID);
    if (good == nullptr)
        return;

    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    ClientMarketGood* const entry = ClientMarketFindEntry(market, goodID);
    if (entry != nullptr && entry->Stock > 0)
    {
        if ((unsigned)entry->Stock < (unsigned)count)
            count = entry->Stock;
        entry->Stock -= count;
        Dealer->NoteBought(entry->Stock == 0);
        ClientMarketRequestBuy(GetClientLocationCurrentBase(), goodID, count);

        if (entry->Stock == 0 && m_InfoCardFacts != nullptr)
            ClearInfoCard();

        const bool inHold = AddPurchase(good->ArchID, count);

        ReqPlayerSpendCash(GetMarketPackagePrice(entry->Info.GoodID) * count);
        m_NoTransaction = false;
        m_TradePending = true;

        if (good->FreeAmmoArchID != NO_ARCHETYPE_ID && good->FreeAmmoCount > 0)
            BuyFreeAmmo(*good, market, m_Ship.Loadout, inHold ? count : 0);
    }

    if (Dealer->TradeMode == TRADE_MODE_SHIP)
        return;
    m_PendingBuyGoodID = goodID;
    if (NNItemNeedsHardpoint(good->ArchID))
        m_CheckHardpointAfterBuy = true;
    else
        m_CheckStockAfterBuy = true;
}

// m_SavedLoadout decides whether the item is used equipment.
// Retail: 0x0047eea0
void CNNInventory::SellSelected(int count)
{
    if (count == 0)
        return;
    const EquipDesc* const item = GetSelectedItem();
    if (item == nullptr)
        return;
    if (m_Mode == NN_FILTER_WEAPONS)
        g_WeaponGroups.RemoveHardpoint(item->Hardpoint.Value);

    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    const TradeGoodID goodID = Arch2Good(item->ArchID);
    ClientMarketGood* const entry = ClientMarketFindEntry(market, goodID);
    if (entry != nullptr)
    {
        const int itemCount = item->Count;
        if ((unsigned)itemCount < (unsigned)count)
            count = itemCount;
        entry->Stock += count;

        int cash = 0;
        if (NNItemFilterMode(item->ArchID) != NN_FILTER_COMMODITY && !ArchIsCombinable(item->ArchID) &&
            m_SavedLoadout.FindEquipmentItem(item->ID) != nullptr)
        {
            const double unit =
                (double)ClientMarketGetPrice(market, entry->Info.GoodID) *
                    Resale::g_UsedEquipmentFraction +
                USED_PRICE_ROUNDING;
            cash = (int)((double)item->Health * count * unit);
        }
        else
        {
            cash = (int)((double)ClientMarketGetPrice(market, entry->Info.GoodID) * count);
        }
        ReqPlayerGainCash(cash);

        const unsigned short itemID = item->ID;
        m_TradePending = true;
        ClientMarketRequestSell(GetClientLocationCurrentBase(), goodID, count);
        ReqRemovePlayerEquip(itemID, count);
        m_Ship.LoadShip(&GetPlayerEquipDescList(), true);
        // LoadShip has deleted the item.
        m_SelectedItem = nullptr;
        m_NoTransaction = false;

        if (count == itemCount && m_InfoCardFacts != nullptr)
            ClearInfoCard();
    }

    CNavBar::RefreshBarRepairTab(false);
}

// Retail: 0x0047f040
int CNNInventory::GetMarketPackagePrice(TradeGoodID goodID)
{
    // The price of the good with the ammo that comes with it. The ammo is limited by the stock, the
    // hold and the ammo limit.
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    if (market == nullptr)
        return 0;

    int price = (int)ClientMarketGetPrice(market, goodID);
    const CGoodInfo* const good = GoodList::FindByID(goodID);
    if (good == nullptr || good->FreeAmmoArchID == NO_ARCHETYPE_ID || good->FreeAmmoCount <= 0)
        return price;

    const TradeGoodID ammoGood = Arch2Good(good->FreeAmmoArchID);
    const int ammoPrice = (int)ClientMarketGetPrice(market, ammoGood);
    int count = good->FreeAmmoCount;
    const ClientMarketGood* const entry = ClientMarketFindEntry(market, ammoGood);
    if (entry == nullptr || entry->Stock <= 0)
        count = 0;
    else if (entry->Stock < count)
        count = entry->Stock;

    float gunVolume = 0.0f;
    const GameArchetypeID gunArch = Good2Arch(goodID);
    if (gunArch != NO_ARCHETYPE_ID)
    {
        const Archetype::CEquipmentArchetype* const gun = Archetype::GetEquipment(gunArch);
        if (gun != nullptr)
            gunVolume = gun->Volume;
    }
    float ammoVolume = 0.0f;
    const GameArchetypeID ammoArch = Good2Arch(ammoGood);
    if (ammoArch != NO_ARCHETYPE_ID)
    {
        const Archetype::CEquipmentArchetype* const ammo = Archetype::GetEquipment(ammoArch);
        if (ammo != nullptr)
            ammoVolume = ammo->Volume;
    }

    // A dealer uses the hold and the loadout of the player's ship.
    const CNNInventory* const owner = m_DealerMode ? static_cast<CNNDealer*>(this)->Inventory : this;

    if (gunVolume > 0.0f && ammoVolume > 0.0f)
    {
        float capacity = 0.0f;
        float used = 0.0f;
        owner->m_Ship.GetCargoCapacityAndUsed(&capacity, &used);
        int fit = (int)(((double)capacity - used - gunVolume) / ammoVolume);
        if (fit < 0)
            fit = 0;
        if (count > fit)
            count = fit;
    }

    int room = Archetype::GetAmmoLimit(good->FreeAmmoArchID);
    const EquipDesc* const carried =
        owner->m_Ship.Loadout.FindMatchingCargo(good->FreeAmmoArchID, 0, 1.0f);
    if (carried != nullptr)
        room -= carried->Count;
    if (count > room)
        count = room;
    price += count * ammoPrice;
    return price;
}

// The dealer is bound first, because the inventory uses its transfer panel.
// Retail: 0x00477ab0
void NNInventoryOpenDealer(NNTradeMode tradeMode, NNInventoryResultFn resultFn, void* resultArg,
                           TradeGoodID shipPackage)
{
    if (Win3DFindByName("NN_Dealer") != nullptr)
        return;

    CWin3D* window = Win3DFindByName("NN_Inventory");
    bool created = false;
    if (window == nullptr || window->HasFlag(WIN3D_UNREGISTERED))
    {
        window = WinFactoryCreate("NN_Inventory", "NN_Inventory", NNMainButtonGetPanelButton(USER_INVENTORY),
                                  nullptr);
        if (window == nullptr)
            return;
        window->HideAndDeactivate();
        created = true;
    }

    const Vector panelOrigin = {-0.64f, 0.33f,
                                -1.288f};
    NNMainButtonSetPanelOrigin(USER_INVENTORY, &panelOrigin);
    g_NNMainButton->SetInfoCardLayout();

    CNNInventory* const inventory = static_cast<CNNInventory*>(window->AsWinControl());

    CWin3D* const dealerWindow =
        WinFactoryCreate("NN_Dealer", "NN_Dealer", inventory->GetParent(), nullptr);
    if (dealerWindow != nullptr)
    {
        dealerWindow->HideAndDeactivate();
        inventory->Dealer = static_cast<CNNDealer*>(dealerWindow->AsWinControl());
        inventory->Dealer->TradeMode = tradeMode;
        inventory->Dealer->BindControls();
        if (created)
            inventory->BindControls();
        inventory->Dealer->Inventory = inventory;
        inventory->Dealer->HideAndDeactivate();
    }

    inventory->Open(resultArg, resultFn);
    if (inventory->Dealer != nullptr)
        inventory->Dealer->ShowShipPackage(shipPackage);
}

// Retail: 0x00477bf0
void NNInventoryOpenShipDealer(int index, NNInventoryResultFn resultFn, void* resultArg)
{
    // index counts the ships that the base sells; an invalid one opens the first ship.
    const ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<const ClientMarketGood*> goods;
    ClientMarketCollectCategory(market, &goods, GOOD_CATEGORY_SHIP);

    if (goods.empty())
        return;
    const ClientMarketGood* good = goods.front();
    int position = 0;
    for (const ClientMarketGood* const entry : goods)
    {
        if (position == index)
        {
            good = entry;
            break;
        }
        ++position;
    }

    NNInventoryOpenDealer(TRADE_MODE_SHIP, resultFn, resultArg, good->Info.GoodID);
}
