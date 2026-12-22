// CTypeSelect and CTextMsgButton.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp.

#include "TypeSelect.h"

#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "MenuNavState.h"
#include "NeuroNet/Dialogs/NNPrompt.h"
#include "NeuroNet/Chat/ChatInit.h"

#include "Common/DecompExtended.h"
#include "Resources/StringIDs.h"

#include <mmsystem.h>
#include <string.h>

namespace
{
    bool s_MultiplayerNoticeAccepted = false;

    // [MainMenu] show_online_notice.
    bool s_ShowOnlineNotice = false;

    // [MainMenu] multiplayer_server_list.
    const int SERVER_LIST_ASK = -1;
    const int SERVER_LIST_LAN = 0;
    const int SERVER_LIST_INTERNET = 1;
    int s_ServerList = SERVER_LIST_ASK;

    const DecompExtended::EnumName SERVER_LIST_NAMES[] = {
        {"ask", SERVER_LIST_ASK},
        {"lan", SERVER_LIST_LAN},
        {"internet", SERVER_LIST_INTERNET},
    };

    const DecompExtended::Key TYPE_SELECT_KEYS[] = {
        DecompExtended::Bool("MainMenu", "show_online_notice", &s_ShowOnlineNotice, false,
                           DecompExtended::SIDE_CLIENT,
                           "MULTIPLAYER in the main menu shows the online-play notice until "
                           "it has been accepted once per run; false goes on without it."),
        DecompExtended::Enum("MainMenu", "multiplayer_server_list", &s_ServerList, SERVER_LIST_ASK,
                           SERVER_LIST_NAMES, DecompExtended::SIDE_CLIENT,
                           "Server list MULTIPLAYER opens: ask (the LAN or INTERNET prompt), lan "
                           "or internet (without the prompt)."),
    };

    DecompExtended::Registration s_TypeSelectKeysRegistration(TYPE_SELECT_KEYS);

    float const COLUMN_REST_DISTANCE = 0.455000013f;
    float const SLIDE_X = -COLUMN_REST_DISTANCE;
    float const COLUMN_TOP_Y = 0.172499999f;
    float const COLUMN_STEP_Y = 0.0822000017f;
    float const COLUMN_Z = -1.0f;

    // m_AnimTime goes from SLIDE_IN_START to SLIDE_IN_END while the buttons move in, and from
    // SLIDE_OUT_START to SLIDE_OUT_HIDDEN while they move out.
    constexpr double SLIDE_SPEED = 1.5;
    constexpr double SLIDE_IN_MAX_FRAME_SECONDS = 0.5;
    constexpr double SLIDE_IN_END = 1.0;
    constexpr double SLIDE_OUT_START = 0.35;
    constexpr double SLIDE_OUT_HIDDEN = -0.9;
    // The sound plays between these times.
    constexpr double SLIDE_IN_SWISH_FROM = -0.8;
    constexpr double SLIDE_IN_SWISH_TO = -0.1;
    constexpr double SLIDE_OUT_SWISH_FROM = 0.0;
    constexpr double SLIDE_OUT_SWISH_TO = -0.4;
    constexpr int HIDDEN_FRAMES_BEFORE_COMMAND = 2;

    constexpr unsigned MULTIPLAYER_BUTTON = 2;

    CTypeSelect s_TypeSelect;
} // namespace

// Each button arrives 0.1 later than the one above it.
void CTypeSelect::PlaceColumnButton(unsigned index)
{
    float const slide = (6 - (int)index) * 0.1f + m_AnimTime;
    bool const resting = slide - COLUMN_REST_DISTANCE > SLIDE_X;
    Vector const position = {resting ? SLIDE_X : slide - COLUMN_REST_DISTANCE,
                             COLUMN_TOP_Y - index * COLUMN_STEP_Y, COLUMN_Z};
    Vector const staticOffset = {resting ? 0.0f : slide, 0.0f, 0.0f};
    m_Buttons[index].SetPosition(&position);
    m_Statics[index]->SetPosition(&staticOffset);
}

