// The options window: its frame, its pages, the slides and the questions.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#include "NNPreferencesInternal.h"
#include "Decomp/MsvcrtCompat.h"

#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Interface/KeyMap.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NNModal.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Core/PerfOptions.h"
#include "Render/PixelFormat.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Decomp/TextBuffer.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"

#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Decomp/DecompStrings.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <windows.h>

namespace
{
    CWinfactory<CNNPreferences> s_NNPreferencesFactory("NN_Preferences");

    // The longest step of the opening slide, and of the closing slide and the page flip.
    constexpr double MAX_SLIDE_STEP_SECONDS = 0.2;
    constexpr double MAX_FLIP_STEP_SECONDS = 0.03;
    // The change of m_Anim in a second. Each button of the column starts SLIDE_BUTTON_STAGGER after
    // the one below it.
    constexpr double SLIDE_SPEED = 1.5;
    constexpr double SLIDE_BUTTON_STAGGER = 0.1;
    constexpr double FLIP_DEGREES_PER_SECOND = 360.0;
    // In pixels per second.
    constexpr double CREDITS_SCROLL_SPEED = 20.0;
    // The buttons of the main menu window from top to bottom.
    constexpr PrefPage PAGE_COLUMN[PREF_PAGE_BUTTON_COUNT] = {
        PREF_PAGE_INTERFACE, PREF_PAGE_KEY_MAP, PREF_PAGE_VIDEO,
        PREF_PAGE_AUDIO, PREF_PAGE_CREDITS, PREF_PAGE_CLOSE
    };

    // Empty paragraphs before the credits, which so start below the window.
    constexpr int CREDITS_LEAD_IN_PARAGRAPHS = 20;

    char const PERF_OPTIONS_FILE[] = "PerfOptions.ini";

    // [Credits] text_ids: the texts of the credits page.
    constexpr unsigned int MAX_CREDITS_TEXTS = 64;
    int s_CreditsTextIDs[MAX_CREDITS_TEXTS] = {0x6003f, 0x60040, 0x60041, 0x60042, 0x60043,
                                               0x60044, 0x60045, 0x60046, 0x60047, 0x60048};
    unsigned int s_CreditsTextCount = 10;

    const DecompExtended::Key CREDITS_KEYS[] = {
        DecompExtended::IntList("Credits", "text_ids", s_CreditsTextIDs, &s_CreditsTextCount,
                              "393279, 393280, 393281, 393282, 393283, 393284, 393285, 393286, "
                              "393287, 393288",
                              DecompExtended::SIDE_CLIENT, "string id",
                              "Texts of the credits page in the options menu, shown one after "
                              "another; up to 64.")
            .Range(0.0, 1048575.0),
    };

    DecompExtended::Registration s_CreditsKeysRegistration(CREDITS_KEYS);
} // namespace

// Retail: 0x004a9600
CNNPreferences::~CNNPreferences()
{
}

// Retail: 0x004ada30
bool CNNPreferences::ProcessMessage(unsigned, unsigned, unsigned)
{
    OutputDebugStringA("OnMessage\n");
    return false;
}

// Retail: 0x004abdb0
void CNNPreferences::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWin3D* child = m_ChildHead;
    for (; child != nullptr; child = child->GetNextSibling())
    {
        if (!child->HasFlag(WIN3D_VISIBLE))
            continue;
        if (child->AsWinControl() == m_SetKeyFrame)
            Win3DFlushBeforeOverlayDraw();
        child->Draw();
    }
}

// Places the column for the slide position m_Anim. A control stops at x 0.
void CNNPreferences::SlidePageColumn()
{
    for (int index = 0; index < PREF_PAGE_BUTTON_COUNT; ++index)
    {
        int const step = PREF_PAGE_BUTTON_COUNT - index;
        float const x = (float)std::min<double>(step * SLIDE_BUTTON_STAGGER + m_Anim, 0.0);
        PrefPage const page = PAGE_COLUMN[index];
        SetPosition3(m_PageButtons[page], x, 0.0f, 0.0f);
        SetPosition3(m_PageTexts[page], x, 0.0f, 0.0f);
    }
}

