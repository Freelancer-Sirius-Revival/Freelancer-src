// The player-status panel (CHUD_Status): weapon list, repair and battery counts, special-mode
// captions, the expand / collapse of the panel and its command handler.
//
// The class is declared in HUD_Status.h; the gauge window is in HUD_Core.cpp.
//
// Retail: freelancer.exe, Client\Space\HUD_Status.cpp.

#include "HUD_Status.h"
#include "Common/GoodList.h"

#include "Core/Player.h"
#include "Space/Objects/GameObj.h"
#include "Common/Loot.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PlayerStartStates.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"
#include "Interface/EventHandler.h"
#include "HUDTargetableObjects.h"
#include "Common/Fonts/FontImp.h"
#include "Interface/Controls/TextWin.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Interface/KeyMap.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NeuroNet/Economy/NNInventory.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Common/Mouse.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Render/IRenderPipeline.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Constants local to this file.
namespace
{
    // The least refire delay, in seconds, [StatusPanel] show_refire_delay shows.
    float const MIN_SHOWN_REFIRE_DELAY = 1.0f;
    // The weapon group digits: the active group's colour and the others'.
    unsigned const ACTIVE_GROUP_DIGIT_COLOUR = 0xff75eaff;
    unsigned const GROUP_DIGIT_COLOUR = 0xffc2b9af;
    // TractorInAllLoot()'s values for loot without volume and for nanobots and shield
    // batteries: above any price, the first above the second.
    float const ZERO_VOLUME_LOOT_VALUE = 1.0e30f;
    float const REPAIR_LOOT_VALUE = 1.0e20f;
} // namespace

// Variables local to this file.
namespace
{
    // This file's 3D math engine, acquired on first use.
    CI3DMathEngine* s_HUDStatusMath = nullptr;

    // The one CHUD_Status, set by its constructor and cleared by its destructor; others read
    // it through GetHUDStatus.
    CHUD_Status* s_HUDStatus = nullptr;
} // namespace

bool g_TurretViewKeysTurnCamera = true;

// The keys of this file.
namespace
{
    float s_RefreshSeconds = 0.1f;
    float s_AnimationSeconds = 0.3f;
    int s_NanobotCountMax = 999;
    int s_BatteryCountMax = 999;
    bool s_NanobotButtonClickable = true;
    bool s_BatteryButtonClickable = true;
    bool s_ShowNanobotCount = true;
    bool s_ShowBatteryCount = true;
    bool s_ShowNanobotIcon = true;
    bool s_ShowBatteryIcon = true;
    bool s_SpecialModeCaptions = true;
    float s_TractorAllRangeSquared = 1000.0f * 1000.0f;
    bool s_AutoLevelToggle = true;
    bool s_ShowRefireDelay = true;
    bool s_ExplicitGroupAssignment = true;
    bool s_ShowWeaponGroups = true;

    const DecompExtended::Key STATUS_KEYS[] = {
        DecompExtended::Float("StatusPanel", "refresh_interval", &s_RefreshSeconds, 0.1f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "Time between two refreshes of the weapon list and the panel's "
                            "states; 0 refreshes every frame.")
            .AtLeast(0.0),
        DecompExtended::Float("StatusPanel", "animation_time", &s_AnimationSeconds, 0.3f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "Duration of each stage of the panel's open and close animations.")
            .AtLeast(0.0),
        DecompExtended::Int("StatusPanel", "nanobot_count_max", &s_NanobotCountMax, 999,
                          DecompExtended::SIDE_CLIENT, "count",
                          "Maximum displayed nanobot count. Higher counts still display this value.")
            .AtLeast(0.0),
        DecompExtended::Int("StatusPanel", "battery_count_max", &s_BatteryCountMax, 999,
                          DecompExtended::SIDE_CLIENT, "count",
                          "Maximum displayed shield battery count. "
                          "Higher counts still display this value.")
            .AtLeast(0.0),
        DecompExtended::Bool("StatusPanel", "nanobot_button_clickable", &s_NanobotButtonClickable,
                           true, DecompExtended::SIDE_CLIENT,
                           "A click on the nanobot icon uses nanobots (the key always does)."),
        DecompExtended::Bool("StatusPanel", "battery_button_clickable", &s_BatteryButtonClickable,
                           true, DecompExtended::SIDE_CLIENT,
                           "A click on the shield battery icon uses a battery (the key always "
                           "does)."),
        DecompExtended::Bool("StatusPanel", "show_nanobot_count", &s_ShowNanobotCount, true,
                           DecompExtended::SIDE_CLIENT, "Shows the nanobot count."),
        DecompExtended::Bool("StatusPanel", "show_battery_count", &s_ShowBatteryCount, true,
                           DecompExtended::SIDE_CLIENT, "Shows the shield battery count."),
        DecompExtended::Bool("StatusPanel", "show_nanobot_icon", &s_ShowNanobotIcon, true,
                           DecompExtended::SIDE_CLIENT, "Shows the nanobot icon."),
        DecompExtended::Bool("StatusPanel", "show_battery_icon", &s_ShowBatteryIcon, true,
                           DecompExtended::SIDE_CLIENT, "Shows the shield battery icon."),
        DecompExtended::Bool("StatusPanel", "special_mode_captions", &s_SpecialModeCaptions, true,
                           DecompExtended::SIDE_CLIENT,
                           "Shows the mouse flight, turret view and rear view captions and the "
                           "key hint under them (the docking and trade lane captions stay)."),
        DecompExtended::Float("Tractor", "collect_all_range", &s_TractorAllRangeSquared, 1000.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Loot within this distance makes the tractor-all button available "
                            "and is pulled in by it; each item still needs to be within the "
                            "tractor's own reach.")
            .AtLeast(0.0)
            .Squared(),
        DecompExtended::Bool("Controls", "auto_level_toggle", &s_AutoLevelToggle, true,
                           DecompExtended::SIDE_CLIENT,
                           "The auto-level key switches auto-level on and off; otherwise it "
                           "keeps the current state."),
        DecompExtended::Bool("TurretView", "steering_keys_turn_camera", &g_TurretViewKeysTurnCamera,
                           true, DecompExtended::SIDE_CLIENT,
                           "In the turret view the steering keys turn the camera; otherwise "
                           "they steer the ship."),
        DecompExtended::Bool("WeaponGroups", "explicit_assignment", &s_ExplicitGroupAssignment, true,
                           DecompExtended::SIDE_CLIENT,
                           "In flight, only Assign Weapon Group saves a selection. Toggling a weapon "
                           "clears the yellow group indicator. Activate Weapon Group restores the saved "
                           "selection. Set to false to edit the selected group automatically."),
        DecompExtended::Bool("StatusPanel", "show_weapon_groups", &s_ShowWeaponGroups, true,
                           DecompExtended::SIDE_CLIENT,
                           "Show one group number per weapon. Yellow marks the active group. "
                           "Otherwise show the most recently used group in grey."),
        DecompExtended::Bool("StatusPanel", "show_refire_delay", &s_ShowRefireDelay, true,
                           DecompExtended::SIDE_CLIENT,
                           "Show a countdown after the ammunition count for delays of "
                           "at least one second. For example, 12--3.5 means 12 rounds "
                           "and 3.5 seconds remaining. Updates follow refresh_interval."),
    };

    DecompExtended::Registration s_StatusKeysRegistration(STATUS_KEYS);

    // [StatusPanel] show_refire_delay: the ammunition and refire text of a weapon row into out
    // (0x20 bytes). False for a weapon whose refire delay is below 1 s, or when the launcher is
    // not found; the row then shows the plain ammunition count.
    bool FormatAmmoAndRefireDelay(HUDStatusWeapon const& weapon, char* out)
    {
        CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
        if (ship == nullptr)
            return false;
        CELauncher* const launcher = CELauncher::Cast(ship->GetEquipManager().FindByID(weapon.SubID));
        if (launcher == nullptr)
            return false;

        float const delay = launcher->LauncherArch()->RefireDelay;
        if (delay < MIN_SHOWN_REFIRE_DELAY)
            return false;

        float remaining = delay - launcher->GetRefireElapsed();
        if (remaining <= 0.0f)
            remaining = 0.0f;
        if (weapon.AmmoCount >= 0)
            sprintf(out, "%d--%.1f", weapon.AmmoCount, remaining);
        else
            sprintf(out, "%.1f", remaining);
        return true;
    }
} // namespace


CHUD_Status* GetHUDStatus()
{
    return s_HUDStatus;
}

bool HUDStatusIsTurretView()
{
    return s_HUDStatus->TurretView != 0;
}

bool HUDStatusIsRearView()
{
    return s_HUDStatus->RearView != 0;
}

// ---------------------------------------------------------------------------------------------
// CHUD_Status
// ---------------------------------------------------------------------------------------------

// Constants local to this file.
namespace
{
    // The command IDs in registration order.
    unsigned const STATUS_COMMAND_IDS[] = {
        USER_STATUS, USER_LAUNCH_MISSILES, USER_LAUNCH_TORPEDOS, USER_LAUNCH_CRUISE_DISRUPTORS,
        USER_LAUNCH_MINES, USER_LAUNCH_COUNTERMEASURES, USER_AFTERBURN, USER_AFTERBURN_ON,
        USER_AFTERBURN_OFF, USER_TOGGLE_AUTO_LEVEL, USER_TOGGLE_AUTO_AVOIDANCE,
        USER_SWITCH_TO_PLAYER_SHIP, USER_SWITCH_TO_WEAPON_LIST, USER_FIRE_WEAPON1,
        USER_FIRE_WEAPON2,
        USER_FIRE_WEAPON3, USER_FIRE_WEAPON4, USER_FIRE_WEAPON5, USER_FIRE_WEAPON6,
        USER_FIRE_WEAPON7, USER_FIRE_WEAPON8, USER_FIRE_WEAPON9, USER_FIRE_WEAPON10,
        USER_TOGGLE_WEAPON1, USER_TOGGLE_WEAPON2, USER_TOGGLE_WEAPON3, USER_TOGGLE_WEAPON4,
        USER_TOGGLE_WEAPON5, USER_TOGGLE_WEAPON6, USER_TOGGLE_WEAPON7,
        USER_TOGGLE_WEAPON8, USER_TOGGLE_WEAPON9, USER_TOGGLE_WEAPON10, USER_FIRE_WEAPON_GROUP1,
        USER_FIRE_WEAPON_GROUP2, USER_FIRE_WEAPON_GROUP3, USER_FIRE_WEAPON_GROUP4,
        USER_FIRE_WEAPON_GROUP5, USER_FIRE_WEAPON_GROUP6, USER_ASSIGN_WEAPON_GROUP1,
        USER_ASSIGN_WEAPON_GROUP2, USER_ASSIGN_WEAPON_GROUP3, USER_ASSIGN_WEAPON_GROUP4,
        USER_ASSIGN_WEAPON_GROUP5, USER_ASSIGN_WEAPON_GROUP6,
        USER_WEAPON_GROUP1, USER_WEAPON_GROUP2, USER_WEAPON_GROUP3, USER_WEAPON_GROUP4,
        USER_WEAPON_GROUP5, USER_WEAPON_GROUP6, USER_REPAIR_HEALTH, USER_REPAIR_SHIELD,
        USER_CANCEL, USER_REMAPPABLE_LEFT, USER_REMAPPABLE_RIGHT, USER_REMAPPABLE_UP,
        USER_REMAPPABLE_DOWN, USER_COLLECT_LOOT,
    };

