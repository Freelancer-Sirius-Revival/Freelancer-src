// The target panel, section [Target] of hud.ini, and the brackets around the subtarget on its
// view.
//
// Retail: freelancer.exe, Client\space\HUD_Target.cpp.

#include "HUDTarget.h"

#include "Core/Player.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Fonts/FontImp.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "HUD_Core.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "Space/PlayerGroup.h"
#include "NeuroNet/NNGroupControl.h"
#include "NeuroNet/NNHelp.h"
#include "NeuroNet/NNMessaging.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "NeuroNet/NNScanner.h"
#include "Interface/Controls/NNStaticControl.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Space/Environment/StarSys.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/GroupChat.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"
#include "SDK/D3D8Min.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    // The player has asked for a trade and has no answer yet. It outlives the panel: the next panel
    // withdraws the request.
    bool s_TradeRequested = false;

    // [TargetPanel] always_show_wireframe: the view of the target has a window of its own beside the
    // lists. The panel then never changes to TARGET_PANEL_TARGET.
    bool s_AlwaysShowWireframe = true;

    const VoiceLineID SCANNING_CARGO_LINE_ID = (VoiceLineID)CreateID("scanning_cargo");

    // Meters. Beyond it the trade button is hidden, and an open trade ends.
    float s_TradeRange = 1500.0f;

    // The names of the target are typed out letter by letter.
    bool s_NameTypewriter = false;

    // Seconds.
    float s_PanelAnimationSeconds = 0.3f;

    // Seconds.
    float s_SubTargetFlashSeconds = 0.6f;

    // Beyond it the target is dropped.
    float s_MaxTargetDistanceSquared = 10000.0f * 10000.0f;

    // The key changes between the view from behind and the view from above.
    bool s_SwitchToTargetTogglesTopDown = true;

    const DecompExtended::Key TARGET_PANEL_KEYS[] = {
        DecompExtended::Float("Trade", "max_distance", &s_TradeRange, 1500.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Largest distance at which players can trade. Farther away a request "
                            "or an open trade ends. Keep the default in multiplayer, because the "
                            "server logs trades from farther away ([AntiCheat] "
                            "trade_distance_margin).")
            .AtLeast(0.0),
        DecompExtended::Bool("TargetPanel", "name_typewriter", &s_NameTypewriter, false,
                           DecompExtended::SIDE_CLIENT,
                           "true: names of targets and sub-targets appear letter by letter (20 "
                           "ms each), as in the original. false: they appear at once."),
        DecompExtended::Float("TargetPanel", "animation_time", &s_PanelAnimationSeconds, 0.3f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "Duration of the opening and closing animation of the target panel.")
            .Range(0.01, 10.0),
        DecompExtended::Float("TargetPanel", "subtarget_flash_duration", &s_SubTargetFlashSeconds,
                            0.6f, DecompExtended::SIDE_CLIENT, "s",
                            "Time in which the red bracket shrinks around a newly selected "
                            "sub-target.")
            .Range(0.01, 10.0),
        DecompExtended::Float("Targeting", "max_target_distance", &s_MaxTargetDistanceSquared,
                            10000.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Targets farther away than this are deselected, unless they are on "
                            "the watch list. Multiplayer advantage: targets stay selected at a "
                            "longer range.")
            .AtLeast(0.0)
            .Squared(),
        DecompExtended::Bool("TargetPanel", "always_show_wireframe", &s_AlwaysShowWireframe,
                           true, DecompExtended::SIDE_CLIENT,
                           "true: expanded target panel shows the target in a second window "
                           "beside the contact list and the formation list. Button for the "
                           "target view is then hidden, and a double click on a contact does not "
                           "open this view. HUD_target.cmp must contain the second window. "
                           "false: target view takes the place of the list, as in the "
                           "original."),
        DecompExtended::Bool("TargetPanel", "switch_to_target_toggles_top_down",
                           &s_SwitchToTargetTogglesTopDown, true, DecompExtended::SIDE_CLIENT,
                           "Key and button for the target view switch between the rear view and "
                           "the top view while the expanded panel shows the target (always with "
                           "always_show_wireframe). false: they only show the target in the "
                           "expanded panel, as in the original. [Developer] TARGET WINDOW LOCK "
                           "in freelancer.ini sets the first view."),
    };

    DecompExtended::Registration s_TargetPanelKeysRegistration(TARGET_PANEL_KEYS);

    // Seconds between two updates of the labels and buttons. A timer with this value makes the
    // next update refresh them.
    const float LABEL_REFRESH_SECONDS = 1.0f;
    const float PANEL_FULL_SCALE = 1.0f;
    const float PANEL_COLLAPSED_SCALE = 0.1f;
    const float SCAN_DEFAULT_DISTANCE = 999999.0f;
    const float RANK_MAX = 10000.0f;
    const float SWEEP_STEP = 0.3f;
    const float SWEEP_RATE = 3.3333333f;
    const float SWEEP_ROUND = 0.49999f;
    const float FLASH_EXPONENT = 7.0f;

    constexpr float FLASH_OUTER_BRACKET_SCALE = 1.4f;
    constexpr float FLASH_OUTER_BRACKET_DIM = 0.25f;
    constexpr float FLASH_MIDDLE_BRACKET_SCALE = 1.2f;
    constexpr float FLASH_MIDDLE_BRACKET_DIM = 0.5f;

    // Milliseconds for each letter.
    constexpr int NAME_TYPEWRITER_MS = 0x14;

    // Moves the target to the side, in widths of the screen.
    constexpr float VIEW_SCREEN_SHIFT = -0.0125f;

    constexpr int WIRE_SPHERE_SEGMENTS = 0x10;
    constexpr float WIRE_SPHERE_FOV_Y = 45.0f;

    constexpr int SWEEP_ALPHA = 0x80;

    const Vector MINIMIZED_FRAME_POSITION = {-0.4105f, -0.37f, -1.0f};
    const Vector MINIMIZED_FRAME_LOWERED = {-0.4105f, PANEL_ROW_LOWERED_Y, -1.0f};
    const Vector TOGGLE_OPEN_POSITION = {-0.375f, -0.27f, 0.0f};

    // The places of the view of the target and of the controls that belong to it.
    struct TargetViewLayout
    {
        Vector ViewCenter;
        Vector ShipName;
        Vector SubtargetName;
        Vector PreviousButton;
        Vector NextButton;
        Vector TradeButton;
        Vector RankText;
    };

    // In the window of the lists, as in the original.
    const TargetViewLayout LIST_WINDOW_LAYOUT = {
        {-0.387f, -0.29f, -1.0f},  {-0.488f, -0.2f, 0.0f},   {-0.488f, -0.218f, 0.0f},
        {-0.262f, -0.237f, 0.0f},  {-0.262f, -0.268f, 0.0f}, {-0.202f, -0.37f, 0.0f},
        {-0.49f, -0.361f, 0.0f},
    };

    // In the second window of HUD_target.cmp.
    const TargetViewLayout SECOND_WINDOW_LAYOUT = {
        {-0.1245f, -0.2935f, -1.0f}, {-0.243f, -0.203f, 0.0f},  {-0.243f, -0.221f, 0.0f},
        {-0.0595f, -0.278f, 0.0f},   {-0.0595f, -0.309f, 0.0f}, {-0.018f, -0.37f, 0.0f},
        {-0.255f, -0.361f, 0.0f},
    };

    const TargetViewLayout& GetTargetViewLayout()
    {
        return s_AlwaysShowWireframe ? SECOND_WINDOW_LAYOUT : LIST_WINDOW_LAYOUT;
    }

    bool IsGameobjDead(const CClientGameobj* gameobj)
    {
        return (gameobj->GetFlags() & GAMEOBJ_FLAG_DEAD) != 0;
    }

    void ClearTargetOf(IObjRW* rw)
    {
        static_cast<IObjAffect*>(rw)->SetTarget(nullptr, SUBOBJ_ID_NONE,
                                                 GetPlayerConnectionID());
    }

    // The other player is told in both cases.
    void WithdrawTrade()
    {
        g_Server->StopTradeRequest(GetPlayerConnectionID());
        g_Server->TerminateTrade(GetPlayerConnectionID(), TRADE_END_CANCELLED);
        s_TradeRequested = false;
    }

    float PositionDistance(const Vector& a, const Vector& b)
    {
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        const float dz = a.z - b.z;
        return sqrtf(dz * dz + dy * dy + dx * dx);
    }

    // Retail: 0x004e45b0
    void __cdecl CollectHardpointName(const char* name, void* context)
    {
        static_cast<CHUDTarget*>(context)->AddHardpointName(name);
    }

    bool IsControlShown(const CWin3D* control)
    {
        const unsigned char shown = WIN3D_ACTIVE | WIN3D_VISIBLE;
        return control != nullptr && (control->Flags & shown) == shown;
    }

    CHudfactory<CHUDTarget> s_HUDTargetFactory("Target");

    unsigned char DimChromeByte80(unsigned char byte)
    {
        return (unsigned char)(byte * 0.8f);
    }

    // Sets the color for the next lines.
    void SetDimmedColor(const unsigned char* colour, float factor)
    {
        Win3DColor3Ub((unsigned char)(colour[0] * factor), (unsigned char)(colour[1] * factor),
                      (unsigned char)(colour[2] * factor));
    }

    // True for a formation, as the server has sent it, of at least two ships that still exist.
    // Without a leader the player must be its first member.
    bool IsInPlayerFormation(const CShip* ship)
    {
        const int members = (int)GetFormationMemberCount();
        if (WatchedObject(ship->GetFormationLeader()) == nullptr &&
            (members == 0 || GetFormationMemberID(0) != ship->GetID()))
        {
            return false;
        }
        const WorldObjectID playerShipID = GetPlayerObjRW()->GetID();
        int live = 0;
        bool foundPlayer = false;
        for (int index = 0; index < members; ++index)
        {
            const WorldObjectID memberID = GetFormationMemberID((unsigned)index);
            if (memberID != NO_OBJECT_ID && ClientObjDB_FindObject(memberID, ClientGameobjKind::SHIP) != nullptr)
            {
                if (memberID == playerShipID)
                {
                    foundPlayer = true;
                }
                ++live;
            }
        }
        return live > 1 && foundPlayer;
    }

    // The formation list is offered to a player who flies in a formation or leads one. Otherwise
    // it would be empty.
    bool IsFormationListAvailable(const CShip* ship)
    {
        const IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior != nullptr && behavior->GetCurrentBehaviorIndex() == BEHAVIOR_FORMATION)
            return true;
        return SinglePlayer() ? !ship->GetFormationFollowerSlots().empty() : IsInPlayerFormation(ship);
    }

    // False without a cargo scanner.
    bool IsInCargoScanRange(const IObjRW* target)
    {
        IObjRW* const player = GetPlayerObjRW();
        const CShip* const ship = HUDShipOfObjRw(player);
        if (ship == nullptr)
            return false;
        const CEScanner* const scanner =
            CEScanner::Cast(ship->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
        return scanner != nullptr &&
               PositionDistance(target->GetPosition(), player->GetPosition()) <=
                   scanner->ScannerArch()->CargoScanRange;
    }
} // namespace