void CNNPreferences::SlideOpen(double dt)
{
    m_Anim += dt * SLIDE_SPEED;
    SlidePageColumn();
    if (m_Anim > 0.0)
    {
        // A page that the player chose during the slide stays.
        if (m_CurPage == PREF_PAGE_KEY_MAP)
        {
            StartPageChange(PREF_PAGE_INTERFACE);
            ShowCurrentPage();
            m_Flipping = false;
        }
        SetPosition3(m_BigBox, 0.0f, 0.0f, 0.0f);
        m_Anim = 1.0;
    }
    else
    {
        SetPosition3(m_BigBox, (float)(m_Anim * -1.2), 0.0f, 0.0f);
    }
    if (m_Anim > -0.8 && m_Anim < -0.1)
        PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
}

void CNNPreferences::SlideClosed(double dt)
{
    m_Anim -= dt * SLIDE_SPEED;
    SlidePageColumn();
    if (m_Anim + 0.6 > 0.0)
        PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    if (m_Anim >= -1.0)
    {
        SetPosition3(m_BigBox, (float)(m_Anim * -1.2), 0.0f, 0.0f);
        return;
    }

    for (PrefPage const page : PAGE_COLUMN)
    {
        m_PageButtons[page]->HideAndDeactivate();
        m_PageTexts[page]->HideAndDeactivate();
    }
    m_Closed = true;
    g_NNScreenUp = false;
}

// The page changes after half a turn of the box.
void CNNPreferences::TurnPage(double dt)
{
    m_FlipAngle += dt * FLIP_DEGREES_PER_SECOND;
    if (m_FlipAngle >= 180.0)
    {
        m_FlipAngle = 0.0;
        ShowCurrentPage();
        m_FlipHalf = !m_FlipHalf;
        m_Flipping = false;
    }
    double const angle = m_FlipHalf ? m_FlipAngle + 180.0 : m_FlipAngle;
    Vector const angles = {(float)angle, 0.0f, 0.0f};
    Matrix const rotation = RotateMatrix(angles);
    DALib::g_Engine->SetInstanceOrientation(m_BigBox->GetMeshHolder().EngineInstance, &rotation);
    DALib::g_Engine->UpdateInstance(m_BigBox->GetMeshHolder().EngineInstance, 0, 0.0f);
}

// The window slides and turns its pages only in the main menu.
// Retail: 0x004ab6e0
void CNNPreferences::Update()
{
    CWinControl::Update();
    double dt = std::min<double>(GetClientFrameTimeCapped(), MAX_SLIDE_STEP_SECONDS);

    if (!m_InGame && m_ClosingAnim)
    {
        dt = std::min<double>(dt, MAX_FLIP_STEP_SECONDS);
        SlideClosed(dt);
        if (m_Closed)
            return;
    }
    else if (!m_InGame && m_Anim < 1.0)
    {
        SlideOpen(dt);
    }

    if (m_Flipping && m_InGame)
    {
        ShowCurrentPage();
        m_Flipping = false;
    }
    else if (m_Flipping)
    {
        dt = std::min<double>(dt, MAX_FLIP_STEP_SECONDS);
        TurnPage(dt);
    }

    if (m_CurPage == PREF_PAGE_CREDITS && !m_Flipping)
    {
        m_CreditsScroll += dt * CREDITS_SCROLL_SPEED;
        m_CreditsText->SetScrollOrigin(0, (int)m_CreditsScroll);
    }

    FollowDisplayChange();
    if (m_VideoConfirm)
        CountDownVideoConfirmation(dt);
}

