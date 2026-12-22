// CPageAccountSelect: the multiplayer "enter your CD key" page. Declared in
// PageAccountSelect.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageAccountSelect.

#include "PageAccountSelect.h"

#include "Core/FrameTimer.h"
#include "Interface/UISounds.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/UIPage/UIRichTextWin.h"
#include "Interface/UIPage/UITextEdit.h"
#include "Interface/UIPage/UITextMsgButton.h"
#include "Common/Graphics/OpenGL.h"
#include "MenuNavState.h"
#include "NeuroNet/Chat/ChatInit.h"

#include "Common/PlayerAccount.h"
#include "Resources/StringIDs.h"
#include "Common/Fonts/IDsRdl.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <vector>

// Helpers local to this file.
namespace
{
    CPageAccountSelect s_PageAccountSelect;

    // The key field's allow list, handed to AddFilterChars with its terminator counted.
    wchar_t const ACCOUNT_ID_CHARS[] = L"0123456789-ABCDEF";

    // The characters of a text account key.
    constexpr int ACCOUNT_KEY_LENGTH = 40;

    // The slide of the buttons and the key box: m_SlideT runs from SLIDE_IN_START up past
    // SLIDE_IN_END at SLIDE_SPEED per second (frame time capped at SLIDE_IN_MAX_FRAME_SECONDS),
    // is parked at SLIDE_SETTLED once in place, and on leaving runs from 0 down to
    // SLIDE_OUT_HIDDEN.
    constexpr double SLIDE_IN_START = -1.5;
    constexpr double SLIDE_IN_END = 1.0;
    constexpr double SLIDE_SETTLED = 2.0;
    constexpr double SLIDE_SPEED = 1.5;
    constexpr double SLIDE_IN_MAX_FRAME_SECONDS = 0.5;
    constexpr double SLIDE_OUT_HIDDEN = -0.9;
    // The slide-in times between which each frame plays the swish sound.
    constexpr double SLIDE_IN_SWISH_FROM = -0.8;
    constexpr double SLIDE_IN_SWISH_TO = -0.1;
} // namespace

// Retail: 0x005726c0
CPageAccountSelect::CPageAccountSelect()
    : UIPage::CMasterWin(m_Desc.GetPageData())
    , Result(MENU_STATE_NONE)
    , m_SlideT(0.0)
    , m_Leaving(false)
    , m_LeaveDirection(ACCOUNT_SELECT_LEAVE_NONE)
    , m_BoxHome{0.0f, 0.0f, 0.0f}
    , m_AccountID(nullptr)
    , m_SelectServer(nullptr)
    , m_Back(nullptr)
    , m_Explain(nullptr)
    , m_AccountBox(nullptr)
{
    // The page data pointer is taken before the descriptor is built.
}

// Retail: 0x00573470
CPageAccountSelect::~CPageAccountSelect()
{
}