CHUDTarget* g_HUDTargetPanel = nullptr;

// Retail: 0x004dfbd0
HUDSubTargetFlash::HUDSubTargetFlash()
{
    SubID = SUBOBJ_ID_NONE;
    m_Timer = 0.0f;
    m_Duration = s_SubTargetFlashSeconds;
    m_BaseSize = 16.0f;
    m_CornerFrac = 0.22727273f;
    m_TickFrac = 0.27272728f;
    m_TickLenFrac = 0.36363637f;
    m_Color[0] = 0xff;
    m_Color[1] = 0;
    m_Color[2] = 0;
    m_Color[3] = 0xff;
}

// Retail: 0x004dfc40
void HUDSubTargetFlash::Update(float deltaSeconds, unsigned short newSubID)
{
    if (newSubID != SubID)
    {
        SubID = newSubID;
        m_Timer = m_Duration;
        if (newSubID != SUBOBJ_ID_NONE)
        {
            PlayOrRewindUISoundSlot(UI_SOUND_HUD_SUBTARGET);
        }
    }
    if (m_Timer > 0.0f)
    {
        m_Timer = m_Timer - deltaSeconds;
        if (m_Timer < 0.0f)
        {
            m_Timer = 0.0f;
        }
    }
}

// Retail: 0x004dfca0
void HUDSubTargetFlash::DrawBracket(const float* screenPos, float halfSize) const
{
    // Four squares at the corners and four ticks at the sides that point inwards.
    const float s = halfSize;
    const float a = (s * m_CornerFrac) + (s * m_CornerFrac);
    const float b = s * m_TickFrac;
    const float c = (s * m_TickLenFrac) + (s * m_TickLenFrac);
    const float px = screenPos[0];
    const float py = screenPos[1];

    Win3DBegin(WIN3D_LINES);

    Win3DVertex3f(px - s, py - s, 0.0f);
    Win3DVertex3f((px - s) + a, py - s, 0.0f);
    Win3DVertex3f((px - s) + a, py - s, 0.0f);
    Win3DVertex3f((px - s) + a, (py - s) + a, 0.0f);
    Win3DVertex3f((px - s) + a, (py - s) + a, 0.0f);
    Win3DVertex3f(px - s, (py - s) + a, 0.0f);
    Win3DVertex3f(px - s, (py - s) + a, 0.0f);
    Win3DVertex3f(px - s, py - s, 0.0f);

    Win3DVertex3f(px, (py - s) + c, 0.0f);
    Win3DVertex3f(px - b, py - s, 0.0f);
    Win3DVertex3f(px - b, py - s, 0.0f);
    Win3DVertex3f(b + px, py - s, 0.0f);
    Win3DVertex3f(b + px, py - s, 0.0f);
    Win3DVertex3f(px, (py - s) + c, 0.0f);

    Win3DVertex3f(s + px, py - s, 0.0f);
    Win3DVertex3f((px - a) + s, py - s, 0.0f);
    Win3DVertex3f((px - a) + s, py - s, 0.0f);
    Win3DVertex3f((px - a) + s, (py - s) + a, 0.0f);
    Win3DVertex3f((px - a) + s, (py - s) + a, 0.0f);
    Win3DVertex3f(s + px, (py - s) + a, 0.0f);
    Win3DVertex3f(s + px, (py - s) + a, 0.0f);
    Win3DVertex3f(s + px, py - s, 0.0f);

    Win3DVertex3f((s + px) - c, py, 0.0f);
    Win3DVertex3f(((s + px) - c) + c, py - b, 0.0f);
    Win3DVertex3f(((s + px) - c) + c, py - b, 0.0f);
    Win3DVertex3f(((s + px) - c) + c, b + py, 0.0f);
    Win3DVertex3f(((s + px) - c) + c, b + py, 0.0f);
    Win3DVertex3f((s + px) - c, py, 0.0f);

    Win3DVertex3f(s + px, s + py, 0.0f);
    Win3DVertex3f((px - a) + s, s + py, 0.0f);
    Win3DVertex3f((px - a) + s, s + py, 0.0f);
    Win3DVertex3f((px - a) + s, (py - a) + s, 0.0f);
    Win3DVertex3f((px - a) + s, (py - a) + s, 0.0f);
    Win3DVertex3f(s + px, (py - a) + s, 0.0f);
    Win3DVertex3f(s + px, (py - a) + s, 0.0f);
    Win3DVertex3f(s + px, s + py, 0.0f);

    Win3DVertex3f(px, (s + py) - c, 0.0f);
    Win3DVertex3f(px + b, ((s + py) - c) + c, 0.0f);
    Win3DVertex3f(px + b, ((s + py) - c) + c, 0.0f);
    Win3DVertex3f(px - b, ((s + py) - c) + c, 0.0f);
    Win3DVertex3f(px - b, ((s + py) - c) + c, 0.0f);
    Win3DVertex3f(px, (s + py) - c, 0.0f);

    Win3DVertex3f(px - s, s + py, 0.0f);
    Win3DVertex3f((px - s) + a, s + py, 0.0f);
    Win3DVertex3f((px - s) + a, s + py, 0.0f);
    Win3DVertex3f((px - s) + a, (py - a) + s, 0.0f);
    Win3DVertex3f((px - s) + a, (py - a) + s, 0.0f);
    Win3DVertex3f(px - s, (py - a) + s, 0.0f);
    Win3DVertex3f(px - s, (py - a) + s, 0.0f);
    Win3DVertex3f(px - s, s + py, 0.0f);

    Win3DVertex3f((px - s) + c, py, 0.0f);
    Win3DVertex3f(px - s, py + b, 0.0f);
    Win3DVertex3f(px - s, py + b, 0.0f);
    Win3DVertex3f(px - s, py - b, 0.0f);
    Win3DVertex3f(px - s, py - b, 0.0f);
    Win3DVertex3f((px - s) + c, py, 0.0f);

    Win3DEnd();
}

// Retail: 0x004e04f0
void HUDSubTargetFlash::Draw(CSpaceCamera* camera, float* screenPos) const
{
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DSetOrtho2DForCamera(camera);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, D3DBLEND_INVSRCCOLOR);

    screenPos[0] = (float)(int)(screenPos[0] + 0.5);
    screenPos[1] = (float)(int)(screenPos[1] + 0.5);

    // The brackets shrink to m_BaseSize while the timer runs down.
    const float size = powf(2.0f, FLASH_EXPONENT / m_Duration * m_Timer) * m_BaseSize;

    if (m_Timer > 0.0f)
    {
        SetDimmedColor(m_Color, FLASH_OUTER_BRACKET_DIM);
        DrawBracket(screenPos, size * FLASH_OUTER_BRACKET_SCALE);

        SetDimmedColor(m_Color, FLASH_MIDDLE_BRACKET_DIM);
        DrawBracket(screenPos, size * FLASH_MIDDLE_BRACKET_SCALE);
    }

    Win3DColor3Ub(m_Color[0], m_Color[1], m_Color[2]);
    DrawBracket(screenPos, size);

    Win3DApplyCamera(AsCamera(camera));
}

