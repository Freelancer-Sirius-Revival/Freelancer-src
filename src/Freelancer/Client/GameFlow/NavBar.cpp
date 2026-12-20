// NavBar: the base-side hotspot bar (room-switch buttons, service tabs, maneuver frame) and the
// slide / scale animation that opens the news, mission, repair and ship-trader windows. The
// class is declared in NavBar.h.
//
// Retail: freelancer.exe, Client\GF\NavBar.cpp.

#include "NavBar.h"

#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Common/Graphics/FadeToBlack.h"
#include "GF.h"
#include "CharacterObject.h"
#include "ObjectShip.h"
#include "GameFlow/Thorn/Script.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUD_Maneuvers.h"
#include "Common/Hierarchy.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Mouse.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "LocationController.h"
#include "MirrorPropertyBucket.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NeuroNet/Economy/NNInventory.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "NeuroNet/Economy/NNRepair.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "RoomControl.h"
#include "RoomControlHotspot.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Universe.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <string.h>

CWinfactory<CNavBar> g_NavBarFactory("NavBar");

// Helpers local to this file.
namespace
{
    // Lets the mouse pick control and everything under it, or no part of it. The flag is
    // consulted by picking only (Win3DPick, Win3DPickWithin), so drawing is unaffected.
    void SetPickableWithChildren(CWin3D* control, bool pickable)
    {
        if (pickable)
            control->Flags = (unsigned char)(control->Flags | WIN3D_PICKABLE);
        else
            control->Flags = (unsigned char)(control->Flags & ~WIN3D_PICKABLE);
        for (CWin3D* child = control->GetChildHead(); child != nullptr; child = child->GetNextSibling())
            SetPickableWithChildren(child, pickable);
    }

    // MakeScaledBackground's lazily acquired 3DMathEngine.
    CI3DMathEngine* s_NavBarMath = nullptr;

    // Room buttons keep the tooltip ID in the low word while a fade is pending.
    int const ROOM_FADE_PENDING = 0x10000;
    int const TOOLTIP_ID_MASK = 0xffff;

    int const CONTROLS_PER_KIND = 9;
    int const ROOM_BUTTON_LAYOUT_LIMIT = 5;
    int const SERVICE_TAB_LAYOUT_LIMIT = 3;

    // The duration of every slide and scale ([Interface] base_bar_animation_time), and the
    // layout delay.
    float s_AnimSeconds = 0.3f;
    float const LAYOUT_DELAY = 0.25f;

    // The seconds a failed launch check's message stays in the rollover.
    constexpr float LAUNCH_ERROR_SECONDS = 8.0f;
    // LayoutTabs: the x shift of the tab group when the selected room button is the first or
    // the last one, and the drop of each service tab below the room buttons.
    constexpr float TAB_END_SHIFT = 0.01f;
    constexpr float TAB_DROP = 0.065f;
    // SetINIValue: the smallest buffer a value gets.
    constexpr size_t MIN_INI_VALUE_BUFFER = 0x80;

    const DecompExtended::Key NAV_BAR_KEYS[] = {
        DecompExtended::Float("Interface", "base_bar_animation_time", &s_AnimSeconds, 0.3f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "Time the navigation bar on a base takes to slide and scale its "
                            "buttons and service tabs in and out.")
            .Range(0.001, 60.0),
    };

    DecompExtended::Registration s_NavBarKeysRegistration(NAV_BAR_KEYS);

    // The original also holds three floats here (-0.6, -0.6, 0.6) that nothing reads.

    // The launch checks' voice messages, CreateID'd at load.
    unsigned const NAV_BAR_VOICE_NO_ENGINE = CreateID("must_have_mounted_engine_to_launch");
    unsigned const NAV_BAR_VOICE_NO_POWER =
        CreateID("must_have_mounted_power_plant_to_launch");
    unsigned const NAV_BAR_VOICE_NO_SCANNER = CreateID("must_have_mounted_scanner_to_launch");

    // Where an opened service tab slides to.
    Vector const NAV_BAR_REPAIR_TARGET = {0.0f, -0.35f, 0.0f};
    Vector const NAV_BAR_SHIP_TARGET = {0.0f, -0.35f, 0.0f};
    Vector const NAV_BAR_NEWS_TARGET = {0.0f, -0.4f, 0.0f};
    Vector const NAV_BAR_MISSION_TARGET = {0.0f, -0.4f, 0.0f};

    // The maneuver tab mesh for 1..3 service tabs.
    char const* const TAB_MESHES[SERVICE_TAB_LAYOUT_LIMIT] = {
        "Interface\\Baseside\\CITY_maneuvertab1.cmp",
        "Interface\\Baseside\\CITY_maneuvertab2.cmp",
        "Interface\\Baseside\\CITY_maneuvertab3.cmp"};

    // The tabs' x offsets for 1..3 tabs; the single tab's offset is a zero nothing writes.
    float s_NavBarTabOffset1[1] = {0.0f};
    float const TAB_OFFSET2[2] = {-0.018f, 0.018f};
    float const TAB_OFFSET3[3] = {-0.037f, 0.0f, 0.037f};
    float const* const TAB_OFFSETS[SERVICE_TAB_LAYOUT_LIMIT] = {
        s_NavBarTabOffset1, TAB_OFFSET2, TAB_OFFSET3};

    // The room buttons' x offsets for 2, 3, 4 and 5 buttons, one contiguous run (row 2 at [0],
    // row 3 at [2], row 4 at [5], row 5 at [9]). LayoutRoomButtons caps its count at 5 but walks
    // every room button, so a sixth..ninth button reads on past row 5, into four floats with the
    // bits of the original's row pointer table (a ninth button reads index 17).
    float const ROW_OFFSET_DATA[18] = {
        0.0325f, -0.0325f,                          // 2
        0.065f, 0.0f, -0.065f,                    // 3
        0.0975f, 0.0325f, -0.0325f,
        -0.0975f,                                                   // 4
        0.13f, 0.065f, 0.0f, -0.065f,
        -0.13f,                                                   // 5
        NNFloatBits(0x00668830), NNFloatBits(0x00610c1c), NNFloatBits(0x00610c24),
        NNFloatBits(0x00610c30)};                                                  // past row 5
    // Row 1: a zero nothing writes.
    float s_NavBarRowOffset1[1] = {0.0f};
    // Indexed by the room button count 1..5; [0] is never read, since a zero count walks no
    // button.
    float const* const ROW_OFFSETS[ROOM_BUTTON_LAYOUT_LIMIT + 1] = {
        nullptr, s_NavBarRowOffset1, &ROW_OFFSET_DATA[0],
        &ROW_OFFSET_DATA[2], &ROW_OFFSET_DATA[5], &ROW_OFFSET_DATA[9]};

    // The maneuver frame mesh for 1..5 room buttons.
    char const* const BOX_MESHES[ROOM_BUTTON_LAYOUT_LIMIT] = {
        "Interface\\HUD\\HUD_maneuverbox2.cmp",
        "Interface\\HUD\\HUD_maneuverbox3.cmp",
        "Interface\\HUD\\HUD_maneuverbox4.cmp",
        "Interface\\HUD\\HUD_maneuverbox5.cmp",
        "Interface\\HUD\\HUD_maneuverbox6.cmp"};

    // Tooltip ids by case-insensitive hotspot name.
    HUDNamedValue const HOTSPOT_IDS[] = {
        {"IDS_HOTSPOT_EXIT", IDS_HOTSPOT_EXIT},
        {"IDS_HOTSPOT_BAR", IDS_HOTSPOT_BAR},
        {"IDS_HOTSPOT_COMMODITYTRADER", IDS_HOTSPOT_COMMODITYTRADER},
        {"IDS_HOTSPOT_EQUIPMENTDEALER", IDS_HOTSPOT_EQUIPMENTDEALER},
        {"IDS_HOTSPOT_SHIPDEALER", IDS_HOTSPOT_SHIPDEALER},
        {"IDS_HOTSPOT_PLANETSCAPE", IDS_HOTSPOT_PLANETSCAPE},
        {"IDS_HOTSPOT_DECK", IDS_HOTSPOT_DECK},
        {"IDS_HOTSPOT_LAUNCH", IDS_HOTSPOT_LAUNCH},
        {"IDS_NN_REPAIR_YOUR_SHIP", IDS_NN_REPAIR_YOUR_SHIP},
        {"IDS_HOTSPOT_NEWSVENDOR", IDS_HOTSPOT_NEWSVENDOR},
        {"IDS_HOTSPOT_MISSIONVENDOR", IDS_HOTSPOT_MISSIONVENDOR},
        {"IDS_COMMODITYTRADER_NAME", IDS_COMMODITY_TRADER},
        {"IDS_DEALER_FRONT_DESK", IDS_DEALER_FRONT_DESK},
        {"IDS_EQUIPMENTDEALER_NAME", IDS_EQUIPMENT_DEALER},
        {"IDS_SHIPDEALER_NAME", IDS_SHIP_DEALER},
        {"IDS_EQUIPMENT_ROOM_RIGHT", IDS_CHANGE_VIEW},
        {"IDS_HOTSPOT_COMMODITYTRADER_ROOM", IDS_HOTSPOT_COMMODITYTRADER_ROOM},
        {"IDS_HOTSPOT_EQUIPMENTDEALER_ROOM", IDS_HOTSPOT_EQUIPMENTDEALER_ROOM},
        {"IDS_HOTSPOT_SHIPDEALER_ROOM", IDS_HOTSPOT_SHIPDEALER_ROOM}};