// Retail: 0x004abdf0
void CNNPreferences::SetRowsHidden(bool hide)
{
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        int const commandCount = (int)CurrentKeyGroup().size();
        for (int index = 0; index < PREF_KEY_ROWS; ++index)
        {
            KeyRowControls& controls = m_KeyRows[index];
            controls.SetButtonsShown(!hide);
            m_StaticRows[index]->SetShown(!hide);
            controls.Key->SetClickable(!hide);
            controls.AltKey->SetClickable(!hide);
            // A row past the last command still has the texts of another group.
            controls.SetTextsShown(!hide && index < commandCount);
        }
        if (!hide)
        {
            if (commandCount > PREF_KEY_ROWS)
                m_KeyScroll->ShowAndActivate();
            else
                m_KeyScroll->HideAndDeactivate();
            m_StaticRows[PREF_KEY_ROWS]->ShowAndActivate();
            return;
        }
        m_KeyScroll->HideAndDeactivate();
        m_StaticRows[PREF_KEY_ROWS]->HideAndDeactivate();
    }
    else if (CurrentOptions() != nullptr)
    {
        for (OptionRowControls& controls : m_OptionRows)
        {
            controls.Caption->SetClickable(!hide);
            if (!hide)
                continue;
            controls.Toggle->HideAndDeactivate();
            controls.Slider->HideAndDeactivate();
            controls.Button->HideAndDeactivate();
            controls.ButtonText->HideAndDeactivate();
        }
        if (!hide)
        {
            RefreshRows(REFRESH_ALL_ROWS);
            return;
        }
    }
    if (hide)
        m_CreditsText->HideAndDeactivate();
}

// The prompts for keys, unsaved settings and the video mode share this frame. The page takes no
// input while it is shown.
// Retail: 0x004abfb0
void CNNPreferences::ShowKeyDialog()
{
    m_DialogButtonText[0]->SetTextIDs(IDS_CONTINUE);
    m_DialogButtonText[1]->SetTextIDs(IDS_DIALOG_CANCEL);
    m_SetKeyFrame->ShowAndActivate();
    SetRowsHidden(true);
    m_OverwriteButton->ShowAndActivate();
    m_DialogCancelButton->ShowAndActivate();
    m_DialogButtonText[0]->ShowAndActivate();
    m_DialogButtonText[1]->ShowAndActivate();
    m_DialogText[0]->ShowAndActivate();
    if (m_VideoConfirm || m_KeyCapture)
    {
        m_DialogText[1]->ShowAndActivate();
        m_DialogText[2]->ShowAndActivate();
    }
}

void CNNPreferences::HideDialogControls()
{
    m_DialogText[0]->HideAndDeactivate();
    m_DialogText[1]->HideAndDeactivate();
    m_DialogText[2]->HideAndDeactivate();
    m_DialogButtonText[0]->HideAndDeactivate();
    m_DialogButtonText[1]->HideAndDeactivate();
    m_OverwriteButton->HideAndDeactivate();
    m_DialogCancelButton->HideAndDeactivate();
    m_SetKeyFrame->HideAndDeactivate();
}

void CNNPreferences::ClearDirty()
{
    m_Dirty = false;
    m_CancelText->SetTextColour(g_NNPaletteGrey);
    m_CancelButton->SetUseColour(true);
    m_CancelButton->Clickable = false;
}

void CNNPreferences::FinishPageConfirmation()
{
    ClearDirty();
    ShowConfirmDialog(false);
    LeaveCurrentPage();
    if (!m_Dirty)
        GotoRequestedPage();
}

void CNNPreferences::ShowControlTip(CWin3D const* source)
{
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        for (int index = 0; index < PREF_KEY_ROWS; ++index)
        {
            KeyRowControls const& controls = m_KeyRows[index];
            if (source == controls.Key || source == controls.AltKey)
                NNRolloverShowIDsAtGlobal(IDS_KEYMAP_HELP, 0.0f, 0.2f);
            else if (source == controls.Command)
                ShowRowTip(index);
        }
    }
    else if (m_CurPage == PREF_PAGE_INTERFACE && (source == m_VideoModeCycle || source == m_VideoModeText))
    {
        for (int index = 0; index < PREF_OPTION_ROWS; ++index)
        {
            if (m_InterfaceOptions[index].ID == IDS_RESOLUTION)
                ShowRowTip(index);
        }
    }
    else
    {
        for (int index = 0; index < PREF_OPTION_ROWS; ++index)
        {
            OptionRowControls const& controls = m_OptionRows[index];
            if (source == controls.Caption || source == controls.Toggle ||
                source == controls.ToggleText || source == controls.Slider ||
                source == controls.Value || source == controls.Button ||
                source == controls.ButtonText)
            {
                ShowRowTip(index);
            }
        }
    }
}