    // The wide placeholder both count texts start with. TEXT_PROP_SET_TEXT reads a wchar_t*.
    wchar_t const STATUS_COUNT_PLACEHOLDER[] = L"123";
} // namespace

HUDStatusCaption::HUDStatusCaption()
{
    Text = nullptr;
    Capacity = 0;
}

HUDStatusCaption::~HUDStatusCaption()
{
    // Both words are zeroed only when there was text to free.
    if (Text != nullptr)
    {
        free(Text);
        Text = nullptr;
        Capacity = 0;
    }
}

// Retail: 0x004da170
CHUD_Status::CHUD_Status(INIReader& /*reader*/)
    : m_PendingWeaponGroupInit(1)
    , m_ActiveWeaponGroup(0)
    , m_ThrustersOn(0)
    , m_HasThruster(0)
    , m_CruiseActive(0)
    , m_RefreshTimer(s_RefreshSeconds)
    , m_ShowWeaponList(1)
    , m_LastShowWeaponList(1)
    , m_UsingTradeLane(0)
    , TurretView(0)
    , RearView(0)
    , m_WeaponTopRow(0)
    , m_PendingExpandedSync(1)
    , m_DockingOrTradeLaneCaption(0)
{
    // m_HomePosition, m_ShowWeaponList / m_LastShowWeaponList and the CHUDItem name are
    // written before the Create call; the rest after it (Create reads none of them).
    s_HUDStatus = this;

    m_HomePosition = {0.295f, -0.367f, 0.0f};

    CHUDItem::m_Name = "Test_Status";
    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Status");
    ClassName = "HUD_Status";

    m_HitCenter = {0.418f, -0.29f, -1.0f};
    m_HitHalfWidth = 0.11f;
    m_HitHalfHeight = 0.11f;

    for (unsigned index = 0; index < _countof(STATUS_COMMAND_IDS); ++index)
    {
        RegisterEvent(STATUS_COMMAND_IDS[index]);
    }
}

// Retail: 0x004da740
CHUD_Status::~CHUD_Status()
{
    s_HUDStatus = nullptr;
}

// Retail: 0x004db120
void CHUD_Status::HideExpandedControls(bool hideFlag)
{
    uintptr_t const hide = (uintptr_t)(hideFlag ? 1u : 0u);
    if (m_ShowWeaponList != 0)
    {
        for (int index = 0; index < HUD_WEAPON_ROWS; ++index)
        {
            m_WeaponText[index]->SetProperty(WIN_PROP_HIDE, hide, 0);
            m_WeaponNumberText[index]->SetProperty(WIN_PROP_HIDE, hide, 0);
            m_AmmoText[index]->SetProperty(WIN_PROP_HIDE, hide, 0);
        }
        m_WeaponListScroll->SetProperty(WIN_PROP_HIDE, hide, 0);
    }
    m_ViewPanel->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_CloseButton->SetProperty(WIN_PROP_HIDE, hide, 0);
}

// Retail: 0x004da930
bool CHUD_Status::Create(CWin3D* newParent, void* data)
{
    // No result is tested for null.
    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const backgroundPos = {0.3387f, -0.243f, -0.91f};
    m_ViewPanel = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                      "StatusBackground", "Interface\\hud\\HUD_shipinfo.cmp",
                                      &backgroundPos, nullptr, &zero, &zero);

    Vector const minimizedPos = {0.4101f, -0.37f, -1.0f};
    m_MinimizedFrame = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "StatusMinimizedFrame",
        "Interface\\hud\\HUD_shipinfo_min.cmp", &minimizedPos, nullptr, &zero, &zero);

    HalfExtents = {0.105f, 0.02f, 0.0f};
    m_HitOffset = {0.4f, -0.371f, 0.0f};

    // The open button sits at m_HomePosition.
    Vector const openHalf = {0.02f, 0.02f, 0.0f};
    m_ToggleButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "HudStatusOpen", "interface\\hud\\hud_ShipInfo_button.3db", nullptr,
        "ui_window_open", nullptr, &m_HomePosition, nullptr, &openHalf, IDS_TIP_HUD_PLAYER_STATUS,
        NO_TOOL_TIP, NO_COMMAND);
    m_ToggleButton->SetProperty(BUTTON_PROP_SPIN, 1, 0);

    if (s_ShowWeaponGroups)
    {
        IFont* const font = FindMenuFontImp("NavMap1280");
        for (int group = 0; group < WEAPON_GROUP_COUNT; ++group)
        {
            wchar_t const digit[] = {(wchar_t)(L'1' + group), 0};
            m_GroupDigits[group].SetFont(font);
            m_GroupDigits[group].SetText(digit);
        }
    }

    // Ten rows. step = float(index * 0.018f). The number column is -0.199f - step; the name
    // and ammo columns are the double -0.199 - step, rounded once to float and reused. The
    // double subtraction rounds to the same float as the x87 extended one for all ten rows.
    // The number and name columns' height 0.016999999f is one float step below the ammo
    // column's 0.017f.
    char controlName[64];
    for (int index = 0; index < HUD_WEAPON_ROWS; ++index)
    {
        sprintf(controlName, "WeaponNumberText%d", index);
        float const step = (float)index * 0.018f;
        Vector const numberPos = {0.27f, -0.199f - step, 0.0f};
        // The initial weapon numbers reuse the map's sector row strings.
        m_WeaponNumberText[index] = CreateTextControl(
            controlName, "HudSmall", &numberPos, nullptr, 0.02f, 0.016999999f, 1.0f,
            (unsigned)(IDS_SECTOR_ROW_1 + index), FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_WeaponNumberText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(controlName, "WeaponText%d", index);
        float const rowY = (float)(-0.199 - (double)step);
        Vector const textPos = {0.288f, rowY, 0.0f};
        m_WeaponText[index] = CreateTextControl(controlName, "HudSmall", &textPos, nullptr, 0.165f,
                                                0.016999999f, 1.0f, NO_TEXT, FONT_ALIGN_START,
                                                NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_WeaponText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(controlName, "AmmoText%d", index);
        Vector const ammoPos = {0.458f, rowY, 0.0f};
        m_AmmoText[index] = CreateTextControl(controlName, "HudSmall", &ammoPos, nullptr, 0.04f,
                                              0.017f, 1.0f, IDS_ZERO, FONT_ALIGN_START, NO_TOOL_TIP,
                                              TEXT_ANCHOR_TOP_LEFT);
        m_AmmoText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        m_WeaponNumberText[index]->Hide();
        m_WeaponText[index]->Hide();
        m_AmmoText[index]->Hide();
    }

    Vector const smallHalf = {0.014f, 0.014f, 0.0f};
    // A use button with no width cannot be clicked.
    Vector const repairHalf = {s_NanobotButtonClickable ? 0.014f : 0.0f, 0.014f, 0.0f};
    Vector const batteryHalf = {s_BatteryButtonClickable ? 0.014f : 0.0f, 0.014f, 0.0f};

    Vector const closePos = {0.383f, -0.307f, -0.5f};
    m_CloseButton = CreateButtonControl(BUTTON_FLAG_ACTION, "StatusCloseButton",
                                        "interface\\NeuroNet\\Inventory\\x.3db", nullptr,
                                        "ui_select_item", nullptr, &closePos, nullptr, &smallHalf,
                                        IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);

    Vector const repairPos = {0.341f, -0.371f, 0.0f};
    // An empty mesh path gives a button with no icon.
    m_RepairButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "HudRepairButton",
        s_ShowNanobotIcon ? "interface\\hud\\HUD_repairactivate.3db" : "", nullptr,
        "ui_item_select", nullptr, &repairPos, nullptr, &repairHalf, IDS_TIP_START_NANOBOTS,
        NO_TOOL_TIP, USER_REPAIR_HEALTH);
    Vector const repairCountPos = {0.347f, -0.359f, 0.0f};
    // A count text of no width shows nothing.
    m_RepairCountText = CreateTextControl(
        "RepairCountText", "HudSmall", &repairCountPos, nullptr, s_ShowNanobotCount ? 0.034f : 0.0f,
        0.03f, 0.8f, NO_TEXT, FONT_ALIGN_CENTER, IDS_TIP_NANOBOTS_AVAILABLE, TEXT_ANCHOR_TOP_LEFT);
    m_RepairCountText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(STATUS_COUNT_PLACEHOLDER),
                                 0x10);

    Vector const batteryPos = {0.397f, -0.371f, 0.0f};
    m_UseBatteryButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "UseBatteryButton",
        s_ShowBatteryIcon ? "interface\\hud\\HUD_shieldgaugeicon.3db" : "", nullptr,
        "ui_item_select", nullptr, &batteryPos, nullptr, &batteryHalf, IDS_TIP_USE_SHIELD_BATTERY,
        NO_TOOL_TIP, USER_REPAIR_SHIELD);
    Vector const batteryCountPos = {0.404f, -0.359f, 0.0f};
    m_BatteryCountText = CreateTextControl(
        "BatteryCountText", "HudSmall", &batteryCountPos, nullptr,
        s_ShowBatteryCount ? 0.034f : 0.0f, 0.03f, 0.8f, NO_TEXT, FONT_ALIGN_CENTER,
        IDS_TIP_SHIELD_BATTERIES_AVAILABLE, TEXT_ANCHOR_TOP_LEFT);
    m_BatteryCountText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(STATUS_COUNT_PLACEHOLDER),
                                  0x10);

    // The scroll bar, then the expanded controls hidden.
    Vector const scrollPos = {0.49f, -0.234f, -1.0f};
    m_WeaponListScroll = CreateUIScroll("WeaponListScroll", &scrollPos, 0.016f, 0.118f, 0, 5, HUD_WEAPON_ROWS,
                                        WIN_VERTICAL);
    HideExpandedControls(true);

    // The special-mode captions, both hidden.
    Vector const specialPos = {-0.513f, -0.29f, 0.0f};
    m_SpecialModeText = CreateTextControl("SpecialModeText", "PageHeader", &specialPos, nullptr,
                                          1.022f, 0.03f, 1.5f, NO_TEXT, FONT_ALIGN_CENTER,
                                          NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    Vector const cancelPos = {-0.513f, -0.321f, 0.0f};
    m_SpecialModeTextCancel = CreateTextControl(
        "SpecialModeTextCancel", "Normal", &cancelPos, nullptr, 1.028f, 0.03f, 1.3f, NO_TEXT,
        FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    m_SpecialModeText->HideAndDeactivate();
    m_SpecialModeTextCancel->HideAndDeactivate();

    RebuildWeaponList();

    Vector const lootPos = {0.21f, -0.37f, 0.0f};
    m_LootButton = CreateButtonControl(BUTTON_FLAG_ACTION, "LootButton",
                                       "interface\\HUD\\HUD_loot_bw.3db", nullptr, "ui_select_item",
                                       nullptr, &lootPos, nullptr, &smallHalf, IDS_TIP_COLLECT_LOOT,
                                       NO_TOOL_TIP, USER_COLLECT_LOOT);
    m_LootButton->HideAndDeactivate();

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// Cache the row of the highest legal hardpoint type. Cache hits match case exactly,
// while the archetype search ignores case.
// Retail: 0x004dd730
int CHUD_Status::FindHardpointRow(char const* hardpoint)
{
    // The cache first, matched case-sensitively. strlen runs on every entry, so a null name
    // with a non-empty cache faults here.
    for (std::vector<HUDStatusHPRow>::const_iterator it = m_HPRowCache.begin();
         it != m_HPRowCache.end(); ++it)
    {
        if (it->Hardpoint.compare(0, it->Hardpoint.size(), hardpoint, std::strlen(hardpoint)) == 0)
        {
            return it->Row;
        }
    }

    // No name, no selected ship archetype or no Ship record -> 0, nothing cached.
    if (hardpoint == nullptr)
    {
        return 0;
    }
    unsigned const shipID = GetPlayerShipArchetypeID();
    if (shipID == 0)
    {
        return 0;
    }
    Archetype::CShipArchetype const* const shipArch = Archetype::GetShip(shipID);
    if (shipArch == nullptr)
    {
        return 0;
    }

    // Every hp type whose hardpoint list names Hardpoint (DACOM stricmp), once per matching
    // name.
    std::vector<int> types;
    int const groupCount = (int)shipArch->LegalHps.size();
    for (int group = 0; group < groupCount; ++group)
    {
        Archetype::LegalHPTypes const& legal = shipArch->LegalHps[group];
        int const nameCount = (int)legal.Hardpoints.size();
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            if (_stricmp(hardpoint, legal.Hardpoints[nameIndex].Value) == 0)
            {
                types.push_back((int)legal.Type);
            }
        }
    }
    if (types.empty())
    {
        return 0; // nothing cached either
    }

    // The row of the ShipView hp-type table holding the largest matched type; signed compares,
    // the first such row wins.
    int bestRow = 0;
    int bestType = 0;
    int const rowCount = ShipViewHPTypeTableCount();
    for (int row = 0; row < rowCount; ++row)
    {
        int const type = ShipViewHPTypeTableType(row);
        for (int index = 0; index < (int)types.size(); ++index)
        {
            if (type == types[index] && type > bestType)
            {
                bestType = type;
                bestRow = row;
            }
        }
    }

    // Cache {hardpoint, bestRow} at the end.
    HUDStatusHPRow entry;
    entry.Hardpoint.assign(hardpoint, std::strlen(hardpoint));
    entry.Row = bestRow;
    m_HPRowCache.push_back(entry);
    return bestRow;
}

// Sort the launcher indices in descending order and copy them backwards into display order.
// Equal entries therefore appear in reverse traversal order.
// Retail: 0x004dd9e0
void CHUD_Status::RebuildWeaponList()
{
    m_Weapons.erase(m_Weapons.begin(), m_Weapons.end());

    // The player ship's launchers (traverser mask 0xe0), gathered in a local vector. The walk
    // stops at the first item CELauncher::Cast rejects.
    std::vector<HUDStatusWeapon> found;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        CObject* const object = const_cast<CObject*>(player->Cobject());
        if (object != nullptr &&
            IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            CEqObj* const owner = static_cast<CEqObj*>(object);
            EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN);
            CELauncher* launcher = CELauncher::Cast(owner->GetEquipManager().Traverse(walk));
            while (launcher != nullptr)
            {
                Archetype::CEquipmentArchetype* const arch = launcher->GetArch(); // read first
                EquipDesc desc;
                // The hardpoint when GetEquipDesc succeeds, else null.
                char const* hardpointName = nullptr;
                if (launcher->GetEquipDesc(desc))
                {
                    hardpointName = desc.Hardpoint.Value;
                }
                HUDStatusWeapon row;
                row.SortKey = FindHardpointRow(hardpointName);
                row.SubID = launcher->GetID();
                row.Active = launcher->IsActive() ? 1 : 0;
                row.IDsName = arch->IDsName;
                row.AmmoCount = launcher->GetAmmoCount();
                row.Hardpoint.assign(hardpointName, std::strlen(hardpointName));
                found.insert(found.end(), row);
                launcher = CELauncher::Cast(owner->GetEquipManager().Traverse(walk));
            }
        }
    }

    // An index vector 0..Count-1.
    int const count = (int)found.size();
    std::vector<int> order;
    for (int index = 0; index < count; ++index)
    {
        order.insert(order.end(), index);
    }

    // Bubble sort of the indices, swapping a pair when the first has the smaller sortKey or, on
    // equal keys, the smaller name (DACOM stricmp < 0) -- so the indices end up in descending
    // order.
    int const last = count - 1;
    bool sorted = true;
    do
    {
        sorted = true;
        if (last <= 0)
        {
            break;
        }
        for (int index = 0; index < last; ++index)
        {
            HUDStatusWeapon const& first = found[order[index]];
            HUDStatusWeapon const& second = found[order[index + 1]];
            bool swapFlag = false;
            if (first.SortKey < second.SortKey)
            {
                swapFlag = true;
            }
            else if (first.SortKey == second.SortKey &&
                     _stricmp(first.Hardpoint.c_str(), second.Hardpoint.c_str()) < 0)
            {
                swapFlag = true;
            }
            if (!swapFlag)
                continue;

            int const swap = order[index];
            order[index] = order[index + 1];
            order[index + 1] = swap;
            sorted = false;
        }
    } while (!sorted);

    // Copied into m_Weapons from the last index down, each inserted at the end, the name
    // re-read through c_str().
    for (int index = last; index >= 0; --index)
    {
        HUDStatusWeapon const& source = found[order[index]];
        HUDStatusWeapon copy;
        copy.SubID = source.SubID;
        copy.AmmoCount = source.AmmoCount;
        copy.IDsName = source.IDsName;
        copy.Active = source.Active;
        copy.Hardpoint = source.Hardpoint.c_str();
        copy.SortKey = source.SortKey;
        m_Weapons.push_back(copy);
    }
}