    // The current room's runtime.
    CRoomRuntime* CurrentRoomRuntime()
    {
        return GetClientCurrentLocationRuntime();
    }

    // The id of the base the player is at.
    unsigned CurrentBaseID()
    {
        return GetClientCurrentLocationBaseData()->GetBaseID();
    }

    // Tells the named window it is closed from outside; NotifyServiceWindows and
    // OnButtonClicked use it.
    void NotifyServiceWindow(char const* name)
    {
        CWin3D* const found = Win3DFindByName(name);
        if (found == nullptr)
            return;
        CWinControl* const control = found->AsWinControl();
        if (control == nullptr)
            return;
        control->SetProperty(WIN_PROP_CLOSE_FROM_OUTSIDE, 0, 0);
    }

    // A CWin3D shown and parented. False for null.
    bool IsShownAndParented(CWin3D const* window)
    {
        return window != nullptr && window->HasFlag(WIN3D_VISIBLE) && window->GetParent() != nullptr;
    }

    // The "NavBar" window as a CNavBar (the static wrappers' shared head).
    CNavBar* FindNavBar()
    {
        CWin3D* const found = Win3DFindByName("NavBar");
        if (found == nullptr)
            return nullptr;
        CWinControl* const control = found->AsWinControl();
        if (control == nullptr)
            return nullptr;
        return static_cast<CNavBar*>(control);
    }

    // The player's ship may launch: a copy of the equipment list walked for an equipped engine,
    // power plant and scanner; the first one missing is voiced and its rollover shown for 8
    // seconds, false.
    // Retail: 0x004422b0
    bool CheckLaunchEquipment()
    {
        bool engine = false;
        bool power = false;
        bool scanner = false;
        std::list<EquipDesc> const items = GetPlayerEquipDescList().GetItems();
        std::list<EquipDesc>::const_iterator it;
        for (it = items.begin(); it != items.end(); ++it)
        {
            if (!it->IsEquipped())
                continue;
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(it->GetArchID());
            if (arch == nullptr)
                continue;
            Archetype::AClassType const aClassType = arch->GetClassType();
            if (aClassType == Archetype::A_CLASS_POWER)
                power = true;
            else if (aClassType == Archetype::A_CLASS_ENGINE)
                engine = true;
            else if (aClassType == Archetype::A_CLASS_SCANNER)
                scanner = true;
        }
        if (!engine)
        {
            NNVoiceEnqueue(NAV_BAR_VOICE_NO_ENGINE, 0);
            NNRolloverShowIDsGlobal(IDS_ERR_LAUNCH_NEEDS_ENGINE, LAUNCH_ERROR_SECONDS);
            return false;
        }
        if (!power)
        {
            NNVoiceEnqueue(NAV_BAR_VOICE_NO_POWER, 0);
            NNRolloverShowIDsGlobal(IDS_ERR_LAUNCH_NEEDS_POWER_PLANT, LAUNCH_ERROR_SECONDS);
            return false;
        }
        if (!scanner)
        {
            NNVoiceEnqueue(NAV_BAR_VOICE_NO_SCANNER, 0);
            NNRolloverShowIDsGlobal(IDS_ERR_LAUNCH_NEEDS_SCANNER, LAUNCH_ERROR_SECONDS);
            return false;
        }
        return true;
    }

    // A change in the repair tab's availability also changes the layout of its neighbours.
    bool UpdateRepairButton(NavBarButton& button, bool forceDisabled)
    {
        unsigned char const disabled = CNNRepair::PlayerNeedsRepair() && !forceDisabled ? 0 : 1;
        button.Control->SetProperty(WIN_PROP_DISABLE, disabled, 0);
        bool const changed = button.Disabled != disabled;
        button.Disabled = disabled;
        return changed;
    }

    // Visiting a dealer unlocks its stock list on the base infocard.
    void RecordDealerVisit(VisitFlag dealer)
    {
        unsigned const solar = GetClientLocationBaseSolarID();
        if (solar == 0)
            return;
        unsigned char flags = GetPlayerVisitFlags(solar);
        flags |= dealer;
        SetPlayerVisitFlags(solar, flags, true);
    }

    Vector const* ServiceTarget(unsigned type)
    {
        switch (type)
        {
        case HOTSPOT_REPAIR:
            return &NAV_BAR_REPAIR_TARGET;
        case HOTSPOT_START_SHIP_DEALER:
            return &NAV_BAR_SHIP_TARGET;
        case HOTSPOT_NEWS_VENDOR:
            return &NAV_BAR_NEWS_TARGET;
        case HOTSPOT_MISSION_VENDOR:
            return &NAV_BAR_MISSION_TARGET;
        default:
            return nullptr;
        }
    }
} // namespace

// Retail: 0x0043fd00
NavBarButton::NavBarButton()
    : Disabled(0)
    , RoomSwitch(1)
    , Name()
    , IDsName(nullptr)
    , Control(nullptr)
    , Hotspot(nullptr)
    , Open(0)
    , Type(0)
{
    // Position is not written.
}

// Retail: 0x0043d6e0
CNavBar::CNavBar()
    : CWinControl()
    , CButtonMover()
    , CButtonScaler()
    , m_VirtualRoom()
    , Buttons()
    , m_INIValues()
    , m_RoomControlNames()
    , m_ButtonControlNames()
    , Current(nullptr)
    , m_FadingOut(0)
    , m_FadeTimer(0.0f)
    , m_FadingIn(0)
    , m_VirtualRoomPending(0)
    , m_VirtualRoomLocation(0)
    , m_ScriptRunning(0)
    , m_LayoutDelay(0.0f)
    , m_RepairRedirect(0)
    , m_ReturnToDesk(0)
    , m_ManeuverFrame(nullptr)
    , m_ManeuverTab(nullptr)
    , m_PendingCharacter(nullptr)
    , m_CharacterPending(0)
    , m_ScaledBackground(nullptr)
    , m_ClosingButton(nullptr)
    , m_QueuedClose(nullptr)
    , m_QueuedOpen(nullptr)
{
    // m_DefaultMesh is left unwritten (Create sets it).
}

// Retail: 0x0043da70
CNavBar::~CNavBar()
{
    DeleteScaledBackground();
    std::map<std::string, char*>::iterator it;
    for (it = m_INIValues.begin(); it != m_INIValues.end(); ++it)
        delete[] it->second;
    m_INIValues.clear();
}

// Retail: 0x0043dc40
bool CNavBar::Create(CWin3D* newParent, void* data)
{
    // "ManeuverFrame" at (0, 0.176, -0.5).
    Vector const halfExtents = {0.0f, 0.0f, 0.0f};
    Vector const startYpr = {0.0f, 0.0f, 0.0f};
    Vector const framePosition = {0.0f, 0.176f, -0.5f};
    m_ManeuverFrame = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                          "ManeuverFrame", "Interface\\HUD\\HUD_maneuverbox6.cmp",
                                          &framePosition, nullptr, &halfExtents, &startYpr);
    // "ManeuverTab" at (0, 0.282, -1.0), hidden.
    Vector const tabPosition = {0.0f, 0.282f, -1.0f};
    m_ManeuverTab = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                        "ManeuverTab", "Interface\\Baseside\\CITY_maneuvertab3.cmp",
                                        &tabPosition, nullptr, &halfExtents, &startYpr);
    m_ManeuverTab->Hide();

    // CWin3D::Create; on failure both children deleted
    // (their pointers are not cleared) and false.
    if (!CWin3D::Create(newParent, data))
    {
        if (m_ManeuverFrame != nullptr)
            CWin3D::DeleteTree(m_ManeuverFrame);
        if (m_ManeuverTab != nullptr)
            CWin3D::DeleteTree(m_ManeuverTab);
        return false;
    }

    // The layout ini through LoadINI.
    char path[0x100];
    GetFileSysPath(path, "interface\\baseside\\navbar.ini", nullptr);
    LoadINI(path);

    // The same file's [NavBar] values into m_INIValues.
    INIReader ini;
    if (ini.Open(path, false) && ini.FindHeader("NavBar") && ini.ReadValue())
    {
        do
        {
            char const* const name = ini.GetNamePtr();
            SetINIValue(name, ini.GetValueString());
        } while (ini.ReadValue());
    }

    // The mesh an unconfigured button shows.
    m_DefaultMesh = "interface\\baseside\\unknown.3db";
    return true;
}

