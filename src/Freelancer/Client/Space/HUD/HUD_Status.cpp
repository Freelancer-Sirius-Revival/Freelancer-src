// The status panel: weapons, nanobots, shield batteries, captions of the flight modes and the
// commands for them.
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
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Constants local to this file.
namespace
{
    // Seconds. show_refire_delay does not show shorter ones.
    float const MIN_SHOWN_REFIRE_DELAY = 1.0f;
    unsigned const ACTIVE_GROUP_DIGIT_COLOUR = 0xff75eaff;
    unsigned const GROUP_DIGIT_COLOUR = 0xffc2b9af;
    // Above any price, for the order of the loot.
    float const ZERO_VOLUME_LOOT_VALUE = 1.0e30f;
    float const REPAIR_LOOT_VALUE = 1.0e20f;
} // namespace

// Variables local to this file.
namespace
{
    CHUD_Status* s_HUDStatus = nullptr;
} // namespace

bool g_TurretViewKeysTurnCamera = true;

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
                           "In flight, only Assign Weapon Group saves a selection; toggling a "
                           "weapon clears the yellow group indicator and Activate Weapon Group "
                           "restores the saved selection. Off, toggling edits the selected "
                           "group."),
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

    // False when there is no launcher, the delay is below MIN_SHOWN_REFIRE_DELAY or the text does
    // not fit. The row then shows only the ammunition.
    bool FormatAmmoAndRefireDelay(HUDStatusWeapon const& weapon, char (&out)[0x20])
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
            return _snprintf_s(out, sizeof(out), _TRUNCATE, "%d--%.1f", weapon.AmmoCount, remaining) >= 0;
        return _snprintf_s(out, sizeof(out), _TRUNCATE, "%.1f", remaining) >= 0;
    }
} // namespace


CHUD_Status* GetHUDStatus()
{
    return s_HUDStatus;
}

bool HUDStatusIsTurretView()
{
    return s_HUDStatus->TurretView;
}

bool HUDStatusIsRearView()
{
    return s_HUDStatus->RearView;
}

// Constants local to this file.
namespace
{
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

    // Wide enough for every count.
    wchar_t const STATUS_COUNT_PLACEHOLDER[] = L"123";
} // namespace

HUDStatusCaption::HUDStatusCaption()
{
    Text = nullptr;
    Capacity = 0;
}

HUDStatusCaption::~HUDStatusCaption()
{
    if (Text != nullptr)
    {
        free(Text);
        Text = nullptr;
        Capacity = 0;
    }
}