// Refresh row colours on every draw, independently of the text refresh interval.
// Retail: 0x004de0a0
void CHUD_Status::RefreshWeaponRows()
{
    RebuildWeaponList();

    // The top row is clamped (unsigned compare) to Count - 10, or to 0 while the list fits.
    int const count = (int)m_Weapons.size();
    int maxTop = 0;
    if (count > HUD_WEAPON_ROWS)
    {
        maxTop = count - HUD_WEAPON_ROWS;
    }
    if ((unsigned)m_WeaponTopRow > (unsigned)maxTop)
    {
        m_WeaponTopRow = maxTop;
    }

    // The cursor ray -- the cursor pixel onto the near plane of the Win3D camera, through a
    // copy of its orientation, then normalised.
    Vector ray;
    Win3DCursorRayThroughEngine(&ray, s_HUDStatusMath);

    // Up to ten rows from m_WeaponTopRow (signed compares against count). The active
    // launcher's row is g_NNPaletteGreen, the rest g_NNPaletteCyan; a hovered row is pulsed
    // unless the mouse pick is blocked.
    int row = m_WeaponTopRow;
    if (row >= count)
    {
        return;
    }
    for (int slot = 0;;)
    {
        ColorRGBA8 color = g_NNPaletteCyan;
        if (m_Weapons[row].Active != 0)
        {
            color = g_NNPaletteGreen;
        }
        if (m_WeaponNumberText[slot]->HitTest(&ray) || m_WeaponText[slot]->HitTest(&ray) ||
            m_AmmoText[slot]->HitTest(&ray))
        {
            if (!HUDIsMousePickBlocked())
            {
                ColorRGBA8 pulsed = {0, 0, 0, 0};
                NNUIPulseBlendFrom(&pulsed, color);
                color = pulsed;
            }
        }
        m_WeaponNumberText[slot]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        m_WeaponText[slot]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        m_AmmoText[slot]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);

        ++slot;
        if (slot >= HUD_WEAPON_ROWS)
        {
            break;
        }
        ++row;
        if (row >= count)
        {
            break;
        }
    }
}

// During scaling only the panel background and a visible loot button are drawn.
// Retail: 0x004db2c0
void CHUD_Status::Draw()
{
    if (CSpaceApp::IsInitInProgress())
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }

    // While either animation runs, the loot button draws itself when it exists and is visible.
    if ((CButtonMover::IsActive() || CButtonScaler::IsActive()) && m_LootButton != nullptr &&
        m_LootButton->HasFlag(WIN3D_VISIBLE))
    {
        m_LootButton->Draw();
    }

    // While the scaler runs only the background draws.
    if (CButtonScaler::IsActive())
    {
        m_ViewPanel->Draw();
        return;
    }

    RefreshWeaponRows();
    CHUDTargetBase::Draw();
}

// Keep the most recently used groups first. Untouched groups stay in numerical order.
void CHUD_Status::RememberWeaponGroup(int group)
{
    for (int i = 0; i < WEAPON_GROUP_COUNT; ++i)
    {
        if (m_GroupOrder[i] == group)
        {
            for (; i > 0; --i)
                m_GroupOrder[i] = m_GroupOrder[i - 1];
            m_GroupOrder[0] = group;
            return;
        }
    }
}

// A direct group command leaves the selection alone. Prefer the selected group
// for shared weapons, even if another group fired more recently.
int CHUD_Status::DisplayedWeaponGroup(unsigned groups) const
{
    if (m_ActiveWeaponGroup >= 0 && (groups & (1u << m_ActiveWeaponGroup)))
        return m_ActiveWeaponGroup;
    for (int group : m_GroupOrder)
    {
        if (groups & (1u << group))
            return group;
    }
    return -1;
}

