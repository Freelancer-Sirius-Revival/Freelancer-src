// CTypeSelect and CTextMsgButton: the main-menu button column and its caption buttons. Declared
// in TypeSelect.h.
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

#include "Common/ErrorHandler.h"
#include "Common/DecompExtended.h"
#include "Resources/StringIDs.h"

#include <mmsystem.h>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    // Set once the multiplayer notice has been accepted.
    unsigned char s_MultiplayerNoticeAccepted = 0;

    // Whether MULTIPLAYER asks for the online-play notice first ([MainMenu]
    // show_online_notice).
    bool s_ShowOnlineNotice = false;

    // The server list MULTIPLAYER opens ([MainMenu] multiplayer_server_list): the choice of the
    // LAN / INTERNET prompt (0 LAN, 1 internet), or SERVER_LIST_ASK for the prompt.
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

    // The source file and the WARNING format every ErrorHandler::LogLastError call of Intro.cpp
    // passes.
    char s_IntroLastErrorFormat[] = "%s(%d) : WARNING:LastError:%s";

    // A flag that is always 1: the m_IsNetworkAlive call is always skipped.
    unsigned char const SKIP_NETWORK_ALIVE_PROBE = 1;

    // DLLVERSIONINFO as the DllGetVersion probe fills it (cbSize = 0x14).
    struct DllVersionInfo
    {
        DWORD Size;
        DWORD Major;
        DWORD Minor;
        DWORD Build;
        DWORD PlatformID;
    };
    typedef HRESULT(CALLBACK* DllGetVersionFn)(DllVersionInfo* info);

    // How far left of the centre the column rests; SLIDE_X is its x.
    float const COLUMN_REST_DISTANCE = 0.455000013f;
    float const SLIDE_X = -COLUMN_REST_DISTANCE;
    float const COLUMN_TOP_Y = 0.172499999f;
    float const COLUMN_STEP_Y = 0.0822000017f;
    float const COLUMN_Z = -1.0f;

    // The column's slide: m_AnimTime runs from CTypeSelect::SLIDE_IN_START up to SLIDE_IN_END
    // at SLIDE_SPEED per second (frame time capped at SLIDE_IN_MAX_FRAME_SECONDS), and on a
    // command from SLIDE_OUT_START down to SLIDE_OUT_HIDDEN.
    constexpr double SLIDE_SPEED = 1.5;
    constexpr double SLIDE_IN_MAX_FRAME_SECONDS = 0.5;
    constexpr double SLIDE_IN_END = 1.0;
    constexpr double SLIDE_OUT_START = 0.35;
    constexpr double SLIDE_OUT_HIDDEN = -0.9;
    // The slide times between which each frame plays the swish sound.
    constexpr double SLIDE_IN_SWISH_FROM = -0.8;
    constexpr double SLIDE_IN_SWISH_TO = -0.1;
    constexpr double SLIDE_OUT_SWISH_FROM = 0.0;
    constexpr double SLIDE_OUT_SWISH_TO = -0.4;
    // The hidden frames after the slide-out before the command becomes NextState.
    constexpr int HIDDEN_FRAMES_BEFORE_COMMAND = 2;

    // The column's Multiplayer button, enabled while a multiplayer client exists.
    constexpr unsigned MULTIPLAYER_BUTTON = 2;

    // The shdocvw.dll major version from which sensapi.dll has IsNetworkAlive.
    constexpr DWORD MIN_SHDOCVW_MAJOR_VERSION = 5;

    CTypeSelect s_TypeSelect;
} // namespace

// Button index's slide position for the current m_AnimTime, used by both the slide-in and the
// slide-out.
void CTypeSelect::PlaceColumnButton(unsigned index)
{
    int const count = 6 - (int)index;
    double const offset = (double)count * 0.1;
    double const slideX = offset + m_AnimTime - (double)COLUMN_REST_DISTANCE;
    Vector position;
    position.y = (float)((double)COLUMN_TOP_Y -
                                     (double)index *
                                         (double)COLUMN_STEP_Y);
    position.z = COLUMN_Z;
    Vector staticOffset = {0.0f, 0.0f, 0.0f};
    // At or left of SLIDE_X (or unordered) the button follows the slide and the mesh is pushed
    // by offset + m_AnimTime; right of it the button rests at SLIDE_X and the mesh at its origin.
    if (slideX > (double)SLIDE_X)
    {
        position.x = SLIDE_X;
    }
    else
    {
        position.x = (float)slideX;
        staticOffset.x = (float)(offset + m_AnimTime);
    }
    m_Buttons[index].SetPosition(&position);
    m_Statics[index]->SetPosition(&staticOffset);
}

// ---------------------------------------------------------------------------------------
// CTextMsgButton
// ---------------------------------------------------------------------------------------

// Retail: 0x00566380
CTextMsgButton::CTextMsgButton()
    : m_Command(0)
{
    m_Enabled = 1;
}

// Retail: 0x0059cda0
CTextMsgButton::~CTextMsgButton()
{
}