// Retail: 0x004e08b0
CHUDTarget::CHUDTarget(INIReader& /*reader*/)
    : CHUDTargetBase()
    , CButtonScaler()
    , m_ShipName(nullptr)
    , m_SubtargetName(nullptr)
    , m_ScanButton(nullptr)
    , m_TractorButton(nullptr)
    , m_TradeButton(nullptr)
    , m_PreviousButton(nullptr)
    , m_NextButton(nullptr)
    , m_CommButton(nullptr)
    , m_RequestGroupButton(nullptr)
    , m_LabelRefreshTimer(0.0f)
    , m_HadViewObject(false)
    , m_SubTargetCursor(0)
    , m_SubTargetCount(0)
    , m_HardpointCount(0)
    , m_HardpointCursor(0)
    , m_ScannerOpen(false)
    , m_SweepTime(0.0f)
    , m_SweepRestart(false)
    , m_SweepTrailCount(0)
    , m_MinimizedFrame(nullptr)
    , m_ContactListButton(nullptr)
    , m_TargetButton(nullptr)
    , m_NextEnemyButton(nullptr)
    , m_FormationButton(nullptr)
    , m_Mode(TARGET_PANEL_CONTACT_LIST)
    , m_ShownMode(TARGET_PANEL_CONTACT_LIST)
    , m_FormationAvailable(false)
    , m_RankText(nullptr)
    , m_ShownRank(-1.0f)
    , m_Rank(0.0f)
    , m_ClearPlayerTarget(false)
    , m_SmallFont(nullptr)
    , m_PlayerNameFont(nullptr)
    , m_FirstUpdate(false)
{
    g_HUDTargetPanel = this;

    m_HomePosition = {-0.296f, -0.367f, 0.0f};

    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Target");

    m_HitCenter = GetTargetViewLayout().ViewCenter;
    ClassName = "HUD_Target";
    m_HitHalfWidth = 0.11f;
    m_HitHalfHeight = 0.11f;

    m_ViewObject.Set(nullptr);

    m_HadViewObject = false;
    m_LabelRefreshTimer = 0.0f;
    m_SubTargetCursor = 0;
    m_SubTargetCount = 0;
    m_ScannerOpen = false;
    m_ClearPlayerTarget = false;
    m_ShownRank = -1.0f;
    m_Rank = 0.0f;
    m_FormationAvailable = false;
    m_SmallFont = FindMenuFontImp("HudSmall");
    m_PlayerNameFont = FindMenuFontImp("PlayerName");

    const unsigned EVENTS[] = {USER_TARGET, USER_NEXT_SUBTARGET, USER_PREV_SUBTARGET, USER_TARGET_CHANGED,
                                    USER_CONTACT_LIST, USER_SWITCH_TO_TARGET, USER_FORMATION_LIST,
                                    USER_TRACTOR_BEAM, USER_NEXT_ENEMY, USER_PREV_ENEMY,
                                    USER_CLOSEST_ENEMY, USER_FIRE_FORWARD, USER_GROUP_INVITE,
                                    USER_TRADE_REQUEST, USER_CLEAR_TARGET, USER_SCAN_CARGO};
    for (unsigned index = 0; index < _countof(EVENTS); ++index)
    {
        RegisterEvent(EVENTS[index]);
    }
    m_FirstUpdate = true;
}

// Retail: 0x004e0cd0
CHUDTarget::~CHUDTarget()
{
    g_HUDTargetPanel = nullptr;
}

// Creates the controls for the open and the closed panel.
// Retail: 0x004e0ee0
bool CHUDTarget::Create(CWin3D* newParent, void* data)
{
    const Vector zero = {0.0f, 0.0f, 0.0f};
    const TargetViewLayout& layout = GetTargetViewLayout();

    const Vector backgroundPos = {-0.3405f, -0.243f, -0.91f};
    m_ViewPanel = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                      "TargetBackground", "Interface\\hud\\HUD_target.cmp",
                                      &backgroundPos, nullptr, &zero, &zero);

    m_MinimizedFrame = CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "TargetMinimizedFrame",
        "Interface\\hud\\HUD_target_min.cmp", &MINIMIZED_FRAME_POSITION, nullptr, &zero, &zero);

    HalfExtents = {0.109f, 0.02f, 0.0f};
    m_HitOffset = {-0.402f, -0.371f, 0.0f};

    const Vector toggleHalf = {0.02f, 0.02f, 0.0f};
    m_ToggleButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "HudTargetOpen", "interface\\hud\\hud_ShipTarget.3db", nullptr,
        "ui_window_open", nullptr, &m_HomePosition, nullptr, &toggleHalf, IDS_TIP_TARGET_STATUS,
        NO_TOOL_TIP, NO_COMMAND);
    m_ToggleButton->SetSpin(true);

    m_ShipName = CreateTextControl("TargetShipName", "HudSmall", &layout.ShipName, nullptr, 0.205f,
                                   0.03f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                   TEXT_ANCHOR_TOP_LEFT);
    m_ShipName->SetTypewriter(s_NameTypewriter, NAME_TYPEWRITER_MS);
    m_ShipName->SetHomeOffset(layout.ShipName);

    m_SubtargetName = CreateTextControl("SubtargetName", "HudSmall", &layout.SubtargetName, nullptr,
                                        0.205f, 0.03f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                        TEXT_ANCHOR_TOP_LEFT);
    m_SubtargetName->SetTypewriter(s_NameTypewriter, NAME_TYPEWRITER_MS);
    m_SubtargetName->SetHomeOffset(layout.SubtargetName);

    const Vector smallHalf = {0.014f, 0.014f, 0.0f};

    m_PreviousButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "TargetPreviousButton", "interface\\hud\\HUD_previoussub.3db", nullptr,
        "ui_item_select", nullptr, &layout.PreviousButton, nullptr, &smallHalf,
        IDS_TIP_PREVIOUS_SUB_TARGET, NO_TOOL_TIP, NO_COMMAND);

    m_NextButton = CreateButtonControl(BUTTON_FLAG_ACTION, "TargetNextButton",
                                       "interface\\hud\\HUD_nextsub.3db", nullptr, "ui_item_select",
                                       nullptr, &layout.NextButton, nullptr, &smallHalf,
                                       IDS_TIP_NEXT_SUB_TARGET, NO_TOOL_TIP, NO_COMMAND);

    const Vector scanPos = {-0.411f, -0.37f, 0.0f};
    m_ScanButton = CreateButtonControl(BUTTON_FLAG_ACTION, "TargetScanButton",
                                       "interface\\hud\\HUD_scanshipinactive.3db", nullptr,
                                       "ui_item_select", nullptr, &scanPos, nullptr, &smallHalf,
                                       IDS_TIP_START_SCANNER, NO_TOOL_TIP, USER_SCAN_CARGO);

    m_TractorButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "TargetTractorButton", "interface\\hud\\HUD_tractorbeam2.3db", nullptr,
        "ui_item_select", nullptr, &scanPos, nullptr, &smallHalf, IDS_TIP_TOGGLE_TRACTOR_BEAM,
        NO_TOOL_TIP, USER_TRACTOR_BEAM);

    // The original gives the button no command. With USER_RADIO the tooltip names the key.
    const Vector commPos = {-0.445f, -0.37f, 0.0f};
    m_CommButton = CreateButtonControl(BUTTON_FLAG_ACTION, "TargetCommButton",
                                       "interface\\hud\\HUD_communication.3db", nullptr,
                                       "ui_item_select", nullptr, &commPos, nullptr, &smallHalf,
                                       IDS_TIP_HAIL, NO_TOOL_TIP, USER_RADIO);

    m_RequestGroupButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "TargetRequestGroupButton", "interface\\hud\\HUD_grouprequest.3db",
        nullptr, "ui_item_select", nullptr, &commPos, nullptr, &smallHalf,
        IDS_TIP_INVITE_TO_JOIN_GROUP, NO_TOOL_TIP, NO_COMMAND);

    m_TradeButton = CreateButtonControl(BUTTON_FLAG_ACTION, "TargetTradeButton",
                                        "interface\\hud\\HUD_trade.3db", nullptr, "ui_item_select",
                                        nullptr, &layout.TradeButton, nullptr, &smallHalf,
                                        IDS_TIP_REQUEST_TO_TRADE, NO_TOOL_TIP, NO_COMMAND);

    const Vector closePos = {-0.386f, -0.308f, -0.5f};
    m_CloseButton = CreateButtonControl(BUTTON_FLAG_ACTION, "TargetCloseButton",
                                        "interface\\NeuroNet\\Inventory\\x.3db", nullptr,
                                        "ui_select_item", nullptr, &closePos, nullptr, &smallHalf,
                                        IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);

    const Vector contactListPos = {-0.343f, -0.37f, 0.0f};
    m_ContactListButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "SwitchToContactList", "interface\\hud\\HUD_contactlist.3db", nullptr,
        "ui_select_item", nullptr, &contactListPos, nullptr, &smallHalf,
        IDS_TIP_SWITCH_TO_CONTACT_LIST, NO_TOOL_TIP, USER_CONTACT_LIST);

    const Vector targetPos = {-0.377f, -0.37f, 0.0f};
    m_TargetButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "SwitchToTarget", "interface\\HUD\\HUD_targetedobject.3db", nullptr,
        "ui_select_item", nullptr, &targetPos, nullptr, &smallHalf, IDS_TIP_SWITCH_TO_TARGET,
        NO_TOOL_TIP, USER_SWITCH_TO_TARGET);

    const Vector nextEnemyPos = {-0.479f, -0.37f, 0.0f};
    m_NextEnemyButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "NextEnemyButton", "interface\\HUD\\HUD_nextenemy.3db", nullptr,
        "ui_select_item", nullptr, &nextEnemyPos, nullptr, &smallHalf, IDS_TIP_CLOSEST_ENEMY,
        NO_TOOL_TIP, USER_CLOSEST_ENEMY);

    // Only the open panel has this button.
    const Vector formationPos = {-0.363f, -0.171f, 0.0f};
    m_FormationButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "FormationList", "interface\\HUD\\HUD_formation.3db", nullptr,
        "ui_select_item", nullptr, &formationPos, nullptr, &smallHalf, IDS_TIP_FORMATION_MEMBERS,
        NO_TOOL_TIP, USER_FORMATION_LIST);
    m_FormationButton->Hide();

    m_RowControls = {
        {m_NextEnemyButton, nextEnemyPos, {-0.465f, -0.171f, 0.0f}},
        {m_ScanButton, scanPos, {-0.397f, -0.171f, 0.0f}},
        {m_TractorButton, scanPos, {-0.397f, -0.171f, 0.0f}},
        {m_CommButton, commPos, {-0.431f, -0.171f, 0.0f}},
        {m_RequestGroupButton, commPos, {-0.431f, -0.171f, 0.0f}},
        {m_ContactListButton, contactListPos, {-0.295f, -0.171f, 0.0f}},
        {m_TargetButton, targetPos, {-0.329f, -0.171f, 0.0f}},
    };

    m_RankText = CreateTextControl("TargetRankText", "HudSmall", &layout.RankText, nullptr, 0.228f,
                                   0.03f, NO_TEXT, FONT_ALIGN_CENTER, IDS_TIP_TOUGHNESS_RATING,
                                   TEXT_ANCHOR_TOP_LEFT);

    HideExpandedControls(true);
    m_PreviousButton->Hide();
    m_NextButton->Hide();
    m_TradeButton->Hide();
    m_TargetButton->SetVisible(!s_AlwaysShowWireframe);
    LightModeButtons();

    {
        CStyleNode style(TEXT_STYLE_NOTICE);
        m_StyleList.Append(style);
    }
    if (LoadIDsIntoRdl(IDS_TRADE_REQUEST_SENT_TO, m_StyleList))
    {
        m_StyleList.RemoveLastParagraph();
    }

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// To open, the buttons move first and then the view grows. To close, the view shrinks first.
// Retail: 0x004e2fe0
void CHUDTarget::ToggleExpanded()
{
    if (CButtonMover::IsActive() || CButtonScaler::IsActive())
    {
        return;
    }

    if (!m_Expanded)
    {
        CButtonMover::Start(s_PanelAnimationSeconds);
        CButtonMover::AddButton(m_ToggleButton, &m_HomePosition, &TOGGLE_OPEN_POSITION);
        CButtonMover::AddButton(m_MinimizedFrame, &MINIMIZED_FRAME_POSITION, &MINIMIZED_FRAME_LOWERED);
        for (const PanelRowControl& row : m_RowControls)
        {
            const Vector lowered = row.Lowered();
            CButtonMover::AddButton(row.Control, &row.Closed, &lowered);
        }

        m_LabelRefreshTimer = LABEL_REFRESH_SECONDS;
        m_ShipName->SetTypewriter(s_NameTypewriter, NAME_TYPEWRITER_MS);
        m_SubtargetName->SetTypewriter(s_NameTypewriter, NAME_TYPEWRITER_MS);
        return;
    }

    HideExpandedControls(true);
    CButtonScaler::Start(s_PanelAnimationSeconds);
    CButtonScaler::AddButton(m_ViewPanel, PANEL_FULL_SCALE, PANEL_COLLAPSED_SCALE);
    m_FormationButton->HideAndDeactivate();
}

