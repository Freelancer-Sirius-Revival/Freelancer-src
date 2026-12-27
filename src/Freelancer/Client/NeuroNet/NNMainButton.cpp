// The NeuroNet bar: its icons, their animation and the panels that they open.
//
// Retail: freelancer.exe, Client\nn\NN_MainButton.cpp, class NN_MainButton.

#include "NNMainButton.h"

#include "Common/Graphics/MeshHolder.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUDTarget.h"
#include "GameFlow/LocationController.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "GameFlow/NavBar.h"
#include "NNMessaging.h"
#include "NNModal.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "Common/Csys.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <string.h>
#include <windows.h>

bool g_NNKeepPanelOpen = false;

namespace
{
    CWinfactory<CNNMainButton> s_NNMainButtonFactory("NN_MainButton");

    // [Interface] neuronet_bar_animation_time: the seconds of each slide and each scaling.
    float s_BarAnimationSeconds = 0.3f;

    // The smallest scale of the background in the info card layout.
    constexpr float INFO_CARD_PANEL_SCALE = 0.05f;

    const DecompExtended::Key MAIN_BUTTON_KEYS[] = {
        DecompExtended::Float("Interface", "neuronet_bar_animation_time", &s_BarAnimationSeconds,
                            0.3f, DecompExtended::SIDE_CLIENT, "s",
                            "Time the NeuroNet button bar in space takes to slide and scale its "
                            "buttons in and out.")
            .Range(0.001, 60.0),
    };

    DecompExtended::Registration s_MainButtonKeysRegistration(MAIN_BUTTON_KEYS);

    struct NNPanel
    {
        unsigned Command;               // also the id of the panel
        char const* WindowName;
        char const* ButtonName;
        char const* RootName;
        char const* IconMesh;
        float IconX;
        int ToolTipIDs;
        char const* BackgroundMesh;
        Vector BackgroundPosition;
        float BackgroundScale;          // when the background starts to grow
        Vector OpenTarget;              // where the icon slides to
        Vector Origin;                  // of the open panel; SetPanelOrigin can replace it
        bool MultiplayerOnly;
    };

    constexpr char CHARACTER_BACKGROUND_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";

    // By NNPanelIndex.
    NNPanel const PANELS[NN_PANEL_COUNT] = {
        {USER_NAV_MAP, "NeuroNetNavMap", "NNNavmapButton", "NNNavmapButtonRoot",
         "interface\\NeuroNet\\icons\\NN_Map.3db", 0.45600003f, IDS_TIP_NAV_MAP_MISSION_LOG,
         "Interface\\NeuroNet\\NavMap\\NewNavMap\\navmap_background.cmp", {0.0f, 0.07f, -1.47f}, 0.08f,
         {0.0f, 0.06f, -1.25f}, {-0.62f, 0.3f, -1.25f}, false},
        {USER_INVENTORY, "NN_Inventory", "NNInventoryButton", "NNInventoryButtonRoot",
         "interface\\NeuroNet\\icons\\NN_Inventory.3db", 0.504f, IDS_TIP_INVENTORY,
         CHARACTER_BACKGROUND_MESH, {0.0f, 0.076f, -1.288f}, 0.05f,
         {0.0f, 0.07f, -1.25f}, {0.0f, 0.076f, -1.288f}, false},
        {USER_STORY_STAR, "NeuroNetStoryStar", "NNMissionLogButton", "NNMissionLogButtonRoot",
         "interface\\NeuroNet\\icons\\NN_storystar.3db", 0.40800002f, IDS_TIP_NEURAL_NET_LOG,
         CHARACTER_BACKGROUND_MESH, {0.0f, 0.076f, -1.288f}, 0.05f,
         {0.0f, 0.07f, -1.25f}, {0.0f, 0.076f, -1.288f}, false},
        {USER_PLAYER_STATS, "NN_PlayerInfo", "NNPlayerInfoButton", "NNPlayerInfoButtonRoot",
         "interface\\NeuroNet\\icons\\NN_PlayerStatus.3db", 0.55200005f, IDS_TIP_NN_PLAYER_STATUS,
         CHARACTER_BACKGROUND_MESH, {0.0f, 0.076f, -1.288f}, 0.05f,
         {0.0f, 0.08f, -1.25f}, {0.0f, 0.076f, -1.288f}, false},
        {USER_HELP, "NN_Help", "NNHelpButton", "NNHelpButtonRoot",
         "interface\\NeuroNet\\icons\\NN_info.3db", 0.6f, IDS_TIP_CURRENT_INFORMATION,
         CHARACTER_BACKGROUND_MESH, {0.0f, 0.076f, -1.288f}, 0.05f,
         {0.0f, 0.08f, -1.25f}, {0.0f, 0.076f, -1.288f}, false},
        {USER_CHAT_WINDOW, "ChatControl", "NNChatButton", "NNChatButtonRoot",
         "interface\\NeuroNet\\icons\\NN_Chat.3db", 0.36f, IDS_TIP_CHAT,
         "Interface\\NeuroNet\\Chat\\CHAT_background.cmp", {0.0f, 0.055f, -1.0f}, 0.08f,
         {0.0f, 0.055f, -1.0f}, {0.0f, 0.0f, -1.0f}, true},
        {USER_GROUP_WINDOW, "NN_GroupControl", "NNGroupButton", "NNGroupButtonRoot",
         "interface\\NeuroNet\\icons\\NN_request.3db", 0.31200004f, IDS_TIP_ATTENTION_REQUIRED,
         "Interface\\intro\\objects\\MULTI_attentionreq'd.cmp", {0.0f, 0.05f, -1.0f}, 0.08f,
         {0.0f, 0.05f, -1.0f}, {0.0f, 0.0f, -1.0f}, true},
    };