// Pre-fill the account ID when a key is available. The field stays hidden during entry.
// Retail: 0x005727f0
bool CPageAccountSelect::Create(CWin3D* newParent, void* /*Payload*/)
{
    // CMasterWin::Create with no payload.
    if (!UIPage::CMasterWin::Create(newParent, nullptr))
        return false;
    Result = MENU_STATE_NONE;

    m_AccountID = static_cast<CUITextEdit*>(FindWidget("AccountID"));
    m_SelectServer = static_cast<CUITextMsgButton*>(FindWidget("SelectServer"));
    m_Back = static_cast<CUITextMsgButton*>(FindWidget("Back"));
    m_Explain = static_cast<CUIRichTextWin*>(FindWidget("Explain"));
    m_AccountBox = FindWidget("AccountBoxShort");

    m_AccountID->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_ACCOUNT_ID_TO_USE;
    m_SelectServer->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_CREATE_NEW_ACCOUNT;
    m_Back->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_BACK_TO_MAIN_MENU;

    RegisterEvent(USER_CANCEL);

    LoadStyledIDs(m_ExplainText, TEXT_STYLE_BODY, IDS_MP_ACCOUNT_ID_HELP);

    // The key field: the hex-and-dash allow list shown upper case, '-' for anything refused.
    m_AccountID->SetFixedStyle(true);
    m_AccountID->SetIMEEnabled(false);
    {
        CStyleNode const style(TEXT_STYLE_BODY);
        RdlAppendClone(m_AccountID->GetFixedStyle(), style);
    }
    {
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
        RdlAppendClone(m_AccountID->GetPrefix(), justify);
    }
    {
        CTextNode const space(L" ", -1);
        RdlAppendClone(m_AccountID->GetPrefix(), space);
    }
    m_AccountID->SetMaxLength(ACCOUNT_KEY_LENGTH);
    m_AccountID->SetDrawFrame(true);
    m_AccountID->SetFrameColor(g_HUDChromeColorRGBA);
    m_AccountID->SetAlignMode(RICH_ALIGN_MIDDLE);
    m_AccountID->AddFilterChars(ACCOUNT_ID_CHARS, _countof(ACCOUNT_ID_CHARS));
    m_AccountID->SetReplacementChar(L'-');
    m_AccountID->SetCaseMode(RICH_CASE_UPPER);
    m_AccountID->SetFilterIsAllowList(true);

    // The explanation shows m_ExplainText by reference.
    m_Explain->ClearContent();
    {
        CRDLRefNode ref(m_ExplainText);
        m_Explain->AppendNode(ref);
    }
    m_Explain->SetAutoScrollbar(true);

    // A key of ACCOUNT_KEY_LENGTH characters fits with its terminator (the original's buffer
    // does not hold it).
    char textKey[ACCOUNT_KEY_LENGTH + 1];
    if (CPlayerAccount::GenerateTextKey(textKey))
    {
        size_t const count = strlen(textKey) + 1;
        std::vector<wchar_t> wide(count);
        mbstowcs(wide.data(), textKey, count);
        m_AccountID->SetText(wide.data(), nullptr);
    }
    m_AccountID->Activate();

    m_SlideT = SLIDE_IN_START;
    m_Leaving = false;
    m_LeaveDirection = ACCOUNT_SELECT_LEAVE_NONE;
    m_Back->SetSkipUpload(true);
    m_SelectServer->SetSkipUpload(true);
    m_AccountID->HideAndDeactivate();
    m_Explain->HideAndDeactivate();
    m_BoxHome = m_AccountBox->Placement.translation;
    return true;
}

// Retail: 0x005727b0
void CPageAccountSelect::Destroy()
{
    UnregisterEvent(USER_CANCEL);
    UIPage::CMasterWin::Destroy();
    m_AccountID = nullptr;
    m_SelectServer = nullptr;
    m_Back = nullptr;
    m_Explain = nullptr;
    m_AccountBox = nullptr;
}

// Reveal the edit field on arrival and publish the next state only after the exit slide.
// Retail: 0x00572cc0
void CPageAccountSelect::Update()
{
    // A NaN m_SlideT still runs the slide-in.
    if (!(m_SlideT > SLIDE_IN_END) && !m_Leaving)
    {
        double dt = GetClientFrameTimeCapped();
        if (dt > SLIDE_IN_MAX_FRAME_SECONDS)
            dt = SLIDE_IN_MAX_FRAME_SECONDS;
        m_SlideT = dt * SLIDE_SPEED + m_SlideT;

        if (m_SlideT < 0.0)
        {
            float const t = (float)m_SlideT;
            Vector backOffset = {t, 0.0f, 0.0f};
            Vector serverOffset = {(float)(-m_SlideT), 0.0f, 0.0f};
            Vector const lift = {0.0f, t, 0.0f};
            m_Back->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&backOffset), 0);
            m_SelectServer->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&serverOffset), 0);
            Vector boxPosition;
            Win3DVec3Add(&boxPosition, &m_BoxHome, &lift);
            m_AccountBox->SetPosition(&boxPosition);
        }
        else
        {
            Vector zeroOffset = {0.0f, 0.0f, 0.0f};
            m_Back->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_SelectServer->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_AccountBox->SetPosition(&m_BoxHome);
            m_Explain->ShowAndActivate();
            m_AccountID->ShowAndActivate();
            m_Back->SetSkipUpload(false);
            m_SelectServer->SetSkipUpload(false);
            m_AccountID->SetToolTipEnabled(true);
            m_SelectServer->SetToolTipEnabled(true);
            m_Back->SetToolTipEnabled(true);
            m_SlideT = SLIDE_SETTLED;
        }

        if (m_SlideT > SLIDE_IN_SWISH_FROM && m_SlideT < SLIDE_IN_SWISH_TO)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    }

    // Leaving skips the cap of the frame time used on entry.
    if (m_Leaving && m_LeaveDirection != ACCOUNT_SELECT_LEAVE_NONE)
    {
        m_SlideT = m_SlideT - GetClientFrameTimeCapped() * SLIDE_SPEED;
        float const t = (float)m_SlideT;
        Vector backOffset = {t, 0.0f, 0.0f};
        Vector serverOffset = {(float)(-m_SlideT), 0.0f, 0.0f};
        m_Back->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&backOffset), 0);
        m_SelectServer->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&serverOffset), 0);
        Vector boxPosition = {m_BoxHome.x, t + m_BoxHome.y, m_BoxHome.z};
        m_AccountBox->SetPosition(&boxPosition);

        if (m_SlideT <= SLIDE_OUT_HIDDEN)
        {
            m_Back->HideAndDeactivate();
            m_Explain->HideAndDeactivate();
            m_SelectServer->HideAndDeactivate();
            m_AccountID->HideAndDeactivate();
            m_AccountBox->HideAndDeactivate();
            if (m_LeaveDirection == ACCOUNT_SELECT_LEAVE_SERVER_SELECT)
                Result = MENU_STATE_SERVER_SELECT;
            else if (m_LeaveDirection == ACCOUNT_SELECT_LEAVE_BACK)
                Result = MENU_STATE_MAIN_MENU;
            m_Leaving = false;
        }
    }

    // Win3D's child walk.
    CWin3D::Update();
}