// Retail: 0x004e1930
void CHUDTarget::HideExpandedControls(bool hide)
{
    m_ViewPanel->SetVisible(!hide);
    m_ShipName->SetVisible(!hide);
    m_SubtargetName->SetVisible(!hide);
    m_CloseButton->SetVisible(!hide);
    m_RankText->SetVisible(!hide);
    m_PreviousButton->SetVisible(!hide);
    m_NextButton->SetVisible(!hide);
    // UpdateTradeButton shows the trade button. Here it would show for one frame without need.
}

// Draws the target, the sweep of the cargo scan and the brackets of the subtarget.
// Retail: 0x004e3c90
void CHUDTarget::DrawViewObject()
{
    const IObjRW* const view = WatchedObject(m_ViewObject);
    if (view == nullptr)
    {
        return;
    }
    if (WatchedObject(CHUDItem::m_Target) == nullptr)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_SHIP_WIRES) == 0)
    {
        return;
    }
    if (!s_AlwaysShowWireframe && m_Mode != TARGET_PANEL_TARGET)
    {
        return;
    }

    int savedViewport[4];
    Win3DGetViewport(WIN3D_QUERY_VIEWPORT, savedViewport);
    SetupViewCamera(GetGameOption(GAME_OPT_TARGET_WINDOW_LOCK) != 0, VIEW_SCREEN_SHIFT);

    // A moon, planet or sun is drawn as a wire sphere.
    CSimple* const simple =
        ObjectCast<CSimple>(CObjectOfObjRW(WatchedObject(m_ViewObject)), CObject::CLASS_SIMPLE);
    if (simple != nullptr)
    {
        if ((simple->GetType() & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
        {
            Win3DDisable(WIN3D_DEPTH_TEST);
            m_ViewCamera.SetFovY(WIRE_SPHERE_FOV_Y);
            Win3DApplyCameraPerspective(AsCamera(&m_ViewCamera));
            const ColorRGBA8& chrome = g_HUDChromeColorRGBA;
            const ColorRGBA8 colour = {DimChromeByte80(chrome.r), DimChromeByte80(chrome.g),
                                       DimChromeByte80(chrome.b), DimChromeByte80(chrome.a)};
            Win3DColor4Ubv(colour);
            Vector center;
            const float radius = simple->GetPhysicalRadiusR(center);
            const IObjRW* const viewed = WatchedObject(m_ViewObject);
            Win3DDrawWireSphere(&m_ViewCamera, &viewed->GetTransform(), radius, WIRE_SPHERE_SEGMENTS,
                                WIRE_SPHERE_SEGMENTS);
        }
        else
        {
            ColourViewParts();
            const IObjRW* const viewed = WatchedObject(m_ViewObject);
            m_PartCache.Draw(AsCamera(&m_ViewCamera),
                           &viewed->GetTransform());
        }
        DrawScanSweep();
    }

    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3],
                         __FILE__, __LINE__);

    // The brackets lie at the centre of mass of the equipment, or at the position of the target.
    if (m_SubTargetFlash.SubID == SUBOBJ_ID_NONE)
    {
        return;
    }
    const CEqObj* const eqObj = ObjectCast<CEqObj>(simple, CObject::CLASS_EQ_OBJ);
    if (eqObj == nullptr)
        return;
    Vector where;
    if (!eqObj->GetSubObjCenterOfMass(m_SubTargetFlash.SubID, where))
    {
        where = WatchedObject(m_ViewObject)->GetPosition();
    }
    Vector screen;
    if (!AsCamera(&m_ViewCamera)->ProjectVec(&screen, &where))
    {
        return;
    }
    m_SubTargetFlash.Draw(Win3DGetCamera(), &screen.x);
}

// The second line names the subtarget, or else the place. An unvisited solar only shows its type.
// Retail: 0x004e3f80
void CHUDTarget::UpdateLabels()
{
    if (m_ShipName == nullptr || m_SubtargetName == nullptr)
    {
        return;
    }
    m_ShipName->Hide();
    m_SubtargetName->Hide();
    m_ShipName->SetTextIDs(IDS_BLANK);
    m_SubtargetName->SetTextIDs(IDS_BLANK);

    const CSimple* const simple =
        ObjectCast<CSimple>(CObjectOfObjRW(WatchedObject(m_ViewObject)), CObject::CLASS_SIMPLE);
    if (simple == nullptr)
        return;

    const bool show =
        m_Expanded && !CButtonMover::IsActive() && !CButtonScaler::IsActive();

    if (HUDIsUnknownTarget(simple))
    {
        m_ShipName->SetText(GetIDsText(HUDObjectTypeIDs(simple)).c_str());
        m_ShipName->SetVisible(show);
        return;
    }

    const CShip* const ship = ObjectCast<CShip>(simple, CObject::CLASS_SHIP);
    const bool playerShip = ship != nullptr && ship->IsPlayer();

    // The name of a player has a font of its own and lies lower.
    CNNTextControl* const labels[2] = {m_ShipName,
                                      m_SubtargetName};
    for (int index = 0; index < 2; ++index)
    {
        CNNTextControl* const label = labels[index];
        label->SetFont(playerShip ? m_PlayerNameFont : m_SmallFont);
        label->RestoreHomeOffset();
        if (playerShip)
        {
            HUDLowerPlayerName(label);
        }
        label->SetOwnOffset(label->Offset);
    }

    std::wstring caption;
    if (!HUDBuildObjectCaption(simple, caption, CAPTION_NAME, true))
    {
        ShowFallbackLabels(simple, ship, show);
        return;
    }
    m_ShipName->SetText(caption.c_str());
    m_ShipName->SetVisible(show);

    // Without a place the label stays blank.
    const std::wstring subTargetName = GetSubTargetName();
    if (!subTargetName.empty())
        m_SubtargetName->SetText(subTargetName.c_str());
    else if (HUDBuildObjectCaption(simple, caption, CAPTION_LOCATION, true))
        m_SubtargetName->SetText(caption.c_str());
    m_SubtargetName->SetVisible(show);
}

// For a target without a caption: name of the pilot or of the object, then the subtarget or the
// group.
void CHUDTarget::ShowFallbackLabels(const CSimple* simple, const CShip* ship, bool show)
{
    std::wstring name = GetShipPilotName(simple);
    if (name.empty())
        name = GetIDsText(GetObjectIDsName(simple));

    std::wstring subText = GetSubTargetName();
    if (m_SubTargetFlash.SubID == SUBOBJ_ID_NONE && ship != nullptr && ship->GetGroupName() != 0)
        subText = GetIDsText(ship->GetGroupName());

    m_ShipName->SetText(name.c_str());
    m_ShipName->SetVisible(show);
    m_SubtargetName->SetText(subText.c_str());
    m_SubtargetName->SetVisible(show);
}