    // In the info card layout every icon slides to the same place.
    constexpr Vector INFO_CARD_OPEN_TARGET = {0.0f, -0.075f, -1.25f};

    // Unknown commands use the slot of the nav map.
    NNPanelIndex NNPanelSlot(int panelID)
    {
        for (int slot = 0; slot < NN_PANEL_COUNT; ++slot)
        {
            if (PANELS[slot].Command == (unsigned)panelID)
                return (NNPanelIndex)slot;
        }
        return NN_PANEL_NAV_MAP;
    }
} // namespace

// Retail: 0x0045b700
CNNMainButton::CNNMainButton()
{
    m_ClosingStart = {0.0f, 0.0f, 0.0f};
    m_OpenButton = nullptr;
    m_ClosingButton = nullptr;
    m_OpenPanelID = 0;
    m_ScaledBackground = nullptr;
    m_QueuedButton = nullptr;
    m_InfoCardLayout = false;
    m_InventoryAfterDealer = false;
    m_InventoryWithDealer = false;
    g_NNMainButton = this;
    m_ForceMissionLog = false;
}

// Retail: 0x0045b820
CNNMainButton::~CNNMainButton()
{
    if (g_NNMainButton == this)
    {
        g_NNMainButton = nullptr;
    }
}

// Each icon is a pair: the root stays in the bar and has the tooltip and the command; the other
// button is hidden until it slides out to open the panel.
void CNNMainButton::CreatePanelButtons(NNPanelIndex slot)
{
    NNPanel const& panel = PANELS[slot];
    Vector const position = {panel.IconX, 0.459f, -1.25f};
    Vector const halfExtents = {0.018f, 0.018f, 0.0f};

    CWinControl* const button =
        CreateButtonControl(BUTTON_FLAGS_NONE, panel.ButtonName, panel.IconMesh, nullptr,
                            "ui_select_item", nullptr, &position, nullptr, &halfExtents, NO_TOOL_TIP,
                            NO_TOOL_TIP, NO_COMMAND);
    m_Buttons[slot] = button;
    button->SetHomeOffset(position);
    button->HideAndDeactivate();

    CWinControl* const root =
        CreateButtonControl(BUTTON_FLAGS_NONE, panel.RootName, panel.IconMesh, nullptr,
                            "ui_select_item", nullptr, &position, nullptr, &halfExtents,
                            panel.ToolTipIDs, NO_TOOL_TIP, (int)panel.Command);
    m_Roots[slot] = root;
    root->SetSpin(true);
}