void CNNPreferences::HandlePageConfirmation(CWin3D const* source)
{
    if (source == m_OverwriteButton)
    {
        if (m_CurPage == PREF_PAGE_KEY_MAP)
        {
            char const* const userPath = EnsureUserKeyMapPath();
            GetKeyMapINIRelPath();
            SaveUserKeyMapINI(userPath);
        }
        else
        {
            if (m_VideoConfirm)
            {
                m_VideoConfirm = false;
                m_CurrentMode = m_SelectedMode;
                RefreshRows(IDS_RESOLUTION);
            }
            TakeSnapshot();
        }
        FinishPageConfirmation();
        SavePerfOptions(PERF_OPTIONS_FILE);
    }
    else if (source == m_DialogCancelButton)
    {
        CancelChanges();
    }
}

void CNNPreferences::RequestPage(PrefPage page)
{
    if (m_CurPage == page)
        return;

    m_ReqPage = page;
    LeaveCurrentPage();
    if (!m_Dirty)
        GotoRequestedPage();
}

// Tooltips also work during a page change and while a prompt is open.
// Retail: 0x004ac0a0
intptr_t CNNPreferences::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                         uintptr_t value)
{
    if (event == WIN_NOTIFY_TEXT_HOVER || event == WIN_NOTIFY_HOVER)
        ShowControlTip(sender);

    if (event == WIN_NOTIFY_TOOL_TIP && m_Anim < 0.0)
        return 1;
    if (m_Flipping)
        return 0;

    if (event == WIN_NOTIFY_CLICK)
    {
        OnClick(sender);
        return 0;
    }
    if (m_ConfirmMode || m_VideoConfirm || m_KeyCapture)
        return 0;

    if (event == WIN_NOTIFY_SCROLL_VALUE)
        HandleSliderChange(sender, (int)value);
    else if (event == WIN_NOTIFY_RELEASE && m_CurPage == PREF_PAGE_AUDIO)
        StopTestSound(sender);
    return 0;
}

void CNNPreferences::OnClick(CWin3D const* source)
{
    // An open question gets the click alone.
    if (m_ConfirmMode)
    {
        HandlePageConfirmation(source);
        return;
    }
    if (m_VideoConfirm)
    {
        HandleVideoConfirmation(source);
        return;
    }
    if (m_KeyCapture)
    {
        HandleKeyConfirmation(source);
        return;
    }

    switch (m_CurPage)
    {
    case PREF_PAGE_KEY_MAP:   HandleKeyMapClick(source); break;
    case PREF_PAGE_INTERFACE: HandleOptionClick(source, m_InterfaceOptions); break;
    case PREF_PAGE_VIDEO:     HandleOptionClick(source, m_VideoOptions); break;
    case PREF_PAGE_AUDIO:     HandleOptionClick(source, m_AudioOptions); break;
    case PREF_PAGE_CREDITS:
        if (source == m_DefaultsButton)
            m_CreditsScroll = 0.0;
        break;
    default:
        break;
    }

    for (int page = PREF_PAGE_KEY_MAP; page < PREF_PAGE_CLOSE; ++page)
    {
        if (source == m_PageButtons[page])
        {
            RequestPage((PrefPage)page);
            break;
        }
    }

    if (source == m_CloseButton || source == m_PageButtons[PREF_PAGE_CLOSE])
        RequestPage(PREF_PAGE_CLOSE);
}

// The page shows its controls when it has rotated into view, in the game in the next frame.
void CNNPreferences::StartPageChange(PrefPage page)
{
    if (m_CurPage == page)
        return;

    m_CurPage = page;
    m_Flipping = true;
    m_PageTexts[page]->SetTextColour(g_NNPaletteAmber);
}