// Shows the new target in the open info and scanner windows. A trade ends.
// Retail: 0x004e4690
void CHUDTarget::OnViewObjectChanged()
{
    m_SubTargetFlash.SubID = SUBOBJ_ID_NONE;
    CWin3D* const scanner = Win3DFindByName("NN_Scanner");
    if (scanner != nullptr)
    {
        scanner->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }

    const IObjRW* const view = WatchedObject(m_ViewObject);
    if (view != nullptr)
    {
        CWin3D* const help = Win3DFindByName("NN_Help");
        if (help != nullptr)
        {
            static_cast<CNNHelp*>(help)->ShowObjectInfo(view);
        }

        // The names have the color of the reputation.
        if (WatchedObject(CHUDItem::m_Target) != nullptr && WatchedObject(m_ViewObject) != nullptr &&
            m_ShipName != nullptr && m_SubtargetName != nullptr)
        {
            const ColorRGBA8 colour =
                HUDReputationColor(WatchedObject(CHUDItem::m_Target), WatchedObject(m_ViewObject));
            m_ShipName->SetColourOverride(colour, true);
            m_SubtargetName->SetColourOverride(colour, true);
        }
        m_ShipName->SetTypewriter(s_NameTypewriter, NAME_TYPEWRITER_MS);
        m_SubtargetName->SetTypewriter(s_NameTypewriter, NAME_TYPEWRITER_MS);

        m_SubTargetCount = RebuildSubTargets(&m_SubTargets);

        // Collects the hardpoints of all parts for the sweep of the cargo scan.
        m_HardpointNames.clear();
        const ArchetypeIndex rootArch =
            DALib::g_Engine->GetInstanceArchetype(view->GetIndex());
        DALib::g_Engine->ReleaseHandle(rootArch);
        DALib::g_Hardpoint->EnumerateHardpoints(&CollectHardpointName, rootArch, this);
        InstanceIndex cursor = INVALID_INSTANCE_INDEX;
        for (;;)
        {
            cursor = DALib::g_Engine->GetRelatedInstance(
                view->GetIndex(), RELATED_DESCENDANTS, cursor);
            if (cursor == INVALID_INSTANCE_INDEX)
            {
                break;
            }
            const ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(cursor);
            DALib::g_Engine->ReleaseHandle(arch);
            DALib::g_Hardpoint->EnumerateHardpoints(&CollectHardpointName, arch, this);
        }
        m_HardpointCount = (int)m_HardpointNames.size();
        m_HardpointCursor = 0;

        m_ClearPlayerTarget = false;
        const IObjRW* const player = GetPlayerObjRW();
        if (WatchedObject(m_ViewObject) != nullptr && player != nullptr)
        {
            if (GetAttitudeClass(player, WatchedObject(m_ViewObject)) == ATTITUDE_HOSTILE)
            {
                m_ClearPlayerTarget = true;
            }
        }
        if (scanner != nullptr)
        {
            OpenScanner();
        }
    }

    if (s_TradeRequested || NNTradeIsOpen())
    {
        WithdrawTrade();
    }
}

// Retail: 0x004e19e0
intptr_t CHUDTarget::OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value)
{
    if (event == WIN_NOTIFY_CLICK)
        OnClick(sender);
    return CHUDTargetBase::OnControlNotify(event, sender, value);
}

void CHUDTarget::OnClick(const CWinControl* sender)
{
    if (sender == m_CloseButton)
    {
        ToggleExpanded();
        return;
    }
    IObjRW* const view = WatchedObject(m_ViewObject);
    if (view == nullptr)
        return;

    if (sender == m_NextButton || sender == m_PreviousButton)
    {
        SelectSubTarget(sender == m_NextButton);
    }
    else if (sender == m_RequestGroupButton)
    {
        const CShip* const ship = HUDShipOfObjRw(view);
        if (GetPlayerObjRW() != nullptr && ship != nullptr && ship->GetOwnerPlayer() != NO_CLIENT_ID)
            HUDPostCommand(USER_GROUP_INVITE, false);
    }
    else if (sender == m_TradeButton)
    {
        HUDPostCommand(USER_TRADE_REQUEST, false);
    }
}

void CHUDTarget::HailFromRadioCommand()
{
    IObjRW* const view = WatchedObject(m_ViewObject);
    const IObjRW* const player = GetPlayerObjRW();
    if (view == nullptr || player == nullptr)
        return;

    const CShip* const ship = HUDShipOfObjRw(view);
    if (ship == nullptr || ship->IsPlayer())
        return;

    const StarSystemID systemID = GetPlayerStarSystemID();
    const WorldObjectID viewID = view->GetID();
    const WorldObjectID shipID = player->GetID();
    g_Server->Hail(shipID, viewID, systemID);
}

// Retail: 0x004e1bb0
void CHUDTarget::Draw()
{
    if (CSpaceApp::IsInitInProgress())
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }
    // While the panel grows or shrinks only the view and the trade button are drawn. A second
    // draw of the button makes it blink.
    if (CButtonScaler::IsActive())
    {
        m_ViewPanel->Draw();
        if (m_TradeButton != nullptr && m_TradeButton->HasFlag(WIN3D_VISIBLE))
            m_TradeButton->Draw();
        return;
    }
    CHUDTargetBase::Draw();
}

// When a hostile target is lost, the closest enemy becomes the target.
// Retail: 0x004e1c20
void CHUDTarget::Update()
{
    if (m_FirstUpdate)
    {
        m_FirstUpdate = false;
        if (TestGameSessionFlags(SESSION_TARGET_PANEL_EXPANDED) != m_Expanded)
            ToggleExpanded();
    }

    DropInvalidTarget();

    if (CButtonMover::IsActive() || CButtonScaler::IsActive())
    {
        // The toggle button is hidden while the view shrinks.
        m_ToggleButton->SetVisible(!m_Expanded || CButtonMover::IsActive());
        CButtonScaler::Update();
        UpdateTradeButton();
        CHUDTargetBase::Update();
        return;
    }

    if (m_Expanded)
        UpdateFormationButton();

    const CShip* const playerShip = HUDShipOfObjRw(WatchedObject(CHUDItem::m_Target));
    if (playerShip != nullptr)
        FollowPlayerTarget();

    if (m_Mode != m_ShownMode || s_AlwaysShowWireframe)
        LightModeButtons();

    if (WatchedObject(m_ViewObject) == nullptr && m_ClearPlayerTarget)
    {
        m_ClearPlayerTarget = false;
        HUDPostCommand(USER_CLOSEST_ENEMY, false);
        if (SyncPlayerTarget() != nullptr)
            PlayOrRewindUISoundSlot(UI_SOUND_TARGET_CHANGE);
    }

    if (!s_AlwaysShowWireframe && m_Expanded && m_Mode != TARGET_PANEL_TARGET)
    {
        if (m_ShownMode == TARGET_PANEL_TARGET)
            ShowListModeControls();
        m_ShownMode = m_Mode;
        CWin3D::Update();
        CButtonMover::Update();
        CButtonScaler::Update();
        UpdateButtons(false);
        return;
    }

    if (!s_AlwaysShowWireframe && m_Expanded && m_ShownMode != TARGET_PANEL_TARGET)
    {
        m_ShownMode = m_Mode;
        ShowTargetModeControls();
    }

    CHUDTargetBase::Update();

    if (playerShip == nullptr || WatchedObject(m_ViewObject) == nullptr)
    {
        HideTargetDetails();
        m_TradeButton->HideAndDeactivate();
        UpdateButtons(true);
        return;
    }

    const unsigned short subTarget = playerShip->GetSubTarget();
    const bool changed = subTarget != m_SubTargetFlash.SubID;
    m_SubTargetFlash.Update((float)GetClientFrameTimeCapped(), subTarget);
    if (m_Expanded && changed)
    {
        UpdateLabels();
        m_SubtargetName->SetTypewriter(s_NameTypewriter, NAME_TYPEWRITER_MS);
    }
    UpdateButtons(true);
}

// Without a target the expanded panel goes to the contact list.
void CHUDTarget::FollowPlayerTarget()
{
    const IObjRW* const current = SyncPlayerTarget();
    if (current == nullptr && m_HadViewObject && m_Expanded)
        m_Mode = TARGET_PANEL_CONTACT_LIST;
    SetViewObject(current);
    m_HadViewObject = WatchedObject(m_ViewObject) != nullptr;
}

// Only these controls stay in the list modes.
void CHUDTarget::ShowListModeControls()
{
    SetHiddenWithChildren(true);
    ShowAndActivate();
    m_ViewPanel->ShowAndActivate();
    m_CloseButton->ShowAndActivate();
    m_ContactListButton->ShowAndActivate();
    m_NextEnemyButton->ShowAndActivate();
    m_TargetButton->ShowAndActivate();
    m_FormationButton->SetVisible(m_FormationAvailable);
    m_LabelRefreshTimer = LABEL_REFRESH_SECONDS;
}

void CHUDTarget::ShowTargetModeControls()
{
    m_ShipName->ShowAndActivate();
    m_SubtargetName->ShowAndActivate();
    m_RankText->ShowAndActivate();
    m_PreviousButton->ShowAndActivate();
    m_NextButton->ShowAndActivate();
    m_TradeButton->ShowAndActivate();
    m_ToggleButton->HideAndDeactivate();
}