// Retail: 0x004da170
CHUD_Status::CHUD_Status(INIReader& /*reader*/)
    : m_PendingWeaponGroupInit(true)
    , m_ActiveWeaponGroup(0)
    , m_RefreshTimer(s_RefreshSeconds)
    , m_ShowWeaponList(true)
    , m_LastShowWeaponList(true)
    , TurretView(false)
    , RearView(false)
    , m_WeaponTopRow(0)
    , m_PendingExpandedSync(true)
    , m_DockingOrTradeLaneCaption(false)
{
    s_HUDStatus = this;

    m_HomePosition = {0.295f, -0.367f, 0.0f};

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
void CHUD_Status::HideExpandedControls(bool hide)
{
    if (m_ShowWeaponList)
    {
        for (int index = 0; index < HUD_WEAPON_ROWS; ++index)
        {
            m_WeaponText[index]->SetVisible(!hide);
            m_WeaponNumberText[index]->SetVisible(!hide);
            m_AmmoText[index]->SetVisible(!hide);
        }
        m_WeaponListScroll->SetVisible(!hide);
    }
    m_ViewPanel->SetVisible(!hide);
    m_CloseButton->SetVisible(!hide);
}

// Retail: 0x004da930
bool CHUD_Status::Create(CWin3D* newParent, void* data)
{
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

    Vector const openHalf = {0.02f, 0.02f, 0.0f};
    m_ToggleButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "HudStatusOpen", "interface\\hud\\hud_ShipInfo_button.3db", nullptr,
        "ui_window_open", nullptr, &m_HomePosition, nullptr, &openHalf, IDS_TIP_HUD_PLAYER_STATUS,
        NO_TOOL_TIP, NO_COMMAND);
    m_ToggleButton->SetSpin(true);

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

    char controlName[64];
    for (int index = 0; index < HUD_WEAPON_ROWS; ++index)
    {
        sprintf(controlName, "WeaponNumberText%d", index);
        float const step = (float)index * 0.018f;
        Vector const numberPos = {0.27f, -0.199f - step, 0.0f};
        // These strings are the numbers from 1.
        m_WeaponNumberText[index] = CreateTextControl(
            controlName, "HudSmall", &numberPos, nullptr, 0.02f, 0.016999999f, 1.0f,
            (unsigned)(IDS_SECTOR_ROW_1 + index), FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_WeaponNumberText[index]->SetClickable(true);

        sprintf(controlName, "WeaponText%d", index);
        float const rowY = -0.199f - step;
        Vector const textPos = {0.288f, rowY, 0.0f};
        m_WeaponText[index] = CreateTextControl(controlName, "HudSmall", &textPos, nullptr, 0.165f,
                                                0.016999999f, 1.0f, NO_TEXT, FONT_ALIGN_START,
                                                NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_WeaponText[index]->SetClickable(true);

        sprintf(controlName, "AmmoText%d", index);
        Vector const ammoPos = {0.458f, rowY, 0.0f};
        m_AmmoText[index] = CreateTextControl(controlName, "HudSmall", &ammoPos, nullptr, 0.04f,
                                              0.017f, 1.0f, IDS_ZERO, FONT_ALIGN_START, NO_TOOL_TIP,
                                              TEXT_ANCHOR_TOP_LEFT);
        m_AmmoText[index]->SetClickable(true);

        m_WeaponNumberText[index]->Hide();
        m_WeaponText[index]->Hide();
        m_AmmoText[index]->Hide();
    }

    Vector const smallHalf = {0.014f, 0.014f, 0.0f};
    Vector const repairHalf = {s_NanobotButtonClickable ? 0.014f : 0.0f, 0.014f, 0.0f};
    Vector const batteryHalf = {s_BatteryButtonClickable ? 0.014f : 0.0f, 0.014f, 0.0f};

    Vector const closePos = {0.383f, -0.307f, -0.5f};
    m_CloseButton = CreateButtonControl(BUTTON_FLAG_ACTION, "StatusCloseButton",
                                        "interface\\NeuroNet\\Inventory\\x.3db", nullptr,
                                        "ui_select_item", nullptr, &closePos, nullptr, &smallHalf,
                                        IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);

    Vector const repairPos = {0.341f, -0.371f, 0.0f};
    m_RepairButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "HudRepairButton",
        s_ShowNanobotIcon ? "interface\\hud\\HUD_repairactivate.3db" : "", nullptr,
        "ui_item_select", nullptr, &repairPos, nullptr, &repairHalf, IDS_TIP_START_NANOBOTS,
        NO_TOOL_TIP, USER_REPAIR_HEALTH);
    Vector const repairCountPos = {0.347f, -0.359f, 0.0f};
    // Without width nothing is visible.
    m_RepairCountText = CreateTextControl(
        "RepairCountText", "HudSmall", &repairCountPos, nullptr, s_ShowNanobotCount ? 0.034f : 0.0f,
        0.03f, 0.8f, NO_TEXT, FONT_ALIGN_CENTER, IDS_TIP_NANOBOTS_AVAILABLE, TEXT_ANCHOR_TOP_LEFT);
    m_RepairCountText->SetText(STATUS_COUNT_PLACEHOLDER);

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
    m_BatteryCountText->SetText(STATUS_COUNT_PLACEHOLDER);

    Vector const scrollPos = {0.49f, -0.234f, -1.0f};
    m_WeaponListScroll = CreateUIScroll("WeaponListScroll", &scrollPos, 0.016f, 0.118f, 0, 5, HUD_WEAPON_ROWS,
                                        WIN_VERTICAL);
    HideExpandedControls(true);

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

// Row of the table of hardpoint types for the highest type that fits this hardpoint. The result
// is kept for the next call.
// Retail: 0x004dd730
int CHUD_Status::FindHardpointRow(char const* hardpoint)
{
    // The cache first, matched case-sensitively. strlen runs on every entry, so a null name
    // with a non-empty cache faults here.
    for (HUDStatusHPRow const& cached : m_HPRowCache)
    {
        if (cached.Hardpoint.compare(0, cached.Hardpoint.size(), hardpoint, std::strlen(hardpoint)) == 0)
        {
            return cached.Row;
        }
    }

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
        return 0;
    }

    int bestRow = 0;
    int bestType = 0;
    int const rowCount = ShipViewHPTypeTableCount();
    for (int row = 0; row < rowCount; ++row)
    {
        int const type = ShipViewHPTypeTableType(row);
        for (int const matchedType : types)
        {
            if (type == matchedType && type > bestType)
            {
                bestType = type;
                bestRow = row;
            }
        }
    }

    HUDStatusHPRow entry;
    entry.Hardpoint.assign(hardpoint, std::strlen(hardpoint));
    entry.Row = bestRow;
    m_HPRowCache.push_back(entry);
    return bestRow;
}

// Sorted by the row of the hardpoint type, then by the name of the hardpoint.
// Retail: 0x004dd9e0
void CHUD_Status::RebuildWeaponList()
{
    m_Weapons.erase(m_Weapons.begin(), m_Weapons.end());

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
                Archetype::CEquipmentArchetype* const arch = launcher->GetArch();
                EquipDesc desc;
                char const* hardpointName = nullptr;
                if (launcher->GetEquipDesc(desc))
                {
                    hardpointName = desc.Hardpoint.Value;
                }
                HUDStatusWeapon row;
                row.SortKey = FindHardpointRow(hardpointName);
                row.SubID = launcher->GetID();
                row.Active = launcher->IsActive();
                row.IDsName = arch->IDsName;
                row.AmmoCount = launcher->GetAmmoCount();
                row.Hardpoint.assign(hardpointName, std::strlen(hardpointName));
                found.insert(found.end(), row);
                launcher = CELauncher::Cast(owner->GetEquipManager().Traverse(walk));
            }
        }
    }

    int const count = (int)found.size();
    std::vector<int> order;
    for (int index = 0; index < count; ++index)
    {
        order.insert(order.end(), index);
    }

    // Highest first.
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