// Use the first hotspot with state 1 as the starting point for scripted transitions.
// Retail: 0x0043dfe0
void CNavBar::OnLocationEntered()
{
    m_ReturnToDesk = 0;
    if (CurrentRoomRuntime() == nullptr)
        return;
    if (GetClientCurrentLocationBaseData() == nullptr)
        return;
    Rebuild();
    // CurrentRoomRuntime again, its result unused.
    CurrentRoomRuntime();
    // Current = the first button whose hotspot reads state 1.
    NavBarButton* found = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->Hotspot != nullptr && it->Hotspot->StateRead == 1)
        {
            found = &*it;
            break;
        }
    }
    Current = found;
    Refresh();
}

// Retail: 0x0053e4a0
void CNavBar::Slot46(unsigned /*param1*/)
{
}

// Retail: 0x0043e050
void CNavBar::Refresh()
{
    bool const virtualRoom = !m_VirtualRoom.empty();
    unsigned const location = virtualRoom ? 0 : GetClientLocationCurrentRoom();
    for (NavBarButton& button : Buttons)
    {
        if (button.RoomSwitch != 0)
        {
            bool here = button.Type == location;
            if (virtualRoom)
            {
                char const* const target = button.Hotspot->RoomSwitch;
                here = target != nullptr && strcmp(m_VirtualRoom.c_str(), target) == 0;
            }
            button.Control->SetProperty(WIN_PROP_LIT, here ? 1 : 0, 0);
        }
        else if (button.Type == HOTSPOT_FRONT_DESK)
        {
            button.Disabled = 1;
            button.Control->Disable();
        }
        else if (button.Type == HOTSPOT_REPAIR)
        {
            UpdateRepairButton(button, false);
        }
        else
        {
            button.Control->Enable();
        }
    }
    LayoutRoomButtons();
    LayoutTabs(true);
}

// Anchor the service tabs to the selected room button, shifting groups inward at the ends.
// Retail: 0x0043e210
void CNavBar::LayoutTabs(bool animate)
{
    NavBarButton* selected = nullptr;
    NavBarButton* lastRoom = nullptr;
    float shift = 0.0f;
    for (NavBarButton& button : Buttons)
    {
        if (button.RoomSwitch == 0)
            continue;
        if ((static_cast<CNNButtonControl*>(button.Control)->GetButtonBits() & BUTTON_SELECTED) != 0)
        {
            selected = &button;
            if (lastRoom == nullptr)
            {
                shift = -TAB_END_SHIFT;
                break;
            }
        }
        lastRoom = &button;
    }
    if (selected == nullptr)
        return;
    if (selected == lastRoom)
        shift = TAB_END_SHIFT;

    Vector base = {0.0f, 0.0f, 0.0f};
    selected->Control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&base), 0);

    int const count = CountEnabledTabs();
    if (count <= 0 || count > SERVICE_TAB_LAYOUT_LIMIT)
        return;
    int const tabIndex = count - 1;
    if (tabIndex > 0)
        base.x += shift;

    // The tab mesh and its offset (x, 0.295, -1.0).
    m_ManeuverTab->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(TAB_MESHES[tabIndex]), 0);
    Vector const tabPosition = {base.x, 0.295f, -1.0f};
    m_ManeuverTab->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&tabPosition), 0);

    float const* offset = TAB_OFFSETS[tabIndex];
    CButtonMover::Start(s_AnimSeconds);
    m_LayoutDelay = LAYOUT_DELAY;

    NavBarButton* deskTab = nullptr;
    NavBarButton* dealerTab = nullptr;
    for (NavBarButton& button : Buttons)
    {
        if (button.RoomSwitch != 0)
            continue;
        if (button.Disabled == 0)
        {
            if (animate)
                button.Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&base), 0);
            Vector end = {*offset + base.x, base.y - TAB_DROP, base.z};
            ++offset;
            if (animate)
                CButtonMover::AddButton(button.Control, &base, &end);
            else
                button.Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&end), 0);
            button.Position = end;
        }
        if (button.Type == HOTSPOT_FRONT_DESK)
            deskTab = &button;
        if (button.Type == HOTSPOT_START_DEALER || button.Type == HOTSPOT_START_SHIP_DEALER ||
            button.Type == HOTSPOT_START_EQUIP_DEALER)
            dealerTab = &button;
    }

    // While sliding, the desk tab starts where the dealer tab sits.
    if (animate && deskTab != nullptr && dealerTab != nullptr)
        deskTab->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&dealerTab->Position), 0);
}

// The layout stops growing at five buttons, but every room button gets an offset.
// Retail: 0x0043e4c0
void CNavBar::LayoutRoomButtons()
{
    // The room buttons, counted up to 5.
    int count = 0;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch != 0)
            ++count;
    }
    if (count > ROOM_BUTTON_LAYOUT_LIMIT)
        count = ROOM_BUTTON_LAYOUT_LIMIT;

    // Each at (offset, 0.007, 0), walking every room button.
    float const* offset = ROW_OFFSETS[count];
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch == 0)
            continue;
        Vector const position = {*offset, 0.007f, 0.0f};
        it->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&position), 0);
        ++offset;
    }

    // The frame mesh BOX_MESHES[count - 1]; with no room button the frame has no mesh.
    char const* const mesh = count > 0 ? BOX_MESHES[count - 1] : "";
    m_ManeuverFrame->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(mesh), 0);
}

// Retail: 0x0043e570
void CNavBar::RefreshRepairTab(bool force)
{
    NavBarButton* const repair = FindTab(HOTSPOT_REPAIR);
    if (repair != nullptr && UpdateRepairButton(*repair, force))
        LayoutTabs(false);
}

// Retail: 0x0043e600
void CNavBar::NotifyServiceWindows()
{
    NotifyServiceWindow("NN_Repair");
    NotifyServiceWindow("NN_ShipTrader");
    NotifyServiceWindow("NN_News");
    NotifyServiceWindow("NN_MissionVendor");
}

// Retail: 0x0043e6c0
void CNavBar::Draw()
{
    // CWinControl::Draw only while the cursor shows, no fade runs and the HUD does not block
    // picking.
    if (GetClientMouseCursorDrawFlag() == 0)
        return;
    if (m_FadingOut != 0 || m_FadingIn != 0)
        return;
    if (HUDIsMousePickBlocked())
        return;
    CWinControl::Draw();
}

// Advance room transitions and deferred clicks. A queued close runs before a queued open.
// Retail: 0x0043e700
void CNavBar::Update()
{
    CWin3D::Update();
    bool const barUp = CanUseBar();
    UpdateButtonVisibility(barUp);
    if (barUp)
    {
        if (m_ReturnToDesk != 0)
            TryReturnToDesk();
        if (m_LayoutDelay > 0.0f)
            m_LayoutDelay = (float)((double)m_LayoutDelay - GetClientFrameTimeCapped());
        else
        {
            CButtonMover::Update();
            CButtonScaler::Update();
        }
    }

    UpdateRoomTransition();
    if (m_RepairRedirect != 0 && !IsFading() && m_LayoutDelay <= 0.0f && !IsAnimating() && CanUseBar())
        TryOpenRepair();

    // A walk to a character can finish while the room is still fading in.
    if (m_CharacterPending != 0 && !IsFading() && CanUseBar())
    {
        CButtonMover::Finish();
        if (m_PendingCharacter != nullptr)
        {
            int const point[2] = {0, 0};
            m_PendingCharacter->OnHotspotClick(0, point);
            m_PendingCharacter = nullptr;
            m_CharacterPending = 0;
        }
    }

    if (!IsAnimating() && m_QueuedClose != nullptr)
    {
        NotifyServiceWindows();
        // A window can start its own closing animation during notification.
        if (!IsAnimating())
            StartServiceClose(m_QueuedClose);
        m_QueuedClose = nullptr;
        return;
    }
    if (!IsAnimating() && m_QueuedOpen != nullptr)
    {
        OpenService(m_QueuedOpen);
        m_QueuedOpen = nullptr;
    }
}

bool CNavBar::CanUseBar() const
{
    return GetClientMouseCursorDrawFlag() != 0 && !IsFading() && !g_NNScreenUp;
}

// Draw hides the whole bar. Keeping the controls visible avoids a flicker if a dealer
// opens between Update and Draw. Hidden tabs must also stop receiving mouse events.
void CNavBar::UpdateButtonVisibility(bool barUp)
{
    m_ManeuverFrame->SetProperty(WIN_PROP_HIDE, 0, 0);
    SetPickableWithChildren(m_ManeuverFrame, barUp);
    m_ManeuverTab->SetProperty(WIN_PROP_HIDE, CountEnabledTabs() != 0 ? 0 : 1, 0);
    SetPickableWithChildren(m_ManeuverTab, barUp);
    for (NavBarButton& button : Buttons)
    {
        button.Control->SetProperty(WIN_PROP_HIDE, 0, 0);
        SetPickableWithChildren(button.Control, barUp);
        if (button.Disabled != 0)
            button.Control->Disable();
    }
}