// Retail: 0x005664e0
void CTextMsgButton::MouseEnter(Vector const* /*Ray*/)
{
    if (m_Enabled != 0)
        PlayUIRolloverSound();
}

// Send the command on left-button press and return the parent's response.
// Retail: 0x005664a0
bool CTextMsgButton::MouseEvent(Win3DMouseEvent const* event)
{
    if (event->Action != WIN3D_MOUSE_PRESS)
        return false;
    if (m_Enabled == 0)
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
    m_Enabled = 1;
    Create(newParent, nullptr); // result not checked
    m_Width = boxWidth;
    m_Height = boxHeight;
    SetText(caption);
    SetFont("ButtonText", 1.0f);
}

// ---------------------------------------------------------------------------------------
// CTypeSelect
// ---------------------------------------------------------------------------------------

// Retail: 0x005662a0
CTypeSelect::CTypeSelect()
    : NextState(MENU_STATE_NONE)
    , m_Version(nullptr)
    , m_SensApi(nullptr)
    , m_IsNetworkAlive(nullptr)
    , m_PollIntervalMs(0)
    , m_LastPollMs(0)
    , m_AnimTime(0.0)
    , m_PendingCommand(MENU_STATE_NONE)
    , m_Animating(0)
    , m_Phase(0)
{
    for (unsigned index = 0; index < BUTTON_COUNT; ++index)
        m_Statics[index] = nullptr;
}

// Retail: 0x005661b0
CTypeSelect::~CTypeSelect()
{
    if (m_SensApi != nullptr)
    {
        if (!FreeLibrary(m_SensApi))
            ErrorHandler::LogLastError(__FILE__, __LINE__, SEVERITY_LEVEL_WARNING,
                                         s_IntroLastErrorFormat, GetLastError());
        m_SensApi = nullptr;
    }
    m_IsNetworkAlive = nullptr;
}

// Only the presence of the multiplayer client matters while the network probe is skipped.
unsigned char CTypeSelect::ProbeMultiplayerAvailable()
{
    // CDPClient::GetClient on g_LoginMgr's CDPClient base.
    if (g_LoginMgr.GetClient() == nullptr)
        return 0;
    if (SKIP_NETWORK_ALIVE_PROBE != 0 || m_IsNetworkAlive == nullptr)
        return 1;
    DWORD flags = 0;
    return m_IsNetworkAlive(&flags) != 0 ? 1 : 0;
}

// Register the column and start polling for multiplayer availability once per second.
// Retail: 0x005668f0
bool CTypeSelect::Create(CWin3D* newParent, void* /*Data*/)
{
    m_AnimTime = 1.0;
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    if (m_SensApi == nullptr)
    {
        // DllGetVersion of shdocvw.dll.
        DWORD major;
        DWORD minor;
        bool haveVersion = false;
        if (!IsBadWritePtr(&major, sizeof(major)) && !IsBadWritePtr(&minor, sizeof(minor)))
        {
            major = 0;
            minor = 0;
            HMODULE const shDocVw = LoadLibraryA("shdocvw.dll");
            if (shDocVw != nullptr)
            {
                HRESULT result;
                DllGetVersionFn const getVersion = reinterpret_cast<DllGetVersionFn>(
                    GetProcAddress(shDocVw, "DllGetVersion"));
                if (getVersion != nullptr)
                {
                    DllVersionInfo info;
                    info.Size = sizeof(DllVersionInfo);
                    info.Major = 0;
                    info.Minor = 0;
                    info.Build = 0;
                    info.PlatformID = 0;
                    result = getVersion(&info);
                    if (result >= 0)
                    {
                        major = info.Major;
                        minor = info.Minor;
                    }
                }
                else
                {
                    result = E_FAIL;
                }
                FreeLibrary(shDocVw);
                // Only E_FAIL itself skips the version test.
                haveVersion = result != E_FAIL;
            }
        }
        else
        {
            // The locals are always writable, so this branch is never taken.
            major = 0;
            haveVersion = true;
        }
        (void)minor;

        // MIN_SHDOCVW_MAJOR_VERSION or later -> sensapi.dll!IsNetworkAlive.
        if (haveVersion && major >= MIN_SHDOCVW_MAJOR_VERSION)
        {
            m_SensApi = LoadLibraryA("sensapi.dll");
            if (m_SensApi != nullptr)
            {
                m_IsNetworkAlive = reinterpret_cast<IsNetworkAliveFn>(
                    GetProcAddress(m_SensApi, "IsNetworkAlive"));
                if (m_IsNetworkAlive == nullptr)
                {
                    if (!FreeLibrary(m_SensApi))
                        ErrorHandler::LogLastError(__FILE__, __LINE__, SEVERITY_LEVEL_WARNING,
                                                     s_IntroLastErrorFormat, GetLastError());
                    m_IsNetworkAlive = nullptr;
                    m_SensApi = nullptr;
                }
            }
            else
            {
                m_IsNetworkAlive = nullptr;
                m_SensApi = nullptr;
            }
        }
        else
        {
            m_IsNetworkAlive = nullptr;
            m_SensApi = nullptr;
        }
    }

    m_Buttons[MULTIPLAYER_BUTTON].SetEnabled(ProbeMultiplayerAvailable());
    m_PollIntervalMs = 1000;
    m_LastPollMs = timeGetTime();
    return true;
}

