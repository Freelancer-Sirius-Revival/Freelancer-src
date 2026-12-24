// The inventory window: its rows and filters, mounting, trading and jettisoning.
//
// Retail: freelancer.exe, class NN_Inventory.

#include "NNInventory.h"

#include "Interface/Controls/CargoBarControl.h"
#include "BaseMarket.h"
#include "NNCommodityByBase.h"
#include "Core/Player.h"
#include "DealerEquipStats.h"
#include "Core/GameOptions.h"
#include "GameFlow/ObjectShip.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/WeaponGroups.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"              // g_Server
#include "Interface/UISounds.h"
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "GameFlow/NavBar.h"
#include "NNDealer.h"
#include "NeuroNet/NNMainButton.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"              // NNMainButtonSetPanelOrigin, NNMainButtonOnModalOpen
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"        // the Win3D immediate-mode drawing calls
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/TextPane.h"
#include "NeuroNet/TextStyles.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Common/DecompExtended.h"
#include "Common/ResaleFractions.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"

#include "Common/Archetype.h"
#include "Common/Constants.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Hierarchy.h"
#include "Server/Pub.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Resources/StringIDs.h"

#include <windows.h>

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <algorithm>
#include <vector>

CWinfactory<CNNInventory> g_NNInventoryFactory("NN_Inventory");

namespace
{
    // Differs from every count.
    constexpr int UNKNOWN_ROW_COUNT = -1;
    // Differs from every revision.
    constexpr int UNKNOWN_REVISION = -1;
    // Items without a price move to the new ship first.
    constexpr float UNPRICED_TRANSFER_PRICE = 100000000.0f;
    constexpr float JETTISON_COOLDOWN_SECONDS = 1.0f;
    constexpr unsigned HOVERED_ROW_DRAW_LAYER = 1;
    constexpr unsigned SELECTED_ROW_DRAW_LAYER = 2;
    // The smallest part of the cargo bar for the item under the cursor.
    constexpr float MIN_HOVERED_CARGO_FILL = 0.025f;
    constexpr int SPECIAL_CLASSES_PER_RUN = 10;
} // namespace

namespace
{
    constexpr unsigned IDS_ITEM_INFOCARD = 0x388;            // "ITEM INFOCARD"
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
    // [WeaponGroups] ammo_guns_join_on_mount: also guns that need ammo join the first weapon group.
    bool s_AmmoGunsJoinOnMount = false;
    // [EquipmentDealer] mount_internal_on_buy: a bought internal item is mounted when none of its
    // class is.
    bool s_MountInternalOnBuy = true;
    // [Inventory] cargo_space_decimals.
    bool s_CargoSpaceDecimals = false;

    // Only guns that need no ammo, unless ammo_guns_join_on_mount is set.
    void JoinFirstWeaponGroup(unsigned archID, const char* hardpoint)
    {
        const Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
        if (equip == nullptr || equip->GetClassType() != Archetype::A_CLASS_GUN)
            return;
        const IDString& projectileName =
            static_cast<const Archetype::CLauncherArchetype*>(equip)->ProjectileArchetype;
        if (projectileName.IsEmpty())
            return;
        const Archetype::CEquipmentArchetype* const projectile =
            Archetype::GetEquipmentByName(projectileName);
        if (projectile != nullptr &&
            (s_AmmoGunsJoinOnMount ||
             !static_cast<const Archetype::CProjectileArchetype*>(projectile)->RequiresAmmo))
            g_WeaponGroups.AddHardpoint(0, hardpoint);
    }

    // Changes each "%d" of format to "%g", for double arguments.
    void IntegerConversionsToDecimal(wchar_t* format)
    {
        for (wchar_t* cursor = format; cursor[0] != L'\0'; ++cursor)
        {
            if (cursor[0] == L'%' && cursor[1] == L'%')
            {
                ++cursor;
                continue;
            }
            if (cursor[0] == L'%' && cursor[1] == L'd')
                cursor[1] = L'g';
        }
    }

    const DecompExtended::Key INVENTORY_KEYS[] = {
        DecompExtended::Bool("Inventory", "cargo_space_decimals", &s_CargoSpaceDecimals, false,
                           DecompExtended::SIDE_CLIENT,
                           "The cargo bar's tooltip shows free and total cargo space with "
                           "decimals (as 12.5) instead of cut to whole units; the text of "
                           "string 1179 stays, its %d are shown as decimals."),
        DecompExtended::Bool("Inventory", "class_in_item_name", &s_ClassInItemName, true,
                           DecompExtended::SIDE_CLIENT,
                           "Weapon and equipment rows of the inventory and dealer lists add "
                           "\" (Class n)\" to the item's name, n from its hardpoint type."),
        DecompExtended::Bool("Inventory", "mount_toggle", &s_MountToggle, true,
                           DecompExtended::SIDE_CLIENT,
                           "Rows of the inventory list have a toggle that mounts or unmounts the "
                           "item; false hides it."),
        DecompExtended::Bool("WeaponGroups", "ammo_guns_join_on_mount", &s_AmmoGunsJoinOnMount,
                           false, DecompExtended::SIDE_CLIENT,
                           "A gun mounted at a dealer or from the cargo hold joins the first "
                           "weapon group also when its munition needs ammo (missile and torpedo "
                           "launchers); guns whose munition needs none always join."),
        DecompExtended::Bool("EquipmentDealer", "mount_internal_on_buy", &s_MountInternalOnBuy,
                           true, DecompExtended::SIDE_CLIENT,
                           "A single bought cargo-bay item that needs no hardpoint (other than "
                           "nanobots and shield batteries) is mounted when nothing of its class "
                           "is; false puts it into the cargo hold."),
    };

    DecompExtended::Registration s_InventoryKeysRegistration(INVENTORY_KEYS);
} // namespace

// The filter of the player's own inventory when it opens again.
NNItemFilter g_NNInventoryLastMode = NN_FILTER_WEAPONS;

unsigned g_NanobotArchID = CreateID("ge_s_repair_01");
unsigned g_ShieldBatteryArchID = CreateID("ge_s_battery_01");

unsigned g_NNVoiceInsufficientCargoSpaceID = CreateID("insufficient_cargo_space");
unsigned g_NNVoiceNotEnoughMoneyID = CreateID("not_enough_money");
unsigned g_NNVoiceMountedID = CreateID("mounted");
unsigned g_NNVoiceLoadedIntoCargoHoldID = CreateID("loaded_into_cargo_hold");
unsigned g_NNVoiceNoPlaceToMountID = CreateID("no_place_to_mount");
unsigned g_NNVoiceCargoJettisonedID = CreateID("cargo_jettisoned");
unsigned g_NNVoiceShipPurchaseCompleteID = CreateID("ship_purchase_complete");

bool NNIsFixedEquipment(unsigned archID)
{
    const CGoodInfo* const good = GoodList::FindByArchetype(archID);
    return good != nullptr && good->Price == 0.0f;
}

// Items without a name or a good are not listed. The original also hides items with a market price
// of 0 while docked.
// Retail: 0x0047e460
NNItemFilter NNItemFilterMode(unsigned archID)
{
    const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(archID);
    if (arch == nullptr || arch->IDsName == 0)
        return NN_FILTER_NONE;

    if (GoodList::FindByID(Arch2Good(archID)) == nullptr)
        return NN_FILTER_NONE;

    const int hpType = (int)arch->GetHPType();
    // The hp_type of a munition is its kind, not a hardpoint type.
    const HardpointType* const type = HardpointTypeFind(arch->HPType.ID);
    if (type != nullptr && hpType != HP_TYPE_MUNITION)
        return NNFilterOfHardpoint(type->Display.Filter);

    if (hpType == HP_TYPE_INTERNAL)
        return NN_FILTER_CARGO_BAY;
    if (hpType == HP_TYPE_MUNITION)
        return NN_FILTER_AMMO;
    if (hpType >= HP_TYPE_SHIELD_GENERATOR && hpType <= HP_TYPE_THRUSTER)
        return NN_FILTER_EQUIPMENT;
    if (hpType == HP_TYPE_CARGO_POD)
        return NN_FILTER_COMMODITY;
    if (hpType >= HP_TYPE_FIGHTER_SHIELD_SPECIAL1 && hpType <= HP_TYPE_FREIGHTER_SHIELD_SPECIAL10)
        return NN_FILTER_EQUIPMENT;
    if (hpType == HP_TYPE_GUN || (hpType >= HP_TYPE_TORPEDO && hpType <= HP_TYPE_TURRET) ||
        (hpType >= HP_TYPE_GUN_SPECIAL1 && hpType <= HP_TYPE_TORPEDO_SPECIAL1))
        return NN_FILTER_WEAPONS;
    return NN_FILTER_COMMODITY;
}

NNItemFilter NNFilterOfHardpoint(HardpointFilter filter)
{
    switch (filter)
    {
    case HARDPOINT_FILTER_EQUIPMENT:
        return NN_FILTER_EQUIPMENT;
    case HARDPOINT_FILTER_AMMO:
        return NN_FILTER_AMMO;
    case HARDPOINT_FILTER_CARGO_BAY:
        return NN_FILTER_CARGO_BAY;
    default:
        return NN_FILTER_WEAPONS;
    }
}

bool NNItemNeedsHardpoint(unsigned archID)
{
    if (archID == 0)
        return false;
    const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(archID);
    if (arch == nullptr)
        return false;
    switch (arch->GetClassType())
    {
    case Archetype::A_CLASS_GUN:
    case Archetype::A_CLASS_MINE_DROPPER:
    case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
    case Archetype::A_CLASS_SHIELD_GENERATOR:
    case Archetype::A_CLASS_THRUSTER:
    case Archetype::A_CLASS_ENGINE:
    case Archetype::A_CLASS_POWER:
    case Archetype::A_CLASS_SCANNER:
    case Archetype::A_CLASS_TRACTOR:
    case Archetype::A_CLASS_REPAIR_DROID:
    case Archetype::A_CLASS_ARMOR:
    case Archetype::A_CLASS_CLOAKING_DEVICE:
        return true;
    default:
        return false;
    }
}

bool NNIsMountedOnHardpoint(const EquipDesc& item)
{
    // Items of older savegames can be mounted without a hardpoint name.
    return item.Equipped && !item.IsInternal() && item.Hardpoint.Value != nullptr &&
           item.Hardpoint.Value[0] != 0 && NNItemNeedsHardpoint(item.ArchID);
}

namespace
{
    // The item of list on the hardpoint. Lights and effects can share it.
    const EquipDesc* FindItemOnHardpoint(const EquipDescList& list, const char* hardpoint)
    {
        for (const EquipDesc& item : list)
        {
            if (_stricmp(item.Hardpoint.Value, hardpoint) == 0 && NNItemNeedsHardpoint(item.ArchID))
                return &item;
        }
        return nullptr;
    }
} // namespace

// Retail: 0x0047e440
NNItemFilter CNNInventory::GetItemFilterMode(const EquipDesc* desc)
{
    if (desc == nullptr)
        return NN_FILTER_NONE;
    return NNItemFilterMode(desc->ArchID);
}

// A launcher in the hold also counts.
// Retail: 0x00482d80
bool NNListHasLauncherFor(const EquipDescList* list, unsigned ammoArchID)
{
    for (const EquipDesc& item : *list)
    {
        const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item.ArchID);
        if (arch == nullptr)
            continue;
        const Archetype::AClassType aClassType = arch->GetClassType();
        if (aClassType != Archetype::A_CLASS_GUN && aClassType != Archetype::A_CLASS_MINE_DROPPER &&
            aClassType != Archetype::A_CLASS_COUNTER_MEASURE_DROPPER)
            continue;
        const Archetype::CLauncherArchetype* const launcher = static_cast<const Archetype::CLauncherArchetype*>(arch);
        if (launcher->ProjectileArchetype.IsEmpty())
            continue;
        const Archetype::CEquipmentArchetype* const ammo = Archetype::GetEquipmentByName(launcher->ProjectileArchetype);
        if (ammo != nullptr && ammo->Nickname.ID == ammoArchID)
            return true;
    }
    return false;
}

// Retail: 0x00477cf0
CNNInventory::CNNInventory()
    : m_Mode(NN_FILTER_WEAPONS)
{
    m_PendingMountHardpoint.Clear();
    ResetFields();
}