void CNNPreferences::ShowCurrentPage()
{
    switch (m_CurPage)
    {
    case PREF_PAGE_KEY_MAP:   ShowKeyMapPage(); break;
    case PREF_PAGE_INTERFACE: ShowOptionPage(IDS_GENERAL_OPTIONS); break;
    case PREF_PAGE_VIDEO:     ShowOptionPage(IDS_PERFORMANCE_OPTIONS); break;
    case PREF_PAGE_AUDIO:     ShowOptionPage(IDS_AUDIO_OPTIONS); break;
    case PREF_PAGE_CREDITS:   ShowCreditsPage(); break;
    default:                  break;
    }
}

// Starts the credits. The Defaults button becomes Replay.
// Retail: 0x004ae9a0
void CNNPreferences::ShowCreditsPage()
{
    m_DefaultsText->SetTextIDs(IDS_REPLAY);
    m_CreditsScroll = 0.0;
    m_CreditsText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    m_Title->SetTextIDs(IDS_CREDITS);
    SetRowsHidden(false);
}

void CNNPreferences::LeaveCreditsPage()
{
    m_CreditsText->HideAndDeactivate();
    m_PageTexts[PREF_PAGE_CREDITS]->SetTextColour(g_NNPaletteCyan);
    m_DefaultsText->SetTextIDs(IDS_DEFAULT);
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_Title->HideAndDeactivate();
}

// A page with unsaved changes keeps its controls until the player answers the prompt.
void CNNPreferences::LeaveCurrentPage()
{
    switch (m_CurPage)
    {
    case PREF_PAGE_KEY_MAP: LeaveKeyMapPage(); break;
    case PREF_PAGE_INTERFACE:
    case PREF_PAGE_VIDEO:
    case PREF_PAGE_AUDIO: LeaveOptionPage(m_CurPage); break;
    case PREF_PAGE_CREDITS: LeaveCreditsPage(); break;
    default: break;
    }
}

// In the main menu, Escape skips the closing slide. In the game, both exits delete this object.
// Retail: 0x004aee30
void CNNPreferences::GotoRequestedPage()
{
    if (m_ReqPage != PREF_PAGE_CLOSE && m_ReqPage != PREF_PAGE_ESCAPE)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_WINDOW_OPEN);
        PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_EXPAND);
    }
    switch (m_ReqPage)
    {
    case PREF_PAGE_KEY_MAP:
    case PREF_PAGE_INTERFACE:
    case PREF_PAGE_VIDEO:
    case PREF_PAGE_AUDIO:
    case PREF_PAGE_CREDITS:
        StartPageChange(m_ReqPage);
        return;
    case PREF_PAGE_CLOSE:
        if (!m_InGame)
        {
            m_ClosingAnim = true;
            m_Anim = 0.0;
            int const slide[] = {PREF_PAGE_KEY_MAP, PREF_PAGE_INTERFACE, PREF_PAGE_VIDEO,
                                 PREF_PAGE_AUDIO, PREF_PAGE_CLOSE};
            for (int index = 0; index < (int)_countof(slide); ++index)
            {
                CNNButtonControl* const button = m_PageButtons[slide[index]];
                button->Clickable = false;
            }
            LeaveCurrentPage();
            SavePerfOptions(PERF_OPTIONS_FILE);
            return;
        }
        m_Closed = true;
        NNModalResumeGame(m_CursorDrawFlag);
        g_NNScreenUp = false;
        SavePerfOptions(PERF_OPTIONS_FILE);
        break;
    case PREF_PAGE_ESCAPE:
        m_Closed = true;
        g_NNScreenUp = false;
        if (!m_InGame)
            return;
        NNModalResumeGame(m_CursorDrawFlag);
        SavePerfOptions(PERF_OPTIONS_FILE);
        break;
    default:
        return;
    }
    CWin3D::DeleteTree(this);
}