int CNavBar::CountEnabledTabs() const
{
    int count = 0;
    for (NavBarButton const& button : Buttons)
    {
        if (button.RoomSwitch == 0 && button.Disabled == 0)
            ++count;
    }
    return count;
}

NavBarButton* CNavBar::FindTab(unsigned type)
{
    for (NavBarButton& button : Buttons)
    {
        if (button.RoomSwitch == 0 && button.Type == type)
            return &button;
    }
    return nullptr;
}

NavBarButton* CNavBar::FindOpenTab()
{
    for (NavBarButton& button : Buttons)
    {
        if (button.RoomSwitch == 0 && button.Open != 0)
            return &button;
    }
    return nullptr;
}

void CNavBar::TryReturnToDesk()
{
    // An open repair tab permits the camera to return while its animation is running.
    bool repairOpen = false;
    for (NavBarButton const& button : Buttons)
    {
        if (button.RoomSwitch == 0 && button.Open != 0 && button.Type == HOTSPOT_REPAIR)
        {
            repairOpen = true;
            break;
        }
    }
    if (!repairOpen && IsAnimating())
        return;
    if (Win3DFindByName("NN_Dealer") != nullptr || Win3DFindByName("NN_ShipTrader") != nullptr)
        return;

    m_ReturnToDesk = 0;
    NavBarButton* const desk = FindTab(HOTSPOT_FRONT_DESK);
    if (desk != nullptr)
        ActivateButton(Current, desk);
}

void CNavBar::TryOpenRepair()
{
    if (!m_VirtualRoom.empty())
    {
        if (_stricmp(m_VirtualRoom.c_str(), "Equipment") != 0)
            return;
    }
    else
    {
        unsigned const location = GetClientLocationCurrentRoom();
        if (location != MakeLocationID(CurrentBaseID(), "Equipment"))
            return;
    }

    m_RepairRedirect = 0;
    NavBarButton* const repair = FindTab(HOTSPOT_REPAIR);
    if (repair != nullptr)
        OpenService(repair);
}

void CNavBar::UpdateRoomTransition()
{
    if (IsFading())
    {
        // Compare before rounding the elapsed time back to float.
        double const elapsed = GetClientFrameTimeCapped() + (double)m_FadeTimer;
        m_FadeTimer = (float)elapsed;
        if (elapsed >= (double)GetFadeDuration())
        {
            if (m_FadingOut != 0)
            {
                m_FadingOut = 0;
                CameraToDesk();
            }
            else if (m_FadingIn != 0)
            {
                m_FadingIn = 0;
                SetClientMouseCursorDrawFlag(1);
                SelectRoomButton(Current);
            }
        }
    }

    // Virtual rooms share a scene. Wait for the location change before moving the camera.
    if (m_VirtualRoomPending == 0 || m_VirtualRoomLocation == GetClientLocationCurrentRoom())
        return;
    m_VirtualRoomPending = 0;
    if (m_VirtualRoom.empty())
        return;

    CRoomRuntime* const room = CurrentRoomRuntime();
    if (_stricmp(m_VirtualRoom.c_str(), "Trader") == 0)
    {
        room->SnapCamera("Camera_Trader_Desk");
        PlacePlayerAtSetpoint("Player_Trader");
    }
    if (_stricmp(m_VirtualRoom.c_str(), "Equipment") == 0)
    {
        room->SnapCamera("Camera_Equip_Desk");
        PlacePlayerAtSetpoint("Player_Equip");
    }
    if (_stricmp(m_VirtualRoom.c_str(), "ShipDealer") == 0)
    {
        room->SnapCamera("Camera_Ship_Desk");
        PlacePlayerAtSetpoint("Player_Ship");
    }
}

// Route dealer tabs through the character when present so the conversation runs first.
// Retail: 0x0043ee80
intptr_t CNavBar::SetProperty(int msg, uintptr_t control, uintptr_t /*param3*/)
{
    // Every other msg is answered with 0 and not forwarded to CWinControl::SetProperty.
    if (msg != WIN_NOTIFY_CLICK)
        return 0;
    if (g_NNScreenUp)
        return 0;
    // Swallowed while animating or while the room camera moves.
    if (IsAnimating())
        return 1;
    CRoomRuntime* const room = CurrentRoomRuntime();
    if (room != nullptr && room->IsCameraMoving() != 0)
        return 1;

    // The button whose control was clicked; none -> 0.
    NavBarButton* button = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (reinterpret_cast<uintptr_t>(it->Control) == control)
        {
            button = &*it;
            break;
        }
    }
    if (button == nullptr)
        return 0;

    // A dealer tab clicks its dealer character when the room has one.
    if (button->RoomSwitch == 0)
    {
        int role = CHARACTER_ROLE_NONE;
        if (button->Type == HOTSPOT_START_DEALER)
            role = CHARACTER_ROLE_TRADER;
        else if (button->Type == HOTSPOT_START_SHIP_DEALER)
            role = CHARACTER_ROLE_SHIP_DEALER;
        else if (button->Type == HOTSPOT_START_EQUIP_DEALER)
            role = CHARACTER_ROLE_EQUIPMENT_DEALER;
        if (role != CHARACTER_ROLE_NONE)
        {
            CCharacterObject* const character =
                CurrentRoomRuntime()->FindCharacterByRole(role);
            if (character != nullptr)
            {
                int const point[2] = {0, 0};
                character->OnHotspotClick(0, point);
                return 1;
            }
        }
    }

    // A stateful hotspot runs its transition, anything else its action.
    if (button->Hotspot != nullptr && button->Hotspot->StateRead != 0)
    {
        if (Current == nullptr)
            Current = button;
        ActivateButton(Current, button);
        return 1;
    }
    OnButtonClicked(button);
    return 1;
}

// Retail: 0x0043efd0
void CNavBar::SaveINI(FILE* file)
{
    fprintf(file, "[NavBar]\n");
    std::map<std::string, char*>::iterator it;
    for (it = m_INIValues.begin(); it != m_INIValues.end(); ++it)
        fprintf(file, "%s = %s\n", it->first.c_str(), it->second);
    fprintf(file, "\n");
}

// Retail: 0x0043f060
bool CNavBar::SetINIValue(char const* name, char const* value)
{
    // A missing key gets a new buffer of MIN_INI_VALUE_BUFFER bytes, or of the value's size when
    // it is longer. A held buffer is replaced when a longer value may not fit it: its size is at
    // least MIN_INI_VALUE_BUFFER and at least the length of the value it holds.
    std::string const key(name);
    size_t const needed = strlen(value) + 1;
    std::map<std::string, char*>::iterator found = m_INIValues.find(key);
    if (found == m_INIValues.end())
    {
        char* const buffer = new char[needed > MIN_INI_VALUE_BUFFER ? needed : MIN_INI_VALUE_BUFFER];
        found = m_INIValues.insert(std::map<std::string, char*>::value_type(key, buffer)).first;
    }
    else if (needed > MIN_INI_VALUE_BUFFER && strlen(found->second) + 1 < needed)
    {
        delete[] found->second;
        found->second = new char[needed];
    }
    strcpy(found->second, value);
    return true;
}