// Drops a target that is cloaked or too far away. A marked target has no maximum distance.
void CHUDTarget::DropInvalidTarget()
{
    const IObjRW* const synced = SyncPlayerTarget();
    if (synced == nullptr || WatchedObject(CHUDItem::m_Target) == nullptr)
    {
        return;
    }
    const CClientGameobj* const gameobj = ClientObjDB_FindObject(synced->GetID(), ClientGameobjKind::SHIP);
    if (gameobj == nullptr)
    {
        return;
    }

    const CShip* const ship = HUDShipOfObjRw(gameobj);
    bool clear = false;
    if (ship != nullptr && ship->GetCloakPercentage() >= FULLY_CLOAKED_PERCENTAGE)
    {
        clear = true;
    }
    else if (!gameobj->GetWatchListed())
    {
        const Vector& from = gameobj->GetPosition();
        const Vector& to = WatchedObject(CHUDItem::m_Target)->GetPosition();
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float dz = to.z - from.z;
        clear = (dx * dx + dz * dz) + dy * dy > s_MaxTargetDistanceSquared;
    }
    if (clear)
    {
        ClearTargetOf(WatchedObject(CHUDItem::m_Target));
    }
}

void CHUDTarget::UpdateFormationButton()
{
    const CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
    m_FormationAvailable = ship != nullptr && IsFormationListAvailable(ship);
    m_FormationButton->SetVisible(m_FormationAvailable);
    if (!m_FormationAvailable && m_Mode == TARGET_PANEL_FORMATION)
    {
        m_Mode = TARGET_PANEL_CONTACT_LIST;
    }
}

void CHUDTarget::HideTargetDetails()
{
    m_ShipName->Hide();
    m_SubtargetName->Hide();
    m_RankText->Hide();
    m_PreviousButton->HideAndDeactivate();
    m_NextButton->HideAndDeactivate();
}

// Retail: 0x004e4af0
bool CHUDTarget::MouseEvent(const Win3DMouseEvent* event)
{
    if (event->Button != WIN3D_MOUSE_LEFT)
        return true;

    NNToolTipHideGlobal();
    const IObjRW* const view = WatchedObject(m_ViewObject);
    if (m_SubTargetID == SUBOBJ_ID_NONE || event->Action != WIN3D_MOUSE_PRESS || view == nullptr)
        return true;

    PlayOrRewindUISoundSlot(UI_SOUND_HUD_SUBTARGET);
    SpaceSendSetTarget(view->GetID(), m_SubTargetID);
    return true;
}

// After the move the panel opens or is closed.
// Retail: 0x004e3320
void CHUDTarget::OnMoveFinished()
{
    if (!m_Expanded)
    {
        HideExpandedControls(false);
        m_ToggleButton->HideAndDeactivate();
        m_MinimizedFrame->HideAndDeactivate();
        CButtonScaler::Start(s_PanelAnimationSeconds);
        CButtonScaler::AddButton(m_ViewPanel, PANEL_COLLAPSED_SCALE, PANEL_FULL_SCALE);
        CButtonScaler::Update();
        return;
    }

    m_Expanded = false;
    SetGameSessionFlags(SESSION_TARGET_PANEL_EXPANDED, false);
    LightModeButtons();
    HalfExtents = {0.109f, 0.02f, 0.0f};
    m_HitOffset = {-0.402f, -0.371f, 0.0f};
    m_LabelRefreshTimer = LABEL_REFRESH_SECONDS;
}

void CHUDTarget::LightModeButtons()
{
    m_ContactListButton->SetLit(m_Mode == TARGET_PANEL_CONTACT_LIST);
    m_TargetButton->SetLit(m_Mode == TARGET_PANEL_TARGET);
    m_FormationButton->SetLit(m_Mode == TARGET_PANEL_FORMATION);
}

// After the change of size the panel is open, or the buttons move back.
// Retail: 0x004e3480
void CHUDTarget::OnScaleFinished()
{
    if (!m_Expanded)
    {
        m_Expanded = true;
        SetGameSessionFlags(SESSION_TARGET_PANEL_EXPANDED, true);
        for (const PanelRowControl& row : m_RowControls)
            row.Control->SetOwnOffset(row.Open);

        if (m_Mode != TARGET_PANEL_TARGET)
        {
            SetHiddenWithChildren(true);
            ShowAndActivate();
            m_ViewPanel->ShowAndActivate();
            m_CloseButton->ShowAndActivate();
            m_ShipName->HideAndDeactivate();
            m_SubtargetName->HideAndDeactivate();
            m_RankText->HideAndDeactivate();
            m_PreviousButton->HideAndDeactivate();
            m_NextButton->HideAndDeactivate();
            m_TradeButton->HideAndDeactivate();
        }
        else
        {
            m_ToggleButton->HideAndDeactivate();
            m_MinimizedFrame->HideAndDeactivate();
            UpdateLabels();
            m_RankText->ShowAndActivate();
            m_PreviousButton->ShowAndActivate();
            m_NextButton->ShowAndActivate();
            m_TradeButton->ShowAndActivate();
        }

        m_LabelRefreshTimer = LABEL_REFRESH_SECONDS;
        m_ContactListButton->ShowAndActivate();
        m_NextEnemyButton->ShowAndActivate();
        // While the target has a window of its own, there is no button for its view.
        m_TargetButton->SetVisible(!s_AlwaysShowWireframe);
        m_FormationButton->SetVisible(m_FormationAvailable);
        LightModeButtons();
        HalfExtents = {0.131f, 0.117f, 0.0f};
        m_HitOffset = {-0.379f, -0.266f, 0.0f};
        return;
    }

    m_MinimizedFrame->Show();
    CButtonMover::Start(s_PanelAnimationSeconds);
    CButtonMover::AddButton(m_ToggleButton, &TOGGLE_OPEN_POSITION, &m_HomePosition);
    CButtonMover::AddButton(m_MinimizedFrame, &MINIMIZED_FRAME_LOWERED, &MINIMIZED_FRAME_POSITION);
    for (const PanelRowControl& row : m_RowControls)
    {
        const Vector lowered = row.Lowered();
        row.Control->SetOwnOffset(lowered);
        CButtonMover::AddButton(row.Control, &lowered, &row.Closed);
    }
}

namespace
{
    void SelectEnemy(CClientShipGameobj* playerShip, IObjRW* enemy)
    {
        if (enemy != nullptr)
            playerShip->SetTargetWithGuns(enemy, SUBOBJ_ID_NONE);
    }
} // namespace

void CHUDTarget::ToggleScanner()
{
    CWin3D* const scanner = Win3DFindByName("NN_Scanner");
    if (scanner == nullptr)
        OpenScanner();
    else
        scanner->ProcessMessage(WIN_MSG_HIDE, 0, 0);
}

void CHUDTarget::SelectSubTarget(bool next)
{
    if (next)
        SelectNextSubTarget();
    else
        SelectPreviousSubTarget();
    UpdateLabels();
    m_SubtargetName->SetTypewriter(s_NameTypewriter, NAME_TYPEWRITER_MS);
}

void CHUDTarget::OpenPanel(TargetPanelMode mode)
{
    m_Mode = mode;
    if (!m_Expanded)
        ToggleExpanded();
}

// With s_SwitchToTargetTogglesTopDown a second press changes between the two views of the target.
// With s_AlwaysShowWireframe the list stays open.
void CHUDTarget::SwitchToTarget()
{
    if (s_SwitchToTargetTogglesTopDown && m_Expanded &&
        (s_AlwaysShowWireframe || m_Mode == TARGET_PANEL_TARGET))
    {
        const int topDown = GetGameOption(GAME_OPT_TARGET_WINDOW_LOCK);
        SetGameOption(GAME_OPT_TARGET_WINDOW_LOCK, topDown != 0 ? 0 : 1);
    }
    OpenPanel(s_AlwaysShowWireframe ? m_Mode : TARGET_PANEL_TARGET);
    m_LabelRefreshTimer = LABEL_REFRESH_SECONDS;
}

// Commands for targets and the panel. Other handlers also get the changes of the target.
// Retail: 0x004e2970
bool CHUDTarget::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
    {
        return false;
    }
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return false;
    }
    CClientGameobj* const playerGameobj =
        static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(player));
    if (playerGameobj->GetManagerKind() != ClientGameobjKind::SHIP)
    {
        return false;
    }
    CShip* const playerShipObject = HUDShipOfObjRw(player);
    if (playerShipObject == nullptr)
        return false;
    CClientShipGameobj* const playerShip = static_cast<CClientShipGameobj*>(playerGameobj);

    switch (msgID)
    {
    case USER_FIRE_FORWARD:
        static_cast<IObjAffect*>(player)->FireWeapons(nullptr, 0, nullptr,
                                                  GetPlayerConnectionID());
        return true;

    case USER_PREV_ENEMY:
        SelectEnemy(playerShip, playerShipObject->PreviousEnemy());
        return true;

    case USER_NEXT_ENEMY:
        SelectEnemy(playerShip, playerShipObject->NextEnemy());
        return true;

    case USER_CLOSEST_ENEMY:
        SelectEnemy(playerShip, playerShip->PickNextTarget(GetPlayerConnectionID()));
        return true;

    case USER_TRACTOR_BEAM:
    {
        const CShip* const ship = HUDShipOfObjRw(WatchedObject(CHUDItem::m_Target));
        if (ship == nullptr)
            return true;
        playerShip->RequestTractor(ship->GetTarget());
        return true;
    }

    case USER_SCAN_CARGO:
        m_LabelRefreshTimer = LABEL_REFRESH_SECONDS;
        ToggleScanner();
        return true;

    case USER_TARGET_CHANGED:
        m_LabelRefreshTimer = LABEL_REFRESH_SECONDS;
        if (m_Expanded && (s_AlwaysShowWireframe || m_Mode == TARGET_PANEL_TARGET))
            UpdateLabels();
        return false;

    // Without the button the names would be drawn over the contact list.
    case USER_NEXT_SUBTARGET:
        if (IsControlShown(m_NextButton))
            SelectSubTarget(true);
        return true;

    case USER_PREV_SUBTARGET:
        if (IsControlShown(m_PreviousButton))
            SelectSubTarget(false);
        return true;

    case USER_CONTACT_LIST:
        OpenPanel(TARGET_PANEL_CONTACT_LIST);
        return true;

    case USER_FORMATION_LIST:
        if (IsFormationListAvailable(playerShipObject))
            OpenPanel(TARGET_PANEL_FORMATION);
        return true;

    case USER_MINIMIZE_HUD:
    case USER_TARGET:
        ToggleExpanded();
        return true;

    case USER_SWITCH_TO_TARGET:
        SwitchToTarget();
        return true;

    case USER_GROUP_INVITE:
        InviteTargetToGroup();
        return true;

    case USER_TRADE_REQUEST:
        RequestTrade();
        return true;

    case USER_CLEAR_TARGET:
        if (WatchedObject(CHUDItem::m_Target) != nullptr)
        {
            ClearTargetOf(WatchedObject(CHUDItem::m_Target));
        }
        m_ClearPlayerTarget = false;
        return false;

    default:
        return false;
    }
}