// Destroy the children but delete only the allocated static controls and version label.
// Retail: 0x00566ab0
void CTypeSelect::Destroy()
{
    UnregisterAllEvents();
    if (m_SensApi != nullptr)
    {
        if (!FreeLibrary(m_SensApi))
            ErrorHandler::LogLastError(__FILE__, __LINE__, SEVERITY_LEVEL_WARNING,
                                         s_IntroLastErrorFormat, GetLastError());
        m_SensApi = nullptr;
    }
    m_IsNetworkAlive = nullptr;
    HideAndDeactivate();

    // Every child is destroyed; StaticControls are also deleted. The class name (<= 31 chars) is
    // copied before Destroy and compared afterwards (14 bytes, terminator included).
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

// Poll multiplayer availability even when idle. Publish the command on the second hidden frame.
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

    // Above SLIDE_IN_END (or unordered) only a running slide-out continues; otherwise a running
    // slide-out continues and an idle column slides in.
    bool const slideIn = (m_AnimTime <= SLIDE_IN_END) && m_Animating == 0;
    if (!(m_AnimTime <= SLIDE_IN_END) && m_Animating == 0)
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

    // Slide-out skips the cap of the frame time used on entry.
    m_AnimTime = m_AnimTime - GetClientFrameTimeCapped() * SLIDE_SPEED;
    for (unsigned index = 0; index < BUTTON_COUNT; ++index)
        PlaceColumnButton(index);

    if (m_AnimTime < SLIDE_OUT_SWISH_FROM && m_AnimTime > SLIDE_OUT_SWISH_TO)
        PlayUISoundSlot(UI_SOUND_MOTION_SWISH);

    // At or below SLIDE_OUT_HIDDEN the column is hidden; on the second such frame the
    // pending command becomes the next state.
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
        m_Animating = 0;
    }
}

// Retail: 0x00566500
void CTypeSelect::Draw()
{
    DrawChildren();
}

// Resolve multiplayer prompts before starting the slide. Exit opens its dialog immediately.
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
        // Start the slide-out unless one is running.
        if (m_Animating != 0)
            return false;
        m_PendingCommand = (int)command;
        m_Phase = 0;
        m_Animating = 1;
        m_AnimTime = SLIDE_OUT_START;
        return true;

    case MENU_STATE_MULTIPLAYER:
    {
        // Multiplayer. Until it has been accepted once, the online-play notice
        // (IDS_MP_ESRB_NOTICE);
        // declined -> true, nothing started, the latch left clear.
        if (s_ShowOnlineNotice && s_MultiplayerNoticeAccepted == 0)
        {
            if (!CNNPrompt::RunYesNo(IDS_MP_ESRB_NOTICE, TEXT_STYLE_PAGE_PROMPT, false, 0, 0))
                return true;
        }

        // LAN / INTERNET choice; each caption is trimmed only when its load succeeds.
        s_MultiplayerNoticeAccepted = 1;
        RenderDisplayList lanCaption;
        RenderDisplayList internetCaption;
        RenderDisplayList question;
        if (LoadIDsIntoRdl(IDS_LAN, lanCaption))
            RdlRemoveLastParagraph(lanCaption);
        if (LoadIDsIntoRdl(IDS_INTERNET, internetCaption))
            RdlRemoveLastParagraph(internetCaption);
        if (LoadIDsIntoRdl(IDS_MP_GAME_TYPE_PROMPT, question))
            RdlRemoveLastParagraph(question);

        // Without the prompt the choice is [MainMenu] multiplayer_server_list.
        int choice = -1;
        if (s_ServerList != SERVER_LIST_ASK)
            choice = s_ServerList;
        else if (!CNNPrompt::RunChoice(&question, TEXT_STYLE_PAGE_PROMPT, &lanCaption,
                                       &internetCaption, &choice, false))
            return true;

        g_EnumerateLanHosts = 1;
        g_InternetServerList = 0;
        if (choice == SERVER_LIST_INTERNET)
            g_InternetServerList = 1;
        g_LoginMgr.ResetServerLists();

        // The slide-out of MENU_STATE_LOAD_GAME.
        if (m_Animating != 0)
            return false;
        m_PendingCommand = (int)command;
        m_Phase = 0;
        m_Animating = 1;
        m_AnimTime = SLIDE_OUT_START;
        return true;
    }

    case MENU_STATE_EXIT:
        // NN_Exit.
        RequestClientQuitDialog();
        return true;

    case MENU_STATE_FLASHER:
        NextState = (int)command;
        return true;

    default:
        return false;
    }
}

// Retail: 0x00566fc0
bool CTypeSelect::OnEvent(unsigned msgID)
{
    // USER_CANCEL raises NN_Exit.
    if (msgID != USER_CANCEL)
        return false;
    RequestClientQuitDialog();
    return true;
}

CTypeSelect& GetTypeSelect()
{
    return s_TypeSelect;
}