// Reuse the named controls for the new room and hide any left over.
// Retail: 0x0043f2e0
void CNavBar::Rebuild()
{
    // The list emptied and the nine RoomControl /
    // ButtonControl child names queued.
    Buttons.clear();
    char controlName[0x100];
    for (int index = 1; index <= CONTROLS_PER_KIND; ++index)
    {
        sprintf(controlName, "RoomControl%d", index);
        m_RoomControlNames.push_back(std::string(controlName));
        sprintf(controlName, "ButtonControl%d", index);
        m_ButtonControlNames.push_back(std::string(controlName));
    }

    // One button per hotspot of the current room.
    RoomData* const data = CurrentRoomRuntime()->GetRoom();
    for (size_t hotspotIndex = 0; hotspotIndex < data->Hotspots.size(); ++hotspotIndex)
    {
        RoomButtonInfo const* const hotspot = data->Hotspots[hotspotIndex];

        // A hotspot of another virtual room is skipped, except the
        // Deck / Planetscape ones outside any virtual room.
        if (hotspot->VirtualRoom != nullptr && m_VirtualRoom.compare(hotspot->VirtualRoom) != 0)
        {
            if (_stricmp(hotspot->VirtualRoom, "Deck") != 0 &&
                _stricmp(hotspot->VirtualRoom, "Planetscape") != 0)
                continue;
            if (m_VirtualRoom.size() != 0)
                continue;
        }

        // A news hotspot only with news at this base.
        if (hotspot->Behavior == HOTSPOT_NEWS_VENDOR)
        {
            MirrorPropertyBucket<NewsBroadcastProperties>* const news =
                GetClientLocationBaseNews(CurrentRoomRuntime()->GetBaseID());
            int newsCount = 0;
            MetaNode<NewsBroadcastProperties>* node = nullptr;
            while (news->List.Traverse(node, true))
                ++newsCount;
            if (newsCount == 0)
                continue;
        }

        // A room button for a set_virtual_room or room_switch hotspot
        // (the latter selected when it names this room), else a tab of the hotspot's behaviour.
        NavBarButton* button = nullptr;
        if (hotspot->SetVirtualRoom != nullptr && hotspot->RoomSwitch != nullptr)
        {
            unsigned const location = MakeLocationID(CurrentBaseID(), hotspot->RoomSwitch);
            button = AddButton(location, 0, 1, hotspot->SetVirtualRoom, hotspot->Name);
        }
        else if (hotspot->RoomSwitch != nullptr)
        {
            int const thisRoom = strcmp(hotspot->RoomSwitch, data->Nickname) == 0 ? 1 : 0;
            unsigned const location = MakeLocationID(CurrentBaseID(), hotspot->RoomSwitch);
            button = AddButton(location, thisRoom, 1, hotspot->RoomSwitch, hotspot->Name);
        }
        else
        {
            button = AddButton((unsigned)hotspot->Behavior, 0, 0, hotspot->Name,
                               hotspot->Name);
        }
        if (button == nullptr)
            continue;

        button->Hotspot = hotspot;
        if (hotspot->RoomSwitch != nullptr && m_VirtualRoom.compare(hotspot->RoomSwitch) == 0)
            Current = button;
    }

    // The launch tab in the Cityscape / Deck / Planetscape rooms outside
    // any other virtual room, with a ship to launch.
    char const* const nickname = data->Nickname;
    if (strcmp(nickname, "Cityscape") == 0 || strcmp(nickname, "Deck") == 0 ||
        strcmp(nickname, "Planetscape") == 0)
    {
        if (m_VirtualRoom.size() == 0 || strcmp(m_VirtualRoom.c_str(), "Deck") == 0 ||
            strcmp(m_VirtualRoom.c_str(), "Planetscape") == 0)
        {
            if (GetPlayerShipArchetypeID() != 0)
                AddButton(HOTSPOT_LAUNCH, 0, 0, "IDS_HOTSPOT_LAUNCH", "IDS_HOTSPOT_LAUNCH");
        }
    }

    // Every unused child reset to the default mesh, no tooltip,
    // hidden and disabled; both name queues emptied (ButtonControl first).
    std::list<std::string>::iterator name;
    for (name = m_ButtonControlNames.begin(); name != m_ButtonControlNames.end(); ++name)
    {
        CWinControl* const control = FindChild(name->c_str());
        if (control == nullptr)
            continue;
        control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(m_DefaultMesh), 0);
        control->SetProperty(WIN_PROP_TOOL_TIP, 0, 0);
        control->Hide();
        control->Disable();
    }
    m_ButtonControlNames.clear();
    for (name = m_RoomControlNames.begin(); name != m_RoomControlNames.end(); ++name)
    {
        CWinControl* const control = FindChild(name->c_str());
        if (control == nullptr)
            continue;
        control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(m_DefaultMesh), 0);
        control->SetProperty(WIN_PROP_TOOL_TIP, 0, 0);
        control->Hide();
        control->Disable();
    }
    m_RoomControlNames.clear();
}

// Retail: 0x0043f8e0
NavBarButton* CNavBar::AddButton(unsigned type, int /*param2*/, unsigned char roomSwitch,
                                 char const* name, char const* idsName)
{
    // These names are always room buttons.
    if (strcmp(name, "Cityscape") == 0 || strcmp(name, "Deck") == 0 ||
        strcmp(name, "Planetscape") == 0 || strcmp(name, "IDS_HOTSPOT_DECK") == 0 ||
        strcmp(name, "IDS_HOTSPOT_PLANETSCAPE") == 0)
        roomSwitch = 1;

    // Room buttons take the next "ButtonControlN", tabs the next
    // "RoomControlN" (the queue's front, popped). A room with more than nine of either (modded
    // room data) gets no button for the rest, as for a missing child.
    std::string controlName;
    if (roomSwitch != 0)
    {
        if (m_ButtonControlNames.empty())
            return nullptr;
        controlName = m_ButtonControlNames.front();
        m_ButtonControlNames.pop_front();
    }
    else
    {
        if (m_RoomControlNames.empty())
            return nullptr;
        controlName = m_RoomControlNames.front();
        m_RoomControlNames.pop_front();
    }

    // A type of -1 becomes the location name of this base.
    if (type == 0xffffffff)
        type = MakeLocationID(CurrentBaseID(), name);

    // The child; none -> null.
    CWinControl* const control = FindChild(controlName.c_str());
    if (control == nullptr)
        return nullptr;

    // Pushed to the front.
    Buttons.push_front(NavBarButton());
    NavBarButton* const button = &Buttons.front();
    button->IDsName = idsName;
    button->Name = name;
    button->RoomSwitch = roomSwitch;
    button->Type = type;
    button->Control = control;

    // Its tooltip ids from HOTSPOT_IDS, FDUMP when unknown.
    int ids = 0;
    if (!HOTSPOT_IDS->Lookup(button->IDsName, &ids, sizeof(HOTSPOT_IDS) / sizeof(HOTSPOT_IDS[0])))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown HotspotName = '%s'\n", __FILE__, __LINE__, button->IDsName);
    }

    // Shown, the tooltip (a ship dealer hotspot on an equipment dealer tab says
    // "equipment dealer"), the ids kept as the control's user data, tabs set spinning.
    button->Control->Show();
    button->Control->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);
    if (ids == IDS_HOTSPOT_SHIPDEALER && type == HOTSPOT_START_EQUIP_DEALER)
        button->Control->SetProperty(WIN_PROP_TOOL_TIP, IDS_HOTSPOT_EQUIPMENTDEALER, 0);
    button->Control->SetUserData(ids);
    if (roomSwitch == 0)
        button->Control->SetProperty(BUTTON_PROP_SPIN, 1, 0);

    // Its mesh from m_INIValues; without an entry the default mesh, and
    // the path the control reports recorded under the hotspot name.
    std::map<std::string, char*>::iterator found = m_INIValues.find(button->Name);
    if (found != m_INIValues.end())
    {
        button->Control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(found->second), 0);
    }
    else
    {
        button->Control->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(m_DefaultMesh), 0);
        char meshPath[0x100];
        button->Control->SetProperty(WIN_PROP_GET_MESH_PATH,
                                     reinterpret_cast<uintptr_t>(meshPath), sizeof(meshPath));
        SetINIValue(button->Name.c_str(), meshPath);
    }
    return button;
}

// The first call starts the fade. After the camera move and fade-in, Update calls again to rebuild.
// Retail: 0x0043fd30
void CNavBar::SelectRoomButton(NavBarButton* button)
{
    // Current is null when the bar is rebuilt for a new location during the fade and no button
    // reads state 1; nothing is selected then.
    if (button == nullptr)
        return;

    // The room already entered -> nothing. The launch tab has no hotspot.
    char const* const targetRoom =
        button->Hotspot != nullptr ? button->Hotspot->RoomSwitch : nullptr;
    if (targetRoom != nullptr && strcmp(m_VirtualRoom.c_str(), targetRoom) == 0)
        return;

    CWinControl* const control = button->Control;
    if ((control->GetUserData() & ROOM_FADE_PENDING) == 0)
    {
        control->SetUserData(control->GetUserData() | ROOM_FADE_PENDING);
        Current = button;
        SetFadeTarget(1.0f, (float)(1.0 / (double)GetFadeDuration()));
        m_FadingOut = 1;
        m_FadeTimer = 0.0f;
        CurrentRoomRuntime()->ClearCameraMoving();
        SetClientMouseCursorDrawFlag(0);
        NotifyServiceWindows();
        return;
    }

    // Clear the entire upper word when the fade finishes.
    control->SetUserData(control->GetUserData() & TOOLTIP_ID_MASK);
    RoomButtonInfo const* const hotspot = button->Hotspot;
    if (hotspot != nullptr && hotspot->RoomSwitch != nullptr)
        m_VirtualRoom.assign(hotspot->RoomSwitch);
    else
        m_VirtualRoom.erase();
    Current = nullptr;
    Rebuild();
    Refresh();
}

// Retail: 0x0043ffa0
void CNavBar::CameraToDesk()
{
    // Current is null when the bar is rebuilt for a new location during the fade and no button
    // reads state 1; the room's default camera is used then.
    NavBarButton* const button = Current;
    CRoomRuntime* const room = CurrentRoomRuntime();
    RoomButtonInfo const* const hotspot = button != nullptr ? button->Hotspot : nullptr;
    bool defaultCamera = true;
    if (hotspot != nullptr && hotspot->RoomSwitch != nullptr)
    {
        char const* const targetRoom = hotspot->RoomSwitch;
        if (_stricmp(targetRoom, "Trader") == 0)
        {
            room->SnapCamera("Camera_Trader_Desk");
            PlacePlayerAtSetpoint("Player_Trader");
            defaultCamera = false;
        }
        else if (_stricmp(targetRoom, "Equipment") == 0)
        {
            room->SnapCamera("Camera_Equip_Desk");
            PlacePlayerAtSetpoint("Player_Equip");
            defaultCamera = false;
        }
        else if (_stricmp(targetRoom, "ShipDealer") == 0)
        {
            room->SnapCamera("Camera_Ship_Desk");
            PlacePlayerAtSetpoint("Player_Ship");
            defaultCamera = false;
        }
        else if (_stricmp(targetRoom, "Planetscape") != 0 && _stricmp(targetRoom, "Deck") != 0)
        {
            // Another room keeps its camera.
            defaultCamera = false;
        }
    }
    if (defaultCamera)
        room->SnapCamera("Camera_0");

    // Fade back in.
    SetFadeTarget(0.0f, (float)(1.0 / (double)GetFadeDuration()));
    m_FadingIn = 1;
    m_FadeTimer = 0.0f;
}