// Applies a pending video mode first, so that the player can judge it.
// Retail: 0x004b2540
void CNNPreferences::ShowConfirmDialog(bool show)
{
    if (m_Creating)
        return;
    m_ConfirmMode = show;
    if (!show)
    {
        HideDialogControls();
        SetRowsHidden(false);
        return;
    }
    if (!IsSameMode(m_CurrentMode, m_SelectedMode))
    {
        if (TryApplyVideoMode(m_SelectedMode))
        {
            m_VideoConfirm = true;
            wchar_t text[0x40];
            GetIDsStringWWithRawFallback(IDS_REVERTING_IN, text, (int)_countof(text));
            m_DialogText[1]->SetText(text);
            m_CreditsText->HideAndDeactivate();
        }
        else
        {
            RefreshRows(IDS_RESOLUTION);
        }
    }
    wchar_t question[0x40];
    GetIDsStringWWithRawFallback(IDS_CONFIRM_KEEP_SETTINGS, question, (int)_countof(question));
    m_DialogText[0]->SetText(question);
    ShowKeyDialog();
    m_DialogButtonText[0]->SetTextIDs(IDS_YES);
    m_DialogButtonText[1]->SetTextIDs(IDS_NO);
}

// Retail: 0x004b2700
void CNNPreferences::CancelChanges()
{
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        char const* const userPath = EnsureUserKeyMapPath();
        char const* const defaultPath = GetKeyMapINIRelPath();
        if (!LoadUserKeyMapINI(userPath))
            LoadUserKeyMapINI(defaultPath);
        LoadKeyList(KEY_LIST_PATH);
        FillKeyRows((int)m_KeyScroll->GetValue());
    }
    else
    {
        if (m_VideoConfirm)
        {
            TryApplyVideoMode(m_CurrentMode);
            m_VideoConfirm = false;
            m_SelectedMode = m_CurrentMode;
            RefreshRows(IDS_RESOLUTION);
        }
        Revert(true);
    }
    FinishPageConfirmation();
}

namespace
{
    void ShowRowTipRecord(int infoIDs)
    {
        ToolTipHoverInfo record;
        record.Reset();
        record.IDs = infoIDs;
        record.IDsAlt = infoIDs;
        ModeOptionTexts const* const texts = FindModeOptionTexts(infoIDs);
        if (texts != nullptr)
            ToolTipHoverSetCaption(&record, DecompStrings::Get(texts->Tip));
        NNRolloverShowHoverAtGlobal(&record, 0.0f, 0.2f);
    }
} // namespace

// Retail: 0x004b2130
void CNNPreferences::ShowRowTip(int row)
{
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        int const first = (int)m_KeyScroll->GetValue();
        int const infoIDs = CurrentKeyGroup()[first + row].InfoIDs;
        if (infoIDs > 0)
            ShowRowTipRecord(infoIDs);
        return;
    }
    std::vector<PrefOption> const* const options = CurrentOptions();
    if (options == nullptr)
        return;
    PrefOption const& entry = (*options)[row];
    if (entry.InfoIDs <= 0 || m_KeyCapture || m_VideoConfirm)
        return;
    ShowRowTipRecord(entry.InfoIDs);
}