// Retail: 0x00477ee0
void CNNInventory::ResetFields()
{
    m_FirstRow = 0;
    m_LastRowCount = UNKNOWN_ROW_COUNT;
    m_SelectedIndex = NO_ROW;
    m_HoverIndex = NO_ROW;
    m_SelectedItem = nullptr;
    m_InventoryScroll = nullptr;
    m_PlayerCash = nullptr;
    m_FilterWeapons = nullptr;
    m_FilterCargoBay = nullptr;
    m_FilterEquipment = nullptr;
    m_FilterCommodity = nullptr;
    m_FilterAmmo = nullptr;
    m_JettisonButton = nullptr;
    m_InfoCardInfo = nullptr;
    m_EmptyCargoBar = nullptr;
    m_SelectedCargoBar = nullptr;
    m_FullCargoBar = nullptr;
    m_CloseButton = nullptr;

    m_LastEquipRevision = UNKNOWN_REVISION;
    m_LastCollisionRevision = UNKNOWN_REVISION;
    m_NoTransaction = false;
    m_ShowShipInfoCard = false;
    m_NeedBind = false;
    m_DealerMode = false;
    Dealer = nullptr;
    m_ResultFn = nullptr;
    m_TransferItemButton = nullptr;
    m_TransferItemView = nullptr;
    m_TransferItemMesh = nullptr;
    m_TransferItemName = nullptr;
    m_TransferItemDamage = nullptr;
    m_TransferItemPrice = nullptr;
    m_TransferItemGoodDeal = nullptr;
    m_TransferItemUnitPrice = 0;
    m_TransferItemMaxCount = 0;
    m_HoveredCargoVolume = 0;
    m_TransferItemArchID = 0;
    m_CargoLabel = nullptr;
    m_JettisonCooldown = 0.0f;
    m_InfoCardFacts = nullptr;
    m_InfoCardStats = nullptr;
    m_InfoCardValues = nullptr;
    for (int index = 0; index < JETTISON_CONTROL_COUNT; ++index)
        m_QuantityControl[index] = nullptr;
    m_JettisonQuantity = 1;
    m_JettisonMaxQuantity = 1;
    m_InfoCardTitle = nullptr;
    m_FocusEquipID = SUBOBJ_ID_NONE;
    m_CheckHardpointAfterBuy = false;
    m_TradePending = false;
    m_CheckStockAfterBuy = false;
    m_DeselectBoughtGoodIfEmpty = false;
    m_ShownInfoArchID = 0;
    m_ShownInfoIDs = 0;
    m_TradeRouteButton = nullptr;
    m_TradeRouteText = nullptr;
}

// Retail: 0x00477da0
CNNInventory::~CNNInventory()
{
    if (Dealer != nullptr)
    {
        CWin3D::Reparent(Dealer, nullptr);
        CNNDealer* const attached = Dealer;
        if (attached != nullptr)
        {
            CWin3D::DeleteTree(attached);
        }
        Dealer = nullptr;
        CNavBar::ShowDealerTab();
    }

    const Vector panelOrigin = {0.0f, 0.076f, -1.288f};
    NNMainButtonSetPanelOrigin(USER_INVENTORY, &panelOrigin);
}

// Retail: 0x0047fbb0
void CNNInventory::SetPosition(const Vector* newPosition)
{
    CWinControl::SetPosition(newPosition);
    if (Dealer != nullptr)
        Dealer->SetPosition(newPosition);
}

// The controls are created in the first Update.
// Retail: 0x0047b3e0
bool CNNInventory::Create(CWin3D* newParent, void*)
{
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags &= ~(WIN3D_ACTIVE | WIN3D_VISIBLE | WIN3D_UNREGISTERED);
    m_NeedBind = true;
    return true;
}

// Retail: 0x0047b310
void CNNInventory::Update()
{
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

    if (m_NeedBind)
    {
        BindControls();
        g_NNMainButton->FreeScaledBackground();
    }

    RefreshItemList(true);

    if (GetPlayerShipArchetypeID() == 0 && m_InventoryScroll != nullptr)
        m_InventoryScroll->SetScrollRange(0, 0);

    if (m_JettisonCooldown <= 0.0f)
        return;

    const double remaining = m_JettisonCooldown - GetClientFrameTimeCapped();
    m_JettisonCooldown = (float)remaining;
    if (remaining < 0.0)
        m_JettisonCooldown = 0.0f;
}

// The callback runs before the window is deleted.
// Retail: 0x0047ad20
void CNNInventory::Close()
{
    if (Dealer != nullptr && Dealer->HasFlag(WIN3D_VISIBLE))
    {
        Dealer->HideAndDeactivate();
        Dealer->TradeMode = TRADE_MODE_NONE;
    }

    m_Ship.LoadShip(&GetPlayerEquipDescList(), true);

    if (m_ResultFn != nullptr)
    {
        m_ResultFn(m_NoTransaction, m_ResultArg);
        m_ResultFn = nullptr;
    }

    CWin3D::Reparent(this, nullptr);
    CWin3D::DeleteTree(this);
}

// Retail: 0x0047ade0
bool CNNInventory::ProcessMessage(unsigned msg, unsigned value, unsigned extra)
{
    if (msg == WIN_MSG_HIDE)
    {
        Close();
        return true;
    }

    if (msg == WIN_MSG_SHOW)
    {
        CWinControl::ProcessMessage(WIN_MSG_SHOW, value, extra);
        if (Dealer != nullptr)
            Dealer->ShowAndActivate();
        Update();
        if (Dealer == nullptr)
            return true;

        Dealer->Update();
        if (Dealer->TradeMode == TRADE_MODE_SHIP)
        {
            Dealer->RestorePlayerShipView();
            Update();
            Dealer->Update();
        }
        return true;
    }

    return CWinControl::ProcessMessage(msg, value, extra);
}

// Retail: 0x004795f0
void CNNInventory::ShowQuantityControls(bool show)
{
    if (m_QuantityControl[JETTISON_TITLE] == nullptr)
        return;
    if (show)
    {
        for (int index = 0; index < JETTISON_CONTROL_COUNT; ++index)
            m_QuantityControl[index]->ShowAndActivate();
        if (m_InfoCardInfo == nullptr || m_InfoCardTitle == nullptr)
            return;
        m_InfoCardInfo->HideAndDeactivate();
        m_InfoCardTitle->HideAndDeactivate();
        return;
    }
    for (int index = 0; index < JETTISON_CONTROL_COUNT; ++index)
        m_QuantityControl[index]->HideAndDeactivate();
    if (m_InfoCardInfo == nullptr || m_InfoCardTitle == nullptr)
        return;
    m_InfoCardInfo->ShowAndActivate();
    m_InfoCardTitle->ShowAndActivate();
}

// Retail: 0x0044fd00
bool CNNInventory::IsScanner() const
{
    return false;
}

void CNNInventory::ClearSelection()
{
    m_SelectedIndex = NO_ROW;
    m_SelectedItem = nullptr;
    m_Ship.ShowItem(nullptr, false, NN_FILTER_NONE);
    ShowQuantityControls(false);
    if (Dealer != nullptr)
    {
        Dealer->m_ShownInfoArchID = 0;
        Dealer->m_ShownInfoIDs = 0;
    }
}

void CNNInventory::SetInfoCardPanes(CRichTextWin* facts, CRichTextWin* stats, CRichTextWin* values)
{
    m_InfoCardFacts = facts;
    m_InfoCardStats = stats;
    m_InfoCardValues = values;
}

// Retail: 0x0047e590
void CNNInventory::UpdateFilterButtons()
{
    if (m_FilterCargoBay != nullptr)
        m_FilterCargoBay->SetLit(m_Mode == NN_FILTER_CARGO_BAY);
    if (m_FilterWeapons != nullptr)
        m_FilterWeapons->SetLit(m_Mode == NN_FILTER_WEAPONS);
    if (m_FilterEquipment != nullptr)
        m_FilterEquipment->SetLit(m_Mode == NN_FILTER_EQUIPMENT);
    if (m_FilterCommodity != nullptr)
        m_FilterCommodity->SetLit(m_Mode == NN_FILTER_COMMODITY);
    if (m_FilterAmmo != nullptr)
        m_FilterAmmo->SetLit(m_Mode == NN_FILTER_AMMO);
}

// Only an inventory without a dealer remembers its filter.
// Retail: 0x0047f240
void CNNInventory::SetMode(NNItemFilter newMode, bool propagate)
{
    m_Mode = newMode;
    if (Dealer == nullptr && !m_DealerMode)
        g_NNInventoryLastMode = newMode;

    m_FirstRow = 0;
    m_SelectedIndex = NO_ROW;
    UpdateFilterButtons();
    ShowQuantityControls(false);
    if (m_InventoryScroll != nullptr)
        m_InventoryScroll->SetScrollValue(m_FirstRow);

    ClearSelection();

    if (m_InventoryScroll != nullptr)
        m_InventoryScroll->SetScrollValue(0);

    if (Dealer != nullptr && propagate && Dealer->TradeMode != TRADE_MODE_COMMODITY)
    {
        Dealer->SetMode(m_Mode, true);
        Dealer->ClearSelection();
    }
}

namespace
{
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
    if (desc->ArchID == g_NanobotArchID)
    {
        limit = shipArch.NanobotLimit;
        limited = true;
    }
    else if (desc->ArchID == g_ShieldBatteryArchID)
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
    if (desc->ArchID == 0)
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
    const unsigned baseID = GetClientLocationCurrentBase();
    if (baseID != 0)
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
        const unsigned goodID = Arch2Good(sourceIt->ArchID);
        const int classValue =
            (int)Archetype::GetEquipment(sourceIt->ArchID)->GetClassType();
        if (goodID == 0 || (g_ClassesLeftOnOldShip & DealerClassBitOf(classValue)) != 0 ||
            NNIsFixedEquipment(sourceIt->ArchID))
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
bool CNNInventory::AddPurchase(unsigned archID, int count)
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
        NNVoiceEnqueue(g_NNVoiceMountedID, false);
        InventoryShipModel::PlayMountSound(archID);
        return false;
    }

    if (s_MountInternalOnBuy && NNItemFilterMode(archID) == NN_FILTER_CARGO_BAY && count == 1 &&
        !NNItemNeedsHardpoint(archID) &&
        archID != g_NanobotArchID && archID != g_ShieldBatteryArchID && !HasEquippedOfClass(archID))
    {
        ReqAddPlayerMountedCargo(archID, 1.0f);
        NNVoiceEnqueue(g_NNVoiceMountedID, false);
        return true;
    }

    ReqAddPlayerCargo(archID, count, 1.0f);
    NNVoiceEnqueue(g_NNVoiceLoadedIntoCargoHoldID, false);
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
            const unsigned ammoGood = Arch2Good(good.FreeAmmoArchID);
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
    const unsigned goodID = Dealer->GetSelectedMarketGood();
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

        if (good->FreeAmmoArchID != 0 && good->FreeAmmoCount > 0)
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
    const unsigned goodID = Arch2Good(item->ArchID);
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
        m_NoTransaction = false;

        if (count == itemCount && m_InfoCardFacts != nullptr)
            ClearInfoCard();
    }

    CNavBar::RefreshBarRepairTab(false);
}