// Use the number control's position and visibility so the digits follow the panel
// without adding a separate mouse target for each group.
void CHUD_Status::PostDraw()
{
    if (!s_ShowWeaponGroups || !m_Expanded || !m_ShowWeaponList || !m_GroupDigits[0].FontIface)
        return;
    if (!GetGameOption(GAME_OPT_INTERFACE_GROUP) || !GetGameOption(GAME_OPT_NEURONET) ||
        !GetGameOption(GAME_OPT_DRAW_TEXT_CONTROLS))
        return;

    for (int row = 0; row < HUD_WEAPON_ROWS; ++row)
    {
        CNNTextControl const* const number = m_WeaponNumberText[row];
        int const group = DisplayedWeaponGroup(m_RowGroups[row]);
        if (group < 0 || !number->HasFlag(WIN3D_VISIBLE))
            continue;

        Vector point = number->Placement.translation;
        point.x += 0.268f;
        point.y += number->Offset.y - 0.002f;
        point.z += number->Offset.z;
        FontStringDrawOrigin origin = {};
        TextWinProjectPoint(&point, &origin.x, &origin.y);
        TextWinProjectExtent(0.0066f, 0.018f, point.z, &origin.Scale, &origin.Height);
        origin.HorizontalAlign = FONT_ALIGN_CENTER;
        origin.VerticalAlign = FONT_ALIGN_CENTER;
        // Packed RGBA, as in the NeuroNet palette.
        FontAtlasSetDrawColor(group == m_ActiveWeaponGroup ? ACTIVE_GROUP_DIGIT_COLOUR : GROUP_DIGIT_COLOUR);
        origin.DrawChildren(&m_GroupDigits[group], 0.0f, 0.0f);
    }
}

// Use the resolved view object as the ship for weapon groups.
// Retail: 0x004db0d0
void CHUD_Status::SetTarget(IObjRW* newTarget)
{
    // CHUDItem::SetTarget non-virtually, SetViewObject virtually, then the weapon groups get
    // the view watcher's object.
    CHUDItem::SetTarget(newTarget);
    SetViewObject(newTarget);
    g_WeaponGroups.SetShip(WatchedObject(m_ViewObject));
}

// Slide the controls before growing the panel. Closing runs the two stages in reverse.
// Retail: 0x004dccf0
void CHUD_Status::ToggleExpanded()
{
    // Nothing while either animation runs.
    if (CButtonMover::IsActive())
    {
        return;
    }
    if (CButtonScaler::IsActive())
    {
        return;
    }

    if (m_Expanded == 0)
    {
        // Opening, stage 1 -- the minimized controls slide down to -0.4 over s_AnimationSeconds (0.3 s);
        // OnMoveFinished continues.
        CButtonMover::Start(s_AnimationSeconds);
        Vector const toggleEnd = {0.371f, -0.27f, 0.0f};
        CButtonMover::AddButton(m_ToggleButton, &m_HomePosition, &toggleEnd);
        Vector const frameStart = {0.4101f, -0.37f, -1.0f};
        Vector const frameEnd = {0.4101f, -0.4f, -1.0f};
        CButtonMover::AddButton(m_MinimizedFrame, &frameStart, &frameEnd);
        Vector const repairStart = {0.341f, -0.371f, 0.0f};
        Vector const repairEnd = {0.341f, -0.4f, 0.0f};
        CButtonMover::AddButton(m_RepairButton, &repairStart, &repairEnd);
        Vector const repairCountStart = {0.347f, -0.359f, 0.0f};
        Vector const repairCountEnd = {0.347f, -0.4f, 0.0f};
        CButtonMover::AddButton(m_RepairCountText, &repairCountStart, &repairCountEnd);
        Vector const batteryStart = {0.397f, -0.371f, 0.0f};
        Vector const batteryEnd = {0.397f, -0.4f, 0.0f};
        CButtonMover::AddButton(m_UseBatteryButton, &batteryStart, &batteryEnd);
        Vector const batteryCountStart = {0.404f, -0.359f, 0.0f};
        Vector const batteryCountEnd = {0.404f, -0.4f, 0.0f};
        CButtonMover::AddButton(m_BatteryCountText, &batteryCountStart, &batteryCountEnd);
        m_RefreshTimer = s_RefreshSeconds;
        return;
    }

    // Closing, stage 1 -- the background shrinks 1.0 -> 0.1 over s_AnimationSeconds (0.3 s) (OnScaleFinished
    // continues), and the weapon rows and the scroll bar are hidden.
    HideExpandedControls(true);
    CButtonScaler::Start(s_AnimationSeconds);
    CButtonScaler::AddButton(m_ViewPanel, 1.0f, 0.1f);
    for (int index = 0; index < HUD_WEAPON_ROWS; ++index)
    {
        m_WeaponNumberText[index]->Hide();
        m_WeaponText[index]->Hide();
        m_AmmoText[index]->Hide();
    }
    m_WeaponListScroll->Hide();
}

// Start the opening scale or save the collapsed state after the return slide.
// Retail: 0x004dcf80
void CHUD_Status::OnMoveFinished()
{
    m_RefreshTimer = s_RefreshSeconds;

    if (m_Expanded == 0)
    {
        // Opening, stage 2 -- the toggle button and the minimized frame are hidden, and the
        // background grows 0.1 -> 1.0 over s_AnimationSeconds (0.3 s).
        HideExpandedControls(true);
        m_ToggleButton->HideAndDeactivate();
        m_MinimizedFrame->HideAndDeactivate();
        CButtonScaler::Start(s_AnimationSeconds);
        CButtonScaler::AddButton(m_ViewPanel, 0.1f, 1.0f);
        CButtonScaler::Update();
        return;
    }

    // Closing, done -- collapsed, SESSION_STATUS_PANEL_EXPANDED cleared, and the minimized hit
    // box back.
    m_Expanded = 0;
    SetGameSessionFlags(SESSION_STATUS_PANEL_EXPANDED, false);
    HalfExtents = {0.105f, 0.02f, 0.0f};
    m_HitOffset = {0.4f, -0.371f, 0.0f};
}

// Place the expanded controls or start sliding the collapsed controls home.
// Retail: 0x004dd080
void CHUD_Status::OnScaleFinished()
{
    if (m_Expanded == 0)
    {
        // Opening, done -- expanded, SESSION_STATUS_PANEL_EXPANDED set, the repair / battery controls placed
        // on the panel, the weapon rows and the scroll bar shown when m_ShowWeaponList is set,
        // the minimized frame hidden, and the expanded hit box.
        m_Expanded = 1;
        SetGameSessionFlags(SESSION_STATUS_PANEL_EXPANDED, true);
        HideExpandedControls(false);
        Vector const repairPos = {0.3f, -0.171f, 0.0f};
        m_RepairButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&repairPos), 0);
        Vector const repairCountPos = {0.306f, -0.16f, 0.0f};
        m_RepairCountText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&repairCountPos), 0);
        Vector const batteryPos = {0.357f, -0.171f, 0.0f};
        m_UseBatteryButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&batteryPos), 0);
        Vector const batteryCountPos = {0.365f, -0.16f, 0.0f};
        m_BatteryCountText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&batteryCountPos), 0);
        if (m_ShowWeaponList != 0)
        {
            for (int index = 0; index < HUD_WEAPON_ROWS; ++index)
            {
                m_WeaponNumberText[index]->Show();
                m_WeaponText[index]->Show();
                m_AmmoText[index]->Show();
            }
            m_WeaponListScroll->Show();
        }
        m_MinimizedFrame->Hide();
        HalfExtents = {0.131f, 0.117f, 0.0f};
        m_HitOffset = {0.376f, -0.267f, 0.0f};
        return;
    }

    // Closing, stage 2 -- the minimized frame shown, the repair / battery controls put at -0.4
    // and, with the frame and the toggle button, slid back up over s_AnimationSeconds (0.3 s); OnMoveFinished
    // finishes.
    m_MinimizedFrame->Show();
    CButtonMover::Start(s_AnimationSeconds);
    Vector const toggleStart = {0.371f, -0.27f, 0.0f};
    CButtonMover::AddButton(m_ToggleButton, &toggleStart, &m_HomePosition);
    Vector const repairLow = {0.341f, -0.4f, 0.0f};
    m_RepairButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&repairLow), 0);
    Vector const repairCountLow = {0.347f, -0.4f, 0.0f};
    m_RepairCountText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&repairCountLow), 0);
    Vector const batteryLow = {0.397f, -0.4f, 0.0f};
    m_UseBatteryButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&batteryLow), 0);
    Vector const batteryCountLow = {0.404f, -0.4f, 0.0f};
    m_BatteryCountText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&batteryCountLow), 0);
    Vector const repairHome = {0.341f, -0.371f, 0.0f};
    CButtonMover::AddButton(m_RepairButton, &repairLow, &repairHome);
    Vector const repairCountHome = {0.347f, -0.359f, 0.0f};
    CButtonMover::AddButton(m_RepairCountText, &repairCountLow, &repairCountHome);
    Vector const batteryHome = {0.397f, -0.371f, 0.0f};
    CButtonMover::AddButton(m_UseBatteryButton, &batteryLow, &batteryHome);
    Vector const batteryCountHome = {0.404f, -0.359f, 0.0f};
    CButtonMover::AddButton(m_BatteryCountText, &batteryCountLow, &batteryCountHome);
    Vector const frameLow = {0.4101f, -0.4f, -1.0f};
    Vector const frameHome = {0.4101f, -0.37f, -1.0f};
    CButtonMover::AddButton(m_MinimizedFrame, &frameLow, &frameHome);
    m_RefreshTimer = s_RefreshSeconds;
}

// A manual change leaves the preset intact unless automatic group editing is enabled.
// Retail: 0x004db930
void CHUD_Status::ToggleLauncher(unsigned short subID)
{
    // Only a launcher of the target.
    CEquip* const equip = FindTargetEquip(subID);
    if (equip == nullptr)
    {
        return;
    }
    if (CELauncher::Cast(equip) == nullptr)
    {
        return;
    }

    // The weapon-select sound, then the toggle record.
    PlayOrRewindUISoundSlot(UI_SOUND_HUD_WEAPON_SELECT);
    SpaceSendActivateItem(subID, ACTIVATE_SUB_OP_TOGGLE);

    // The ship of the CHUDItem target.
    CShip* const ship = HUDShipOfObjRw(WatchedObject(m_Target));

    // The ship's target object when it is a CSimple.
    CSimple* targetObject = nullptr;
    if (ship->GetTarget() != nullptr)
    {
        CObject const* const object = ship->GetTarget()->Cobject();
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
        {
            targetObject = static_cast<CSimple*>(const_cast<CObject*>(object));
        }
    }

    // An active gun is aimed there.
    CEGun* const gun = CEGun::Cast(equip);
    if (equip->IsActive() && gun != nullptr)
    {
        gun->SetTarget(targetObject, ship->GetSubTarget());
    }

    if (s_ExplicitGroupAssignment)
    {
        m_ActiveWeaponGroup = NO_CURRENT_WEAPON_GROUP;
        g_WeaponGroups.SetCurrent(NO_CURRENT_WEAPON_GROUP);
    }
    else
    {
        g_WeaponGroups.StoreActive(g_WeaponGroups.GetCurrent());
    }
}