// In every frame; the texts change only at the refresh interval.
// Retail: 0x004de0a0
void CHUD_Status::RefreshWeaponRows()
{
    RebuildWeaponList();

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

    Vector ray;
    Win3DCursorRay(&ray);

    int row = m_WeaponTopRow;
    if (row >= count)
    {
        return;
    }
    for (int slot = 0;;)
    {
        ColorRGBA8 color = g_NNPaletteCyan;
        if (m_Weapons[row].Active)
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
        m_WeaponNumberText[slot]->SetColourOverride(color, true);
        m_WeaponText[slot]->SetColourOverride(color, true);
        m_AmmoText[slot]->SetColourOverride(color, true);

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

// While the panel grows or shrinks only its background is drawn.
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

    if ((CButtonMover::IsActive() || CButtonScaler::IsActive()) && m_LootButton != nullptr &&
        m_LootButton->HasFlag(WIN3D_VISIBLE))
    {
        m_LootButton->Draw();
    }

    if (CButtonScaler::IsActive())
    {
        m_ViewPanel->Draw();
        return;
    }

    RefreshWeaponRows();
    CHUDTargetBase::Draw();
}

// The group used last comes first.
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

// The number shown for a weapon in several groups: the selected group, or else the one used last.
// -1 for none.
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

// Draws the group numbers beside the weapon numbers.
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
        // Colors in the order of the NeuroNet palette.
        FontAtlasSetDrawColor(group == m_ActiveWeaponGroup ? ACTIVE_GROUP_DIGIT_COLOUR : GROUP_DIGIT_COLOUR);
        origin.DrawChildren(&m_GroupDigits[group], 0.0f, 0.0f);
    }
}

// The weapon groups belong to this ship too.
// Retail: 0x004db0d0
void CHUD_Status::SetTarget(IObjRW* newTarget)
{
    CHUDItem::SetTarget(newTarget);
    SetViewObject(newTarget);
    g_WeaponGroups.SetShip(WatchedObject(m_ViewObject));
}