// Retail: 0x00566380
CTextMsgButton::CTextMsgButton()
    : m_Command(0)
{
    m_Enabled = true;
}

// Retail: 0x0059cda0
CTextMsgButton::~CTextMsgButton()
{
}

// Retail: 0x005664e0
void CTextMsgButton::MouseEnter(Vector const* /*Ray*/)
{
    if (m_Enabled)
        PlayUIRolloverSound();
}

// Retail: 0x005664a0
bool CTextMsgButton::MouseEvent(Win3DMouseEvent const* event)
{
    if (event->Action != WIN3D_MOUSE_PRESS)
        return false;
    if (!m_Enabled)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    if (m_Parent == nullptr)
        return false;
    return m_Parent->ProcessMessage(WIN_MSG_COMMAND, (unsigned)m_Command, 0);
}

// Retail: 0x005753d0
void CTextMsgButton::Init(CWin3D* newParent, wchar_t const* caption, float boxWidth,
                         float boxHeight, int newCommand)
{
    m_Command = newCommand;
    m_Enabled = true;
    Create(newParent, nullptr);
    m_Width = boxWidth;
    m_Height = boxHeight;
    SetText(caption);
    SetFont("ButtonText", 1.0f);
}

// Retail: 0x005662a0
CTypeSelect::CTypeSelect()
    : NextState(MENU_STATE_NONE)
    , m_Version(nullptr)
    , m_PollIntervalMs(0)
    , m_LastPollMs(0)
    , m_AnimTime(0.0)
    , m_PendingCommand(MENU_STATE_NONE)
    , m_Animating(false)
    , m_Phase(0)
{
    for (unsigned index = 0; index < BUTTON_COUNT; ++index)
        m_Statics[index] = nullptr;
}

// Retail: 0x005661b0
CTypeSelect::~CTypeSelect()
{
}

bool CTypeSelect::ProbeMultiplayerAvailable()
{
    return g_LoginMgr.GetClient() != nullptr;
}

// Retail: 0x005668f0
bool CTypeSelect::Create(CWin3D* newParent, void* /*Data*/)
{
    m_AnimTime = 1.0;
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    m_Buttons[MULTIPLAYER_BUTTON].SetEnabled(ProbeMultiplayerAvailable());
    m_PollIntervalMs = 1000;
    m_LastPollMs = timeGetTime();
    return true;
}

// Deletes the children that MenuNavState created. The buttons are members.
// Retail: 0x00566ab0
void CTypeSelect::Destroy()
{
    UnregisterAllEvents();
    HideAndDeactivate();

    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        char classCopy[32];
        classCopy[0] = '\0';
        if (child->ClassName != nullptr)
        {
            size_t length = strlen(child->ClassName);
            if (length >= sizeof(classCopy))
                length = sizeof(classCopy) - 1;
            memcpy(classCopy, child->ClassName, length);
            classCopy[length] = '\0';
        }
        child->Destroy();
        if (memcmp(classCopy, "StaticControl", sizeof("StaticControl")) == 0)
            delete child;
        child = next;
    }

    delete m_Version;
    m_Version = nullptr;
    CWin3D::Unregister(this);
}