// Retail: 0x004db8f0
bool CHUD_Status::MouseEvent(Win3DMouseEvent const* event)
{
    // Always consumed.
    if (event->Button != WIN3D_MOUSE_LEFT)
        return true;

    NNToolTipHideGlobal();
    unsigned short const subID = m_SubTargetID;
    if (subID != SUBOBJ_ID_NONE && event->Action == WIN3D_MOUSE_PRESS)
    {
        ToggleLauncher(subID);
    }
    return true;
}

// A click in any column toggles the launcher at the scrolled row. Only the close
// button bypasses the base handler.
// Retail: 0x004db1c0
intptr_t CHUD_Status::SetProperty(int msg, uintptr_t control, uintptr_t param3)
{
    if (msg == WIN_NOTIFY_CLICK)
    {
        // The close button (not forwarded to the base).
        if (control == reinterpret_cast<uintptr_t>(m_CloseButton))
        {
            ToggleExpanded();
            return 1;
        }

        // A weapon row's text (name, number, ammo -- in that order) toggles the launcher at
        // m_WeaponTopRow + row and restarts m_RefreshTimer. The index that is read is tested
        // against the count, since a top row the scroll bar set since the last clamp can index
        // past the end. The original tests only the row.
        int row = 0;
        for (; row < HUD_WEAPON_ROWS; ++row)
        {
            if (control == reinterpret_cast<uintptr_t>(m_WeaponText[row]) ||
                control == reinterpret_cast<uintptr_t>(m_WeaponNumberText[row]) ||
                control == reinterpret_cast<uintptr_t>(m_AmmoText[row]))
            {
                break;
            }
        }
        if (row < HUD_WEAPON_ROWS && (unsigned)(m_WeaponTopRow + row) < m_Weapons.size())
        {
            ToggleLauncher(m_Weapons[m_WeaponTopRow + row].SubID);
            m_RefreshTimer = s_RefreshSeconds;
        }
    }
    else if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        if (!HUDIsMousePickBlocked() && control == reinterpret_cast<uintptr_t>(m_WeaponListScroll))
        {
            m_WeaponTopRow = (int)param3;
            m_RefreshTimer = s_RefreshSeconds;
        }
    }

    return CHUDTargetBase::SetProperty(msg, control, param3);
}

// Helpers local to this file.
namespace
{
    // The last IsMouseFlightUnlocked / IsMouseFlightHoldThresholdReached that Update saw. Only
    // Update reads or writes them.
    unsigned char s_StatusLastMouseFlightUnlocked = 0;
    unsigned char s_StatusLastMouseFlightHoldReached = 0;

    // The shared scratch buffers (TextScratch.h): the special-mode caption's format is
    // g_NNTextScratchA, its line and the weapon rows' name scratch g_NNTextScratchB. Each
    // capacity passed is g_NNTextScratchCapacity.
    wchar_t* const STATUS_SCRATCH_FORMAT = g_NNTextScratchA;
    wchar_t* const STATUS_SCRATCH_LINE = g_NNTextScratchB;
} // namespace

// Update flight captions every frame. Wait for the panel animations to finish before
// initialising weapon groups and refreshing inventory counts.
// Retail: 0x004db340
void CHUD_Status::Update()
{
    // Once the view object is live, sync the panel with SESSION_STATUS_PANEL_EXPANDED.
    if (m_PendingExpandedSync != 0 && WatchedObject(m_ViewObject) != nullptr)
    {
        m_PendingExpandedSync = 0;
        unsigned char const flag = TestGameSessionFlags(SESSION_STATUS_PANEL_EXPANDED) ? 1 : 0;
        if (flag != m_Expanded)
        {
            ToggleExpanded();
        }
    }

    // The captions follow the mouse-flight state.
    if ((IsMouseFlightUnlocked() ? 1 : 0) != s_StatusLastMouseFlightUnlocked)
    {
        UpdateSpecialModeCaptions();
        s_StatusLastMouseFlightUnlocked = IsMouseFlightUnlocked() ? 1 : 0;
    }
    if ((IsMouseFlightHoldThresholdReached() ? 1 : 0) != s_StatusLastMouseFlightHoldReached)
    {
        UpdateSpecialModeCaptions();
        s_StatusLastMouseFlightHoldReached = IsMouseFlightHoldThresholdReached() ? 1 : 0;
    }

    // The player ship and its behaviour manager.
    CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
    if (ship != nullptr)
    {
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior != nullptr)
        {
            if (behavior->GetAllowUserSteering() == 0 && !ship->IsUsingTradelane() &&
                behavior->GetDockingPortStatus() != 0)
            {
                // IDS_DOCKING shown, the cancel caption hidden; with a target of type
                // OBJ_TRADELANE_RING, the cancel caption gets the target's caption.
                m_SpecialModeText->SetProperty(TEXT_PROP_SET_IDS, IDS_DOCKING, 0);
                m_SpecialModeText->ShowAndActivate();
                m_SpecialModeTextCancel->HideAndDeactivate();
                m_DockingOrTradeLaneCaption = 1;
                IObjRW* const shipTarget = ship->GetTarget();
                if (shipTarget != nullptr)
                {
                    CObject const* object = shipTarget->Cobject();
                    if (object != nullptr &&
                        !IsObjectClass(object, CObject::CLASS_SIMPLE))
                    {
                        object = nullptr;
                    }
                    // A target without a CSimple faults here.
                    CSimple const* const simple = static_cast<CSimple const*>(object);
                    if ((simple->GetType() & OBJ_TRADELANE_RING) != 0)
                    {
                        if (HUDBuildObjectCaption(simple, &m_Caption, CAPTION_LOCATION, false))
                        {
                            m_SpecialModeTextCancel->SetProperty(
                                TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_Caption.Text), 0);
                            m_SpecialModeTextCancel->ShowAndActivate();
                        }
                    }
                }
            }
            else if (m_DockingOrTradeLaneCaption != 0 || ship->IsUsingTradelane())
            {
                if (ship->IsUsingTradelane())
                {
                    m_SpecialModeTextCancel->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_Caption.Text), 0);
                    m_SpecialModeTextCancel->ShowAndActivate();
                    m_DockingOrTradeLaneCaption = 1;
                }
                else
                {
                    m_DockingOrTradeLaneCaption = 0;
                    m_SpecialModeText->HideAndDeactivate();
                    m_SpecialModeTextCancel->HideAndDeactivate();
                    UpdateSpecialModeCaptions();
                }
            }
        }
    }

    // Nothing more while either animation runs.
    CHUDTargetBase::Update();
    CButtonScaler::Update();
    if (!CButtonMover::IsActive() && !CButtonScaler::IsActive())
    {
        // m_ShowWeaponList changed -- the rows and the scroll bar follow it.
        if (m_ShowWeaponList != m_LastShowWeaponList)
        {
            m_LastShowWeaponList = m_ShowWeaponList;
            m_RefreshTimer = s_RefreshSeconds;
            if (m_ShowWeaponList == 0)
            {
                for (int index = 0; index < HUD_WEAPON_ROWS; ++index)
                {
                    m_WeaponNumberText[index]->Hide();
                    m_WeaponText[index]->Hide();
                    m_AmmoText[index]->Hide();
                }
                m_WeaponListScroll->Hide();
                m_RefreshTimer = s_RefreshSeconds;
            }
            else
            {
                for (int index = 0; index < HUD_WEAPON_ROWS; ++index)
                {
                    m_WeaponNumberText[index]->Show();
                    m_WeaponText[index]->Show();
                    m_AmmoText[index]->Show();
                }
                m_WeaponListScroll->Show();
            }
        }

        // Launch with group 1 if it exists. In preset mode, a ship with no group 1
        // keeps its initial selection until the player chooses or assigns a group.
        if (m_PendingWeaponGroupInit != 0 && WatchedObject(m_ViewObject) != nullptr)
        {
            m_PendingWeaponGroupInit = 0;
            bool const hasFirstGroup = g_WeaponGroups.FindGroupIndex(0) != NO_WEAPON_GROUP_INDEX;
            m_ActiveWeaponGroup = hasFirstGroup || !s_ExplicitGroupAssignment ? 0 : NO_CURRENT_WEAPON_GROUP;
            g_WeaponGroups.SetCurrent(m_ActiveWeaponGroup);
            if (hasFirstGroup)
                g_WeaponGroups.Activate(0);
            else if (!s_ExplicitGroupAssignment)
                g_WeaponGroups.StoreActive(0);
        }

        // With a live CHUDItem target, the rest runs once m_RefreshTimer plus the frame time
        // (kept in double) passes s_RefreshSeconds; <= and NaN skip. The sum is stored
        // before the test and s_RefreshSeconds taken off after it.
        if (WatchedObject(m_Target) != nullptr)
        {
            double const sum = GetClientFrameTimeCapped() + (double)m_RefreshTimer;
            m_RefreshTimer = (float)sum;
            if (sum > (double)s_RefreshSeconds)
            {
                m_RefreshTimer = (float)(sum - (double)s_RefreshSeconds);
                if (!CButtonMover::IsActive() && !CButtonScaler::IsActive())
                {
                    m_ThrustersOn = 0;
                    m_HasThruster = 0;
                    m_UsingTradeLane = 0;
                    m_CruiseActive = 0;

                    IObjRW* const player = GetPlayerObjRW();
                    if (player != nullptr)
                    {
                        // The first mine dropper and the first countermeasure dropper are asked
                        // for their ammo count; both answers are dropped.
                        CObject* const object = const_cast<CObject*>(player->Cobject());
                        if (object != nullptr &&
                            IsObjectClass(object, CObject::CLASS_EQ_OBJ))
                        {
                            CEqObj* const owner = static_cast<CEqObj*>(object);
                            EquipTraverser mineWalk(EQUIP_TYPE_MINE_DROPPER);
                            CEquip* const mine = owner->GetEquipManager().Traverse(mineWalk);
                            if (mine != nullptr)
                            {
                                CELauncher* const launcher = CELauncher::Cast(mine);
                                if (launcher != nullptr)
                                {
                                    launcher->GetAmmoCount();
                                }
                            }
                            EquipTraverser cmWalk(EQUIP_TYPE_CM_DROPPER);
                            CEquip* const cm = owner->GetEquipManager().Traverse(cmWalk);
                            if (cm != nullptr)
                            {
                                CELauncher* const launcher = CELauncher::Cast(cm);
                                if (launcher != nullptr)
                                {
                                    launcher->GetAmmoCount();
                                }
                            }
                        }

                        // The ship-state bytes. When the chain gives no ship the code goes on
                        // with a null ship and faults.
                        CShip* const playerShip = HUDShipOfObjRw(GetPlayerObjRW());
                        if (playerShip != nullptr)
                        {
                            m_ThrustersOn = playerShip->AnyThrustersOn() ? 1 : 0;
                        }
                        if (playerShip->IsUsingTradelane())
                        {
                            m_UsingTradeLane = 1;
                        }
                        if (playerShip->IsCruiseActive())
                        {
                            m_CruiseActive = 1;
                        }
                        if (playerShip->GetEquipManager().FindFirst(EQUIP_TYPE_THRUSTER) != nullptr)
                        {
                            m_HasThruster = 1;
                        }
                    }

                    UpdateRepairBatteryCounts();
                    if (IsLootInReach())
                    {
                        m_LootButton->ShowAndActivate();
                    }
                    else
                    {
                        m_LootButton->HideAndDeactivate();
                    }
                    if (m_Expanded != 0)
                    {
                        ShowWeaponRows();
                    }
                }
            }
        }
    }

    // Also reached while an animation runs: the toggle button is hidden while the panel is open
    // and the mover is idle.
    uintptr_t const hideToggle = (m_Expanded != 0 && !CButtonMover::IsActive()) ? 1u : 0u;
    m_ToggleButton->SetProperty(WIN_PROP_HIDE, hideToggle, 0);
}