// Retail: 0x004400d0
void CNavBar::OpenService(NavBarButton* button)
{
    if (IsAnimating())
    {
        m_QueuedOpen = button;
        return;
    }
    NNMainButtonOnModalOpen();
    PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);

    // CB-204. Requesting the desk camera here would pause the repair tab for two seconds.
    Vector const* const target = ServiceTarget(button->Type);
    if (target == nullptr)
        return;
    button->Open = 1;
    button->Control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&button->Position), 0);
    CButtonMover::Start(s_AnimSeconds);
    CButtonMover::AddButton(button->Control, &button->Position, target);
}

// Retail: 0x00440260
void CNavBar::CloseService(NavBarButton* button)
{
    if (IsAnimating())
    {
        m_QueuedClose = button;
        return;
    }
    StartServiceClose(button);
}

void CNavBar::StartServiceClose(NavBarButton* button)
{
    m_ClosingButton = button;
    PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);
    MakeServiceBackground(button->Type, 1.0f);
    float const scale = ServiceScale(button->Type);
    CButtonScaler::Start(s_AnimSeconds);
    CButtonScaler::AddButton(m_ScaledBackground, 1.0f, scale);
}

// Retail: 0x00440410
float CNavBar::ServiceScale(unsigned type)
{
    switch (type)
    {
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    case HOTSPOT_REPAIR:
        return 0.08f;
    case HOTSPOT_START_SHIP_DEALER:
        return 0.05f;
    default:
        return 1.0f;
    }
}

// Retail: 0x00440460
void CNavBar::MakeServiceBackground(unsigned type, float scale)
{
    // The type's background mesh and position; other types none.
    switch (type)
    {
    case HOTSPOT_REPAIR:
    {
        Vector const position = {0.0f, 0.0f, -1.1f};
        MakeScaledBackground(scale, "Interface\\NeuroNet\\Inventory\\repair_bakgrnd.cmp",
                             &position);
        return;
    }
    case HOTSPOT_START_SHIP_DEALER:
    {
        Vector const position = {0.0f, -0.086f, -1.288f};
        MakeScaledBackground(scale, "Interface\\NeuroNet\\Inventory\\INV_biginforcard_center.cmp",
                             &position);
        return;
    }
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    {
        Vector const position = {0.0f, -0.1f, -1.498f};
        MakeScaledBackground(scale, "Interface\\NeuroNet\\NewsVendor\\NEWS_background.cmp",
                             &position);
        return;
    }
    default:
        return;
    }
}

// After shrinking, slide the tab home. After growing, open the service window.
// Retail: 0x00440560
void CNavBar::OnScaleFinished()
{
    bool const closing = m_ClosingButton != nullptr;
    DeleteScaledBackground();
    if (closing)
    {
        Vector const* const target = ServiceTarget(m_ClosingButton->Type);
        if (target == nullptr)
            return;

        // Repair stays marked open until the tab accepts clicks again.
        bool const repair = m_ClosingButton->Type == HOTSPOT_REPAIR;
        CButtonMover::Start(s_AnimSeconds);
        if (!repair)
            m_ClosingButton->Open = 0;
        CButtonMover::AddButton(m_ClosingButton->Control, target, &m_ClosingButton->Position);
        m_ClosingButton->Disabled = 0;
        m_ClosingButton->Control->Enable();
        if (repair)
            m_ClosingButton->Open = 0;
        return;
    }

    NavBarButton* const button = FindOpenTab();
    if (button == nullptr)
        return;
    switch (button->Type)
    {
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    {
        NNMainButtonOnModalOpen();
        CRoomRuntime* const room = CurrentRoomRuntime();
        if (room != nullptr)
            room->NotifyControllers(-1, 3, (int)button->Type);
        return;
    }
    case HOTSPOT_REPAIR:
    {
        CWin3D* const repair = WinFactoryCreate("NN_Repair", "NN_Repair", nullptr, nullptr);
        if (repair == nullptr)
            return;
        float const position[3] = {0.0f, 0.0f, -1.1f};
        static_cast<CWinControl*>(repair)->SetProperty(
            WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(position), 0);
        return;
    }
    case HOTSPOT_START_SHIP_DEALER:
    {
        RecordDealerVisit(VISIT_SHIPS);
        WinFactoryCreate("NN_ShipTrader", "NN_ShipTrader", nullptr, nullptr);
        ToggleDealerTabs(true);
        return;
    }
    default:
        return;
    }
}

// Finish closing a service or start growing the background for the newly opened tab.
// Retail: 0x004408b0
void CNavBar::OnMoveFinished()
{
    if (m_ClosingButton != nullptr)
    {
        if (m_ClosingButton->Type == HOTSPOT_START_SHIP_DEALER)
            ToggleDealerTabs(false);
        m_ClosingButton = nullptr;
        RefreshRepairTab(false);
        return;
    }

    DeleteScaledBackground();
    NavBarButton* const button = FindOpenTab();
    if (button == nullptr)
        return;

    float const scale = ServiceScale(button->Type);
    MakeServiceBackground(button->Type, scale);
    CButtonScaler::Start(s_AnimSeconds);
    CButtonScaler::AddButton(m_ScaledBackground, scale, 1.0f);
    button->Disabled = 1;
    button->Control->Disable();
}

// Repairs open immediately in Equipment. Otherwise TryOpenRepair waits for the room
// transition to finish. Set the redirect after dispatch because each click clears it.
void CNavBar::OpenRepairAtEquipmentDealer(NavBarButton* repair)
{
    NNMainButtonOnModalOpen();
    unsigned const location = MakeLocationID(CurrentBaseID(), "Equipment");
    bool const physicalRoom = m_VirtualRoom.empty() && location != 0;
    bool const inEquipment = physicalRoom ? GetClientLocationCurrentRoom() == location
                                          : _stricmp(m_VirtualRoom.c_str(), "Equipment") == 0;
    if (inEquipment)
    {
        OpenService(repair);
        return;
    }

    for (NavBarButton& button : Buttons)
    {
        if (button.RoomSwitch == 0)
            continue;

        if (physicalRoom)
        {
            if (button.Type != location)
                continue;
            OnButtonClicked(&button);
        }
        else
        {
            // Virtual rooms share a location ID. Match the destination by name.
            char const* const target = button.Hotspot->RoomSwitch;
            if (target == nullptr || strcmp(target, "Equipment") != 0)
                continue;
            SelectRoomButton(&button);
        }
        m_RepairRedirect = 1;
        return;
    }

    // Some bases enter Equipment through set_virtual_room on another room's button.
    for (NavBarButton& button : Buttons)
    {
        if (button.RoomSwitch == 0)
            continue;
        char const* const target = button.Hotspot->SetVirtualRoom;
        if (target == nullptr || strcmp(target, "Equipment") != 0)
            continue;

        m_LayoutDelay = LAYOUT_DELAY;
        OnButtonClicked(&button);
        m_RepairRedirect = 1;
        return;
    }
}