// Retail: 0x0045b8f0
bool CNNMainButton::Create(CWin3D* newParent, void* data)
{
    Vector const halfExtents = {0.0f, 0.0f, 0.0f};
    Vector const startYpr = {0.0f, 0.0f, 0.0f};
    if (SinglePlayer())
    {
        Vector const position = {0.403f, 0.366f,
                                 -1.0f};
        CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                            "NNBackground", "Interface\\HUD\\HUD_nnbox5.cmp",
                            &position, nullptr, &halfExtents, &startYpr);
    }
    else
    {
        Vector const position = {0.362f, 0.366f,
                                 -1.0f};
        CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                            "NNBackground", "Interface\\HUD\\HUD_nnbox7.cmp",
                            &position, nullptr, &halfExtents, &startYpr);
    }

    for (int slot = 0; slot < NN_PANEL_COUNT; ++slot)
    {
        m_Buttons[slot] = nullptr;
        m_Roots[slot] = nullptr;
        m_PanelOrigin[slot] = PANELS[slot].Origin;
        if (!PANELS[slot].MultiplayerOnly || !SinglePlayer())
            CreatePanelButtons((NNPanelIndex)slot);
    }

    unsigned const events[] = {USER_NAV_MAP, USER_INVENTORY, USER_STORY_STAR, USER_PLAYER_STATS, USER_HELP,
                                  USER_CHAT_WINDOW, USER_GROUP_WINDOW, USER_DISPLAY_LAST_OBJECTIVE,
                                  USER_INVENTORY_CLOSE};
    for (unsigned const event : events)
        RegisterEvent(event);

    return CWin3D::Create(newParent, data);
}

// Retail: 0x0045c8c0
void CNNMainButton::Update()
{
    // OnEvent refuses the mission log while g_NNScreenUp is set.
    if (!SinglePlayer() && m_ForceMissionLog && m_OpenButton == nullptr &&
        !IsClientServerTickPaused())
    {
        SetLetterboxTarget(0.0f, 3.0f);
        SetClientMouseCursorDrawFlag(true);
        MouseSetCursor("Arrow", false);
        g_NNScreenUp = false;
        OnEvent(USER_STORY_STAR);
        g_NNScreenUp = true;
    }

    CWin3D::Update();
    CButtonMover::Update();
    CButtonScaler::Update();

    StoryStarTick();

    NNVoiceTick((float)GetClientFrameTimeCapped());

    // The inventory opens again when the dealer window is gone.
    if (m_InventoryAfterDealer && !HUDIsMousePickBlocked() &&
        Win3DFindByName("NN_Dealer") == nullptr && !CButtonMover::IsActive() &&
        !CButtonScaler::IsActive())
    {
        m_InventoryAfterDealer = false;
        HUDPostCommand(USER_INVENTORY, false);
    }

    // The inventory opens beside the dealer window.
    if (m_InventoryWithDealer && !HUDIsMousePickBlocked() &&
        Win3DFindByName("NN_Dealer") != nullptr && !CButtonMover::IsActive() &&
        !CButtonScaler::IsActive())
    {
        m_InventoryWithDealer = false;
        HUDPostCommand(USER_INVENTORY, false);
    }
}

// Retail: 0x0045ca00
void CNNMainButton::Draw()
{
    // The open panel closes when the HUD stops picking, unless g_NNKeepPanelOpen is set.
    if (HUDIsMousePickBlocked() && !g_NNScreenUp)
    {
        if (m_OpenButton != nullptr && !CButtonMover::IsActive() && !g_NNKeepPanelOpen)
        {
            ClosePanel();
        }
        return;
    }

    if (IsLetterboxVisible() && !m_ForceMissionLog)
    {
        return;
    }
    if (g_NNScreenUp && m_OpenButton == nullptr)
    {
        return;
    }

    // A closing button is not drawn while the background shrinks. An open button that has arrived
    // draws only its children, the panel.
    CWin3D* child = GetChildHead();
    while (child != nullptr)
    {
        if (child == m_ClosingButton && CButtonScaler::IsActive())
        {
        }
        else if (child == m_OpenButton && !CButtonMover::IsActive())
        {
            Win3DDrawChildrenOf(child);
        }
        else if (child->HasFlag(WIN3D_VISIBLE))
        {
            child->Draw();
        }
        child = child->GetNextSibling();
    }

    NavMapPostPendingOpen();
}

// Retail: 0x0045d550
intptr_t CNNMainButton::OnControlNotify(WinControlNotify event, CWinControl* /*sender*/,
                                        uintptr_t /*value*/)
{
    if (event == WIN_NOTIFY_TOOL_TIP && (CButtonScaler::IsActive() || CButtonMover::IsActive()))
    {
        return 1;
    }
    return 0;
}