// Invites the player who owns the target.
void CHUDTarget::InviteTargetToGroup()
{
    const CShip* const ship = HUDShipOfObjRw(WatchedObject(CHUDItem::m_Target));
    if (ship == nullptr)
        return;
    const CShip* const targetShip = HUDShipOfObjRw(ship->GetTarget());
    if (targetShip != nullptr && targetShip->GetOwnerPlayer() != NO_CLIENT_ID)
        NNGroupSendWireMessage(BaseGroupMessage::INVITE, ChatIDForPlayer(targetShip->GetOwnerPlayer()));
}

void CHUDTarget::OnTradeRequestEnded()
{
    s_TradeRequested = false;
}

// Also writes a line into the chat. Nothing happens while a request is open.
void CHUDTarget::RequestTrade()
{
    if (s_TradeRequested)
    {
        return;
    }
    const CSimple* const simple =
        ObjectCast<CSimple>(CObjectOfObjRW(WatchedObject(m_ViewObject)), CObject::CLASS_SIMPLE);
    if (simple == nullptr || simple->GetOwnerPlayer() == NO_CLIENT_ID)
        return;
    g_Server->RequestTrade(GetPlayerConnectionID(), simple->GetOwnerPlayer());
    s_TradeRequested = true;
    const RenderDisplayList* const ownerName =
        ChatFindPlayerName((GameClientID)((unsigned int)simple->GetOwnerPlayer() & 0xffff));
    if (ownerName == nullptr)
    {
        return;
    }
    // The text of m_StyleList and the name of the player.
    ChatMessageEntry* const entry = ChatAcquireEntry();
    entry->Body.Append(m_StyleList);
    entry->Body.Append(*ownerName);
    ChatCommitEntries();
}

// Retail: 0x004e5460
void CHUDTarget::SetMode(TargetPanelMode newMode)
{
    m_Mode = newMode;
}

void CHUDTarget::ShowClickedContact()
{
    SetMode(s_AlwaysShowWireframe ? TARGET_PANEL_CONTACT_LIST : TARGET_PANEL_TARGET);
}

// Retail: 0x004e5470
TargetPanelMode CHUDTarget::GetMode(bool raw) const
{
    if (raw)
    {
        return m_Mode;
    }
    if (m_Expanded && !CButtonMover::IsActive() && !CButtonScaler::IsActive())
    {
        return m_Mode;
    }
    return TARGET_PANEL_NOT_SHOWN;
}

// The voice announces the scan also when it fails.
// Retail: 0x004e54c0
void CHUDTarget::OpenScanner()
{
    const IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    IObjRW* scanTarget = nullptr;
    player->GetTarget(scanTarget);
    if (scanTarget == nullptr)
    {
        return;
    }
    unsigned type = 0;
    if (scanTarget->GetType(type) != 0)
    {
        return;
    }
    if ((type & OBJ_SHIP_MASK) == 0)
    {
        return;
    }
    NNVoiceEnqueue(SCANNING_CARGO_LINE_ID, false);

    EquipDescVector cargo;
    if (player->ScanCargo(scanTarget, cargo) != 0)
    {
        return;
    }
    GameArchetypeID archID = NO_ARCHETYPE_ID;
    const CObject* const targetObject = ObjectCast<CObject>(scanTarget->Cobject(), CObject::CLASS_OBJECT);
    if (targetObject != nullptr)
    {
        archID = targetObject->GetArchetype()->GetID();
    }
    const EquipDescList cargoList(cargo);
    OpenNNScanner(&cargoList, archID);
}

// Once per second. Without full the labels, arrows and rank stay as they are.
// Retail: 0x004e22b0
void CHUDTarget::UpdateButtons(bool full)
{
    m_LabelRefreshTimer = (float)(GetClientFrameTimeCapped() + m_LabelRefreshTimer);
    if (m_LabelRefreshTimer <= LABEL_REFRESH_SECONDS)
    {
        return;
    }
    m_LabelRefreshTimer = m_LabelRefreshTimer - LABEL_REFRESH_SECONDS;

    if (m_Expanded && WatchedObject(m_ViewObject) != nullptr && full)
    {
        if (WatchedObject(CHUDItem::m_Target) != nullptr && WatchedObject(m_ViewObject) != nullptr &&
            m_ShipName != nullptr && m_SubtargetName != nullptr)
        {
            const ColorRGBA8 colour =
                HUDReputationColor(WatchedObject(CHUDItem::m_Target), WatchedObject(m_ViewObject));
            m_ShipName->SetColourOverride(colour, true);
            m_SubtargetName->SetColourOverride(colour, true);
        }
        UpdateLabels();
    }

    const CObject* const viewCObject = CObjectOfObjRW(WatchedObject(m_ViewObject));
    const CShip* const viewShip = ObjectCast<CShip>(viewCObject, CObject::CLASS_SHIP);
    const bool loot = viewCObject != nullptr && IsObjectClass(viewCObject, CObject::CLASS_LOOT);
    if (full)
    {
        const bool subTargets = WatchedObject(m_ViewObject) != nullptr && m_SubTargetCount > 0;
        const bool showArrows = subTargets && m_Expanded;
        if (m_PreviousButton != nullptr)
        {
            m_PreviousButton->SetVisible(showArrows);
        }
        if (m_NextButton != nullptr)
        {
            m_NextButton->SetVisible(showArrows);
        }
        UpdateRankLine(viewShip);
    }

    if (m_ScanButton != nullptr)
    {
        UpdateScanButton(viewShip);
    }

    if (m_TractorButton != nullptr)
    {
        m_TractorButton->SetVisible(loot);
    }

    if (m_CommButton != nullptr)
    {
        const bool playerShip = viewShip != nullptr && viewShip->IsPlayer();
        m_CommButton->SetVisible(viewShip != nullptr && !playerShip);
        m_RequestGroupButton->SetVisible(playerShip);
    }
    UpdateTradeButton();
}

// Shown for ships while the panel is open.
void CHUDTarget::UpdateRankLine(const CShip* viewShip)
{
    if (viewShip == nullptr)
    {
        m_RankText->HideAndDeactivate();
        return;
    }
    if (!m_Expanded || CButtonMover::IsActive())
    {
        return;
    }
    m_RankText->ShowAndActivate();
    m_Rank = (float)WatchedObject(m_ViewObject)->GetToughness();
    if (m_Rank < 0.0f || m_Rank > RANK_MAX)
    {
        m_Rank = m_ShownRank;
    }
    if (m_Rank != m_ShownRank)
    {
        m_ShownRank = m_Rank;
        const std::wstring line =
            GetIDsText(IDS_TARGET_LEVEL) + L" " + std::to_wstring((int)m_Rank);
        m_RankText->SetText(line.c_str());
    }
}

// Lit while the scanner window is open. Out of range the window closes.
void CHUDTarget::UpdateScanButton(const CShip* viewShip)
{
    const bool canScan = viewShip != nullptr && IsInCargoScanRange(WatchedObject(m_ViewObject));
    m_ScanButton->SetVisible(canScan);
    CWin3D* const scannerWindow = Win3DFindByName("NN_Scanner");
    m_ScannerOpen = scannerWindow != nullptr;
    m_ScanButton->SetLit(m_ScannerOpen);
    if (scannerWindow != nullptr && !canScan)
    {
        scannerWindow->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }
}

// A request or trade ends when the other ship is gone or out of range.
// Retail: 0x004e27e0
void CHUDTarget::UpdateTradeButton()
{
    const CShip* const viewShip = HUDShipOfObjRw(WatchedObject(m_ViewObject));
    float distance = SCAN_DEFAULT_DISTANCE;
    const IObjRW* const player = GetPlayerObjRW();
    bool withdraw = true;
    if (viewShip != nullptr && player != nullptr)
    {
        distance = PositionDistance(WatchedObject(m_ViewObject)->GetPosition(),
                                    player->GetPosition());
        withdraw = distance > s_TradeRange;
    }
    if (withdraw && (s_TradeRequested || NNTradeIsOpen()))
    {
        WithdrawTrade();
    }

    if (m_TradeButton == nullptr)
        return;

    bool enable = false;
    if (!NNTradeIsOpen() && distance <= s_TradeRange && viewShip != nullptr &&
        viewShip->GetOwnerPlayer() != NO_CLIENT_ID && viewShip->GetOwnerPlayer() != GetPlayerConnectionID())
    {
        enable = true;
    }
    m_TradeButton->SetVisible(enable);
}