// Run the button action. Launch can destroy the bar before this call returns.
// Retail: 0x00440ac0
void CNavBar::OnButtonClicked(NavBarButton* button)
{
    m_RepairRedirect = 0;
    CRoomRuntime* const room = CurrentRoomRuntime();
    RoomButtonInfo const* const hotspot = button->Hotspot;

    if (hotspot != nullptr && hotspot->Behavior == HOTSPOT_VIRTUAL_ROOM)
    {
        SelectRoomButton(button);
        return;
    }

    // The current location's own button leaves a virtual room.
    unsigned const type = button->Type;
    if (type != 0 && type == GetClientLocationCurrentRoom())
    {
        if (m_VirtualRoom.empty())
            return;
        m_VirtualRoom.erase();
        SelectRoomButton(button);
        return;
    }

    // Apply set_virtual_room only after the new location loads.
    if (button->RoomSwitch != 0 && type != 0 && hotspot != nullptr)
    {
        m_VirtualRoom.erase();
        if (hotspot->SetVirtualRoom != nullptr)
        {
            m_VirtualRoom.assign(hotspot->SetVirtualRoom);
            m_VirtualRoomPending = 1;
            m_VirtualRoomLocation = GetClientLocationCurrentRoom();
        }
        room->NotifyControllers(-1, 3, (int)button->Type);
        NotifyServiceWindows();
        return;
    }

    switch (type)
    {
    case HOTSPOT_NEWS_VENDOR:
    case HOTSPOT_MISSION_VENDOR:
    {
        if (button->Open == 0)
        {
            NotifyServiceWindows();
            CloseOpenService();
            OpenService(button);
            return;
        }
        NotifyServiceWindow(type == HOTSPOT_NEWS_VENDOR ? "NN_News" : "NN_MissionVendor");
        CloseService(button);
        return;
    }
    case HOTSPOT_LAUNCH:
    {
        if (!CheckLaunchEquipment() || GetPlayerShipArchetypeID() == 0)
            return;
        CObjectShip* const ship = GFObjectShip();
        if (ship != nullptr)
            ship->PlayLaunchScript();
        else
            RequestGameflowMissionBriefing();
        DestroyBar(); // May delete this bar.
        return;
    }
    case HOTSPOT_START_DEALER:
    case HOTSPOT_START_EQUIP_DEALER:
    {
        RecordDealerVisit(type == HOTSPOT_START_DEALER ? VISIT_COMMODITIES : VISIT_EQUIPMENT);
        NNInventoryOpenDealer(type == HOTSPOT_START_DEALER ? TRADE_MODE_COMMODITY : TRADE_MODE_EQUIPMENT,
                              nullptr, nullptr, 0);
        return;
    }
    case HOTSPOT_FRONT_DESK:
    case HOTSPOT_MOVE_RIGHT:
    case HOTSPOT_MOVE_LEFT:
        return;
    case HOTSPOT_START_SHIP_DEALER:
    {
        if (button->Open == 0)
        {
            OpenService(button);
            return;
        }
        NotifyServiceWindow("NN_ShipTrader");
        CloseService(button);
        return;
    }
    case HOTSPOT_REPAIR:
    {
        if (button->Open != 0)
        {
            NotifyServiceWindow("NN_Repair");
            CloseService(button);
            return;
        }
        OpenRepairAtEquipmentDealer(button);
        return;
    }
    default:
    {
        if (IsShownAndParented(Win3DFindByName("NN_Inventory")))
            HUDPostCommand(USER_INVENTORY_CLOSE, 0);
        room->NotifyControllers(-1, 3, (int)button->Type);
        return;
    }
    }
}

// Try the scripted state transition first. Otherwise start a camera move or act immediately.
// Retail: 0x00441700
void CNavBar::ActivateButton(NavBarButton* from, NavBarButton* to)
{
    NNToolTipHideGlobal();
    Current = to;
    if (to->Hotspot == nullptr)
    {
        OnButtonClicked(Current);
        return;
    }

    // from's state_transition naming to's state ("%d,") runs the
    // script named after that prefix (the prefix is assumed to lead the entry).
    char stateKey[8];
    sprintf(stateKey, "%d,", (int)to->Hotspot->StateRead);
    for (int index = 0; index < (int)(sizeof(from->Hotspot->StateTransition) /
                                      sizeof(from->Hotspot->StateTransition[0]));
         ++index)
    {
        char const* const transition = from->Hotspot->StateTransition[index];
        if (transition != nullptr && strstr(transition, stateKey) != nullptr)
        {
            StartScript(transition + strlen(stateKey), 0, 0);
            return;
        }
    }

    // Else to's behaviour moves the camera; a track that does not start falls back to the
    // button's action.
    CRoomRuntime* const room = CurrentRoomRuntime();
    int const behavior = to->Hotspot->Behavior;
    switch (behavior)
    {
    case HOTSPOT_START_EQUIP_DEALER:
    {
        // The bar camera.
        NNMainButtonOnModalOpen();
        NotifyServiceWindows();
        room->SetCameraMoveSkippable(1);
        // A camera move that still runs from an earlier click counts as started: its end opens
        // the dealer (the same below for the other dealers).
        if (room->IsCameraMoving() != 0 ||
            room->TrackCamera("Camera_Track_1", &CNavBar::ScriptDone, this, nullptr))
        {
            SetClientMouseCursorDrawFlag(0);
            ToggleDealerTabs(true);
            m_ReturnToDesk = 1;
            return;
        }
        ToggleDealerTabs(true);
        m_ReturnToDesk = 1;
        OnButtonClicked(Current);
        return;
    }
    case HOTSPOT_START_DEALER:
    case HOTSPOT_START_SHIP_DEALER:
    {
        // The wide camera (the trader's inside a virtual room, for HOTSPOT_START_DEALER).
        if (behavior != HOTSPOT_START_SHIP_DEALER)
            NNMainButtonOnModalOpen();
        char const* camera = "Camera_Wide";
        if (m_VirtualRoom.size() != 0 && to->Hotspot->Behavior == HOTSPOT_START_DEALER)
            camera = "Camera_Trader_Wide";
        room->SetCameraMoveSkippable(1);
        if (room->IsCameraMoving() == 0 &&
            !room->TrackCamera(camera, &CNavBar::ScriptDone, this, nullptr))
        {
            OnButtonClicked(Current);
            return;
        }
        SetClientMouseCursorDrawFlag(0);
        m_ReturnToDesk = 1;
        if (to->Hotspot->Behavior != HOTSPOT_START_SHIP_DEALER)
            ToggleDealerTabs(true);
        return;
    }
    case HOTSPOT_FRONT_DESK:
    {
        // The desk camera of the virtual room; a shown dealer with a shown
        // inventory closes it; NN_ShipTrader told; the room camera released.
        char const* camera = "Camera_0";
        if (m_VirtualRoom.size() != 0)
        {
            if (_stricmp(m_VirtualRoom.c_str(), "Trader") == 0)
                camera = "Camera_Trader_Desk";
            else if (_stricmp(m_VirtualRoom.c_str(), "Equipment") == 0)
                camera = "Camera_Equip_Desk";
            else if (_stricmp(m_VirtualRoom.c_str(), "ShipDealer") == 0)
                camera = "Camera_Ship_Desk";
        }
        if (IsShownAndParented(Win3DFindByName("NN_Dealer")) &&
            IsShownAndParented(Win3DFindByName("NN_Inventory")))
            HUDPostCommand(USER_INVENTORY_CLOSE, 0);
        NotifyServiceWindow("NN_ShipTrader");
        room->SetCameraMoveSkippable(1);
        room->ClearCameraMoving();
        if (!room->TrackCamera(camera, &CNavBar::ScriptDone, this, nullptr))
        {
            OnButtonClicked(Current);
            return;
        }
        SetClientMouseCursorDrawFlag(0);
        ToggleDealerTabs(false);
        m_ReturnToDesk = 0;
        return;
    }
    case HOTSPOT_MOVE_RIGHT:
    case HOTSPOT_MOVE_LEFT:
    {
        // The scripted camera track.
        room->SetCameraMoveSkippable(0);
        if (room->TrackScriptCamera(0, &CNavBar::ScriptDone, this, nullptr, 1))
            return;
        OnButtonClicked(Current);
        return;
    }
    default:
        OnButtonClicked(Current);
        return;
    }
}

// Retail: 0x00441a40
void CNavBar::ToggleDealerTabs(bool showDesk)
{
    // The last desk tab and the last dealer tab; both needed.
    NavBarButton* deskTab = nullptr;
    NavBarButton* dealerTab = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch != 0)
            continue;
        if (it->Type == HOTSPOT_FRONT_DESK)
            deskTab = &*it;
        else if (it->Type == HOTSPOT_START_DEALER || it->Type == HOTSPOT_START_SHIP_DEALER ||
                 it->Type == HOTSPOT_START_EQUIP_DEALER)
            dealerTab = &*it;
    }
    if (deskTab == nullptr || dealerTab == nullptr)
        return;

    Vector offset = {0.0f, 0.0f, 0.0f};
    if (showDesk)
    {
        // An open dealer tab put back; the desk tab enabled and moved
        // to the dealer tab's place; the dealer tab disabled.
        if (dealerTab->Open != 0)
        {
            dealerTab->Open = 0;
            dealerTab->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&dealerTab->Position), 0);
        }
        deskTab->Disabled = 0;
        deskTab->Control->Enable();
        dealerTab->Control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
        deskTab->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
        dealerTab->Disabled = 1;
        dealerTab->Control->Disable();
        return;
    }
    // The mirror image.
    dealerTab->Disabled = 0;
    dealerTab->Control->Enable();
    deskTab->Control->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
    dealerTab->Control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
    deskTab->Disabled = 1;
    deskTab->Control->Disable();
}