// Retail: 0x0045cae0
bool CNNMainButton::OnEvent(unsigned msgID)
{
    if (msgID == USER_STORY_STAR)
    {
        // Unlike the other panels, the mission log also opens while docked or without a ship.
        if (g_NNScreenUp || !GetClientMouseCursorDrawFlag() || IsClientServerTickPaused() ||
            IsClientLocationInTransition())
        {
            return false;
        }
    }
    else if (HUDIsMousePickBlocked())
    {
        return false;
    }

    switch (msgID)
    {
    case USER_DISPLAY_LAST_OBJECTIVE:
        StoryStarRequeueLastObjective();
        return true;

    case USER_STACKABLE_CANCEL:
        ClosePanel();
        return true;

    case USER_INVENTORY_CLOSE:
        if (m_OpenButton == m_Buttons[NN_PANEL_INVENTORY])
        {
            ClosePanel();
            return true;
        }
        m_InventoryAfterDealer = false;
        OpenPanel(m_Buttons[NN_PANEL_INVENTORY], USER_INVENTORY);
        return true;

    case USER_NAV_MAP:
    case USER_PLAYER_STATS:
    case USER_INVENTORY:
    case USER_STORY_STAR:
    case USER_CHAT_WINDOW:
    case USER_GROUP_WINDOW:
    case USER_HELP:
    {
        CWinControl* const button = m_Buttons[NNPanelSlot((int)msgID)];
        if (m_OpenButton == button)
        {
            // With the dealer window open, the inventory opens again after it.
            if (Win3DFindByName("NN_Dealer") != nullptr)
            {
                m_InventoryAfterDealer = true;
            }
            ClosePanel();
            return true;
        }

        m_InventoryAfterDealer = false;
        m_InventoryWithDealer = false;
        if (Win3DFindByName("NN_Dealer") != nullptr &&
            (CButtonMover::IsActive() || CButtonScaler::IsActive()))
        {
            m_InventoryWithDealer = true;
            return false;
        }

        OpenPanel(button, (int)msgID);
        return true;
    }

    default:
        return false;
    }
}

// Retail: 0x0045d5a0
void CNNMainButton::OnMoveFinished()
{
    if (CButtonScaler::IsActive())
    {
        OnScaleFinished();
    }

    if (m_ClosingButton != nullptr)
    {
        m_ClosingButton->HideAndDeactivate();
        m_ClosingButton = nullptr;
        UpdateRootHighlights();
    }

    if (m_OpenButton != nullptr)
    {
        float const scale =
            m_InfoCardLayout ? INFO_CARD_PANEL_SCALE : PANELS[NNPanelSlot(m_OpenPanelID)].BackgroundScale;
        MakeScaledBackground(scale);
        CButtonScaler::Start(s_BarAnimationSeconds);
        CButtonScaler::AddButton(m_ScaledBackground, scale, 1.0f);
        return;
    }

    FreeScaledBackground();

    if (m_QueuedButton != nullptr)
    {
        OpenPanel(m_QueuedButton, m_QueuedPanelID);
        m_QueuedButton = nullptr;
    }
}

// Retail: 0x0045d210
void CNNMainButton::OnScaleFinished()
{
    if (m_ClosingButton != nullptr)
    {
        FreeScaledBackground();
        if (!CButtonMover::IsActive())
        {
            CButtonMover::Start(s_BarAnimationSeconds);
        }
        Vector const zero = {0.0f, 0.0f, 0.0f};
        m_ClosingButton->SetPosition(&zero);
        CButtonMover::AddButton(m_ClosingButton, &m_ClosingStart, &m_ClosingButton->GetHomeOffset());
        m_ClosingButton->SetToolTipIDs(m_ClosingToolTipIDs);
        RemoveCancelHandler(0);
        return;
    }

    if (m_OpenButton == nullptr)
    {
        return;
    }

    // The background stays only for the inventory in the normal layout.
    if (m_OpenPanelID != USER_INVENTORY || m_InfoCardLayout)
        FreeScaledBackground();
    m_InfoCardLayout = false;

    // Another NeuroNet screen has opened during the animation.
    if (!m_ForceMissionLog && g_NNScreenUp)
    {
        m_OpenButton->HideAndDeactivate();
        m_OpenButton = nullptr;
        UpdateRootHighlights();
        return;
    }

    NNPanelIndex const slot = NNPanelSlot(m_OpenPanelID);
    char const* const name = PANELS[slot].WindowName;
    CWin3D* window = Win3DFindByName(name);
    if (window == nullptr)
    {
        window = WinFactoryCreate(name, name, m_OpenButton, nullptr);
    }
    else
    {
        CWin3D::Reparent(window, m_OpenButton);
    }
    m_SavedToolTipIDs = m_OpenButton->GetToolTipIDs();
    m_OpenButton->SetToolTipIDs(NO_TOOL_TIP);
    if (window == nullptr)
    {
        return;
    }

    m_OpenButton->SetPosition(&m_PanelOrigin[slot]);
    window->ProcessMessage(WIN_MSG_SHOW, 0, 0);
    window->ShowAndActivate();
    PlayOrRewindUISoundSlot(UI_SOUND_WINDOW_OPEN);
    PushCancelHandler(0);
    UpdateRootHighlights();
}