// Choose a flight mode caption and the bound key that returns to free flight.
// Trade lane travel leaves the second line for the route.
// Retail: 0x004dca20
void CHUD_Status::UpdateSpecialModeCaptions()
{
    // Without the captions both keep the state they have.
    if (!s_SpecialModeCaptions)
    {
        return;
    }

    // The player ship: in a tradelane, and whether the current behaviour is
    // BEHAVIOR_FORMATION.
    bool tradelane = false;
    bool hideText = false;
    CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
    if (ship != nullptr)
    {
        if (ship->IsUsingTradelane())
        {
            tradelane = true;
        }
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior != nullptr && behavior->GetCurrentBehaviorIndex() == BEHAVIOR_FORMATION)
        {
            hideText = true;
        }
    }

    // Outside the turret view, with mouse flight unlocked (or BEHAVIOR_FORMATION) and no
    // tradelane, the cancel caption is hidden; the text is hidden as well unless the rear view
    // is up or the mouse-flight hold has fired without BEHAVIOR_FORMATION. Otherwise both show.
    bool hideCancel = false;
    if (TurretView == 0 && (IsMouseFlightUnlocked() || hideText) && !tradelane)
    {
        hideCancel = true;
        if (RearView != 0)
        {
            hideText = false;
        }
        else if (IsMouseFlightHoldThresholdReached() && !hideText)
        {
            hideText = false;
        }
        else
        {
            hideText = true;
        }
    }
    else
    {
        hideCancel = false;
        hideText = false;
    }

    m_SpecialModeText->SetProperty(WIN_PROP_HIDE, hideText ? 1u : 0u, 0);
    m_SpecialModeTextCancel->SetProperty(WIN_PROP_HIDE, hideCancel ? 1u : 0u, 0);
    if (hideText)
    {
        return;
    }

    if (TurretView != 0)
    {
        m_SpecialModeText->SetProperty(TEXT_PROP_SET_IDS, IsMouseFlightUnlocked() ? IDS_TURRET_VIEW : IDS_TURRET_VIEW_MOUSE_FLIGHT, 0);
        if (tradelane)
        {
            return;
        }
    }
    else if (RearView != 0)
    {
        m_SpecialModeText->SetProperty(TEXT_PROP_SET_IDS, IDS_REAR_VIEW, 0);
        if (tradelane)
        {
            return;
        }
    }
    else if (tradelane)
    {
        m_SpecialModeText->HideAndDeactivate();
        return;
    }
    else
    {
        m_SpecialModeText->SetProperty(TEXT_PROP_SET_IDS, IDS_MOUSE_FLIGHT, 0);
    }

    // The cancel caption -- IDS_PRESS_KEY_FOR_FREE_FLIGHT as a format around the name of the
    // key bound to the command that leaves the mode ("???" when none is bound):
    // USER_AUTO_TURRET in the turret view, USER_CANCEL with mouse flight unlocked,
    // USER_TURN_SHIP otherwise.
    GetIDsStringWWithRawFallback(IDS_PRESS_KEY_FOR_FREE_FLIGHT, STATUS_SCRATCH_FORMAT,
                                 g_NNTextScratchCapacity);
    wchar_t keyName[0x100];
    wcscpy(keyName, L"???");
    unsigned command = USER_TURN_SHIP;
    if (TurretView != 0)
    {
        command = USER_AUTO_TURRET;
    }
    else if (IsMouseFlightUnlocked())
    {
        command = USER_CANCEL;
    }
    KeyBindingLookup binding;
    if (KeyMapFindActiveBinding(command, &binding))
    {
        KeyMapFormatBindingName(&binding, keyName, _countof(keyName));
    }
    swprintf(STATUS_SCRATCH_LINE, NN_TEXT_SCRATCH_CAPACITY, STATUS_SCRATCH_FORMAT, keyName);
    m_SpecialModeTextCancel->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(STATUS_SCRATCH_LINE), 0);
}

// Retail: 0x004de2f0
void CHUD_Status::UpdateRepairBatteryCounts()
{
    // The count of the first non-mission entry, 0 without one, capped at s_NanobotCountMax /
    // s_BatteryCountMax (999, signed).
    wchar_t text[0x20];
    EquipDesc const* const repair = FindPlayerNonMissionEquip(g_NanobotArchID);
    int repairCount = 0;
    if (repair != nullptr)
    {
        repairCount = repair->Count;
        if (repairCount > s_NanobotCountMax)
        {
            repairCount = s_NanobotCountMax;
        }
    }
    swprintf(text, _countof(text), L"%d", repairCount);
    m_RepairCountText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0x10);

    EquipDesc const* const battery = FindPlayerNonMissionEquip(g_ShieldBatteryArchID);
    int batteryCount = 0;
    if (battery != nullptr)
    {
        batteryCount = battery->Count;
        if (batteryCount > s_BatteryCountMax)
        {
            batteryCount = s_BatteryCountMax;
        }
    }
    swprintf(text, _countof(text), L"%d", batteryCount);
    m_BatteryCountText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0x10);
}

// Offer tractor-all only if the player can steer and at least one nearby item fits.
// Retail: 0x004de3a0
bool CHUD_Status::IsLootInReach()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return false;
    }
    if (GetPlayerEngineCruiseActive())
    {
        return false;
    }
    CShip* const ship = HUDShipOfObjRw(player);
    if (ship == nullptr)
    {
        return false;
    }
    IBehaviorManager* const behavior = ship->GetBehaviorInterface();
    if (behavior == nullptr)
    {
        return false;
    }
    if (behavior->GetAllowUserSteering() == 0)
    {
        return false;
    }
    if (ship->IsUsingTradelane())
    {
        return false;
    }

    // The loot list.
    int kind = (int)ClientGameobjKind::LOOT;
    CClientGameobj* loot = ClientObjDB_GetKindHead(&kind);
    while (loot != nullptr)
    {
        // The player's position first, then the loot's; the distance squared is summed x, z, y
        // in double. >= s_TractorAllRangeSquared (1e6) and NaN skip.
        Vector const& playerPos = player->GetPosition();
        Vector const& lootPos = static_cast<IObjRW*>(loot)->GetPosition();
        double const dx = (double)lootPos.x - (double)playerPos.x;
        double const dy = (double)lootPos.y - (double)playerPos.y;
        double const dz = (double)lootPos.z - (double)playerPos.z;
        double const distanceSquared = dx * dx + dz * dz + dy * dy;
        if (distanceSquared < (double)s_TractorAllRangeSquared)
        {
            // The CLoot behind it and the ship's room for its contents. A non-loot object gives a
            // null container, which faults at ContentsArch.
            CBase* const base = static_cast<CBase*>(static_cast<IObjInspectImpl*>(loot));
            CObject* lootObject = nullptr;
            if (base != nullptr && base->Cobject() != nullptr &&
                IsObjectClass(base->Cobject(), CObject::CLASS_LOOT))
            {
                lootObject = base->Cobject();
            }
            CLoot* const container = static_cast<CLoot*>(lootObject);
            if (ship->GetSpaceForCargoType(container->ContentsArch()) > 0)
            {
                return true;
            }
        }
        loot = loot->GetListNext();
    }
    return false;
}

// Fill the visible page using one-based weapon numbers from the full list.
// Retail: 0x004ddeb0
void CHUD_Status::ShowWeaponRows()
{
    RebuildWeaponList();

    // m_WeaponTopRow is clamped with an unsigned compare.
    int const count = (int)m_Weapons.size();
    int maxTop = 0;
    if (count > HUD_WEAPON_ROWS)
    {
        maxTop = count - HUD_WEAPON_ROWS;
    }
    if ((unsigned)m_WeaponTopRow > (unsigned)maxTop)
    {
        m_WeaponTopRow = maxTop;
    }

    // Fill rows 0.. from m_WeaponTopRow while both last.
    int row = 0;
    int index = m_WeaponTopRow;
    if (index < count)
    {
        for (;;)
        {
            HUDStatusWeapon const& weapon = m_Weapons[index];
            if (s_ShowWeaponGroups)
                m_RowGroups[row] = g_WeaponGroups.GetGroupMask(weapon.Hardpoint.c_str());
            STATUS_SCRATCH_LINE[0] = 0;
            GetIDsStringWWithRawFallback((unsigned)weapon.IDsName, STATUS_SCRATCH_LINE,
                                         g_NNTextScratchCapacity);
            m_WeaponText[row]->Show();
            m_WeaponNumberText[row]->Show();
            m_WeaponText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(STATUS_SCRATCH_LINE), 0);

            ++index;
            char numberText[0x20];
            sprintf(numberText, "%d", index);
            m_WeaponNumberText[row]->SetNumberText(numberText);

            char ammoAndDelayText[0x20];
            if (s_ShowRefireDelay && FormatAmmoAndRefireDelay(weapon, ammoAndDelayText))
            {
                m_AmmoText[row]->Show();
                m_AmmoText[row]->SetNumberText(ammoAndDelayText);
            }
            else if (weapon.AmmoCount >= 0)
            {
                m_AmmoText[row]->Show();
                char ammoCountText[0x20];
                sprintf(ammoCountText, "%d", weapon.AmmoCount);
                m_AmmoText[row]->SetNumberText(ammoCountText);
            }
            else
            {
                m_AmmoText[row]->Hide();
            }

            ++row;
            if (row >= HUD_WEAPON_ROWS)
            {
                break;
            }
            if (index >= count)
            {
                break;
            }
        }
    }

    m_WeaponListScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(count - 1));

    // The rows left over are hidden.
    for (; row < HUD_WEAPON_ROWS; ++row)
    {
        m_RowGroups[row] = 0;
        m_WeaponNumberText[row]->Hide();
        m_AmmoText[row]->Hide();
        m_WeaponText[row]->Hide();
    }
}