// Opening moves the small controls out and then lets the panel grow. Closing does it in reverse.
// Retail: 0x004dccf0
void CHUD_Status::ToggleExpanded()
{
    if (CButtonMover::IsActive())
    {
        return;
    }
    if (CButtonScaler::IsActive())
    {
        return;
    }

    if (!m_Expanded)
    {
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

// Continues the opening or ends the closing.
// Retail: 0x004dcf80
void CHUD_Status::OnMoveFinished()
{
    m_RefreshTimer = s_RefreshSeconds;

    if (!m_Expanded)
    {
        // OnScaleFinished continues.
        HideExpandedControls(true);
        m_ToggleButton->HideAndDeactivate();
        m_MinimizedFrame->HideAndDeactivate();
        CButtonScaler::Start(s_AnimationSeconds);
        CButtonScaler::AddButton(m_ViewPanel, 0.1f, 1.0f);
        CButtonScaler::Update();
        return;
    }

    // The small panel has a hit box of its own.
    m_Expanded = false;
    SetGameSessionFlags(SESSION_STATUS_PANEL_EXPANDED, false);
    HalfExtents = {0.105f, 0.02f, 0.0f};
    m_HitOffset = {0.4f, -0.371f, 0.0f};
}

// Ends the opening or continues the closing.
// Retail: 0x004dd080
void CHUD_Status::OnScaleFinished()
{
    if (!m_Expanded)
    {
        // The nanobots and batteries have another place on the open panel.
        m_Expanded = true;
        SetGameSessionFlags(SESSION_STATUS_PANEL_EXPANDED, true);
        HideExpandedControls(false);
        Vector const repairPos = {0.3f, -0.171f, 0.0f};
        m_RepairButton->SetOwnOffset(repairPos);
        Vector const repairCountPos = {0.306f, -0.16f, 0.0f};
        m_RepairCountText->SetOwnOffset(repairCountPos);
        Vector const batteryPos = {0.357f, -0.171f, 0.0f};
        m_UseBatteryButton->SetOwnOffset(batteryPos);
        Vector const batteryCountPos = {0.365f, -0.16f, 0.0f};
        m_BatteryCountText->SetOwnOffset(batteryCountPos);
        if (m_ShowWeaponList)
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

    // OnMoveFinished continues.
    m_MinimizedFrame->Show();
    CButtonMover::Start(s_AnimationSeconds);
    Vector const toggleStart = {0.371f, -0.27f, 0.0f};
    CButtonMover::AddButton(m_ToggleButton, &toggleStart, &m_HomePosition);
    Vector const repairLow = {0.341f, -0.4f, 0.0f};
    m_RepairButton->SetOwnOffset(repairLow);
    Vector const repairCountLow = {0.347f, -0.4f, 0.0f};
    m_RepairCountText->SetOwnOffset(repairCountLow);
    Vector const batteryLow = {0.397f, -0.4f, 0.0f};
    m_UseBatteryButton->SetOwnOffset(batteryLow);
    Vector const batteryCountLow = {0.404f, -0.4f, 0.0f};
    m_BatteryCountText->SetOwnOffset(batteryCountLow);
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

// With s_ExplicitGroupAssignment no group is selected afterwards, otherwise the selected group
// changes too.
// Retail: 0x004db930
void CHUD_Status::ToggleLauncher(unsigned short subID)
{
    CEquip* const equip = FindTargetEquip(subID);
    if (equip == nullptr)
    {
        return;
    }
    if (CELauncher::Cast(equip) == nullptr)
    {
        return;
    }

    PlayOrRewindUISoundSlot(UI_SOUND_HUD_WEAPON_SELECT);
    SpaceSendActivateItem(subID, ACTIVATE_SUB_OP_TOGGLE);

    CShip* const ship = HUDShipOfObjRw(WatchedObject(m_Target));

    CSimple* targetObject = nullptr;
    if (ship->GetTarget() != nullptr)
    {
        CObject const* const object = ship->GetTarget()->Cobject();
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
        {
            targetObject = static_cast<CSimple*>(const_cast<CObject*>(object));
        }
    }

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

// A click on a row switches the weapon on or off.
// Retail: 0x004db1c0
intptr_t CHUD_Status::SetProperty(int msg, uintptr_t control, uintptr_t param3)
{
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (control == reinterpret_cast<uintptr_t>(m_CloseButton))
        {
            ToggleExpanded();
            return 1;
        }

        // The scroll bar can have set a row outside of the list.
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
    // State of the mouse flight in the last frame.
    bool s_StatusLastMouseFlightUnlocked = false;
    bool s_StatusLastMouseFlightHoldReached = false;

    // Shared with other files. Valid only until the next use.
    wchar_t* const STATUS_SCRATCH_FORMAT = g_NNTextScratchA;
    wchar_t* const STATUS_SCRATCH_LINE = g_NNTextScratchB;
} // namespace

// The panel is opened or closed as in the last session.
// Retail: 0x004db340
void CHUD_Status::Update()
{
    // Once, when there is a ship.
    if (m_PendingExpandedSync && WatchedObject(m_ViewObject) != nullptr)
    {
        m_PendingExpandedSync = false;
        bool const flag = TestGameSessionFlags(SESSION_STATUS_PANEL_EXPANDED);
        if (flag != m_Expanded)
        {
            ToggleExpanded();
        }
    }

    if (IsMouseFlightUnlocked() != s_StatusLastMouseFlightUnlocked)
    {
        UpdateSpecialModeCaptions();
        s_StatusLastMouseFlightUnlocked = IsMouseFlightUnlocked();
    }
    if (IsMouseFlightHoldThresholdReached() != s_StatusLastMouseFlightHoldReached)
    {
        UpdateSpecialModeCaptions();
        s_StatusLastMouseFlightHoldReached = IsMouseFlightHoldThresholdReached();
    }

    UpdateDockingCaption();

    CHUDTargetBase::Update();
    CButtonScaler::Update();
    if (!CButtonMover::IsActive() && !CButtonScaler::IsActive())
    {
        UpdateWeaponListVisibility();
        SelectFirstWeaponGroup();
        RefreshCountsAndRows();
    }

    // Also during an animation.
    m_ToggleButton->SetVisible(!m_Expanded || CButtonMover::IsActive());
}

// Docking, or the route in a trade lane. Afterwards the captions of the flight mode come back.
void CHUD_Status::UpdateDockingCaption()
{
    CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
    if (ship == nullptr)
    {
        return;
    }
    IBehaviorManager* const behavior = ship->GetBehaviorInterface();
    if (behavior == nullptr)
    {
        return;
    }

    if (!behavior->GetAllowUserSteering() && !ship->IsUsingTradelane() &&
        behavior->GetDockingPortStatus() != 0)
    {
        m_SpecialModeText->SetTextIDs(IDS_DOCKING);
        m_SpecialModeText->ShowAndActivate();
        m_SpecialModeTextCancel->HideAndDeactivate();
        m_DockingOrTradeLaneCaption = true;
        IObjRW* const shipTarget = ship->GetTarget();
        if (shipTarget == nullptr)
        {
            return;
        }
        CSimple const* const simple = ObjectCast<CSimple>(shipTarget->Cobject(), CObject::CLASS_SIMPLE);
        // The second line shows the route.
        if (simple != nullptr && (simple->GetType() & OBJ_TRADELANE_RING) != 0 &&
            HUDBuildObjectCaption(simple, &m_Caption, CAPTION_LOCATION, false))
        {
            m_SpecialModeTextCancel->SetText(m_Caption.Text);
            m_SpecialModeTextCancel->ShowAndActivate();
        }
        return;
    }

    if (ship->IsUsingTradelane())
    {
        m_SpecialModeTextCancel->SetText(m_Caption.Text);
        m_SpecialModeTextCancel->ShowAndActivate();
        m_DockingOrTradeLaneCaption = true;
    }
    else if (m_DockingOrTradeLaneCaption)
    {
        m_DockingOrTradeLaneCaption = false;
        m_SpecialModeText->HideAndDeactivate();
        m_SpecialModeTextCancel->HideAndDeactivate();
        UpdateSpecialModeCaptions();
    }
}

void CHUD_Status::UpdateWeaponListVisibility()
{
    if (m_ShowWeaponList == m_LastShowWeaponList)
    {
        return;
    }
    m_LastShowWeaponList = m_ShowWeaponList;
    m_RefreshTimer = s_RefreshSeconds;
    if (!m_ShowWeaponList)
    {
        for (int index = 0; index < HUD_WEAPON_ROWS; ++index)
        {
            m_WeaponNumberText[index]->Hide();
            m_WeaponText[index]->Hide();
            m_AmmoText[index]->Hide();
        }
        m_WeaponListScroll->Hide();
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

// At the start group 1 is selected. With s_ExplicitGroupAssignment a ship without group 1 keeps
// its active weapons, otherwise these become group 1.
void CHUD_Status::SelectFirstWeaponGroup()
{
    if (!m_PendingWeaponGroupInit || WatchedObject(m_ViewObject) == nullptr)
    {
        return;
    }
    m_PendingWeaponGroupInit = false;
    bool const hasFirstGroup = g_WeaponGroups.FindGroupIndex(0) != NO_WEAPON_GROUP_INDEX;
    m_ActiveWeaponGroup = hasFirstGroup || !s_ExplicitGroupAssignment ? 0 : NO_CURRENT_WEAPON_GROUP;
    g_WeaponGroups.SetCurrent(m_ActiveWeaponGroup);
    if (hasFirstGroup)
        g_WeaponGroups.Activate(0);
    else if (!s_ExplicitGroupAssignment)
        g_WeaponGroups.StoreActive(0);
}

// Every s_RefreshSeconds, but not during an animation.
void CHUD_Status::RefreshCountsAndRows()
{
    if (WatchedObject(m_Target) == nullptr)
    {
        return;
    }
    double const sum = GetClientFrameTimeCapped() + m_RefreshTimer;
    m_RefreshTimer = (float)sum;
    if (!(sum > s_RefreshSeconds))
    {
        return;
    }
    m_RefreshTimer = (float)(sum - s_RefreshSeconds);
    if (CButtonMover::IsActive() || CButtonScaler::IsActive())
    {
        return;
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
    if (m_Expanded)
    {
        ShowWeaponRows();
    }
}

// Turret view, rear view or mouse flight, and the key that ends it.
// Retail: 0x004dca20
void CHUD_Status::UpdateSpecialModeCaptions()
{
    if (!s_SpecialModeCaptions)
    {
        return;
    }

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

    // No captions in free flight and in formation. The rear view and the held mouse flight have
    // only the first line.
    bool hideCancel = false;
    if (!TurretView && (IsMouseFlightUnlocked() || hideText) && !tradelane)
    {
        hideCancel = true;
        if (RearView)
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

    m_SpecialModeText->SetVisible(!hideText);
    m_SpecialModeTextCancel->SetVisible(!hideCancel);
    if (hideText)
    {
        return;
    }

    if (TurretView)
    {
        m_SpecialModeText->SetTextIDs(IsMouseFlightUnlocked() ? IDS_TURRET_VIEW : IDS_TURRET_VIEW_MOUSE_FLIGHT);
        if (tradelane)
        {
            return;
        }
    }
    else if (RearView)
    {
        m_SpecialModeText->SetTextIDs(IDS_REAR_VIEW);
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
        m_SpecialModeText->SetTextIDs(IDS_MOUSE_FLIGHT);
    }

    UpdateCancelCaption();
}

// "???" when the command has no key.
void CHUD_Status::UpdateCancelCaption()
{
    GetIDsStringWWithRawFallback(IDS_PRESS_KEY_FOR_FREE_FLIGHT, STATUS_SCRATCH_FORMAT,
                                 g_NNTextScratchCapacity);
    wchar_t keyName[0x100];
    wcscpy(keyName, L"???");
    unsigned command = USER_TURN_SHIP;
    if (TurretView)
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
    m_SpecialModeTextCancel->SetText(STATUS_SCRATCH_LINE);
}

// Retail: 0x004de2f0
void CHUD_Status::UpdateRepairBatteryCounts()
{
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
    m_RepairCountText->SetText(text);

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
    m_BatteryCountText->SetText(text);
}

// The player can steer, and at least one object in range fits into the hold.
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
    if (!behavior->GetAllowUserSteering())
    {
        return false;
    }
    if (ship->IsUsingTradelane())
    {
        return false;
    }

    ClientGameobjKind kind = ClientGameobjKind::LOOT;
    CClientGameobj* loot = ClientObjDB_GetKindHead(&kind);
    while (loot != nullptr)
    {
        Vector const& playerPos = player->GetPosition();
        Vector const& lootPos = static_cast<IObjRW*>(loot)->GetPosition();
        double const dx = (double)lootPos.x - playerPos.x;
        double const dy = (double)lootPos.y - playerPos.y;
        double const dz = (double)lootPos.z - playerPos.z;
        double const distanceSquared = dx * dx + dz * dz + dy * dy;
        if (distanceSquared < s_TractorAllRangeSquared)
        {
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

// Retail: 0x004ddeb0
void CHUD_Status::ShowWeaponRows()
{
    RebuildWeaponList();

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
            m_WeaponText[row]->SetText(STATUS_SCRATCH_LINE);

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

    m_WeaponListScroll->SetScrollRange(0, count - 1);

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
    // Changed by USER_TOGGLE_AUTO_AVOIDANCE.
    bool s_StatusAutoAvoidance = false;

    // False without a tractor beam.
    // Retail: 0x00544d00
    bool ShipTractorInTargets(IObjRW* player, std::vector<IObjRW*> const& targets)
    {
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

    // The hardpoint accepts torpedoes.
    bool IsOnTorpedoHardpoint(CShip const* ship, CEGun const* gun)
    {
        CacheString const hpName = gun->GetParentHPName();
        Archetype::CShipArchetype const* const shipArch =
            static_cast<Archetype::CShipArchetype const*>(ship->GetArchetype());
        int const typeCount = (int)shipArch->LegalHps.size();
        for (int typeIndex = 0; typeIndex < typeCount; ++typeIndex)
        {
            Archetype::LegalHPTypes const& legal = shipArch->LegalHps[typeIndex];
            unsigned const type = (unsigned)legal.Type;
            if (type != HP_TYPE_TORPEDO && type != HP_TYPE_TORPEDO_SPECIAL1 && type != HP_TYPE_TORPEDO_SPECIAL2)
                continue;

            int const nameCount = (int)legal.Hardpoints.size();
            for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
            {
                if (_stricmp(legal.Hardpoints[nameIndex].Value, hpName.Value) == 0)
                    return true;
            }
        }
        return false;
    }

    // False without nanobots or damage.
    bool UseNanobots(IObjRW* player, CShip const* ship)
    {
        EquipDesc const* const repair = FindPlayerNonMissionEquip(g_NanobotArchID);
        if (repair == nullptr || ship->GetRelativeHealth() == 1.0f)
        {
            return false;
        }
        static_cast<IObjAffect*>(player)->UseItem(repair->ID, (unsigned)repair->Count,
                                                  (int)GetPlayerConnectionID());
        return true;
    }

    // False without batteries or a damaged shield.
    bool UseShieldBatteries(IObjRW* player, CShip* ship)
    {
        EquipDesc const* const battery = FindPlayerNonMissionEquip(g_ShieldBatteryArchID);
        if (battery == nullptr)
        {
            return false;
        }
        EquipTraverser walk(EQUIP_TYPE_SHIELD);
        CEquip* shield = ship->GetEquipManager().Traverse(walk);
        while (shield != nullptr)
        {
            if (shield->GetRelativeHealth() < 1.0f && shield->GetMaxHitPoints() > 0.0f)
            {
                static_cast<IObjAffect*>(player)->UseItem(
                    battery->ID, (unsigned)battery->Count,
                    (int)GetPlayerConnectionID());
                return true;
            }
            shield = ship->GetEquipManager().Traverse(walk);
        }
        return false;
    }

    // All droppers of this type, 24 at most.
    void FireDroppers(EquipType dropperType)
    {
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
        if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            return;
        }
        CEqObj* const owner = static_cast<CEqObj*>(object);
        EquipTraverser walk(dropperType);
        unsigned short ids[24];
        int count = 0;
        CEquip* equip = owner->GetEquipManager().Traverse(walk);
        while (equip != nullptr && count < (int)_countof(ids))
        {
            ids[count] = equip->GetID();
            ++count;
            equip = owner->GetEquipManager().Traverse(walk);
        }
        if (count == 0)
        {
            return;
        }
        static_cast<IObjAffect*>(player)->FireWeapons(ids, (unsigned)count, nullptr,
                                                  (int)GetPlayerConnectionID());
    }
} // namespace

// One command for all launchers of this kind. A cruise disruptor on a torpedo hardpoint counts as
// a disruptor.
// Retail: 0x004dd4e0
void CHUD_Status::FireSeekerGuns(SeekerKind kind)
{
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
        if (gun->MunitionArch()->Seeker != 0)
        {
            bool const cruiseDisruptor = gun->MunitionArch()->CruiseDisruptor;
            bool const torpedo = !cruiseDisruptor && IsOnTorpedoHardpoint(ship, gun);
            bool take = false;
            if (kind == SEEKER_MISSILE)
            {
                take = !torpedo && !cruiseDisruptor;
            }
            else if (kind == SEEKER_TORPEDO)
            {
                take = torpedo;
            }
            else if (kind == SEEKER_CRUISE_DISRUPTOR)
            {
                take = cruiseDisruptor;
            }
            if (take)
            {
                if (count >= (int)_countof(ids))
                    break;
                ids[count] = gun->GetID();
                ++count;
            }
        }
        gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
    }

    if (count == 0)
    {
        return;
    }
    Vector aim;
    g_HUDTargetableObjects->GetAimPoint(&aim);
    static_cast<IObjAffect*>(player)->FireWeapons(ids, (unsigned)count, &aim,
                                              (int)GetPlayerConnectionID());
}

// The selected group fires the weapons that are active now, the others their stored weapons.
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
        static_cast<IObjAffect*>(player)->FireWeapons(nullptr, 0, &aim,
                                                  (int)GetPlayerConnectionID());
        return;
    }
    unsigned short ids[16];
    int const count = g_WeaponGroups.GetGroupEquipIDs(group, ids, (int)_countof(ids));
    if (count > 0)
    {
        static_cast<IObjAffect*>(player)->FireWeapons(ids, (unsigned)count, &aim,
                                                  (int)GetPlayerConnectionID());
    }
}

// Loot without volume comes first, then nanobots and batteries, then the highest price.
// Retail: 0x004de4c0
void CHUD_Status::TractorInAllLoot()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }

    std::vector<IObjRW*> loot;
    ClientGameobjKind kind = ClientGameobjKind::LOOT;
    CClientGameobj* item = ClientObjDB_GetKindHead(&kind);
    while (item != nullptr)
    {
        Vector const& playerPos = player->GetPosition();
        Vector const& itemPos = static_cast<IObjRW*>(item)->GetPosition();
        Vector const offset = itemPos - playerPos;
        double const distanceSquared = (double)offset.y * offset.y +
                                       (double)offset.z * offset.z +
                                       (double)offset.x * offset.x;
        if (distanceSquared < s_TractorAllRangeSquared)
        {
            loot.insert(loot.end(), static_cast<IObjRW*>(item));
        }
        item = item->GetListNext();
    }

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
            if (contents->Volume == 0.0f)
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

    CClientGameobj* const playerObject =
        static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(player));
    if (playerObject->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        ShipTractorInTargets(player, loot);
    }
}

// The numbers of the weapon keys count from the start of the list, also when it is scrolled.
// Retail: 0x004dba50
bool CHUD_Status::OnEvent(unsigned msgID)
{
    if (g_Server == nullptr)
    {
        return false;
    }
    if (HUDIsMousePickBlocked())
    {
        if (msgID == USER_AFTERBURN && !HUDCommandRecord()->KeyDown)
        {
            SetPlayerAfterburner(false);
        }
        return false;
    }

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

    switch (msgID)
    {
    case USER_AFTERBURN:
        HUDPostCommand(HUDCommandRecord()->KeyDown ? USER_AFTERBURN_ON : USER_AFTERBURN_OFF,
                       false);
        return true;

    case USER_AFTERBURN_OFF:
        SetPlayerAfterburner(false);
        return true;

    case USER_AFTERBURN_ON:
        SetPlayerAfterburner(true);
        return true;

    case USER_TOGGLE_AUTO_AVOIDANCE:
        s_StatusAutoAvoidance = !s_StatusAutoAvoidance;
        SetPlayerAutoAvoidance(s_StatusAutoAvoidance);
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
        if (!m_Expanded)
        {
            ToggleExpanded();
        }
        m_ShowWeaponList = msgID == USER_SWITCH_TO_WEAPON_LIST;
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
        PlayOrRewindUISoundSlot(UseNanobots(player, ship) ? UI_SOUND_USE_NANOBOTS_SUCCESS
                                                          : UI_SOUND_USE_NANOBOTS_FAILURE);
        return true;

    case USER_REPAIR_SHIELD:
        PlayOrRewindUISoundSlot(UseShieldBatteries(player, ship) ? UI_SOUND_USE_SHIELD_BATTERY_SUCCESS
                                                                 : UI_SOUND_USE_SHIELD_BATTERY_FAILURE);
        return true;

    case USER_WEAPON_GROUP1:
    case USER_WEAPON_GROUP2:
    case USER_WEAPON_GROUP3:
    case USER_WEAPON_GROUP4:
    case USER_WEAPON_GROUP5:
    case USER_WEAPON_GROUP6:
    {
        // The changes since the last selection are stored in the old group, except with
        // s_ExplicitGroupAssignment.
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
    case USER_FIRE_WEAPON_GROUP2:
    case USER_FIRE_WEAPON_GROUP3:
    case USER_FIRE_WEAPON_GROUP4:
    case USER_FIRE_WEAPON_GROUP5:
    case USER_FIRE_WEAPON_GROUP6:
        FireWeaponGroup((int)(msgID - USER_FIRE_WEAPON_GROUP1));
        return true;

    case USER_ASSIGN_WEAPON_GROUP1:
    case USER_ASSIGN_WEAPON_GROUP2:
    case USER_ASSIGN_WEAPON_GROUP3:
    case USER_ASSIGN_WEAPON_GROUP4:
    case USER_ASSIGN_WEAPON_GROUP5:
    case USER_ASSIGN_WEAPON_GROUP6:
    {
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
        // The keys turn the camera of the turret view or the ship.
        static unsigned const TURRET_COMMANDS[4] = {
            USER_LOOK_ROTATE_CAMERA_LEFT, USER_LOOK_ROTATE_CAMERA_RIGHT,
            USER_LOOK_ROTATE_CAMERA_UP, USER_LOOK_ROTATE_CAMERA_DOWN};
        static unsigned const SHIP_COMMANDS[4] = {USER_Y_ROTATE, USER_Y_UNROTATE, USER_X_ROTATE,
                                                  USER_X_UNROTATE};
        if (RearView)
        {
            return true;
        }
        unsigned const slot = msgID - USER_REMAPPABLE_LEFT;
        bool const turnCamera = TurretView && g_TurretViewKeysTurnCamera;
        HUDPostCommand(turnCamera ? TURRET_COMMANDS[slot] : SHIP_COMMANDS[slot], true);
        return true;
    }

    case USER_LAUNCH_MISSILES:
        FireSeekerGuns(SEEKER_MISSILE);
        return true;

    case USER_LAUNCH_TORPEDOS:
        FireSeekerGuns(SEEKER_TORPEDO);
        return true;

    case USER_LAUNCH_CRUISE_DISRUPTORS:
        FireSeekerGuns(SEEKER_CRUISE_DISRUPTOR);
        return true;

    case USER_LAUNCH_MINES:
        FireDroppers(EQUIP_TYPE_MINE_DROPPER);
        return true;

    case USER_LAUNCH_COUNTERMEASURES:
        FireDroppers(EQUIP_TYPE_CM_DROPPER);
        return true;

    default:
        return false;
    }
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_Status> s_HUDStatusFactory("Status");
} // namespace