// Retail: 0x0045c7a0
void CNNMainButton::SetPanelOrigin(int panelID, Vector const* origin)
{
    m_PanelOrigin[NNPanelSlot(panelID)] = *origin;
}

// Retail: 0x0045c820
CWinControl* CNNMainButton::GetPanelButton(int panelID) const
{
    return m_Buttons[NNPanelSlot(panelID)];
}

// Ends a trade. While another panel is open, the new one waits until that has closed.
// Retail: 0x0045ccf0
void CNNMainButton::OpenPanel(CWinControl* button, int panelID)
{
    // A queued panel opens even while a NeuroNet screen is up.
    if (m_QueuedButton == nullptr && g_NNScreenUp)
    {
        return;
    }
    if (CButtonMover::IsActive() || CButtonScaler::IsActive())
    {
        return;
    }

    if (g_NNTrade != nullptr)
    {
        g_Server->TerminateTrade(GetPlayerConnectionID(), TRADE_END_CANCELLED);
        g_NNTrade->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }

    if (button == m_OpenButton)
    {
        return;
    }

    CNavBar::CloseBarService(true);

    if (m_OpenButton != nullptr)
    {
        m_QueuedPanelID = panelID;
        m_QueuedButton = button;
        ClosePanel();
        return;
    }

    PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);
    button->ShowAndActivate();
    CButtonMover::Start(s_BarAnimationSeconds);
    Vector const target =
        m_InfoCardLayout ? INFO_CARD_OPEN_TARGET : PANELS[NNPanelSlot(panelID)].OpenTarget;
    CButtonMover::AddButton(button, &button->GetHomeOffset(), &target);
    m_OpenButton = button;
    m_OpenPanelID = panelID;
    PushCancelHandler(0);
    UpdateRootHighlights();
}

// Retail: 0x0045cef0
void CNNMainButton::ResetPanel()
{
    if (m_OpenButton != nullptr)
    {
        m_OpenButton->HideAndDeactivate();
    }
    m_OpenButton = nullptr;
    FreeScaledBackground();
    CButtonMover::Finish();
}

// The panel is hidden first, so that only the background shrinks.
// Retail: 0x0045cf60
void CNNMainButton::ClosePanel()
{
    if (CButtonMover::IsActive() || CButtonScaler::IsActive() || m_OpenButton == nullptr)
    {
        return;
    }

    PlayOrRewindUISoundSlot(UI_SOUND_MOTION_SWISH);
    m_ClosingButton = m_OpenButton;
    m_ClosingToolTipIDs = m_SavedToolTipIDs;
    NNPanel const& panel = PANELS[NNPanelSlot(m_OpenPanelID)];
    m_ClosingStart = m_InfoCardLayout ? INFO_CARD_OPEN_TARGET : panel.OpenTarget;

    CWin3D* const window = Win3DFindByName(panel.WindowName);
    if (window != nullptr)
    {
        window->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }

    MakeScaledBackground(1.0f);
    CButtonScaler::Start(s_BarAnimationSeconds);
    float const scale = m_InfoCardLayout ? INFO_CARD_PANEL_SCALE : panel.BackgroundScale;
    CButtonScaler::AddButton(m_ScaledBackground, 1.0f, scale);

    m_OpenButton = nullptr;
    UpdateRootHighlights();
}