// Retail: 0x0047f040
int CNNInventory::GetMarketPackagePrice(unsigned goodID)
{
    // The price of the good with the ammo that comes with it. The ammo is limited by the stock, the
    // hold and the ammo limit.
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    if (market == nullptr)
        return 0;

    int price = (int)ClientMarketGetPrice(market, goodID);
    const CGoodInfo* const good = GoodList::FindByID(goodID);
    if (good == nullptr || good->FreeAmmoArchID == 0 || good->FreeAmmoCount <= 0)
        return price;

    const unsigned ammoGood = Arch2Good(good->FreeAmmoArchID);
    const int ammoPrice = (int)ClientMarketGetPrice(market, ammoGood);
    int count = good->FreeAmmoCount;
    const ClientMarketGood* const entry = ClientMarketFindEntry(market, ammoGood);
    if (entry == nullptr || entry->Stock <= 0)
        count = 0;
    else if (entry->Stock < count)
        count = entry->Stock;

    float gunVolume = 0.0f;
    const unsigned gunArch = Good2Arch(goodID);
    if (gunArch != 0)
    {
        const Archetype::CEquipmentArchetype* const gun = Archetype::GetEquipment(gunArch);
        if (gun != nullptr)
            gunVolume = gun->Volume;
    }
    float ammoVolume = 0.0f;
    const unsigned ammoArch = Good2Arch(ammoGood);
    if (ammoArch != 0)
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

namespace
{
    void CreateFilterButton(CNNInventory* window, const char* name, const char* mesh,
                            const Vector& filterBase, float x, int toolTipIDs)
    {
        const Vector position = filterBase + Vector{x, -0.463f, 0.0f};
        const Vector halfExtents = {0.017f, 0.017f, 0.0f};
        window->CreateButtonControl(BUTTON_FLAG_ACTION, name, mesh, nullptr, "ui_filter_select",
                                    nullptr, &position, nullptr, &halfExtents, toolTipIDs,
                                    NO_TOOL_TIP, NO_COMMAND);
    }
} // namespace

// row counts from 0, the names of the controls from 1. priceX is the x of the price.
void CNNInventory::CreateItemRow(int row, const Vector& base, float priceX)
{
    char name[0x100];
    const int number = row + 1;

    sprintf(name, "ItemButton%d", number);
    const float rowY = (float)row * -0.068f;
    const float buttonY = rowY - 0.131f;
    {
        const Vector buttonPosition = base + Vector{0.067f, buttonY, 0.0f};
        const Vector buttonHalfExtents = {0.035f, 0.0335f, 0.0f};
        CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_item_select", &buttonPosition,
                                &buttonHalfExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    sprintf(name, "ItemView0%d", number);
    {
        const Vector viewPosition = base + Vector{0.248f, buttonY, 0.0f};
        const Vector viewHalfExtents = {0.138f, 0.034f, 0.0f};
        CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_item_select", &viewPosition,
                                &viewHalfExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    sprintf(name, "ItemMesh%d", number);
    {
        const Vector meshPosition = base + Vector{0.066999994f, buttonY, 0.0f};
        const Vector meshHalfExtents = {0.036f, 0.041f, 0.0f};
        const Vector meshStartYpr = {0.0f, 0.0f, 0.0f};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING |
            STATIC_FLAG_RENDER_TO_WINDOW | STATIC_FLAG_NO_CLEAR_RENDER,
            name, nullptr, &meshPosition, nullptr,
            &meshHalfExtents, &meshStartYpr, 0x50);
    }

    sprintf(name, "ItemName0%d", number);
    {
        const Vector namePosition = base + Vector{0.256f, rowY - 0.118f, 0.0f};
        CreateTextControl(name, "ItemName", &namePosition, nullptr, 0.27f, 0.04f, NO_TEXT,
                          FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    sprintf(name, "ItemQuantity0%d", number);
    const float quantityY = rowY - 0.148f;
    {
        const Vector quantityPosition = base + Vector{0.171f, quantityY, 0.0f};
        CreateTextControl(name, "ItemName", &quantityPosition, nullptr, 0.1f, 0.04f, NO_TEXT,
                          FONT_ALIGN_START, IDS_TIP_QUANTITY, TEXT_ANCHOR_CENTER);
    }

    sprintf(name, "EquipToggle%d", number);
    {
        const Vector togglePosition = base + Vector{0.047000002f, rowY - 0.11f, 0.001f};
        const Vector toggleHalfExtents = {0.012f, 0.012f, 0.0f};
        CreateToggleButtonControl(
            BUTTON_FLAGS_NONE, name, "Interface\\neuronet\\inventory\\unmount.3db",
            "Interface\\neuronet\\inventory\\mount.3db", nullptr, nullptr, &togglePosition,
            nullptr, &toggleHalfExtents, IDS_TIP_ITEM_IS_UNMOUNTED, IDS_TIP_ITEM_IS_MOUNTED);
    }

    // A bar without a mesh.
    sprintf(name, "ItemDamage%d", number);
    {
        const Vector damagePosition = base + Vector{0.066999994f, rowY - 0.158f, 0.001f};
        const Vector damageHalfExtents = {0.03f, 0.003f, 0.0f};
        CreateCargoBarControl(name, "", &damagePosition, nullptr, &damageHalfExtents,
                              WIN_HORIZONTAL, IDS_TIP_ITEM_HEALTH, g_NNPaletteGreen,
                              g_NNPaletteGreen);
    }

    sprintf(name, "ItemPrice0%d", number);
    {
        const Vector pricePosition = base + Vector{priceX, rowY - 0.152f, 0.0f};
        CreateTextControl(name, "ItemName", &pricePosition, nullptr, 0.12f, 0.04f,
                          IDS_UNIT_SELL_PRICE, FONT_ALIGN_END, IDS_UNIT_SELL_PRICE,
                          TEXT_ANCHOR_CENTER);
    }

    if (Dealer != nullptr && Dealer->TradeMode == TRADE_MODE_COMMODITY)
    {
        sprintf(name, "ItemGoodDeal0%d", number);
        const Vector dealPosition = base + Vector{0.365f, quantityY, 0.001f};
        const Vector dealHalfExtents = {0.012f, 0.012f, 0.0f};
        const Vector dealStartYpr = {0.0f, 0.0f, 0.0f};
        CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, name,
                            "Interface\\NeuroNet\\Inventory\\INV_green_square.3db",
                            &dealPosition, nullptr, &dealHalfExtents, &dealStartYpr);
    }

    sprintf(name, "CargoMissionText%d", number);
    {
        const Vector missionPosition = base + Vector{0.183f, buttonY, 0.0f};
        m_Rows[row].MissionText = CreateTextControl(name, "ItemName", &missionPosition, nullptr,
                                                    0.17f, 0.04f, NO_TEXT, FONT_ALIGN_END,
                                                    NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
}

void CNNInventory::CreateJettisonControls(const Vector& base)
{
    {
        const Vector jettisonPosition = base + Vector{0.42f, -0.076f, 0.0f};
        const Vector jettisonHalfExtents = {0.014f, 0.014f, 0.0f};
        CreateButtonControl(BUTTON_FLAG_ACTION, "JettisonButton",
                            "Interface\\NeuroNet\\Inventory\\INV_dump.3db", nullptr,
                            "ui_item_select", nullptr, &jettisonPosition, nullptr,
                            &jettisonHalfExtents, IDS_TIP_JETTISON_CARGO, NO_TOOL_TIP, NO_COMMAND);
    }

    {
        const Vector titlePosition = base + Vector{0.62f, -0.121f, 0.0f};
        m_QuantityControl[JETTISON_TITLE] = CreateTextControl(
            "Inv_Jettison_Title", "SubHeader", &titlePosition, nullptr, 0.26f, 0.016f,
            IDS_JETTISON_HOW_MANY, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    {
        const Vector sliderPosition = base + Vector{0.494f, -0.182f, 0.0f};
        CUIScroll* const slider = CreateUIScroll("JettisonQuantitySlider", &sliderPosition, 0.253f,
                                                 0.019f, 0, 5, 1, WIN_HORIZONTAL);
        m_QuantityControl[JETTISON_SLIDER] = slider;
        slider->SetStepMode(true);
        slider->SetPageField(1.0f);
    }
    {
        const Vector textPosition = base + Vector{0.706f, -0.258f, 0.0f};
        m_QuantityControl[JETTISON_LABEL] = CreateTextControl(
            "JettisonQuantityText", "Normal", &textPosition, nullptr, 0.384f, 0.06f, IDS_QUANTITY,
            FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    {
        const Vector editPosition = base + Vector{0.864f, -0.258f, 0.0f};
        m_QuantityControl[JETTISON_EDIT] = CreateEditControl(
            "JettisonQuantityEdit", "Normal", &editPosition, nullptr, 0.384f, 0.06f, NO_TEXT,
            FONT_ALIGN_START, NO_TOOL_TIP);
        m_QuantityControl[JETTISON_EDIT]->AllowEditing(QUANTITY_EDIT_MAX_LENGTH);
        m_QuantityControl[JETTISON_EDIT]->SetDigitsOnly(true);
    }
    const Vector jettisonButtonHalfExtents = {0.104f, 0.026f, 0.0f};
    {
        const Vector cancelPosition = base + Vector{0.621f, -0.319f, 0.0f};
        m_QuantityControl[JETTISON_CANCEL_BUTTON] = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "JettisonCancelButton", "ui_item_select", &cancelPosition,
            &jettisonButtonHalfExtents, IDS_TIP_DONT_JETTISON_THIS_ITEM, NO_COMMAND,
            WIRE_EDGE_DEFAULT);
        const Vector cancelTextPosition = base + Vector{0.52f, -0.297f, 0.0f};
        m_QuantityControl[JETTISON_CANCEL_TEXT] = CreateTextControl(
            "JettisonCancelText", "ButtonText", &cancelTextPosition, nullptr, 0.201f, 0.06f,
            IDS_DIALOG_CANCEL, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        const Vector acceptPosition = base + Vector{0.621f, -0.391f, 0.0f};
        m_QuantityControl[JETTISON_ACCEPT_BUTTON] = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "JettisonAcceptButton", "ui_item_select", &acceptPosition,
            &jettisonButtonHalfExtents, IDS_TIP_JETTISON_THIS_ITEM, NO_COMMAND, WIRE_EDGE_DEFAULT);
        const Vector acceptTextPosition = base + Vector{0.52f, -0.369f, 0.0f};
        m_QuantityControl[JETTISON_ACCEPT_TEXT] = CreateTextControl(
            "JettisonAcceptText", "ButtonText", &acceptTextPosition, nullptr, 0.201f, 0.06f,
            IDS_JETTISON, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    m_JettisonQuantity = 1;
    m_JettisonMaxQuantity = 100;
    ShowQuantityControls(false);
}

// Retail: 0x00478100
void CNNInventory::CreateControls()
{
    const bool ownWindow = Dealer == nullptr && !m_DealerMode;
    Vector base = {0.0f, 0.0f, 0.0f};
    Vector filterBase = {0.0f, 0.0f, 0.0f};
    if (Dealer != nullptr)
    {
        SetMesh("Interface\\NeuroNet\\Inventory\\INV_biginforcard.cmp", 0);
        HalfExtents = {0.66f, 0.397f, 0.0f};
        m_HitOffset = {0.64f, -0.398f, 0.0f};
    }
    else if (ownWindow)
    {
        SetMesh("Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp", 0);
        const Vector closePosition = {0.401f, 0.237f, 0.0f};
        const Vector closeHalfExtents = {0.02f, 0.02f, 0.0f};
        m_CloseButton = CreateButtonControl(
            BUTTON_FLAG_ACTION, "Inventory_Close", "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
            "ui_select_item", nullptr, &closePosition, nullptr, &closeHalfExtents, IDS_TIP_CLOSE,
            NO_TOOL_TIP, NO_COMMAND);
        WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);
        base = {-0.43f, 0.258f, 0.0f};
        filterBase = {-0.43f, 0.244f, 0.0f};
    }

    CreateTitle(base, ownWindow);

    const bool commodityDealer = Dealer != nullptr && Dealer->TradeMode == TRADE_MODE_COMMODITY;
    const float priceX = (commodityDealer ? 0.0f : 0.025f) + 0.293f;
    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        CreateItemRow(row, base, priceX);

    if (ownWindow)
    {
        const Vector infoOffset = {0.027f, 0.151f, 0.0f};
        CreateRichTextWin("InfoCard_Info", 0.36f, 0.31f, &infoOffset, RICH_TEXT_AUTO_SCROLLBAR);
    }

    const Vector scrollPosition = base + Vector{0.3989f, -0.099f, 0.0f};
    CreateUIScroll("Inventory_Scroll", &scrollPosition, 0.019f, 0.335f, 0, 5, 5, WIN_VERTICAL);

    CreateFilterButtons(filterBase);
    if (ownWindow)
        CreateTradeRouteButton(base);
    if (GetPlayerShipArchetypeID() != 0)
        CreateCargoBar(filterBase);
    CreateShipView(base);
    if (GetPlayerShipArchetypeID() != 0)
        CreateShipInfoControls(ownWindow);

    // Nothing can be jettisoned at a base.
    if (GetClientLocationCurrentBase() == 0)
        CreateJettisonControls(base);
}

void CNNInventory::CreateTitle(const Vector& base, bool ownWindow)
{
    if (ownWindow)
    {
        const Vector titlePosition = {-0.42f, 0.261f, 0.0f};
        CreateTextControl("PlayerTitle", "PageHeader", &titlePosition, nullptr, 0.839f, 0.03f,
                          IDS_INVENTORY, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    else
    {
        const Vector titlePosition = base + Vector{0.219f, -0.039f, 0.0f};
        CreateTextControl("PlayerTitle", "PageHeader", &titlePosition, nullptr, 0.394f, 0.03f,
                          IDS_INVENTORY, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    const Vector cashPosition = base + Vector{0.219f, -0.072f, 0.0f};
    CreateTextControl("PlayerCash", "SubHeader", &cashPosition, nullptr, 0.394f, 0.03f, NO_TEXT,
                      FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
}

// The commodity dealer has no filters and the equipment dealer none for commodities. Without a
// ship the player's own inventory has none either.
void CNNInventory::CreateFilterButtons(const Vector& filterBase)
{
    bool showFilters = GetPlayerShipArchetypeID() != 0;
    bool showCommodity = showFilters;
    if (Dealer != nullptr)
    {
        showFilters = Dealer->TradeMode != TRADE_MODE_COMMODITY;
        showCommodity = showFilters && Dealer->TradeMode != TRADE_MODE_EQUIPMENT;
    }

    if (showFilters)
    {
        CreateFilterButton(this, "Filter_Weapons",
                           "Interface\\NeuroNet\\Inventory\\weaponsicon.3db", filterBase, 0.226f,
                           IDS_TIP_WEAPONS);
        CreateFilterButton(this, "Filter_Ammo", "Interface\\NeuroNet\\Inventory\\ammo.3db",
                           filterBase, 0.26f, IDS_TIP_AMMUNITION);
        CreateFilterButton(this, "Filter_Equipment",
                           "Interface\\NeuroNet\\Inventory\\equipmenticon.3db", filterBase, 0.294f,
                           IDS_TIP_EXTERNAL_EQUIPMENT);
        CreateFilterButton(this, "Filter_CargoBay",
                           "Interface\\NeuroNet\\Inventory\\cargobay.3db", filterBase, 0.33f,
                           IDS_TIP_INTERNAL_EQUIPMENT);
    }
    if (showCommodity)
        CreateFilterButton(this, "Filter_Commodity",
                           "Interface\\NeuroNet\\Inventory\\commodities.3db", filterBase, 0.364f,
                           IDS_TIP_COMMODITIES);
}

void CNNInventory::CreateTradeRouteButton(const Vector& base)
{
    const Vector position = base + Vector{0.641f, -0.455f, 0.0f};
    const Vector halfExtents = {0.146f, 0.026f, 0.0f};
    m_TradeRouteButton = CreateWireButtonControl(
        WIRE_FLAGS_NONE, "TradeRouteButton", "ui_item_select", &position, &halfExtents,
        IDS_TIP_DISPLAY_KNOWN_TRADE_ROUTES, NO_COMMAND, WIRE_EDGE_DEFAULT);
    const Vector textPosition = base + Vector{0.54f, -0.433f, 0.0f};
    m_TradeRouteText = CreateTextControl("TradeRouteText", "ButtonText", &textPosition, nullptr,
                                         0.201f, 0.06f, IDS_TRADE_ROUTES, FONT_ALIGN_CENTER,
                                         NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
}

// DrawCargoBar draws the hidden bars over parts of the full one.
void CNNInventory::CreateCargoBar(const Vector& filterBase)
{
    const Vector barPosition = filterBase + Vector{0.0984f, -0.453f, 0.0f};
    const Vector fullHalfExtents = {0.06f, 0.014f, 0.0f};
    const Vector zeroVector = {0.0f, 0.0f, 0.0f};
    m_FullCargoBar = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "Full_Cargobar",
        "Interface\\NeuroNet\\Inventory\\cargofull.3db", &barPosition, nullptr, &fullHalfExtents,
        &zeroVector);
    m_FullCargoBar->SetToolTipIDs(IDS_CARGO_SPACE);
    m_EmptyCargoBar = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "Empty_Cargobar",
        "Interface\\NeuroNet\\Inventory\\cargoempty.3db", &barPosition, nullptr, &zeroVector,
        &zeroVector);
    m_EmptyCargoBar->Hide();
    m_SelectedCargoBar = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "SelectedCargobar",
        "Interface\\NeuroNet\\Inventory\\cargoselected.3db", &barPosition, nullptr, &zeroVector,
        &zeroVector);
    m_SelectedCargoBar->Hide();

    const Vector labelPosition = filterBase + Vector{0.166f, -0.489f, 0.0f};
    m_CargoLabel = CreateTextControl("CargoLabel", "Normal", &labelPosition, nullptr, 0.26f, 0.06f,
                                     IDS_CARGO_SPACE, FONT_ALIGN_START, NO_TOOL_TIP,
                                     TEXT_ANCHOR_CENTER);
}

void CNNInventory::CreateShipView(const Vector& base)
{
    const Vector viewPosition = base + Vector{0.25f, -0.245f, 0.0f};
    const Vector viewSize = {0.13f, -0.147f, 0.0f};
    const Vector zeroVector = {0.0f, 0.0f, 0.0f};
    const ColorRGBA8 wireColor = {0xff, 0xff, 0xff, 0xff};
    CWinControl* const view = CreateShipViewControl(
        "ShipView_Control", &zeroVector, &viewPosition, &zeroVector, &viewSize, nullptr, false,
        false, g_HUDChromeColorRGBA, wireColor);
    view->HideAndDeactivate();
}

// The own window has a title above the info card, the ship and equipment dealer a button that opens
// the card.
void CNNInventory::CreateShipInfoControls(bool ownWindow)
{
    if (ownWindow)
    {
        const Vector titlePosition = {0.027f, 0.202f, 0.0f};
        m_InfoCardTitle = CreateTextControl(
            "Infocard_Title", "SubHeader", &titlePosition, nullptr, 0.364f, 0.016f,
            IDS_SHIP_INFOCARD, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    else if (Dealer != nullptr && Dealer->TradeMode != TRADE_MODE_COMMODITY)
    {
        const Vector infoPosition = {0.478f, -0.424f, 0.388f};
        const Vector infoHalfExtents = {0.012f, 0.012f, 0.0f};
        CreateButtonControl(
            BUTTON_FLAG_ACTION, "ShipView_Info", "Interface\\NeuroNet\\Inventory\\question.3db",
            nullptr, "ui_open_infocard", nullptr, &infoPosition, nullptr, &infoHalfExtents,
            IDS_TIP_VIEW_SHIP_INFOCARD, NO_TOOL_TIP, NO_COMMAND);
    }
}

namespace
{
    // Darkens the bar from x to its left end. The quad is drawn in the frame of the bar.
    void NNInventoryDrawBarQuad(const CWinControl* bar, float x, float halfX, float halfY)
    {
        Transform frame;
        frame.rotation = bar->Placement.rotation;
        frame.translation = bar->Offset + bar->Placement.translation;
        Win3DBindModelview(nullptr, &frame);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, 4);
        Win3DColor4Ub(0, 0, 0, 0x0a);
        Win3DBegin(WIN3D_QUADS);
        Win3DVertex3f(x, halfY, 0.001f);
        Win3DVertex3f(x, -halfY, 0.001f);
        Win3DVertex3f(-halfX, -halfY, 0.001f);
        Win3DVertex3f(-halfX, halfY, 0.001f);
        Win3DEnd();
    }
} // namespace

// NO_ROW when the page does not show the list index.
int CNNInventory::VisibleRow(int listIndex) const
{
    if (listIndex < 0)
        return NO_ROW;
    const int row = listIndex - m_FirstRow;
    return row >= 0 && row < NN_INVENTORY_ROWS ? row : NO_ROW;
}

bool CNNInventory::IsRowControl(int row, const CWinControl* control) const
{
    const ItemRowControls& controls = m_Rows[row];
    return controls.HasFrame(control) || control == controls.Health ||
           control == controls.MountToggle || control == controls.Icon;
}

// The hold space that the trade of the selected item would free or take. What it frees goes into
// m_HoveredCargoVolume, unless that is set already; what it takes is returned. Items on hardpoints
// take no space.
int CNNInventory::UpdateCargoVolumeChange()
{
    if (m_HoveredCargoVolume != 0 || Dealer == nullptr || Dealer->m_TransferItemArchID == 0)
        return 0;
    const Archetype::CEquipmentArchetype* const offer = Archetype::GetEquipment(Dealer->m_TransferItemArchID);
    if (offer == nullptr)
        return 0;

    const int volume = (int)((double)Dealer->Quantity * offer->Volume);
    const bool hardpointFilter = m_Mode == NN_FILTER_WEAPONS || m_Mode == NN_FILTER_EQUIPMENT;
    if (m_SelectedIndex == NO_ROW)
        return m_PendingMountHardpoint.Value[0] == '\0' && !hardpointFilter ? volume : 0;

    m_HoveredCargoVolume = volume;
    if (hardpointFilter)
    {
        const EquipDesc* const item = GetSelectedItem();
        if (m_DealerMode || (item != nullptr && item->Equipped))
            m_HoveredCargoVolume = 0;
    }
    return 0;
}

// Shows the used hold space and what a trade of the selected item would change.
void CNNInventory::DrawCargoBar()
{
    if (m_EmptyCargoBar == nullptr || m_FullCargoBar == nullptr || m_SelectedCargoBar == nullptr)
        return;

    const int offerVolume = UpdateCargoVolumeChange();

    float capacity = 0.0f;
    float used = 0.0f;
    m_Ship.GetCargoCapacityAndUsed(&capacity, &used);
    float fill = 0.0f;
    float offered = 0.0f;
    float free = 0.0f;
    if (capacity > 0.0f)
    {
        free = (capacity - used) / capacity;
        fill = (float)m_HoveredCargoVolume / capacity;
        offered = (float)offerVolume / capacity;
    }

    const CWinControl* bar = m_FullCargoBar;
    const float halfX = bar->HalfExtents.x;
    const float halfY = bar->HalfExtents.y;
    const float width = halfX + halfX;
    float right = halfX - width * free;
    float split = 0.0f;

    bool drawFirst = true;
    if (m_HoveredCargoVolume > 0)
    {
        if (fill < MIN_HOVERED_CARGO_FILL)
            fill = MIN_HOVERED_CARGO_FILL;
        split = right - width * fill;
    }
    else if (offerVolume <= 0)
    {
        drawFirst = false;
    }
    else
    {
        split = right;
        right += width * offered;
    }

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (drawFirst)
    {
        pipe->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        NNInventoryDrawBarQuad(bar, split, halfX, halfY);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        bar = m_SelectedCargoBar;
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), bar->GetMeshHolder().EngineInstance, 1.0f, 0, nullptr,
                               nullptr);
    }

    pipe->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    NNInventoryDrawBarQuad(bar, right, halfX, halfY);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    DALib::g_Renderer->RenderInstance(Win3DGetCamera(), m_EmptyCargoBar->GetMeshHolder().EngineInstance, 1.0f, 0,
                           nullptr, nullptr);
}

// Retail: 0x00479700
void CNNInventory::Draw()
{
    if (GetGameOption(GAME_OPT_HUD) == 0)
        return;
    if (m_NeedBind)
        return;

    const int hoverRow = VisibleRow(m_HoverIndex);
    const int selectedRow = VisibleRow(m_SelectedIndex);

    // Selected rows are drawn above hovered ones.
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        const CWinControl* const control = child->AsWinControl();
        child->DrawLayer = 0;
        if (hoverRow != NO_ROW && IsRowControl(hoverRow, control))
            child->DrawLayer = HOVERED_ROW_DRAW_LAYER;
        if (selectedRow != NO_ROW && IsRowControl(selectedRow, control))
            child->DrawLayer = SELECTED_ROW_DRAW_LAYER;
    }

    CWireStaticControl::JoinColumn(m_Rows, NN_INVENTORY_ROWS, &ItemRowControls::IconFrame);
    CWireStaticControl::JoinColumn(m_Rows, NN_INVENTORY_ROWS, &ItemRowControls::Box);
    CWinControl::Draw();

    DrawCargoBar();
}

namespace
{
    // The flag for InventoryShipModel::ShowItem.
    bool NNInventoryShowFlag(const CNNDealer* dealer)
    {
        return dealer == nullptr || dealer->TradeMode == TRADE_MODE_SHIP || dealer->TradeMode == TRADE_MODE_EQUIPMENT;
    }
} // namespace

// The original takes any weapon on any weapon hardpoint, and the same for equipment.
bool CNNInventory::HardpointTakesItem(const EquipDesc& item, const char* hardpoint)
{
    return m_Ship.ShipView->CanMountOnHardpoint(item.ArchID, hardpoint);
}

void CNNInventory::SendLoadout()
{
    ReqPlayerEquipment(&m_Ship.Loadout);
    CObjectShip* const gfShip = GFObjectShip();
    if (gfShip != nullptr)
    {
        gfShip->SetEquipment(&m_Ship.Loadout);
        gfShip->RebuildModel();
    }
}

// Mounts the selected item of the dealer, or moves the selected item of this window to the
// hardpoint.
void CNNInventory::DropOnHardpoint(const char* name)
{
    CacheString hardpoint;
    hardpoint.Value = StringAlloc(name, false);
    if (Dealer != nullptr && Dealer->GetSelectedItem() != nullptr)
    {
        EquipDesc* const item = Dealer->GetSelectedItem();
        if (item == nullptr || !HardpointTakesItem(*item, hardpoint.Value))
            return;
        if (m_Ship.MountItem(item, &hardpoint, 0, true))
            Dealer->m_Ship.RemoveItem(item, 0);
        ClearSelection();
        Dealer->ClearSelection();
        return;
    }

    EquipDesc* const item = GetSelectedItem();
    if (item == nullptr || !HardpointTakesItem(*item, hardpoint.Value))
        return;
    m_Ship.SetItemHardpoint(item, hardpoint.Value);
    if ((Dealer == nullptr || Dealer->TradeMode != TRADE_MODE_SHIP) && IsPlayerDocked())
        SendLoadout();
    ClearSelection();
}

// The partner dealer is shown first. The loadout of the player is saved, to tell used equipment
// from new.
void CNNInventory::Open(void* resultArg, NNInventoryResultFn resultFn)
{
    const NNTradeMode tradeMode = (Dealer != nullptr) ? Dealer->TradeMode : TRADE_MODE_NONE;
    if (Dealer != nullptr)
    {
        Dealer->TradeMode = tradeMode;
        Dealer->ProcessMessage(WIN_MSG_SHOW, 0, 0);
    }
    m_NoTransaction = true;
    m_ResultArg = resultArg;
    m_ResultFn = resultFn;
    if (tradeMode == TRADE_MODE_COMMODITY)
        SetMode(NN_FILTER_COMMODITY, true);
    else if (tradeMode == TRADE_MODE_SHIP || tradeMode == TRADE_MODE_EQUIPMENT)
        SetMode(NN_FILTER_WEAPONS, true);

    m_SavedLoadout.Clear();
    const EquipDescList& playerList = GetPlayerEquipDescList();
    if (&m_SavedLoadout != &playerList)
        m_SavedLoadout = playerList;

    m_Ship.ShipArchID = GetPlayerShipArchetypeID();
    m_Ship.LoadShip(&GetPlayerEquipDescList(), true);

    if (Dealer != nullptr)
    {
        m_TransferItemButton = Dealer->m_TransferItemButton;
        m_TransferItemView = Dealer->m_TransferItemView;
        m_TransferItemMesh = Dealer->m_TransferItemMesh;
        m_TransferItemName = Dealer->m_TransferItemName;
        m_TransferItemDamage = Dealer->m_TransferItemDamage;
        m_TransferItemPrice = Dealer->m_TransferItemPrice;
        m_TransferItemGoodDeal = Dealer->m_TransferItemGoodDeal;
    }
    RefreshItemList(true);
    if (GetParent() != nullptr)
        HUDPostCommand(USER_INVENTORY, false);
}

// An empty hardpoint is selected without an item; nothing is jettisoned then.
void CNNInventory::JettisonChosenQuantity()
{
    ShowQuantityControls(false);
    if (m_SelectedIndex == NO_ROW)
        return;

    const EquipDesc* const item = GetSelectedItem();
    if (item == nullptr || item->Equipped)
        return;

    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    static_cast<IObjAffect*>(player)->JettisonCargo(item->ID, m_JettisonQuantity,
                                                    (int)GetPlayerConnectionID());
    m_JettisonCooldown = JETTISON_COOLDOWN_SECONDS;
    NNVoiceEnqueue(g_NNVoiceCargoJettisonedID, false);
}

void CNNInventory::ShowCargoBarToolTip()
{
    float capacity = 0.0f;
    float used = 0.0f;
    m_Ship.GetCargoCapacityAndUsed(&capacity, &used);
    GetIDsStringWWithRawFallback(IDS_CARGO_SPACE_AVAILABLE_FORMAT, m_ToolTipFormat,
                                 (int)_countof(m_ToolTipFormat));
    if (s_CargoSpaceDecimals)
    {
        IntegerConversionsToDecimal(m_ToolTipFormat);
        swprintf(m_TextScratch, _countof(m_TextScratch), m_ToolTipFormat, (double)capacity - used,
                 (double)capacity);
    }
    else
    {
        const int free = (int)((double)capacity - used);
        const int total = (int)capacity;
        swprintf(m_TextScratch, _countof(m_TextScratch), m_ToolTipFormat, free, total);
    }

    ToolTipHoverInfo info;
    ToolTipHoverInit(&info);
    ToolTipHoverSetCaption(&info, m_TextScratch);
    info.IDsAlt = IDS_CARGO_SPACE;
    info.IDs = IDS_CARGO_SPACE;
    const Transform* const transform =
        DALib::g_Engine->GetInstanceTransform(m_FullCargoBar->GetMeshHolder().EngineInstance);
    info.WorldPos[0] = transform->translation.x;
    info.WorldPos[1] = transform->translation.y;
    info.WorldPos[2] = transform->translation.z;
    info.HalfExtents[0] = m_FullCargoBar->HalfExtents.x;
    info.HalfExtents[1] = m_FullCargoBar->HalfExtents.y;
    info.HalfExtents[2] = m_FullCargoBar->HalfExtents.z;
    info.Live = true;
    NNToolTipFeedHover(&info);
}

// The tool tip of a row that can be mounted says whether it is mounted. False when control has no
// such tool tip.
bool CNNInventory::ShowItemToolTip(const CWinControl* control)
{
    int row = 0;
    for (; row < NN_INVENTORY_ROWS; ++row)
    {
        if (control == m_Rows[row].IconFrame)
            break;
    }
    if (row == NN_INVENTORY_ROWS)
        return false;
    CWinControl* const toggle = m_Rows[row].MountToggle;
    if (toggle == nullptr || !toggle->HasFlag(WIN3D_VISIBLE))
        return false;
    if (control->GetToolTipIDs() == 0)
        return false;

    const bool mounted = toggle->IsInSecondState();
    GetIDsStringWWithRawFallback((unsigned)control->GetToolTipIDs(), g_NNTextScratchB,
                                 g_NNTextScratchCapacity);
    GetIDsStringWWithRawFallback(mounted ? IDS_MOUNTED : IDS_CARGO, g_NNTextScratchA,
                                 g_NNTextScratchCapacity);
    wcscat(g_NNTextScratchB, g_NNTextScratchA);

    ToolTipHoverInfo info;
    ToolTipHoverInit(&info);
    ToolTipHoverSetCaption(&info, g_NNTextScratchB);
    info.IDsAlt = (int)reinterpret_cast<intptr_t>(control);
    info.IDs = 0;
    const CWireStaticControl* const wire = static_cast<const CWireStaticControl*>(m_Rows[row].IconFrame);
    info.WorldPos[0] = wire->GetWireCenter().x;
    info.WorldPos[1] = wire->GetWireCenter().y;
    info.WorldPos[2] = wire->GetWireCenter().z;
    info.HalfExtents[0] = m_Rows[row].IconFrame->HalfExtents.x;
    info.HalfExtents[1] = m_Rows[row].IconFrame->HalfExtents.y;
    info.HalfExtents[2] = m_Rows[row].IconFrame->HalfExtents.z;
    info.Live = true;
    NNToolTipFeedHover(&info);
    return true;
}

// Every message and every property also moves the mark on the ship of the ship dealer.
// Retail: 0x00479d10
intptr_t CNNInventory::OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value)
{
    switch (event)
    {
    case WIN_NOTIFY_TOOL_TIP:
        if (sender == m_FullCargoBar)
        {
            ShowCargoBarToolTip();
            return 1;
        }
        return ShowItemToolTip(sender) ? 1 : 0;

    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
        HighlightRowOf(sender, event == WIN_NOTIFY_HIGHLIGHT);
        break;

    case WIN_NOTIFY_SHIP_VIEW_PICK:
        SelectHardpoint(m_Ship.ShipView->GetHardpointOfInstance((long)value));
        if (Dealer != nullptr)
            Dealer->ClearSelection();
        break;

    case WIN_NOTIFY_SHIP_VIEW_DROP:
        if (IsPlayerDocked())
            DropOnHardpoint(reinterpret_cast<const char*>(value));
        break;

    case WIN_NOTIFY_EDIT_CHANGED:
        ReadJettisonQuantity(reinterpret_cast<const wchar_t*>(value));
        break;

    case WIN_NOTIFY_SCROLL_VALUE:
        if (sender == m_InventoryScroll)
            m_FirstRow = (int)value;
        else if (sender == m_QuantityControl[JETTISON_SLIDER])
            SetJettisonQuantity((int)value);
        break;

    case WIN_NOTIFY_STATIC_CLICK:
    case WIN_NOTIFY_CLICK:
        if (HandleWindowButton(sender))
            return 1;
        HandleRowClick(sender);
        HandleToolClick(sender);
        break;

    default:
        break;
    }

    MarkSelectionOnDealerShip();
    return 0;
}

intptr_t CNNInventory::SetProperty(int msg, uintptr_t value, uintptr_t extra)
{
    switch (msg)
    {
    case INV_PROP_SHOW_SHIP_PACKAGE:
        if (Dealer != nullptr)
            Dealer->ShowShipPackage((unsigned)value);
        break;

    case INV_PROP_SET_TRADE_MODE:
        if (Dealer != nullptr)
            Dealer->TradeMode = (NNTradeMode)value;
        break;

    case INV_PROP_OPEN:
        // extra is the callback, value its argument.
        Open(reinterpret_cast<void*>(value), reinterpret_cast<NNInventoryResultFn>(extra));
        break;

    default:
        break;
    }

    MarkSelectionOnDealerShip();
    return 0;
}

// The button and the view of a row are highlighted together.
void CNNInventory::HighlightRowOf(const CWinControl* control, bool highlighted)
{
    int row = 0;
    for (; row < NN_INVENTORY_ROWS; ++row)
    {
        const ItemRowControls& controls = m_Rows[row];
        if (controls.HasFrame(control) || control == controls.DealIcon ||
            control == controls.Health || control == controls.MountToggle)
            break;
    }
    if (row == NN_INVENTORY_ROWS)
        return;

    if (highlighted)
        m_HoverIndex = m_FirstRow + row;
    else if (m_HoverIndex == m_FirstRow + row)
        m_HoverIndex = NO_ROW;

    if (control != m_Rows[row].IconFrame)
        m_Rows[row].IconFrame->SetHighlighted(highlighted);
    if (control != m_Rows[row].Box)
        m_Rows[row].Box->SetHighlighted(highlighted);
}

// text is null when the field is empty. A number outside of the limits is corrected in the field.
void CNNInventory::ReadJettisonQuantity(const wchar_t* text)
{
    if (text == nullptr)
    {
        m_QuantityControl[JETTISON_SLIDER]->SetScrollValue(1);
        return;
    }
    int number = 0;
    swscanf(text, L"%d", &number);
    if (number < 1)
        m_JettisonQuantity = 1;
    else if (number > m_JettisonMaxQuantity)
        m_JettisonQuantity = m_JettisonMaxQuantity;
    else
        m_JettisonQuantity = number;
    swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", m_JettisonQuantity);
    if (_wcsicmp(text, m_TextScratch) != 0)
        m_QuantityControl[JETTISON_EDIT]->SetText(m_TextScratch);
    m_QuantityControl[JETTISON_SLIDER]->SetScrollValue(m_JettisonQuantity);
}

// The slider has moved.
void CNNInventory::SetJettisonQuantity(int quantity)
{
    m_JettisonQuantity = quantity < 0 ? 0 : quantity;
    swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", m_JettisonQuantity);
    m_QuantityControl[JETTISON_EDIT]->SetText(m_TextScratch);
}

// The buttons that close the window or answer the question about the quantity. False for another
// control.
bool CNNInventory::HandleWindowButton(const CWinControl* control)
{
    if (control == m_CloseButton)
        NNMainButtonOnModalOpen();
    else if (control == m_TradeRouteButton)
        OpenTradeRoutes();
    else if (control == m_QuantityControl[JETTISON_CANCEL_BUTTON])
        ShowQuantityControls(false);
    else if (control == m_QuantityControl[JETTISON_ACCEPT_BUTTON])
        JettisonChosenQuantity();
    else
        return false;
    return true;
}

// The window with the bases that trade the selected commodity takes the place of this one.
void CNNInventory::OpenTradeRoutes()
{
    if (m_Mode != NN_FILTER_COMMODITY || m_SelectedIndex == NO_ROW)
        return;
    const EquipDesc* const item = GetSelectedItem();
    if (item == nullptr)
        return;

    const unsigned archID = item->ArchID;
    NNMainButtonOnModalOpen();
    WinFactoryCreate("NN_CommodityByBase", "NN_CommodityByBase", nullptr,
                     reinterpret_cast<void*>((uintptr_t)archID));
}

void CNNInventory::HandleRowClick(const CWinControl* control)
{
    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        const ItemRowControls& controls = m_Rows[row];
        if (controls.HasFrame(control) || control == controls.DealIcon)
        {
            SelectRow(row);
            m_ShowShipInfoCard = false;
            if (Dealer != nullptr)
                Dealer->ClearSelection();
            return;
        }
        if (control == controls.MountToggle)
        {
            SelectRow(row);
            const bool mounted = controls.MountToggle->IsInSecondState();
            EquipDesc* const item = GetSelectedItem();
            if (item != nullptr)
                ToggleEquip(item, mounted);
            return;
        }
    }
}

// The filters, the jettison button and the button for the info card of the ship.
void CNNInventory::HandleToolClick(const CWinControl* control)
{
    if (control == m_FilterCargoBay)
        SetMode(NN_FILTER_CARGO_BAY, true);
    else if (control == m_FilterWeapons)
        SetMode(NN_FILTER_WEAPONS, true);
    else if (control == m_FilterEquipment)
        SetMode(NN_FILTER_EQUIPMENT, true);
    else if (control == m_FilterCommodity)
        SetMode(NN_FILTER_COMMODITY, true);
    else if (control == m_FilterAmmo)
        SetMode(NN_FILTER_AMMO, true);
    else if (control == m_JettisonButton)
        JettisonSelected();
    else if (control == m_Ship.InfoText)
    {
        SelectRow(NO_ROW);
        m_ShowShipInfoCard = true;
    }
}

// A ship dealer marks the selected item on its own ship too.
void CNNInventory::MarkSelectionOnDealerShip()
{
    if (Dealer == nullptr || Dealer->TradeMode != TRADE_MODE_SHIP || Dealer->m_Ship.ShipView == nullptr ||
        GetSelectedItem() == nullptr)
        return;

    const EquipDesc* const item = GetSelectedItem();
    Dealer->ClearSelection();
    Dealer->m_Ship.ShipView->SelectEquipDesc(item, true);
    Dealer->m_Ship.ShipView->SelectInstance(m_Ship.ShipView->GetSelInstance(), false);
}

// The quantity starts with the whole stack.
// Retail: 0x0047e0e0
void CNNInventory::SelectRow(int row)
{
    ShowQuantityControls(false);
    if (row == NO_ROW)
    {
        m_FirstRow = 0;
        if (m_InventoryScroll != nullptr)
            m_InventoryScroll->SetScrollValue(0);
    }
    const bool flag = NNInventoryShowFlag(Dealer);
    m_SelectedItem = nullptr;
    m_SelectedIndex = m_FirstRow + row;

    if (Dealer != nullptr)
    {
        int count = 1;
        const EquipDesc* const selected = GetSelectedItem();
        if (selected != nullptr)
            count = selected->Count;
        CNNDealer* const partner = Dealer;
        if (count > 1)
            partner->GetQuantitySlider()->SetScrollRange(1, count);
        partner->SetQuantity(count);
    }

    const EquipDesc* const item = GetSelectedItem();
    m_Ship.ShowItem(item, flag, item != nullptr ? NNItemFilterMode(item->ArchID) : NN_FILTER_NONE);

    if (Dealer != nullptr)
    {
        Dealer->ClearSelection();
        Dealer->m_ShownInfoArchID = 0;
        Dealer->m_ShownInfoIDs = 0;
    }
}

// Selects the item on the hardpoint of the ship view, with the filter that shows it. Without one
// the old selection returns.
// Retail: 0x0047e270
void CNNInventory::SelectHardpoint(const char* name)
{
    if (name == nullptr)
        return;
    if (Dealer != nullptr && Dealer->TradeMode == TRADE_MODE_COMMODITY)
        return;

    m_SelectedIndex = 0;
    m_SelectedItem = nullptr;
    ShowQuantityControls(false);
    EquipDesc* const first = GetSelectedItem();
    if (first != nullptr && _stricmp(first->Hardpoint.Value, name) == 0)
    {
        m_Ship.ShowItem(first, NNInventoryShowFlag(Dealer), NNItemFilterMode(first->ArchID));
        return;
    }

    const int savedFirstRow = m_FirstRow;
    const int savedIndex = m_SelectedIndex;
    EquipDesc* const savedItem = first;
    const NNItemFilter savedMode = m_Mode;
    const HardpointDisplay* const display = m_Ship.ShipView->GetHardpointDisplay(name);
    if (display != nullptr)
        SetMode(NNFilterOfHardpoint(display->Filter), true);

    SelectRow(NO_ROW);
    m_FirstRow = 0;
    const EquipDesc* found = nullptr;
    do
    {
        for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        {
            SelectRow(row);
            found = GetSelectedItem();
            if (found != nullptr && _stricmp(found->Hardpoint.Value, name) == 0)
            {
                if (m_InventoryScroll != nullptr)
                    m_InventoryScroll->SetScrollValue(m_FirstRow);
                return;
            }
        }
        ++m_FirstRow;
    } while (found != nullptr);

    m_FirstRow = savedFirstRow;
    m_SelectedIndex = savedIndex;
    m_SelectedItem = savedItem;
    m_Mode = savedMode;
}

// Retail: 0x0047e650
void CNNInventory::JettisonSelected()
{
    // An empty hardpoint is selected without an item.
    if (m_SelectedIndex == NO_ROW)
        return;
    const EquipDesc* item = GetSelectedItem();
    if (item == nullptr || item->Equipped)
        return;
    m_JettisonQuantity = 1;
    m_JettisonMaxQuantity = item->Count;
    if (m_JettisonMaxQuantity != 1)
    {
        ShowQuantityControls(true);
        m_QuantityControl[JETTISON_SLIDER]->SetScrollRange(1, m_JettisonMaxQuantity);
        m_QuantityControl[JETTISON_SLIDER]->SetScrollValue(m_JettisonQuantity);
        swprintf(m_TextScratch, _countof(m_TextScratch), L"%d", m_JettisonQuantity);
        m_QuantityControl[JETTISON_EDIT]->SetText(m_TextScratch);
        return;
    }

    JettisonChosenQuantity();
}

// An equipment dealer sends the change to the server.
void CNNInventory::SetItemEquipped(EquipDesc* item, bool equipped)
{
    if (Dealer != nullptr && Dealer->TradeMode == TRADE_MODE_EQUIPMENT)
        ReqModifyPlayerEquip(item->ID, &item->GetHardpoint(), item->Count, item->Health, equipped);
    else
        item->SetEquipped(equipped);
}

void CNNInventory::ToggleInternalItem(EquipDesc* item, bool state)
{
    if (state)
    {
        SetItemEquipped(item, false);
        return;
    }

    // Only one internal item of a class can be equipped. Fixed equipment keeps its place, so it is
    // equipped instead of item.
    const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->ArchID);
    if (arch != nullptr)
    {
        const Archetype::AClassType aClassType = arch->GetClassType();
        for (EquipDesc& other : m_Ship.Loadout)
        {
            const Archetype::CEquipmentArchetype* const otherArch = Archetype::GetEquipment(other.ArchID);
            if (otherArch != nullptr && otherArch->GetClassType() == aClassType &&
                NNIsFixedEquipment(other.ArchID))
            {
                item = &other;
                break;
            }
        }
        for (EquipDesc& other : m_Ship.Loadout)
        {
            if (&other == item)
                continue;
            const Archetype::CEquipmentArchetype* const otherArch = Archetype::GetEquipment(other.ArchID);
            if (otherArch == nullptr)
                continue;
            if (otherArch->GetClassType() != aClassType)
                continue;
            SetItemEquipped(&other, false);
        }
    }
    SetItemEquipped(item, true);
}

// state is true for an equipped item, which is then unequipped.
// Retail: 0x0047f720
void CNNInventory::ToggleEquip(EquipDesc* item, bool state)
{
    const NNItemFilter filter = GetItemFilterMode(item);
    if (item == nullptr || !NNItemNeedsHardpoint(item->ArchID))
    {
        ToggleInternalItem(item, state);
        return;
    }

    m_FocusEquipID = item->ID;
    if (state)
    {
        float volume = 0.0f;
        if (item->ArchID != 0)
        {
            const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item->ArchID);
            if (arch != nullptr)
                volume = arch->Volume;
        }
        int count = item->Count;
        if (count < 1)
            count = 1;
        float capacity = 0.0f;
        float used = 0.0f;
        m_Ship.GetCargoCapacityAndUsed(&capacity, &used);
        // An overfull hold gives a negative free space, which is very large as unsigned: the item
        // is then accepted.
        const unsigned need = (unsigned)(long long)((double)count * volume);
        const unsigned free = (unsigned)(long long)((double)capacity - used);
        if (need > free)
        {
            NNVoiceEnqueue(g_NNVoiceInsufficientCargoSpaceID, false);
            return;
        }

        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_DETACH);
        if (filter == NN_FILTER_WEAPONS)
            g_WeaponGroups.RemoveHardpoint(item->Hardpoint.Value);
        item->MakeInternal();
        item->SetEquipped(false);
        m_Ship.ShowItem(item, NNInventoryShowFlag(Dealer), NNItemFilterMode(item->ArchID));

        if (Dealer == nullptr)
        {
            if (m_DealerMode)
            {
                if (!IsShipDealer())
                    return;
                m_Ship.RefreshView();
                return;
            }
        }
        else if (Dealer->TradeMode != TRADE_MODE_EQUIPMENT)
        {
            m_Ship.RefreshView();
            return;
        }
    }
    else
    {
        const char* const hardpoint = m_Ship.ShipView->FindHardpointForEquipDesc(item, false);
        if (hardpoint == nullptr)
        {
            NNVoiceEnqueue(g_NNVoiceNoPlaceToMountID, false);
            return;
        }
        CacheString newHardpoint;
        newHardpoint.Value = StringAlloc(hardpoint, false);
        item->SetHardpoint(newHardpoint);
        item->SetEquipped(true);
        NNVoiceEnqueue(g_NNVoiceMountedID, false);

        // Takes the good id: an item whose good has another nickname makes no sound.
        InventoryShipModel::PlayMountSound(Arch2Good(item->ArchID));

        JoinFirstWeaponGroup(item->ArchID, hardpoint);

        m_Ship.ShowItem(item, NNInventoryShowFlag(Dealer), NNItemFilterMode(item->ArchID));
        if (Dealer != nullptr && Dealer->TradeMode != TRADE_MODE_EQUIPMENT)
        {
            m_Ship.RefreshView();
            return;
        }
    }

    if (IsPlayerDocked())
        SendLoadout();
}

namespace
{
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

    // The class from 1 to 10 of a hardpoint type for guns, turrets and shields, 0 for the other
    // types.
    int NNHPTypeClassNumber(int hpType)
    {
        const unsigned index = (unsigned)(hpType - HP_TYPE_GUN_SPECIAL1);
        if (index > HP_TYPE_FREIGHTER_SHIELD_SPECIAL10 - HP_TYPE_GUN_SPECIAL1)
            return 0;
        if (hpType == HP_TYPE_TORPEDO_SPECIAL2 || hpType == HP_TYPE_TORPEDO_SPECIAL1)
            return 0;
        if (hpType <= HP_TYPE_TURRET_SPECIAL10)
            return (hpType - HP_TYPE_GUN_SPECIAL1) % SPECIAL_CLASSES_PER_RUN + 1;
        return (hpType - HP_TYPE_FIGHTER_SHIELD_SPECIAL1) % SPECIAL_CLASSES_PER_RUN + 1;
    }
} // namespace

void CNNInventory::SetItemName(unsigned row, unsigned archID, bool selected, bool transfer)
{
    CWinControl* const nameText = m_Rows[row].Name;
    if (nameText == nullptr)
        return;

    const Archetype::CEquipmentArchetype* const arch = archID != 0 ? Archetype::GetEquipment(archID) : nullptr;
    if (archID == 0)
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
                hpType = (int)arch->GetBuiltInHPType();
            classNumber = NNHPTypeClassNumber(hpType);
        }
        if (classNumber != 0)
        {
            GetIDsStringWWithRawFallback((unsigned)arch->IDsName, g_NNTextScratchB,
                                         g_NNTextScratchCapacity);
            GetIDsStringWWithRawFallback(IDS_CLASS_OPEN, g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            swprintf(g_NNTextScratchA, g_NNTextScratchCapacity, L"%d", classNumber);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            GetIDsStringWWithRawFallback(IDS_CLASS_CLOSE, g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            nameText->SetText(g_NNTextScratchB);
            if (transfer)
                m_TransferItemName->SetText(g_NNTextScratchB);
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

void CNNInventory::SetDealIcon(unsigned row, const CGoodInfo& good, unsigned archID, bool transfer)
{
    int iconIndex = DEAL_GOOD_SELL;
    unsigned ids = 0;
    const unsigned baseID = GetClientLocationCurrentBase();
    if (baseID != 0)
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

// Rows outside of the page are only counted. Returns whether the row is the selected one.
// Retail: 0x0047c740
bool CNNInventory::FillItemRow(int* counter, const ItemRow& item)
{
    const unsigned archID = item.ArchID;
    if (archID == 0 && item.EmptyIDs == 0)
        return false;

    if (item.Filter != m_Mode && item.Filter != NN_FILTER_ALL)
        return false;

    const bool selected = *counter == m_SelectedIndex;
    const bool transfer = selected && archID != 0 && (m_DealerMode || Dealer != nullptr) &&
                          m_TransferItemMesh != nullptr && m_TransferItemName != nullptr &&
                          m_TransferItemDamage != nullptr && m_TransferItemPrice != nullptr &&
                          m_TransferItemGoodDeal != nullptr;

    // Both windows of a trade write to the transfer panel of the dealer.
    CNNInventory* const panel = Dealer != nullptr ? Dealer : this;
    if (selected && archID == 0)
        panel->m_TransferItemArchID = 0;
    else if (transfer)
    {
        panel->m_TransferItemArchID = archID;
        panel->m_TransferItemMaxCount = item.Count;
        panel->m_TransferItemUnitPrice = item.Price;
    }

    const CGoodInfo* good = nullptr;
    if (archID != 0)
        good = GoodList::FindByArchetype(archID);
    if (good == nullptr && item.EmptyIDs == 0)
        return false;

    const unsigned row = (unsigned)(*counter - m_FirstRow);
    if (row < NN_INVENTORY_ROWS)
    {
        ItemRowControls& controls = m_Rows[row];
        controls.Fixed = archID != 0 && NNIsFixedEquipment(archID);
        SetItemName(row, archID, selected, transfer);

        CWinControl* const quantityText = controls.Quantity;
        if (quantityText != nullptr)
        {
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
                quantityText->SetVisible(archID == g_NanobotArchID || archID == g_ShieldBatteryArchID ||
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

        // An item for hardpoints that is not mounted needs a free one.
        if (controls.MountToggle != nullptr)
        {
            bool toggle = item.ShowToggle;
            if (!s_MountToggle || archID == g_NanobotArchID || archID == g_ShieldBatteryArchID)
            {
                toggle = false;
            }
            else if (!item.Equipped && (archID == 0 || NNItemNeedsHardpoint(archID)))
            {
                if (good == nullptr)
                    toggle = false;
                else if (m_Ship.ShipView->FindHardpointForGood(good->ID, false) == nullptr)
                    toggle = false;
            }
            controls.MountToggle->SetVisible(toggle);
            if (toggle)
                controls.MountToggle->SetSecondState(item.Equipped);
        }

        if (controls.DealIcon != nullptr && good != nullptr)
            SetDealIcon(row, *good, archID, transfer);

        if (controls.Box != nullptr)
            controls.Box->SetLit(selected);

        SetItemMesh(row, good, selected, transfer);

        if (controls.IconFrame != nullptr && controls.Box != nullptr && controls.Name != nullptr &&
            controls.Price != nullptr && controls.Quantity != nullptr)
        {
            bool grey = !item.Usable && !selected;
            const ColorRGBA8 dark = {0x80, 0x80, 0x80, 0xff};
            controls.IconFrame->SetColourOverride(dark, grey);
            controls.Box->SetColourOverride(dark, grey);
            const ColorRGBA8 light = {0xc0, 0xc0, 0xc0, 0xff};
            controls.Price->SetColourOverride(light, grey);
            if (archID == 0)
                grey = true;
            controls.Name->SetColourOverride(light, grey);
            if (item.EmptyIDs != 0)
                grey = true;
            controls.Quantity->SetColourOverride(light, grey);
        }
    }

    ++*counter;
    return selected;
}

// The controls of the rows are found by their names.
// Retail: 0x0047b410
void CNNInventory::BindControls()
{
    m_NeedBind = false;
    CreateControls();

    m_InventoryScroll = FindChild("Inventory_Scroll");
    m_PlayerCash = FindChild("PlayerCash");
    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        const auto findControl = [this, row](const char* format)
        {
            char name[0x20];
            sprintf(name, format, row + 1);
            return FindChild(name);
        };
        ItemRowControls& controls = m_Rows[row];
        controls.IconFrame = findControl("ItemButton%d");
        controls.Box = findControl("ItemView0%d");
        controls.Icon = findControl("ItemMesh%d");
        controls.Name = findControl("ItemName0%d");
        controls.Quantity = findControl("ItemQuantity0%d");
        controls.MountToggle = findControl("EquipToggle%d");
        controls.Health = findControl("ItemDamage%d");
        controls.Price = findControl("ItemPrice0%d");
        controls.DealIcon = findControl("ItemGoodDeal0%d");

        if (controls.DealIcon != nullptr)
            controls.DealIcon->HitPriority = 100;
        if (controls.MissionText != nullptr)
            controls.MissionText->HitPriority = 100;
        if (controls.Health != nullptr)
            controls.Health->SetRenderFlags(STATIC_FLAG_NO_WIRE_RENDER);
        if (controls.MountToggle != nullptr)
        {
            controls.MountToggle->HitPriority = 100;
            controls.MountToggle->SetDrawInactive(true);
        }
        if (controls.IconFrame != nullptr)
            controls.IconFrame->SetGlow(true);
    }

    m_InfoCardInfo = static_cast<CRichTextWin*>(FindChild("InfoCard_Info"));

    m_FilterWeapons = FindChild("Filter_Weapons");
    m_FilterCargoBay = FindChild("Filter_CargoBay");
    m_FilterEquipment = FindChild("Filter_Equipment");
    m_FilterCommodity = FindChild("Filter_Commodity");
    m_FilterAmmo = FindChild("Filter_Ammo");

    m_Ship.InfoText = FindChild("ShipView_Info");
    m_Ship.ShipView = static_cast<CShipViewControl*>(FindChild("ShipView_Control"));

    SetMode(g_NNInventoryLastMode, true);

    m_JettisonButton = FindChild("JettisonButton");
    m_Ship.ShipArchID = GetPlayerShipArchetypeID();
    m_Ship.LoadShip(&GetPlayerEquipDescList(), true);
    if (!m_DealerMode)
        m_Ship.ShipView->BuildHardpointList();
    RefreshItemList(true);

    m_PlayerTitle = FindChild("PlayerTitle");
    if (!m_DealerMode && Dealer == nullptr)
        m_ShowShipInfoCard = true;
}

// Retail: 0x0047e9e0
void CNNInventory::ClearInfoCard()
{
    if (m_InfoCardInfo != nullptr && m_DealerMode)
    {
        m_InfoCardInfo->SetScrollOrigin(0, 0);
        m_InfoCardInfo->ClearContent();
    }

    if (Dealer != nullptr && Dealer->m_InfoCardInfo != nullptr)
    {
        Dealer->m_InfoCardInfo->SetScrollOrigin(0, 0);
        Dealer->m_InfoCardInfo->ClearContent();
    }

    if (m_InfoCardFacts != nullptr)
    {
        m_InfoCardFacts->SetScrollOrigin(0, 0);
        m_InfoCardFacts->ClearContent();
        m_InfoCardStats->SetScrollOrigin(0, 0);
        m_InfoCardStats->ClearContent();
        m_InfoCardValues->SetScrollOrigin(0, 0);
        m_InfoCardValues->ClearContent();
    }

    m_ShownInfoArchID = 0;
    if (Dealer != nullptr)
        Dealer->m_ShownInfoArchID = 0;
}

namespace
{
    void AppendBodyIDs(RenderDisplayList& text, unsigned ids)
    {
        text.Append(CStyleNode(TEXT_STYLE_BODY));
        LoadIDsIntoRdl(ids, text);
    }

    // These classes have three panes: text, labels and values.
    bool HasStatTable(Archetype::AClassType classType)
    {
        switch (classType)
        {
        case Archetype::A_CLASS_SHIELD_GENERATOR:
        case Archetype::A_CLASS_THRUSTER:
        case Archetype::A_CLASS_GUN:
        case Archetype::A_CLASS_MINE_DROPPER:
        case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
        case Archetype::A_CLASS_REPAIR_KIT:
        case Archetype::A_CLASS_SHIELD_BATTERY:
        case Archetype::A_CLASS_MUNITION:
        case Archetype::A_CLASS_MINE:
        case Archetype::A_CLASS_COUNTER_MEASURE:
            return true;
        default:
            return false;
        }
    }
} // namespace

// The partner fills the shared info card again.
void CNNInventory::ClearPartnerShownInfo()
{
    if (Dealer != nullptr)
    {
        Dealer->m_ShownInfoArchID = 0;
        Dealer->m_ShownInfoIDs = 0;
    }
    if (m_DealerMode)
    {
        CNNInventory* const partner = static_cast<CNNDealer*>(this)->Inventory;
        partner->m_ShownInfoArchID = 0;
        partner->m_ShownInfoIDs = 0;
    }
}

// A window without panes changes the title of its card. Without a ship it has no title.
void CNNInventory::ShowSingleInfoCard(unsigned titleIDs)
{
    if (m_InfoCardFacts != nullptr)
    {
        m_InfoCardFacts->HideAndDeactivate();
        m_InfoCardStats->HideAndDeactivate();
        m_InfoCardValues->HideAndDeactivate();
        m_InfoCardInfo->ShowAndActivate();
    }
    else if (m_InfoCardTitle != nullptr)
    {
        m_InfoCardTitle->SetTextIDs(titleIDs);
    }
}

void CNNInventory::ShowInfoCardPanes()
{
    m_InfoCardFacts->ShowAndActivate();
    m_InfoCardStats->ShowAndActivate();
    m_InfoCardValues->ShowAndActivate();
    if (m_InfoCardInfo != nullptr)
        m_InfoCardInfo->HideAndDeactivate();
}

// With 0 only the partner forgets what it showed.
void CNNInventory::ShowTextInfoCard(unsigned ids)
{
    ClearPartnerShownInfo();
    if (m_ShownInfoIDs == ids)
        return;
    m_ShownInfoIDs = ids;
    if (ids == 0)
        return;

    RenderDisplayList text;
    AppendBodyIDs(text, m_ShownInfoIDs);

    if (m_InfoCardInfo == nullptr)
        return;
    ShowSingleInfoCard(IDS_ITEM_INFOCARD);
    SetPaneContent(m_InfoCardInfo, text);
}

void CNNInventory::ShowShipPanes(const Archetype::CShipArchetype& shipArch)
{
    RenderDisplayList facts;
    AppendBodyIDs(facts, (unsigned)shipArch.IDsInfo1);
    ShowInfoCardPanes();
    SetPaneContent(m_InfoCardFacts, facts);

    RenderDisplayList stats;
    AppendBodyIDs(stats, (unsigned)shipArch.IDsInfo2);
    SetPaneContent(m_InfoCardStats, stats);

    RenderDisplayList values;
    AppendBodyIDs(values, (unsigned)shipArch.IDsInfo3);
    SetPaneContent(m_InfoCardValues, values);
}

void CNNInventory::ShowEquipmentPanes(unsigned archID, const RenderDisplayList& info)
{
    ShowInfoCardPanes();
    SetPaneContent(m_InfoCardFacts, info);

    RenderDisplayList labels;
    labels.Append(CStyleNode(TEXT_STYLE_CARD_TITLE));
    LoadIDsIntoRdl(IDS_INVENTORY_STATS, labels);
    AppendTextMaybeXMLRdl(L"\n", (unsigned)wcslen(L"\n"), labels, false);
    labels.Append(CStyleNode(TEXT_STYLE_BODY));
    BuildDealerEquipmentStatText(labels, archID, true, false);
    SetPaneContent(m_InfoCardStats, labels);

    RenderDisplayList values;
    values.Append(CStyleNode(TEXT_STYLE_BODY));
    AppendTextMaybeXMLRdl(L"\n", (unsigned)wcslen(L"\n"), values, false);
    BuildDealerEquipmentStatText(values, archID, false, true);
    SetPaneContent(m_InfoCardValues, values);
}

// The inventory and the dealer share the card, so each forgets what the other has replaced.
// Retail: 0x0047ba90
void CNNInventory::ShowInfoCard(unsigned archID, unsigned ids)
{
    if (m_QuantityControl[JETTISON_TITLE] != nullptr && m_QuantityControl[JETTISON_TITLE]->HasFlag(WIN3D_VISIBLE))
        return;

    if (m_InfoCardInfo == nullptr && Dealer != nullptr)
        m_InfoCardInfo = Dealer->m_InfoCardInfo;

    if (archID == 0)
    {
        m_ShownInfoArchID = 0;
        ShowTextInfoCard(ids);
        return;
    }

    if (m_ShownInfoArchID == archID)
        return;
    m_ShownInfoArchID = archID;
    m_ShownInfoIDs = 0;
    ClearPartnerShownInfo();

    int idsName = 0;
    int idsFirst = 0;
    int idsSecond = 0;
    bool tradeText = false;

    if (m_ShowShipInfoCard)
    {
        const Archetype::CShipArchetype* const shipArch = Archetype::GetShip(archID);
        if (shipArch != nullptr)
        {
            idsFirst = shipArch->IDsInfo1;
            idsName = shipArch->IDsName;
            idsSecond = shipArch->IDsInfo;

            if ((m_DealerMode || Dealer != nullptr) && m_InfoCardFacts != nullptr)
            {
                ShowShipPanes(*shipArch);
                return;
            }
        }
    }
    else
    {
        const Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
        const CGoodInfo* const good = GoodList::FindByArchetype(archID);
        if (good != nullptr)
        {
            // HP_TYPE_COMMODITY stands for an item without a hardpoint. Both out-values are
            // ignored.
            const Archetype::CEquipmentArchetype* outWeapon = nullptr;
            const Archetype::CEquipmentArchetype* outShield = nullptr;
            tradeText = ShipViewEquipmentHPClass(archID, &outWeapon, &outShield) == HP_TYPE_COMMODITY;
            idsName = good->IDsName;
            idsFirst = good->IDsInfo;
        }
        else if (equip != nullptr)
        {
            idsName = equip->IDsName;
            idsFirst = equip->IDsInfo;
        }
    }

    if (m_InfoCardInfo == nullptr)
        return;

    RenderDisplayList card;
    card.Append(CStyleNode(TEXT_STYLE_BODY));
    if (idsFirst != 0)
        LoadIDsIntoRdl((unsigned)idsFirst, card);
    if (idsSecond != 0)
        LoadIDsIntoRdl((unsigned)idsSecond, card);

    if (!m_ShowShipInfoCard && m_InfoCardFacts != nullptr)
    {
        const Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
        if (equip != nullptr && HasStatTable(equip->GetClassType()))
        {
            ShowEquipmentPanes(archID, card);
            return;
        }
    }

    ShowSingleInfoCard(m_ShowShipInfoCard ? IDS_SHIP_INFOCARD : IDS_ITEM_INFOCARD);

    if (tradeText && (m_DealerMode || Dealer != nullptr))
    {
        AppendCommodityTradeReport(&card, archID);
    }
    else if (!m_ShowShipInfoCard)
    {
        BuildDealerEquipmentStatText(card, archID, true, true);
    }

    SetPaneContent(m_InfoCardInfo, card);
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

    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
    {
        const ItemRowControls& controls = m_Rows[row];
        const bool visible = (unsigned)(m_FirstRow + row) < (unsigned)count && !previewsShip;

        const bool priceVisible = visible && ShowsPrices();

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
            const unsigned goodID = partner->GetSelectedMarketGood();
            if (goodID != 0 && partner->Inventory->m_Ship.ShipView != nullptr &&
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
            const unsigned pendingGood = m_PendingBuyGoodID;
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
            m_Ship.ShipView->LoadShip(&shipArch->Nickname, true, true);
        }

        if (m_Ship.ShipView != nullptr)
            m_Ship.ShipView->LoadEquipment(&GetPlayerEquipDescList());
        m_Ship.SortFrom(&GetPlayerEquipDescList());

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
    bool EmptySlot = false;
    int EmptySlotInfoIDs = 0;
    const EquipDesc* Selected = nullptr;
    const CGoodInfo* SelectedGood = nullptr;
    const EquipDesc* Hovered = nullptr;
    std::vector<unsigned> ListedAmmo;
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
        rows.SelectedGood = good;
        if (row.ArchID == 0)
        {
            rows.EmptySlot = true;
            rows.EmptySlotInfoIDs = entry->IDsInfo;
        }
    }
}

void CNNInventory::AddLoadoutRows(ItemListState& rows)
{
    const EquipDescList* const list = &m_Ship.Loadout;
    for (const EquipDesc& item : *list)
    {
        const CGoodInfo* const good = GoodList::FindByArchetype(item.ArchID);
        ItemRow row;
        row.ArchID = item.ArchID;
        row.Filter = NNItemFilterMode(item.ArchID);
        row.Count = item.Count;
        row.Price = ItemSalePrice(rows, item, good, row.Filter);
        row.Health = (int)(item.Health * 100.0);
        row.Mission = item.Mission;
        if (good != nullptr && ((row.Filter != NN_FILTER_AMMO && row.Filter != NN_FILTER_COMMODITY) ||
                                NNItemNeedsHardpoint(item.ArchID)))
        {
            row.ShowToggle = true;
            row.Equipped = item.Equipped;
        }

        if (rows.AllFilters)
            row.Filter = NN_FILTER_ALL;

        // Items mounted on hardpoints are on the hardpoint rows, or their hardpoint is hidden.
        if (row.Filter != NN_FILTER_ALL && NNIsMountedOnHardpoint(item))
            continue;

        if (m_FocusEquipID != SUBOBJ_ID_NONE && item.ID == m_FocusEquipID)
            rows.FocusIndex = rows.Count;

        if (!row.Equipped && !m_DealerMode && good != nullptr && NNItemNeedsHardpoint(item.ArchID))
        {
            row.Usable = m_Ship.ShipView->FindHardpointForGood(good->ID, true) != nullptr;
        }
        else if (m_Mode == NN_FILTER_AMMO)
        {
            row.Usable = NNListHasLauncherFor(list, item.ArchID);
        }

        if ((row.Filter == m_Mode || rows.AllFilters) && rows.Count == m_HoverIndex && rows.Hovered == nullptr)
            rows.Hovered = &item;

        const bool selected = FillItemRow(&rows.Count, row);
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
    const EquipDescList* const list = &m_Ship.Loadout;
    for (const EquipDesc& item : *list)
    {
        unsigned ammoID = 0;
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(item.ArchID);
        if (arch != nullptr)
        {
            const int classValue = (int)arch->GetClassType();
            if (classValue == Archetype::A_CLASS_GUN || classValue == Archetype::A_CLASS_MINE_DROPPER ||
                classValue == Archetype::A_CLASS_COUNTER_MEASURE_DROPPER)
            {
                const IDString& projectile = static_cast<Archetype::CLauncherArchetype*>(arch)->ProjectileArchetype;
                if (!projectile.IsEmpty())
                    ammoID = projectile.ID;
            }
        }
        if (ammoID == 0)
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
        const bool selected = FillItemRow(&rows.Count, row);

        rows.ListedAmmo.push_back(ammoID);

        if (rows.Selected == nullptr && selected)
        {
            m_EmptyAmmoStandIn.SetArchID(ammoID);
            rows.Selected = &m_EmptyAmmoStandIn;
            rows.SelectedGood = GoodList::FindByArchetype(ammoID);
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
            ShowInfoCard(0, (unsigned)rows.EmptySlotInfoIDs);
        else if (rows.Selected != nullptr)
            ShowInfoCard(rows.Selected->ArchID, 0);
        else
            ShowInfoCard(0, 0);
    }
    else if (m_SelectedIndex == NO_ROW && Dealer != nullptr && Dealer->m_SelectedIndex == NO_ROW)
    {
        if (Dealer->TradeMode == TRADE_MODE_SHIP)
            ShowInfoCard(0, IDS_SHIP_DEALER_TRANSFER_HELP);
        else
            ClearInfoCard();
    }
}

// Runs again when the number of rows has changed, because that can move the page.
// Retail: 0x0047d2f0
void CNNInventory::RefreshItemList(bool resync)
{
    const NNTradeMode dealerTradeMode = (Dealer != nullptr) ? Dealer->TradeMode : TRADE_MODE_NONE;

    if (resync && GetPlayerShipArchetypeID() != 0)
        ResyncWithPlayerLoadout(dealerTradeMode);

    if (m_PlayerCash != nullptr)
    {
        FormatGroupedNumber(m_TextScratch, (int)GetPlayerCredits(), IDS_CREDITS_DOLLAR);
        m_PlayerCash->SetText(m_TextScratch);
    }

    ItemListState rows;
    const unsigned baseID = GetClientLocationCurrentBase();
    if (baseID != 0)
        rows.Market = GetClientLocationBaseMarket(baseID);

    // A ship dealer lists everything, and both of its windows show trade-in prices.
    rows.AllFilters = IsShipDealer();
    rows.ShipTrade = rows.AllFilters || dealerTradeMode == TRADE_MODE_SHIP;

    if (!m_DealerMode)
        AddHardpointRows(rows);
    AddLoadoutRows(rows);
    AddMissingAmmoRows(rows);
    UpdateSelectionControls(rows);

    const bool rebuild = rows.Count != m_LastRowCount;
    if (rebuild)
    {
        AdjustItemScroll(rows.Count, rows.FocusIndex);
        RefreshItemList(resync);
    }

    UpdateSelectionInfo(rows, rebuild);
    m_FocusEquipID = SUBOBJ_ID_NONE;
}

// Retail: 0x0047fb40
bool CNNInventory::HasEquippedOfClass(unsigned archID) const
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

    const bool allModes = IsShipDealer();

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
            if (!allModes && rowMode != m_Mode)
                continue;
            EquipDesc* const found =
                const_cast<EquipDesc*>(FindItemOnHardpoint(m_Ship.Loadout, entry->Name.c_str()));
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

    // Items mounted on hardpoints have been counted with the hardpoints.
    for (EquipDesc& item : m_Ship.Loadout)
    {
        const NNItemFilter filter = NNItemFilterMode(item.ArchID);
        if (filter == NN_FILTER_NONE)
            continue;
        if (!allModes && filter != m_Mode)
            continue;
        if (!allModes && NNIsMountedOnHardpoint(item))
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

// The dealer is bound first, because the inventory uses its transfer panel.
// Retail: 0x00477ab0
void NNInventoryOpenDealer(NNTradeMode tradeMode, NNInventoryResultFn resultFn, const void* resultArg,
                           unsigned shipPackage)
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
        inventory->SetTradeMode(tradeMode);
        inventory->Dealer->BindControls();
        if (created)
            inventory->BindControls();
        if (inventory->Dealer != nullptr)
        {
            inventory->Dealer->Inventory = inventory;
            inventory->Dealer->HideAndDeactivate();
        }
    }

    inventory->OpenWindow(resultArg, resultFn);
    inventory->OfferShipPackage(shipPackage);
}

// Retail: 0x00477bf0
void NNInventoryOpenShipDealer(int index, NNInventoryResultFn resultFn, const void* resultArg)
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