// Also checks once per second whether multiplayer is available.
// Retail: 0x00566510
void CTypeSelect::Update()
{
    CWin3D::Update();

    unsigned const now = timeGetTime();
    if (now - m_LastPollMs > m_PollIntervalMs)
    {
        m_Buttons[MULTIPLAYER_BUTTON].SetEnabled(ProbeMultiplayerAvailable());
        m_LastPollMs = now;
    }

    bool const slideIn = (m_AnimTime <= SLIDE_IN_END) && !m_Animating;
    if (!(m_AnimTime <= SLIDE_IN_END) && !m_Animating)
        return;

    if (slideIn)
    {
        double dt = GetClientFrameTimeCapped();
        if (dt > SLIDE_IN_MAX_FRAME_SECONDS)
            dt = SLIDE_IN_MAX_FRAME_SECONDS;
        m_AnimTime = dt * SLIDE_SPEED + m_AnimTime;
        for (unsigned index = 0; index < BUTTON_COUNT; ++index)
            PlaceColumnButton(index);

        if (!(m_AnimTime > SLIDE_IN_SWISH_FROM))
            return;
        if (m_AnimTime < SLIDE_IN_SWISH_TO)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
        return;
    }

    m_AnimTime = m_AnimTime - GetClientFrameTimeCapped() * SLIDE_SPEED;
    for (unsigned index = 0; index < BUTTON_COUNT; ++index)
        PlaceColumnButton(index);

    if (m_AnimTime < SLIDE_OUT_SWISH_FROM && m_AnimTime > SLIDE_OUT_SWISH_TO)
        PlayUISoundSlot(UI_SOUND_MOTION_SWISH);

    if (!(m_AnimTime <= SLIDE_OUT_HIDDEN))
        return;
    ++m_Phase;
    for (unsigned index = 0; index < BUTTON_COUNT; ++index)
    {
        m_Buttons[index].HideAndDeactivate();
        m_Statics[index]->HideAndDeactivate();
    }
    if (m_Phase >= HIDDEN_FRAMES_BEFORE_COMMAND)
    {
        NextState = m_PendingCommand;
        m_Animating = false;
    }
}

// Retail: 0x00566500
void CTypeSelect::Draw()
{
    DrawChildren();
}

// Retail: 0x00566bd0
bool CTypeSelect::ProcessMessage(unsigned msg, unsigned command, unsigned /*param3*/)
{
    if (msg != WIN_MSG_COMMAND)
        return false;
    PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);

    switch (command)
    {
    case MENU_STATE_LOAD_GAME:
    case MENU_STATE_OPTIONS:
    case MENU_STATE_NEW_GAME:
        if (m_Animating)
            return false;
        m_PendingCommand = (MenuState)command;
        m_Phase = 0;
        m_Animating = true;
        m_AnimTime = SLIDE_OUT_START;
        return true;

    case MENU_STATE_MULTIPLAYER:
    {
        if (s_ShowOnlineNotice && !s_MultiplayerNoticeAccepted)
        {
            if (!CNNPrompt::RunYesNo(IDS_MP_ESRB_NOTICE, TEXT_STYLE_PAGE_PROMPT, false, 0, 0))
                return true;
        }

        s_MultiplayerNoticeAccepted = true;
        RenderDisplayList lanCaption;
        RenderDisplayList internetCaption;
        RenderDisplayList question;
        if (LoadIDsIntoRdl(IDS_LAN, lanCaption))
            RdlRemoveLastParagraph(lanCaption);
        if (LoadIDsIntoRdl(IDS_INTERNET, internetCaption))
            RdlRemoveLastParagraph(internetCaption);
        if (LoadIDsIntoRdl(IDS_MP_GAME_TYPE_PROMPT, question))
            RdlRemoveLastParagraph(question);

        int choice = -1;
        if (s_ServerList != SERVER_LIST_ASK)
            choice = s_ServerList;
        else if (!CNNPrompt::RunChoice(&question, TEXT_STYLE_PAGE_PROMPT, &lanCaption,
                                       &internetCaption, &choice, false))
            return true;

        g_EnumerateLanHosts = true;
        g_InternetServerList = false;
        if (choice == SERVER_LIST_INTERNET)
            g_InternetServerList = true;
        g_LoginMgr.ResetServerLists();

        if (m_Animating)
            return false;
        m_PendingCommand = (MenuState)command;
        m_Phase = 0;
        m_Animating = true;
        m_AnimTime = SLIDE_OUT_START;
        return true;
    }

    case MENU_STATE_EXIT:
        RequestClientQuitDialog();
        return true;

    case MENU_STATE_FLASHER:
        NextState = (MenuState)command;
        return true;

    default:
        return false;
    }
}

// Retail: 0x00566fc0
bool CTypeSelect::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL)
        return false;
    RequestClientQuitDialog();
    return true;
}

CTypeSelect& GetTypeSelect()
{
    return s_TypeSelect;
}