// Retail: 0x0045d770
void CNNMainButton::MakeScaledBackground(float scale)
{
    FreeScaledBackground();

    Vector const halfExtents = {0.0f, 0.0f, 0.0f};
    Vector const startYpr = {0.0f, 0.0f, 0.0f};
    if (m_InfoCardLayout)
    {
        Vector const position = {0.0f, -0.086f, -1.288f};
        m_ScaledBackground = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "ScaledBackground",
            "Interface\\NeuroNet\\Inventory\\INV_biginforcard_center.cmp", &position, nullptr,
            &halfExtents, &startYpr);
    }
    else
    {
        NNPanel const& panel = PANELS[NNPanelSlot(m_OpenPanelID)];
        m_ScaledBackground = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "ScaledBackground",
            panel.BackgroundMesh, &panel.BackgroundPosition, nullptr, &halfExtents, &startYpr);
    }

    const InstanceIndex instance = m_ScaledBackground->GetMeshHolder().EngineInstance;
    Transform xform;
    MatrixSetIdentity(xform.rotation);
    const Transform* const current = DALib::g_Engine->GetInstanceTransform(instance);
    xform.translation = current->translation;
    xform.rotation = ScaleMatrix(xform.rotation, scale);
    DALib::g_Engine->SetInstanceMatrix(instance, &xform);
    DALib::g_Engine->UpdateInstance(instance, 0, 0.0f);
}

// Retail: 0x0045da00
bool CNNMainButton::HasActivePanel() const
{
    return m_OpenButton != nullptr;
}

// Retail: 0x0045da10
void CNNMainButton::SetGroupButtonAlert(bool alert)
{
    m_Buttons[NN_PANEL_GROUP]->SetColourOverride(g_NNPaletteRed, alert);
    m_Roots[NN_PANEL_GROUP]->SetColourOverride(g_NNPaletteRed, alert);
}

// Retail: 0x0045da50
void CNNMainButton::SetGroupButtonMesh(GroupButtonMesh mode)
{
    char const* path = nullptr;
    switch (mode)
    {
    case GROUP_BUTTON_MESH_REQUEST:
        path = "interface\\NeuroNet\\icons\\NN_request.3db";
        break;
    case GROUP_BUTTON_MESH_TRADE_REQUEST:
        path = "interface\\NeuroNet\\icons\\NN_traderequest.3db";
        break;
    case GROUP_BUTTON_MESH_GROUP_REQUEST:
        path = "interface\\NeuroNet\\icons\\NN_grouprequest.3db";
        break;
    default:
        return;
    }

    // The new mesh keeps the transform of the old one.
    Transform saved;
    TransformSetIdentity(saved);

    CWinControl* const controls[2] = {m_Buttons[NN_PANEL_GROUP], m_Roots[NN_PANEL_GROUP]};
    for (CWinControl* const control : controls)
    {
        if (control->GetMeshHolder().EngineInstance != INVALID_INSTANCE_INDEX)
        {
            saved = *DALib::g_Engine->GetInstanceTransform(control->GetMeshHolder().EngineInstance);
        }
        control->SetMeshPath(path);
        control->GetMeshHolder().ReleaseWithAnim();
        control->GetMeshHolder().LoadFromPath(path, nullptr, false);
        const InstanceIndex instance = control->GetMeshHolder().EngineInstance;
        if (instance != INVALID_INSTANCE_INDEX)
        {
            DALib::g_Engine->SetInstanceMatrix(instance, &saved);
            DALib::g_Engine->UpdateInstance(instance, 0, 0.0f);
        }
    }
}

// Retail: 0x0045dc60
void CNNMainButton::FreeScaledBackground()
{
    if (m_ScaledBackground != nullptr)
    {
        CWin3D::DeleteTree(m_ScaledBackground);
        m_ScaledBackground = nullptr;
    }
}

// Retail: 0x0045dcb0
void CNNMainButton::SetInfoCardLayout()
{
    m_InfoCardLayout = true;
}

// Retail: 0x0045dcc0
void CNNMainButton::SetForceMissionLog(bool force)
{
    m_ForceMissionLog = force;
}

// Retail: 0x0045dcd0
bool CNNMainButton::GetForceMissionLog() const
{
    return m_ForceMissionLog;
}

void CNNMainButton::UpdateRootHighlights()
{
    for (int index = 0; index < NN_PANEL_COUNT; ++index)
    {
        CWinControl* const root = m_Roots[index];
        if (root == nullptr)
        {
            continue;
        }
        bool const lit = m_Buttons[index] == m_OpenButton || m_Buttons[index] == m_ClosingButton;
        root->SetLit(lit);
    }
}