// Helpers local to this file.
namespace
{
    // The auto-avoidance toggle that OnEvent USER_TOGGLE_AUTO_AVOIDANCE flips. Nothing else
    // touches it. The auto-level toggle is freelancer.exe's PlayerStart::g_AutoLevel, which
    // starts as [Player] auto_level of decomp_extended.ini says.
    unsigned char s_StatusAutoAvoidance = 0;

    // The ship's first tractor pulls in every object of targets (IObjAffect::TractorAll).
    // False without a tractor. Only TractorInAllLoot calls it.
    // Retail: 0x00544d00
    bool ShipTractorInTargets(IObjRW* player, std::vector<IObjRW*> const& targets)
    {
        // A null ship faults in FindFirst.
        CShip* const ship = HUDShipOfObjRw(player);
        CEquip* const tractor = ship->GetEquipManager().FindFirst(EQUIP_TYPE_TRACTOR);
        if (tractor == nullptr)
        {
            return false;
        }
        unsigned short tractorID = tractor->GetID();
        static_cast<IObjAffect*>(player)->TractorAll(&tractorID, targets,
                                                  (int)GetPlayerConnectionID());
        return true;
    }
} // namespace

// Group seeking launchers into one command. Cruise disruptors take precedence over
// the hardpoint's torpedo classification.
// Retail: 0x004dd4e0
void CHUD_Status::FireSeekerGuns(int mode)
{
    // The player ship and its first gun; nothing without them.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    CObject* const object = const_cast<CObject*>(player->Cobject());
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return;
    }
    CShip* const ship = static_cast<CShip*>(object);

    // The ids go to a 26-slot buffer; collection stops at 26.
    unsigned short ids[26];
    int count = 0;
    EquipTraverser walk(EQUIP_TYPE_GUN);
    CEGun* gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
    if (gun == nullptr)
    {
        return;
    }
    while (gun != nullptr)
    {
        // Only guns whose munition seeks count.
        if (gun->MunitionArch()->Seeker != 0)
        {
            bool torpedo = false;
            bool cruiseDisruptor = false;
            if (gun->MunitionArch()->CruiseDisruptor) // a second MunitionArch call
            {
                cruiseDisruptor = true;
            }
            else
            {
                // The gun's hardpoint against every name of the ship archetype's legal hp types
                // (DACOM stricmp); a match under HP_TYPE_TORPEDO, HP_TYPE_TORPEDO_SPECIAL1 or
                // HP_TYPE_TORPEDO_SPECIAL2 marks it.
                CacheString const hpName = gun->GetParentHPName();
                Archetype::CShipArchetype const* const shipArch =
                    static_cast<Archetype::CShipArchetype const*>(ship->GetArchetype());
                int const typeCount = (int)shipArch->LegalHps.size();
                for (int typeIndex = 0; typeIndex < typeCount; ++typeIndex)
                {
                    Archetype::LegalHPTypes const& legal = shipArch->LegalHps[typeIndex];
                    int const nameCount = (int)legal.Hardpoints.size();
                    for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
                    {
                        if (_stricmp(legal.Hardpoints[nameIndex].Value, hpName.Value) != 0)
                            continue;

                        unsigned const type = (unsigned)legal.Type;
                        if (type == HP_TYPE_TORPEDO || type == HP_TYPE_TORPEDO_SPECIAL1 || type == HP_TYPE_TORPEDO_SPECIAL2)
                        {
                            torpedo = true;
                        }
                    }
                }
            }

            bool take = false;
            if (mode == SEEKER_MISSILE)
            {
                take = !torpedo && !cruiseDisruptor;
            }
            else if (mode == SEEKER_TORPEDO)
            {
                take = torpedo;
            }
            else if (mode == SEEKER_CRUISE_DISRUPTOR)
            {
                take = cruiseDisruptor;
            }
            if (take)
            {
                // Collection stops when the buffer is full, and those 26 are fired.
                if (count >= (int)_countof(ids))
                    break;
                ids[count] = gun->GetID();
                ++count;
            }
        }
        gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
    }

    // One FireWeapons call at the targetable-objects aim point (g_HUDTargetableObjects).
    if (count == 0)
    {
        return;
    }
    Vector aim;
    g_HUDTargetableObjects->GetAimPoint(&aim);
    static_cast<IObjAffect*>(player)->FireWeapons(ids, (unsigned)count, &aim,
                                              (int)GetPlayerConnectionID());
}

// The selected group uses the live launcher states. Other groups use saved hardpoints.
// Retail: 0x004dcc60
void CHUD_Status::FireWeaponGroup(int group)
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    Vector aim;
    g_HUDTargetableObjects->GetAimPoint(&aim);
    RememberWeaponGroup(group);
    if (group == m_ActiveWeaponGroup)
    {
        // The active group -- a null list fires every active launcher.
        static_cast<IObjAffect*>(player)->FireWeapons(nullptr, 0, &aim,
                                                  (int)GetPlayerConnectionID());
        return;
    }
    // The group's launchers, at most 16.
    unsigned short ids[16];
    int const count = g_WeaponGroups.GetGroupEquipIDs(group, ids, (int)_countof(ids));
    if (count > 0)
    {
        static_cast<IObjAffect*>(player)->FireWeapons(ids, (unsigned)count, &aim,
                                                  (int)GetPlayerConnectionID());
    }
}

// Prioritise zero-volume goods, then repair supplies, then price. Equal values retain
// the order of the client loot list.
// Retail: 0x004de4c0
void CHUD_Status::TractorInAllLoot()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }

    // The loot within 1000 m (s_TractorAllRangeSquared). The offset is rounded to three floats
    // (player position asked first); the square is summed y, z, x in double against it, >= and
    // NaN skipping.
    std::vector<IObjRW*> loot;
    int kind = (int)ClientGameobjKind::LOOT;
    CClientGameobj* item = ClientObjDB_GetKindHead(&kind);
    while (item != nullptr)
    {
        Vector const& playerPos = player->GetPosition();
        Vector const& itemPos = static_cast<IObjRW*>(item)->GetPosition();
        float const offsetZ = itemPos.z - playerPos.z;
        float const offsetY = itemPos.y - playerPos.y;
        float const offsetX = itemPos.x - playerPos.x;
        double distanceSquared = (double)offsetY * (double)offsetY +
                                 (double)offsetZ * (double)offsetZ;
        distanceSquared += (double)offsetX * (double)offsetX;
        if (distanceSquared < (double)s_TractorAllRangeSquared)
        {
            loot.insert(loot.end(), static_cast<IObjRW*>(item));
        }
        item = item->GetListNext();
    }

    // A value per loot -- 1e30 for contents of volume 0, 1e20 for nanobots and shield
    // batteries (both ids read once, before the loop), else the good's price, else 0.
    int const count = (int)loot.size();
    unsigned const nanobotArchID = g_NanobotArchID;
    unsigned const batteryArchID = g_ShieldBatteryArchID;
    std::vector<float> values;
    for (int index = 0; index < count; ++index)
    {
        float value = 0.0f;
        CObject const* const object = loot[index]->Cobject();
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_LOOT))
        {
            Archetype::CEquipmentArchetype const* const contents =
                static_cast<CLoot const*>(object)->ContentsArch();
            unsigned const contentsID = contents->GetID();
            if (contents->Volume == 0.0f)                         // NaN is not equal
            {
                value = ZERO_VOLUME_LOOT_VALUE;
            }
            else if (contentsID == nanobotArchID || contentsID == batteryArchID)
            {
                value = REPAIR_LOOT_VALUE;
            }
            else
            {
                CGoodInfo const* const good = GoodList::FindByID(Arch2Good(contentsID));
                if (good != nullptr)
                {
                    value = good->Price;
                }
            }
        }
        values.push_back(value);
    }

    // Bubble sort, highest value first, the loot swapped alongside. A pair swaps only when the
    // first is strictly below the second.
    int const last = count - 1;
    bool sorted = true;
    do
    {
        sorted = true;
        if (last <= 0)
        {
            break;
        }
        for (int index = 0; index < last; ++index)
        {
            if (!(values[index] < values[index + 1]))
                continue;

            float const higher = values[index + 1];
            values[index + 1] = values[index];
            values[index] = higher;
            IObjRW* const swapped = loot[index];
            loot[index] = loot[index + 1];
            loot[index + 1] = swapped;
            sorted = false;
        }
    } while (!sorted);

    // The ship's tractor takes the list when the player is a ship gameobj.
    CClientGameobj* const playerObject =
        static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(player));
    if (playerObject->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        ShipTractorInTargets(player, loot);
    }
}

