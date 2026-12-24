// The inventory window: its frame, mounting, the cargo bar and jettisoning.
//
// Retail: freelancer.exe, class NN_Inventory.

#include "NNInventoryInternal.h"

#include "Interface/Controls/CargoBarControl.h"
#include "BaseMarket.h"
#include "NNCommodityByBase.h"
#include "Core/Player.h"
#include "Core/GameOptions.h"
#include "GameFlow/ObjectShip.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/WeaponGroups.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"              // g_Server
#include "Interface/UISounds.h"
#include "GameFlow/LocationController.h"
#include "GameFlow/NavBar.h"
#include "NNDealer.h"
#include "NeuroNet/NNMainButton.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"              // NNMainButtonSetPanelOrigin, NNMainButtonClosePanel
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
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Common/DecompExtended.h"
#include "Decomp/TextBuffer.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"

#include "Common/Archetype.h"
#include "Common/Constants.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Server/Pub.h"
#include "Common/INIReader.h"
#include "Resources/StringIDs.h"

#include <windows.h>

#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    CWinfactory<CNNInventory> s_NNInventoryFactory("NN_Inventory");
    constexpr float JETTISON_COOLDOWN_SECONDS = 1.0f;
    constexpr unsigned HOVERED_ROW_DRAW_LAYER = 1;
    constexpr unsigned SELECTED_ROW_DRAW_LAYER = 2;
    // The smallest part of the cargo bar for the item under the cursor.
    constexpr float MIN_HOVERED_CARGO_FILL = 0.025f;

    // [WeaponGroups] ammo_guns_join_on_mount: also guns that need ammo join the first weapon group.
    bool s_AmmoGunsJoinOnMount = false;
    // [Inventory] cargo_space_decimals.
    bool s_CargoSpaceDecimals = false;
} // namespace

// Only guns that need no ammo, unless ammo_guns_join_on_mount is set.
void JoinFirstWeaponGroup(GameArchetypeID archID, const char* hardpoint)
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

namespace
{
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
                           "true: tooltip of the cargo bar shows free and total cargo space with "
                           "decimals (12.5). false: whole units."),
        DecompExtended::Bool("WeaponGroups", "ammo_guns_join_on_mount", &s_AmmoGunsJoinOnMount,
                           false, DecompExtended::SIDE_CLIENT,
                           "true: guns that need ammunition (missile and torpedo launchers) also "
                           "join the first weapon group when they are mounted at a dealer or "
                           "from the cargo hold. false: only guns without ammunition do."),
    };

    DecompExtended::Registration s_InventoryKeysRegistration(INVENTORY_KEYS);
} // namespace

// The filter of the player's own inventory when it opens again.
NNItemFilter g_NNInventoryLastMode = NN_FILTER_WEAPONS;

const VoiceLineID NN_VOICE_MOUNTED_ID = (VoiceLineID)CreateID("mounted");

namespace
{
    const VoiceLineID NN_VOICE_NO_PLACE_TO_MOUNT_ID = (VoiceLineID)CreateID("no_place_to_mount");
    const VoiceLineID NN_VOICE_CARGO_JETTISONED_ID = (VoiceLineID)CreateID("cargo_jettisoned");
} // namespace

const GameArchetypeID NANOBOT_ARCH_ID = (GameArchetypeID)CreateID("ge_s_repair_01");

const GameArchetypeID SHIELD_BATTERY_ARCH_ID = (GameArchetypeID)CreateID("ge_s_battery_01");

const VoiceLineID NN_VOICE_INSUFFICIENT_CARGO_SPACE_ID = (VoiceLineID)CreateID("insufficient_cargo_space");

bool NNIsFixedEquipment(GameArchetypeID archID)
{
    const CGoodInfo* const good = GoodList::FindByArchetype(archID);
    return good != nullptr && good->Price == 0.0f;
}

// Items without a name or a good are not listed. The original also hides items with a market price
// of 0 while docked.
// Retail: 0x0047e460
NNItemFilter NNItemFilterMode(GameArchetypeID archID)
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

bool NNItemNeedsHardpoint(GameArchetypeID archID)
{
    if (archID == NO_ARCHETYPE_ID)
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

// Retail: 0x0047e440
NNItemFilter CNNInventory::GetItemFilterMode(const EquipDesc* desc)
{
    if (desc == nullptr)
        return NN_FILTER_NONE;
    return NNItemFilterMode(desc->ArchID);
}

// A launcher in the hold also counts.
// Retail: 0x00482d80
bool NNListHasLauncherFor(const EquipDescList* list, GameArchetypeID ammoArchID)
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
        if (ammo != nullptr && ammo->GetID() == ammoArchID)
            return true;
    }
    return false;
}

// Retail: 0x00477cf0
CNNInventory::CNNInventory()
{
    m_PendingMountHardpoint.Clear();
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

    if (GetPlayerShipArchetypeID() == NO_ARCHETYPE_ID && m_InventoryScroll != nullptr)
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
        Dealer->m_ShownInfoArchID = NO_ARCHETYPE_ID;
        Dealer->m_ShownInfoIDs = 0;
    }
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
    if (m_HoveredCargoVolume != 0 || Dealer == nullptr || Dealer->m_TransferItemArchID == NO_ARCHETYPE_ID)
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
                                                    GetPlayerConnectionID());
    m_JettisonCooldown = JETTISON_COOLDOWN_SECONDS;
    NNVoiceEnqueue(NN_VOICE_CARGO_JETTISONED_ID, false);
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
    info.SetCaption(m_TextScratch);
    info.IDsAlt = IDS_CARGO_SPACE;
    info.IDs = IDS_CARGO_SPACE;
    info.PlaceAt(*m_FullCargoBar->GetMeshHolder().GetPosition(), m_FullCargoBar->HalfExtents);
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
    const std::wstring caption = GetIDsText((unsigned)control->GetToolTipIDs()) +
                                 GetIDsText(mounted ? IDS_MOUNTED : IDS_CARGO);

    ToolTipHoverInfo info;
    info.SetCaption(caption.c_str());
    info.IDsAlt = (int)reinterpret_cast<intptr_t>(control);
    info.IDs = 0;
    const CWireStaticControl* const wire = static_cast<const CWireStaticControl*>(m_Rows[row].IconFrame);
    info.PlaceAt(wire->GetWireCenter(), wire->HalfExtents);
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
        NNMainButtonClosePanel();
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

    const GameArchetypeID archID = item->ArchID;
    NNMainButtonClosePanel();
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
        Dealer->m_ShownInfoArchID = NO_ARCHETYPE_ID;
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
        if (item->ArchID != NO_ARCHETYPE_ID)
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
            NNVoiceEnqueue(NN_VOICE_INSUFFICIENT_CARGO_SPACE_ID, false);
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
            NNVoiceEnqueue(NN_VOICE_NO_PLACE_TO_MOUNT_ID, false);
            return;
        }
        CacheString newHardpoint;
        newHardpoint.Value = StringAlloc(hardpoint, false);
        item->SetHardpoint(newHardpoint);
        item->SetEquipped(true);
        NNVoiceEnqueue(NN_VOICE_MOUNTED_ID, false);

        InventoryShipModel::PlayMountSound(item->ArchID);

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