// Retail: 0x004e3bd0
IObjRW* CHUDTarget::SyncPlayerTarget()
{
    IObjRW* const playerRw = WatchedObject(CHUDItem::m_Target);
    if (playerRw == nullptr)
    {
        return nullptr;
    }
    CShip* const ship = HUDShipOfObjRw(playerRw);
    if (ship == nullptr)
        return nullptr;
    ship->VerifyTarget();
    const IObjRW* const view = WatchedObject(m_ViewObject);
    if (view != nullptr)
    {
        const CClientGameobj* const gameobj = ClientObjDB_FindObject(view->GetID(), ANY_GAMEOBJ_KIND);
        if (gameobj == nullptr || IsGameobjDead(gameobj))
        {
            ClearTargetOf(WatchedObject(CHUDItem::m_Target));
        }
    }
    return ship->GetTarget();
}

// Retail: 0x004e4ba0
void CHUDTarget::SelectNextSubTarget()
{
    StepSubTarget(1);
}

// Retail: 0x004e4cc0
void CHUDTarget::SelectPreviousSubTarget()
{
    StepSubTarget(-1);
}

// In the order of the subtarget ids, from one end to the other. When their number has changed, it
// starts at the first, so that the next one is the second and the previous one the last.
void CHUDTarget::StepSubTarget(int step)
{
    const int count = RebuildSubTargets(&m_SubTargets);
    if (m_SubTargetCount != count)
    {
        m_SubTargetCount = count;
        m_SubTargetCursor = 0;
    }
    if (count <= 0 || WatchedObject(m_ViewObject) == nullptr)
        return;

    m_SubTargetCursor += step;
    if (m_SubTargetCursor >= count)
        m_SubTargetCursor = 0;
    else if (m_SubTargetCursor < 0)
        m_SubTargetCursor = count - 1;

    const unsigned short subID = std::next(m_SubTargets.begin(), m_SubTargetCursor)->first;
    if (subID != SUBOBJ_ID_NONE)
        SpaceSendSetTarget(WatchedObject(m_ViewObject)->GetID(), subID);
}

// Collision groups and equipment with a name, by subtarget id.
// Retail: 0x004e4dd0
int CHUDTarget::RebuildSubTargets(std::map<unsigned short, long>* map)
{
    map->clear();
    CEqObj* const eqObj =
        ObjectCast<CEqObj>(CObjectOfObjRW(WatchedObject(m_ViewObject)), CObject::CLASS_EQ_OBJ);
    if (eqObj != nullptr)
    {
        ArchGrpTraverser groupWalk;
        while (const ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk))
        {
            (*map)[group->GetID()] = group->GetRootIndex();
        }

        EquipTraverser equipWalk(ATTACHED_NO_SHIELD_MASK);
        while (CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk))
        {
            const CAttachedEquip* const attached = static_cast<CAttachedEquip*>(equip);
            if (attached->IsConnected() && equip->EquipArch()->IDsName != 0)
            {
                (*map)[equip->GetID()] = attached->GetRootIndex();
            }
        }
    }
    return (int)map->size();
}

// Empty without a subtarget.
// Retail: 0x004e49c0
std::wstring CHUDTarget::GetSubTargetName() const
{
    if (m_SubTargetFlash.SubID == SUBOBJ_ID_NONE)
        return std::wstring();
    const CEqObj* const eqObj =
        ObjectCast<CEqObj>(CObjectOfObjRW(WatchedObject(m_ViewObject)), CObject::CLASS_EQ_OBJ);
    if (eqObj == nullptr)
        return std::wstring();

    const ArchGroup* const group = eqObj->GetArchGroups().FindByID(m_SubTargetFlash.SubID);
    if (group != nullptr)
        return GetIDsText(HUDCollisionGroupTypeIDs(group->GetCollisionGroupType()));

    const CAttachedEquip* const attached =
        CAttachedEquip::Cast(eqObj->GetEquipManager().FindByID(m_SubTargetFlash.SubID));
    if (attached == nullptr || !attached->IsConnected())
        return std::wstring();
    return GetIDsText((unsigned)attached->EquipArch()->IDsName);
}

// Returns the next hardpoint in pixels of the view, also when its position is not found.
// Retail: 0x004e4f70
void CHUDTarget::NextHardpointScreenPos(Vector* outScreen)
{
    if (m_HardpointCursor >= m_HardpointCount)
    {
        m_HardpointCursor = 0;
    }
    const int index = m_HardpointCursor;
    m_HardpointCursor = index + 1;
    if (m_HardpointCursor >= m_HardpointCount)
    {
        m_HardpointCursor = 0;
    }
    const char* const name = m_HardpointNames[(size_t)index].c_str();

    const IObjRW* const view = WatchedObject(m_ViewObject);
    long instance = INVALID_INSTANCE_INDEX;
    HardpointInfo info;
    if (!FindHardpointOS(view->GetIndex(), name, instance, info))
    {
        return;
    }
    if (instance == INVALID_INSTANCE_INDEX)
    {
        return;
    }
    const Transform* const xform = DALib::g_Engine->GetInstanceTransform(instance);
    Vector local = info.Position;
    const Vector world = TransformPoint(*xform, local);

    ICamera* const camera = AsCamera(&m_ViewCamera);
    const Vector worldPoint = {world.x, world.y, world.z};
    if (!camera->ProjectVec(outScreen, &worldPoint))
    {
        outScreen->x = m_ViewCamera.ScreenCenterX;
        outScreen->y = m_ViewCamera.ScreenCenterY;
        return;
    }
    const int* const viewport = camera->GetViewport();
    outScreen->x = outScreen->x - (float)viewport[0];
    outScreen->y = outScreen->y - (float)viewport[1];
}

// Retail: 0x004e50d0
void CHUDTarget::DrawScanSweep()
{
    // A red cross moves from hardpoint to hardpoint while the scanner window is open, and leaves
    // a trail.
    if (!m_ScannerOpen || m_HardpointCount == 0)
    {
        m_SweepRestart = true;
        return;
    }
    if (m_SweepRestart)
    {
        m_SweepRestart = false;
        NextHardpointScreenPos(&m_SweepFrom);
        NextHardpointScreenPos(&m_SweepTo);
        m_SweepTime = 0.0f;
        m_SweepTrailCount = 0;
    }

    m_SweepTime = (float)(GetClientFrameTimeCapped() + m_SweepTime);
    while (m_SweepTime >= SWEEP_STEP)
    {
        m_SweepTime = m_SweepTime - SWEEP_STEP;
        m_SweepFrom = m_SweepTo;
        NextHardpointScreenPos(&m_SweepTo);
    }
    const float t = m_SweepTime * SWEEP_RATE;
    const float deltaX = m_SweepTo.x - m_SweepFrom.x;
    const float deltaY = m_SweepTo.y - m_SweepFrom.y;
    const float pointX = deltaX * t + m_SweepFrom.x;
    const float pointY = deltaY * t + m_SweepFrom.y;
    const float x = (float)floor((double)pointX + SWEEP_ROUND);
    const float y = (float)floor((double)pointY + SWEEP_ROUND);

    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DSetOrtho2DForCamera(&m_ViewCamera);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    const ColorRGBA8 red = {0xff, 0, 0, SWEEP_ALPHA};
    Win3DColor4Ubv(red);
    Win3DBegin(WIN3D_LINES);

    const int* const viewport = m_ViewCamera.Viewport;
    const float height = (float)(viewport[3] - viewport[1] + 1);
    const float width = (float)(viewport[2] - viewport[0] + 1);
    Win3DVertex3f(x, 0.0f, 0.0f);
    Win3DVertex3f(x, height, 0.0f);
    Win3DVertex3f(0.0f, y, 0.0f);
    Win3DVertex3f(width, y, 0.0f);

    // The newest line of the trail is the brightest.
    const int step = SWEEP_ALPHA / (m_SweepTrailCount + 1);
    const float stepF = (float)step;
    float alpha = (float)SWEEP_ALPHA;
    for (int index = m_SweepTrailCount - 1; index >= 0; --index)
    {
        alpha = alpha - stepF;
        const ColorRGBA8 fade = {0xff, 0, 0, (unsigned char)(int)alpha};
        Win3DColor4Ubv(fade);
        if (index >= SWEEP_TRAIL_CAPACITY)
            continue;

        Win3DVertex3f(m_SweepTrail[index].x, 0.0f, 0.0f);
        Win3DVertex3f(m_SweepTrail[index].x, height, 0.0f);
        Win3DVertex3f(0.0f, m_SweepTrail[index].y, 0.0f);
        Win3DVertex3f(width, m_SweepTrail[index].y, 0.0f);
    }
    Win3DEnd();

    if (m_SweepTrailCount < SWEEP_TRAIL_CAPACITY)
    {
        m_SweepTrail[m_SweepTrailCount].x = x;
        m_SweepTrail[m_SweepTrailCount].y = y;
        m_SweepTrail[m_SweepTrailCount].z = 0.0f;
        ++m_SweepTrailCount;
        return;
    }
    memmove(&m_SweepTrail[0], &m_SweepTrail[1], (SWEEP_TRAIL_CAPACITY - 1) * sizeof(Vector));
    m_SweepTrail[SWEEP_TRAIL_CAPACITY - 1].x = x;
    m_SweepTrail[SWEEP_TRAIL_CAPACITY - 1].y = y;
    m_SweepTrail[SWEEP_TRAIL_CAPACITY - 1].z = 0.0f;
}