// Enter submits the key like Select Server, but only button commands play the click sound.
// Retail: 0x00573010
bool CPageAccountSelect::ProcessMessage(unsigned msg, unsigned command, unsigned /*param3*/)
{
    if (msg == WIN_MSG_COMMAND)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
        if (command == ACCOUNT_CMD_BACK)
        {
            BeginLeave(ACCOUNT_SELECT_LEAVE_BACK);
            return true;
        }
        if (command != ACCOUNT_CMD_SELECT_SERVER)
            return false;
        return SubmitTypedKey();
    }
    if (msg == WIN_MSG_ESCAPE)
    {
        BeginLeave(ACCOUNT_SELECT_LEAVE_BACK);
        return true;
    }
    if (msg == WIN_MSG_ENTER)
        return SubmitTypedKey();
    return false;
}

// Validate a lowercase copy. An invalid key consumes the command and leaves the page open.
bool CPageAccountSelect::SubmitTypedKey()
{
    wchar_t typed[ACCOUNT_KEY_LENGTH + 2];
    m_AccountID->GetText(typed, ACCOUNT_KEY_LENGTH + 1);
    for (wchar_t* ch = typed; *ch != 0; ++ch)
        *ch = (wchar_t)towlower(*ch);
    size_t const count = wcslen(typed) + 1;
    std::vector<char> narrow(count);
    wcstombs(narrow.data(), typed, count);
    if (!CPlayerAccount::SetTextKey(narrow.data()))
    {
        // The "invalid key" error, run modally; the page stays.
        CNNError::RunModal(IDS_ERR_ACCOUNT_ID_NOT_VALID, false, nullptr);
        m_LeaveDirection = ACCOUNT_SELECT_LEAVE_NONE;
        return true;
    }
    BeginLeave(ACCOUNT_SELECT_LEAVE_SERVER_SELECT);
    return true;
}

// Retail: 0x005733b0
bool CPageAccountSelect::OnEvent(unsigned msgID)
{
    // USER_CANCEL leaves back to the main menu; anything else goes to the base handler, which
    // returns false.
    if (msgID != USER_CANCEL)
        return UIPage::CMasterWin::OnEvent(msgID);
    BeginLeave(ACCOUNT_SELECT_LEAVE_BACK);
    return true;
}

// Retail: 0x00573370
void CPageAccountSelect::SetToolTipsEnabled(bool enabled)
{
    m_AccountID->SetToolTipEnabled(enabled);
    m_SelectServer->SetToolTipEnabled(enabled);
    m_Back->SetToolTipEnabled(enabled);
}

void CPageAccountSelect::BeginLeave(AccountSelectLeave direction)
{
    m_Leaving = true;
    m_SlideT = 0.0;
    m_Back->SetInteractive(false);
    m_SelectServer->SetInteractive(false);
    m_Back->SetSkipUpload(true);
    m_SelectServer->SetSkipUpload(true);
    m_AccountID->HideAndDeactivate();
    m_Explain->HideAndDeactivate();
    PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    SetToolTipsEnabled(false);
    m_LeaveDirection = direction;
}

CPageAccountSelect& GetPageAccountSelect()
{
    return s_PageAccountSelect;
}