void CNNPreferences::CreatePageColumn()
{
    float columnX = -0.3f;
    float columnY = 0.205f;
    float step = 0.077f;
    if (!m_InGame)
    {
        columnX = -0.33f;
        columnY = 0.21f;
        step = 0.085f;
    }

    struct PageButton
    {
        PrefPage Page;
        char const* Button;
        char const* Caption;
        unsigned IDs;
        float Offset;
    };
    unsigned const closeIDs = m_InGame ? IDS_RETURN_TO_GAME : IDS_OPTIONS_MAIN_MENU;
    PageButton const pages[] = {
        {PREF_PAGE_INTERFACE, "interfaceButton", "InterfaceText", IDS_GENERAL, 0.0f},
        {PREF_PAGE_KEY_MAP, "keymapButton", "keymapText", IDS_CONTROLS, step},
        {PREF_PAGE_VIDEO, "VideoButton", "VideoText", IDS_PERFORMANCE, step * 2.0f},
        {PREF_PAGE_AUDIO, "AudioButton", "AudioText", IDS_AUDIO, step * 3.0f},
        {PREF_PAGE_CREDITS, "CreditsButton", "CreditsText", IDS_CREDITS, step * 4.0f},
        {PREF_PAGE_CLOSE, "MainMenuButton", "mainMenuText", closeIDs, step * 6.0f}
    };

    // The captions lie above the buttons in the control list, so all buttons are created first.
    char const BUTTON_MESH[] = "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";
    Vector const buttonExtents = {0.13f, 0.026f, 0.0f};
    Vector const keymapExtents = {0.13f, 0.025f, 0.0f};
    for (PageButton const& entry : pages)
    {
        if (entry.Page == PREF_PAGE_CREDITS && m_InGame)
            continue;
        Vector const position = {columnX, columnY - entry.Offset, 0.0f};
        Vector const* const extents = entry.Page == PREF_PAGE_KEY_MAP ? &keymapExtents : &buttonExtents;
        m_PageButtons[entry.Page] = CreateButtonControl(
            BUTTON_FLAGS_NONE, entry.Button, BUTTON_MESH, nullptr, "ui_select_item", nullptr,
            &position, nullptr, extents, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
    }

    float const textBase = columnY + 0.015f;
    for (PageButton const& entry : pages)
    {
        if (entry.Page == PREF_PAGE_CREDITS && m_InGame)
            continue;
        Vector const position = {columnX - 0.13f, textBase - entry.Offset, 0.0f};
        m_PageTexts[entry.Page] = CreateTextControl(
            entry.Caption, "ButtonText", &position, nullptr, 0.258f, 0.03f, entry.IDs,
            FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_PageTexts[entry.Page]->SetClickable(true);
    }
    m_PageTexts[PREF_PAGE_CLOSE]->SetTextColour(g_NNPaletteCyan);
}

void CNNPreferences::CreateConfirmationDialog()
{
    Vector const zero = {0.0f, 0.0f, 0.0f};
    {
        Vector const framePosition = {0.0f, 0.0f, -1.0f};
        m_SetKeyFrame = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "SetKeyFrame", "Interface\\NeuroNet\\Options\\alt-f4window.cmp", &framePosition,
            nullptr, &zero, &zero);
    }
    {
        float const dialogWidth = 0.27f;
        float const dialogHeight = 0.03f;
        Vector position = {-0.011f, 0.08f, 0.0f};
        m_DialogText[0] = CreateTextControl(
            "SetKeyFrameText1", "ConfirmText", &position, nullptr, dialogWidth, dialogHeight,
            IDS_PRESS_NEW_KEY_FOR, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        position.y = 0.04f;
        m_DialogText[1] = CreateTextControl("SetKeyFrameText2", "ConfirmText", &position, nullptr,
                                            dialogWidth, dialogHeight, NO_TEXT, FONT_ALIGN_CENTER,
                                            NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        position.y = -0.006f;
        m_DialogText[2] = CreateTextControl("SetKeyFrameText3", "ConfirmText", &position, nullptr,
                                            dialogWidth, dialogHeight, NO_TEXT, FONT_ALIGN_CENTER,
                                            NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    {
        Vector const dialogExtents = {0.1f, 0.021f, 0.0f};
        Vector const leftPosition = {-0.112f, -0.07f, 0.0f};
        Vector const rightPosition = {0.112f, -0.07f, 0.0f};
        m_OverwriteButton = CreateWireButtonControl(WIRE_FLAGS_NONE, "SetKeyOverwriteBtn",
                                                    "ui_select_item", &leftPosition, &dialogExtents,
                                                    NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
        m_DialogCancelButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "SetKeyCancelBtn", "ui_select_item", &rightPosition, &dialogExtents,
            NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
        m_DialogCancelButton->FlushLines = true;
        m_DialogButtonText[0] = CreateTextControl(
            "keymap_keyBtnText1", "ButtonText", &leftPosition, nullptr, 0.27f, 0.03f, IDS_CONTINUE,
            FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        m_DialogButtonText[1] = CreateTextControl(
            "keymap_keyBtnText2", "ButtonText", &rightPosition, nullptr, 0.27f, 0.03f,
            IDS_DIALOG_CANCEL, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    HideDialogControls();
}

void CNNPreferences::CreateFrame()
{
    Vector const zero = {0.0f, 0.0f, 0.0f};
    if (m_InGame)
    {
        Vector const planePosition = {0.0f, 0.0f, -1.0f};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "Options_BlackPlane", "Interface\\NeuroNet\\MISC_bigblackplane.3db", &planePosition,
            nullptr, &zero, &zero);
        Vector const boxPosition = {0.0f, -0.075f, -1.0f};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "OptionsBox", "Interface\\NeuroNet\\Inventory\\FRONT_options_box2.cmp", &boxPosition,
            nullptr, &zero, &zero);
    }
    else
    {
        Vector const boxPosition = {0.15f, -0.051f, -1.0f};
        m_BigBox = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "big box", "Interface\\NeuroNet\\Inventory\\FRONT_shortoptions_box2.cmp", &boxPosition,
            nullptr, &zero, &zero);
    }
}

void CNNPreferences::CreateTitle()
{
    Vector titlePosition = {-0.09f, 0.0f, 0.0f};
    if (m_InGame)
    {
        Vector const closePosition = {0.43f, 0.231f, 0.0f};
        Vector const closeExtents = {0.02f, 0.02f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "PreferencesCloseButton",
                                            "Interface\\NeuroNet\\Inventory\\X.3db", nullptr,
                                            "ui_select_item", nullptr, &closePosition, nullptr,
                                            &closeExtents, IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);
        titlePosition.y = 0.247f;
    }
    else
    {
        titlePosition.y = 0.279f;
    }

    m_Title = CreateTextControl("Screen Title", "PageHeader", &titlePosition, nullptr, 0.481f,
                                0.06f, IDS_OPTIONS, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                TEXT_ANCHOR_TOP_LEFT);
    m_Title->SetTextColour(g_NNPaletteCyan);
}

void CNNPreferences::CreateCreditsText()
{
    RenderDisplayList credits;
    Vector const creditsOffset = {-0.113f, 0.208f, -1.0f};
    m_CreditsText = CreateRichTextWin("CreditsMessageText", 0.5f, 0.44f, &creditsOffset,
                                      RICH_TEXT_NO_AUTO_SCROLLBAR);
    m_CreditsText->ClearContent();
    for (int index = 0; index < CREDITS_LEAD_IN_PARAGRAPHS; ++index)
    {
        CParagraphNode para;
        m_CreditsText->AppendNode(para);
    }
    for (unsigned int index = 0; index < s_CreditsTextCount; ++index)
        LoadIDsIntoRdl((unsigned)s_CreditsTextIDs[index], credits);
    m_CreditsText->AppendContent(credits);
}

// Retail: 0x004a9790
bool CNNPreferences::Create(CWin3D* newParent, void* data)
{
    m_Creating = true;
    BuildModeList();

    m_InGame = data == nullptr;
    g_NNScreenUp = true;
    if (m_InGame)
        m_CursorDrawFlag = NNModalPauseGame();

    CreateFrame();

    // A device with little video memory shows 16-bit colour, even in a 32-bit mode.
    m_CurrentMode = {0, 0, m_BigVram ? DisplayedMode().Bpp : 16};
    m_SelectedMode = m_CurrentMode;

    CreateTitle();
    CreatePageColumn();
    CreateOptionRows();
    CreateOptionButtons();
    CreateResolutionControl();
    ClearDirty();
    LeaveOptionPage(PREF_PAGE_AUDIO);
    LeaveOptionPage(PREF_PAGE_VIDEO);
    CreateKeyMapControls();
    CreateCreditsText();
    if (!m_InGame)
        LeaveCreditsPage();

    CreateConfirmationDialog();
    SetRowsHidden(false);
    SetRowsHidden(true);
    LeaveOptionPage(PREF_PAGE_INTERFACE);
    if (m_InGame)
        StartPageChange(PREF_PAGE_INTERFACE);

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    DrawLayer = NN_LAYER_PANEL;
    DrawSubLayer = 6;
    m_Creating = false;
    bool const ok = CWin3D::Create(newParent, data);
    if (!ok)
        m_Closed = true;
    return ok;
}