// Handle status and ship commands. Weapon keys index the full list even when the
// panel is scrolled.
// Retail: 0x004dba50
bool CHUD_Status::OnEvent(unsigned msgID)
{
    // Nothing without a server; while the HUD may not pick only the afterburner key's release
    // is acted on.
    if (g_Server == nullptr)
    {
        return false;
    }
    if (HUDIsMousePickBlocked())
    {
        if (msgID == USER_AFTERBURN && HUDCommandRecord()->KeyDown == 0)
        {
            SetPlayerAfterburner(false);
        }
        return false;
    }

    // The player must be a ship gameobj whose object is a ship.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return false;
    }
    CClientGameobj* const playerObject =
        static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(player));
    if (playerObject->GetManagerKind() != ClientGameobjKind::SHIP)
    {
        return false;
    }
    CShip* const ship = HUDShipOfObjRw(player);
    if (ship == nullptr)
    {
        return false;
    }

    // Ids outside the switch answer false; every case answers true.
    switch (msgID)
    {
    case USER_AFTERBURN:
        // Afterburner key -- post AFTERBURN_ON while it is down, AFTERBURN_OFF once it is up.
        HUDPostCommand(HUDCommandRecord()->KeyDown != 0 ? USER_AFTERBURN_ON : USER_AFTERBURN_OFF,
                       0);
        return true;

    case USER_AFTERBURN_OFF:
        SetPlayerAfterburner(false);
        return true;

    case USER_AFTERBURN_ON:
        SetPlayerAfterburner(true);
        return true;

    case USER_TOGGLE_AUTO_AVOIDANCE:
        s_StatusAutoAvoidance = (s_StatusAutoAvoidance == 0) ? 1 : 0;
        SetPlayerAutoAvoidance(s_StatusAutoAvoidance != 0);
        return true;

    case USER_TOGGLE_AUTO_LEVEL:
        if (s_AutoLevelToggle)
        {
            PlayerStart::g_AutoLevel = !PlayerStart::g_AutoLevel;
        }
        SetPlayerAutoLevel(PlayerStart::g_AutoLevel);
        return true;

    case USER_SWITCH_TO_PLAYER_SHIP:
    case USER_SWITCH_TO_WEAPON_LIST:
        // Open the panel when it is closed, then hide (USER_SWITCH_TO_PLAYER_SHIP) or show
        // (USER_SWITCH_TO_WEAPON_LIST) the weapon list -- m_ShowWeaponList and
        // SESSION_WEAPON_LIST.
        if (m_Expanded == 0)
        {
            ToggleExpanded();
        }
        m_ShowWeaponList = (msgID == USER_SWITCH_TO_WEAPON_LIST) ? 1 : 0;
        SetGameSessionFlags(SESSION_WEAPON_LIST, msgID == USER_SWITCH_TO_WEAPON_LIST);
        return true;

    case USER_STATUS:
    case USER_MINIMIZE_HUD:
        ToggleExpanded();
        return true;

    case USER_COLLECT_LOOT:
        TractorInAllLoot();
        return true;

    case USER_REPAIR_HEALTH:
    {
        // Nanobots -- used (success sound) unless there are none or the hull is exactly whole
        // (NaN uses them); else the failure sound.
        EquipDesc const* const repair = FindPlayerNonMissionEquip(g_NanobotArchID);
        if (repair != nullptr && !(ship->GetRelativeHealth() == 1.0f))
        {
            static_cast<IObjAffect*>(player)->UseItem(repair->ID, (unsigned)repair->Count,
                                                      (int)GetPlayerConnectionID());
            PlayOrRewindUISoundSlot(UI_SOUND_USE_NANOBOTS_SUCCESS);
            return true;
        }
        PlayOrRewindUISoundSlot(UI_SOUND_USE_NANOBOTS_FAILURE);
        return true;
    }

    case USER_REPAIR_SHIELD:
    {
        // Shield batteries -- used (success sound) on the first shield whose relative health is
        // below 1 and whose max hit points are above 0; else the failure sound.
        EquipDesc const* const battery = FindPlayerNonMissionEquip(g_ShieldBatteryArchID);
        if (battery != nullptr)
        {
            EquipTraverser walk(EQUIP_TYPE_SHIELD);
            CEquip* shield = ship->GetEquipManager().Traverse(walk);
            while (shield != nullptr)
            {
                if (shield->GetRelativeHealth() < 1.0f && shield->GetMaxHitPoints() > 0.0f)
                {
                    static_cast<IObjAffect*>(player)->UseItem(
                        battery->ID, (unsigned)battery->Count,
                        (int)GetPlayerConnectionID());
                    PlayOrRewindUISoundSlot(UI_SOUND_USE_SHIELD_BATTERY_SUCCESS);
                    return true;
                }
                shield = ship->GetEquipManager().Traverse(walk);
            }
        }
        PlayOrRewindUISoundSlot(UI_SOUND_USE_SHIELD_BATTERY_FAILURE);
        return true;
    }

    case USER_WEAPON_GROUP1:
    case USER_WEAPON_GROUP2:
    case USER_WEAPON_GROUP3:
    case USER_WEAPON_GROUP4:
    case USER_WEAPON_GROUP5:
    case USER_WEAPON_GROUP6:
    {
        // Re-selecting a preset also discards any temporary changes.
        int const group = (int)(msgID - USER_WEAPON_GROUP1);
        if (!s_ExplicitGroupAssignment)
            g_WeaponGroups.StoreActive(g_WeaponGroups.GetCurrent());
        g_WeaponGroups.SetCurrent(group);
        g_WeaponGroups.Activate(group);
        m_ActiveWeaponGroup = group;
        RememberWeaponGroup(group);
        m_RefreshTimer = s_RefreshSeconds;
        return true;
    }

    case USER_TOGGLE_WEAPON1:
    case USER_TOGGLE_WEAPON2:
    case USER_TOGGLE_WEAPON3:
    case USER_TOGGLE_WEAPON4:
    case USER_TOGGLE_WEAPON5:
    case USER_TOGGLE_WEAPON6:
    case USER_TOGGLE_WEAPON7:
    case USER_TOGGLE_WEAPON8:
    case USER_TOGGLE_WEAPON9:
    case USER_TOGGLE_WEAPON10:
    {
        // Toggle launcher 0..9 of m_Weapons (no m_WeaponTopRow offset) and restart
        // m_RefreshTimer.
        unsigned const row = msgID - USER_TOGGLE_WEAPON1;
        if (m_Weapons.size() > row)
        {
            ToggleLauncher(m_Weapons[row].SubID);
            m_RefreshTimer = s_RefreshSeconds;
        }
        return true;
    }

    case USER_FIRE_WEAPON1:
    case USER_FIRE_WEAPON2:
    case USER_FIRE_WEAPON3:
    case USER_FIRE_WEAPON4:
    case USER_FIRE_WEAPON5:
    case USER_FIRE_WEAPON6:
    case USER_FIRE_WEAPON7:
    case USER_FIRE_WEAPON8:
    case USER_FIRE_WEAPON9:
    case USER_FIRE_WEAPON10:
    {
        // Fire launcher 0..9 of m_Weapons alone at the aim point.
        unsigned const row = msgID - USER_FIRE_WEAPON1;
        if (m_Weapons.size() <= row)
            return true;

        IObjRW* const shooter = GetPlayerObjRW();
        if (shooter == nullptr)
        {
            return true;
        }
        unsigned short subID = m_Weapons[row].SubID;
        Vector aim;
        g_HUDTargetableObjects->GetAimPoint(&aim);
        static_cast<IObjAffect*>(shooter)->FireWeapons(&subID, 1, &aim,
                                                   (int)GetPlayerConnectionID());
        return true;
    }

    case USER_FIRE_WEAPON_GROUP1:
    {
        // Fire weapon group 0 -- the steps of FireWeaponGroup(0).
        IObjRW* const shooter = GetPlayerObjRW();
        if (shooter == nullptr)
        {
            return true;
        }
        Vector aim;
        g_HUDTargetableObjects->GetAimPoint(&aim);
        RememberWeaponGroup(0);
        if (m_ActiveWeaponGroup == 0)
        {
            static_cast<IObjAffect*>(shooter)->FireWeapons(nullptr, 0, &aim,
                                                       (int)GetPlayerConnectionID());
            return true;
        }
        unsigned short ids[16];
        int const count = g_WeaponGroups.GetGroupEquipIDs(0, ids, (int)_countof(ids));
        if (count > 0)
        {
            static_cast<IObjAffect*>(shooter)->FireWeapons(ids, (unsigned)count, &aim,
                                                       (int)GetPlayerConnectionID());
        }
        return true;
    }

    case USER_FIRE_WEAPON_GROUP2:
    case USER_FIRE_WEAPON_GROUP3:
    case USER_FIRE_WEAPON_GROUP4:
    case USER_FIRE_WEAPON_GROUP5:
    case USER_FIRE_WEAPON_GROUP6:
        // Fire weapon group 1..5.
        FireWeaponGroup((int)(msgID - USER_FIRE_WEAPON_GROUP1));
        return true;

    case USER_ASSIGN_WEAPON_GROUP1:
    case USER_ASSIGN_WEAPON_GROUP2:
    case USER_ASSIGN_WEAPON_GROUP3:
    case USER_ASSIGN_WEAPON_GROUP4:
    case USER_ASSIGN_WEAPON_GROUP5:
    case USER_ASSIGN_WEAPON_GROUP6:
    {
        // Store the active launchers as weapon group 0..5.
        int const group = (int)(msgID - USER_ASSIGN_WEAPON_GROUP1);
        g_WeaponGroups.StoreActive(group);
        RememberWeaponGroup(group);
        if (s_ShowWeaponGroups)
            m_RefreshTimer = s_RefreshSeconds;
        return true;
    }

    case USER_REMAPPABLE_LEFT:
    case USER_REMAPPABLE_RIGHT:
    case USER_REMAPPABLE_UP:
    case USER_REMAPPABLE_DOWN:
    {
        // Nothing in the rear view; else post (skipping modifiers) the camera look command in
        // the turret view (while g_TurretViewKeysTurnCamera is set), or the ship rotation
        // command.
        static unsigned const TURRET_COMMANDS[4] = {
            USER_LOOK_ROTATE_CAMERA_LEFT, USER_LOOK_ROTATE_CAMERA_RIGHT,
            USER_LOOK_ROTATE_CAMERA_UP, USER_LOOK_ROTATE_CAMERA_DOWN};
        static unsigned const SHIP_COMMANDS[4] = {USER_Y_ROTATE, USER_Y_UNROTATE, USER_X_ROTATE,
                                                  USER_X_UNROTATE};
        if (RearView != 0)
        {
            return true;
        }
        unsigned const slot = msgID - USER_REMAPPABLE_LEFT;
        bool const turnCamera = TurretView != 0 && g_TurretViewKeysTurnCamera;
        HUDPostCommand(turnCamera ? TURRET_COMMANDS[slot] : SHIP_COMMANDS[slot], 1);
        return true;
    }

    case USER_LAUNCH_MISSILES:
        FireSeekerGuns(SEEKER_MISSILE); // missiles
        return true;

    case USER_LAUNCH_TORPEDOS:
        FireSeekerGuns(SEEKER_TORPEDO); // torpedoes
        return true;

    case USER_LAUNCH_CRUISE_DISRUPTORS:
        FireSeekerGuns(SEEKER_CRUISE_DISRUPTOR); // cruise disruptors
        return true;

    case USER_LAUNCH_MINES:
    case USER_LAUNCH_COUNTERMEASURES:
    {
        // Drop from every mine dropper (USER_LAUNCH_MINES) or every countermeasure dropper
        // (USER_LAUNCH_COUNTERMEASURES) of the player's CEqObj -- the ids into a 24-slot
        // buffer, then FireWeapons with no target position.
        IObjRW* const dropper = GetPlayerObjRW();
        if (dropper == nullptr)
        {
            return true;
        }
        CObject* const object = const_cast<CObject*>(dropper->Cobject());
        if (object == nullptr)
        {
            return true;
        }
        if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            return true;
        }
        CEqObj* const owner = static_cast<CEqObj*>(object);
        EquipTraverser walk(msgID == USER_LAUNCH_MINES ? EQUIP_TYPE_MINE_DROPPER : EQUIP_TYPE_CM_DROPPER);
        CEquip* equip = owner->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
        {
            return true;
        }
        unsigned short ids[24];
        int count = 0;
        while (equip != nullptr && count < (int)_countof(ids))
        {
            ids[count] = equip->GetID();
            ++count;
            equip = owner->GetEquipManager().Traverse(walk);
        }
        if (count == 0)
        {
            return true;
        }
        static_cast<IObjAffect*>(dropper)->FireWeapons(ids, (unsigned)count, nullptr,
                                                   (int)GetPlayerConnectionID());
        return true;
    }

    default:
        return false;
    }
}

// ---------------------------------------------------------------------------------------------
// Factories
// ---------------------------------------------------------------------------------------------

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_Status> s_HUDStatusFactory("Status");
} // namespace