// Retail: 0x00441b90
void CNavBar::StartScript(char const* name, unsigned char fade, unsigned char letterbox)
{
    // One script at a time.
    if (m_ScriptRunning != 0)
        return;
    m_ScriptRunning = 1;
    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(CurrentRoomRuntime(), 0);
    Csys frame;
    frame.SetIdentity();
    sequence->AddScript(name, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
    sequence->SetBindMode(SCRIPT_BIND_SEQUENCE);
    sequence->SetLetterbox(letterbox != 0 ? 1 : 0);
    sequence->SetFade(fade);
    sequence->SetApplySpatial(1);
    sequence->SetRestoreCamera(0);
    sequence->SetPriority(1);
    sequence->SetCallback(&CNavBar::ScriptDone);
    sequence->SetCallbackContext(this);
    sequence->SetCallbackB(nullptr);
    sequence->Play();
    SetClientMouseCursorDrawFlag(0);
}

// Both camera moves and transition scripts resume the selected action here.
// Retail: 0x00441c40
void __cdecl CNavBar::ScriptDone(void* bar, void* /*param2*/, unsigned char /*param3*/)
{
    // Only the first argument is read.
    CNavBar* const self = static_cast<CNavBar*>(bar);
    self->m_ScriptRunning = 0;
    SetClientMouseCursorDrawFlag(1);
    if (self->Current != nullptr)
        self->OnButtonClicked(self->Current);
}

// When a dealer needs a room change, hold the click for Update to replay on arrival.
// Retail: 0x00441c70
bool CNavBar::CharacterClicked(CCharacterObject* character, int role)
{
    // Not while a click is pending; a shown
    // NN_Dealer takes it.
    if (m_CharacterPending != 0)
        return false;
    if (IsShownAndParented(Win3DFindByName("NN_Dealer")))
        return true;

    // The dealer's room -- not when already in it; its room button.
    char const* roomName = nullptr;
    if (role == CHARACTER_ROLE_EQUIPMENT_DEALER)
        roomName = "Equipment";
    else if (role == CHARACTER_ROLE_TRADER)
        roomName = "Trader";
    else if (role == CHARACTER_ROLE_SHIP_DEALER)
        roomName = "ShipDealer";
    else
        return false;
    if (_stricmp(m_VirtualRoom.c_str(), roomName) == 0)
        return false;
    NavBarButton* found = nullptr;
    std::list<NavBarButton>::iterator it;
    for (it = Buttons.begin(); it != Buttons.end(); ++it)
    {
        if (it->RoomSwitch == 0 || it->Hotspot == nullptr)
            continue;
        char const* const targetRoom = it->Hotspot->RoomSwitch;
        if (targetRoom != nullptr && strcmp(targetRoom, roomName) == 0)
        {
            found = &*it;
            break;
        }
    }
    if (found == nullptr)
        return false;

    // The click held until the walk ends (Update), the room entered. A click while a room
    // transition still runs (the cursor hidden) is not held.
    m_CharacterPending = GetClientMouseCursorDrawFlag() != 0 ? 1 : 0;
    m_PendingCharacter = character;
    if (found->Hotspot != nullptr && found->Hotspot->StateRead != 0)
    {
        if (Current == nullptr)
            Current = found;
        ActivateButton(Current, found);
        return true;
    }
    OnButtonClicked(found);
    return true;
}

void CNavBar::DeleteScaledBackground()
{
    if (m_ScaledBackground == nullptr)
        return;
    CWin3D::DeleteTree(m_ScaledBackground);
    m_ScaledBackground = nullptr;
}

// Retail: 0x00441ea0
void CNavBar::MakeScaledBackground(float scale, char const* mesh, Vector const* position)
{
    DeleteScaledBackground();

    // The "ScaledBackground" control.
    Vector const halfExtents = {0.0f, 0.0f, 0.0f};
    Vector const startYpr = {0.0f, 0.0f, 0.0f};
    m_ScaledBackground = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "ScaledBackground", mesh,
        position, nullptr, &halfExtents, &startYpr);

    // The instance's rotation reset to identity scaled by scale (its
    // translation kept), SetInstanceMatrix, UpdateInstance. No null or -1 test.
    const InstanceIndex instance = m_ScaledBackground->GetMeshHolder().EngineInstance;
    Transform xform;
    MatrixSetIdentity(xform.rotation);
    const Transform* const currentTransform = DALib::g_Engine->GetInstanceTransform(instance);
    xform.translation = currentTransform->translation;
    MathEngineCached(s_NavBarMath)->Scale(xform.rotation, xform.rotation, scale);
    DALib::g_Engine->SetInstanceMatrix(instance, &xform);
    DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
}

// Retail: 0x00442060
void CNavBar::Ensure()
{
    CWin3D* found = Win3DFindByName("NavBar");
    if (found == nullptr)
    {
        found = WinFactoryCreate("NavBar", "NavBar", nullptr, nullptr);
        if (found == nullptr)
            return;
    }
    CWinControl* const control = found->AsWinControl();
    if (control == nullptr)
        return;
    static_cast<CNavBar*>(control)->OnLocationEntered();
}

// Retail: 0x004420a0
void CNavBar::DeleteRoomControls()
{
    // For 1..9 each "RoomControl%d", then "ButtonControl%d", window that is a CWinControl is
    // deleted (no Destroy).
    char name[0x100];
    for (int index = 1; index <= CONTROLS_PER_KIND; ++index)
    {
        sprintf(name, "RoomControl%d", index);
        CWin3D* found = Win3DFindByName(name);
        if (found != nullptr)
        {
            CWinControl* const control = found->AsWinControl();
            delete control;
        }
        sprintf(name, "ButtonControl%d", index);
        found = Win3DFindByName(name);
        if (found != nullptr)
        {
            CWinControl* const control = found->AsWinControl();
            delete control;
        }
    }
}

// Retail: 0x00442130
void CNavBar::DestroyBar()
{
    // The launch script may already have removed the bar.
    CWin3D* const found = Win3DFindByName("NavBar");
    if (found == nullptr)
        return;
    CNavBar* const bar = static_cast<CNavBar*>(found);
    bar->DeleteScaledBackground();
    DeleteRoomControls();
    bar->Destroy();
    delete bar;
}

// Retail: 0x004421a0
void CNavBar::OpenDealer(int index)
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    // The "NN_Dealer" lookup, its result unused.
    Win3DFindByName("NN_Dealer");
    bar->Finish();
    bar->ToggleDealerTabs(true);
    bar->SetReturnToDesk(1);
    NNInventoryOpenShipDealer(index, nullptr, nullptr);
}

// Retail: 0x00442200
void CNavBar::OpenButton(unsigned type)
{
    // Not during a repair redirect; a running slide finished first; the first button (of
    // either kind) of type activated.
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    if (bar->GetRepairRedirect() != 0)
        return;
    if (bar->CButtonMover::IsActive())
        bar->Finish();
    std::list<NavBarButton>::iterator it;
    for (it = bar->Buttons.begin(); it != bar->Buttons.end(); ++it)
    {
        if (it->Type != type)
            continue;
        NavBarButton* const button = &*it;
        if (button->Hotspot != nullptr && button->Hotspot->StateRead != 0)
        {
            if (bar->Current == nullptr)
                bar->Current = button;
            bar->ActivateButton(bar->Current, button);
            return;
        }
        bar->OnButtonClicked(button);
        return;
    }
}

// Decomp-only.
bool CNavBar::LaunchFromBar()
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr || bar->IsAnimating())
        return false;
    for (std::list<NavBarButton>::iterator it = bar->Buttons.begin(); it != bar->Buttons.end(); ++it)
    {
        if (it->Type == HOTSPOT_LAUNCH)
        {
            bar->OnButtonClicked(&*it);
            return true;
        }
    }
    return false;
}

// Retail: 0x004424f0
void CNavBar::CloseBarService(bool notify)
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    if (notify)
        NotifyServiceWindows();
    bar->CloseOpenService();
}

void CNavBar::CloseOpenService()
{
    NavBarButton* const button = FindOpenTab();
    if (button != nullptr && ServiceTarget(button->Type) != nullptr)
        CloseService(button);
}

// Retail: 0x00442720
bool CNavBar::HasServiceWindow()
{
    if (FindNavBar() == nullptr)
        return false;
    if (Win3DFindByName("NN_Repair") != nullptr)
        return true;
    if (Win3DFindByName("NN_ShipTrader") != nullptr)
        return true;
    if (Win3DFindByName("NN_News") != nullptr)
        return true;
    return Win3DFindByName("NN_MissionVendor") != nullptr;
}

// Retail: 0x00442790
bool CNavBar::IsBarAnimating()
{
    // The "NavBar" window's mover and scaler active flags, no AsWinControl test.
    CWin3D* const found = Win3DFindByName("NavBar");
    if (found == nullptr)
        return false;
    return static_cast<CNavBar*>(found)->IsAnimating();
}

// Retail: 0x004427e0
void CNavBar::RefreshBarRepairTab(bool force)
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    bar->RefreshRepairTab(force);
}

// Retail: 0x00442810
bool CNavBar::BarCharacterClicked(CCharacterObject* character, int role)
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return false;
    return bar->CharacterClicked(character, role);
}

// Retail: 0x00442850
void CNavBar::ShowDealerTab()
{
    CNavBar* const bar = FindNavBar();
    if (bar == nullptr)
        return;
    bar->ToggleDealerTabs(false);
}
