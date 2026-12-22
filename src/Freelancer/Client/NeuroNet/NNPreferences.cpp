// The options window: Create, the option pages and key map, drawing, mouse and key input and
// the saving of the key map and the performance options. See NNPreferences.h.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#include "NNPreferences.h"
// MsvcrtAtoi: an atoi that wraps mod 2^32 instead of saturating.
#include "Decomp/MsvcrtCompat.h"

#include "GameFlow/GF.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Interface/EventHandler.h"
#include "Interface/KeyMap.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NNModal.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Core/PerfOptions.h"
#include "Render/PixelFormat.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Core/Widescreen.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"

#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"
#include "EngBase/EngBase.h"
#include "SoundManager/SoundManager.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

CWinfactory<CNNPreferences> g_NNPreferencesFactory("NN_Preferences");

// Constants local to this file.
namespace
{
    // The slides and the page flip advance by the frame time, capped at these steps: the
    // opening slide at MAX_SLIDE_STEP_SECONDS, the closing slide and the flip at
    // MAX_FLIP_STEP_SECONDS.
    constexpr double MAX_SLIDE_STEP_SECONDS = 0.2;
    constexpr double MAX_FLIP_STEP_SECONDS = 0.03;
    // m_Anim advances by SLIDE_SPEED a second during the slides; each column button starts its
    // slide SLIDE_BUTTON_STAGGER later than the button below it.
    constexpr double SLIDE_SPEED = 1.5;
    constexpr double SLIDE_BUTTON_STAGGER = 0.1;

    // The resolution chosen for a device without hardware geometry, and the mode looked for
    // when the preset is not available.
    constexpr int FALLBACK_MODE_WIDTH = 800;
    constexpr int FALLBACK_MODE_HEIGHT = 600;
    // The device reports its video memory in bytes; the page works in megabytes. More than
    // SMALL_VIDEO_MEMORY_MB offers the 32-bit modes.
    constexpr int MEGABYTE_SHIFT = 20;
    constexpr unsigned long SMALL_VIDEO_MEMORY_MB = 16;
    // m_CycleIndex of a mode the resolution control does not list.
    constexpr int NOT_IN_CYCLE = -1;
    // FindVideoMode's bpp argument: the depth of the mode passed in.
    constexpr int OUT_MODE_BPP = -1;
    // The seconds a new video mode stays before it is reverted without an answer.
    constexpr double VIDEO_CONFIRM_SECONDS = 10.0;

    // A row argument of the option setters: no row of the page (seeding, defaults, the
    // preset), so no widget changes and no preview sound plays. Also ResolutionRow's answer
    // without a resolution row, and m_ConflictRow without a conflict.
    constexpr int NO_ROW = -1;
    // RefreshRows' id argument for every row of the page.
    constexpr int REFRESH_ALL_ROWS = -1;
    // UpdateDirty's arguments when no toggle has just changed.
    constexpr int NO_CHANGED_OPTION = -1;
    constexpr float NO_CHANGED_VALUE = -1.0f;
    // The value of a PrefOption field that its optlist.ini line does not give.
    constexpr int OPTION_FIELD_UNSET = -1;
    // A row's snapshot value when the row is a header.
    constexpr float SNAPSHOT_HEADER_ROW = -1.0f;
    // A slider shows its option as a percentage, 0 to SLIDER_PERCENT_MAX. The perf options
    // hold the fraction: the slider value times UNIT_PER_PERCENT.
    constexpr int SLIDER_PERCENT_MAX = 100;
    constexpr double PERCENT_PER_UNIT = 100.0;
    constexpr double UNIT_PER_PERCENT = 0.01;
    // ApplyPercent's argument for the preset value of default_graphics.
    constexpr int PERCENT_FROM_DEFAULT_GRAPHICS = -1;
    // A toggle is on above this value of its option.
    constexpr double TOGGLE_ON_THRESHOLD = 0.999;
    // The difficulty slider: levels 0 to MAX_DIFFICULTY_LEVEL, each worth
    // DIFFICULTY_SCALE_PER_LEVEL of the difficulty scale.
    constexpr unsigned MAX_DIFFICULTY_LEVEL = 3;
    constexpr double DIFFICULTY_SCALE_PER_LEVEL = 0.5;

    // The group of the key list's [Group] section before its group_num line.
    constexpr int NO_KEY_GROUP = -1;
    // A command id of the key list that stands for a blank row, and the ids of a row's texts
    // when the command has none.
    constexpr int NO_KEY_COMMAND = -1;
    constexpr int NO_KEY_ROW_IDS = -1;

    // The vertical distance between two option rows.
    constexpr float OPTION_ROW_PITCH = 0.035f;
    // The key map's button and separator rows: the y of row 1 and the distance between rows.
    constexpr double KEY_ROW_TOP_Y = 0.1745;
    constexpr double KEY_ROW_PITCH = 0.059;

    // The credits start below the window after this many empty paragraphs.
    constexpr int CREDITS_LEAD_IN_PARAGRAPHS = 20;
} // namespace

// Helpers local to this file.
namespace
{
    // The empty key-row vector a category outside the key groups answers with.
    std::vector<KeyRow> const NN_PREFERENCES_EMPTY_ROWS;

    // Keys TryBindKey refuses (Shift, Ctrl, Alt, Esc, F1, the left mouse button, LWin, RWin).
    int const FORBIDDEN_KEYS[] = {
        VK_SHIFT, VK_CONTROL, VK_MENU, VK_ESCAPE, VK_F1, WIN3D_MOUSE_LEFT, VK_LWIN, VK_RWIN
    };

    char const KEY_LIST_PATH[] = "../Data/interface/keylist.ini";
    char const PERF_OPTIONS_FILE[] = "PerfOptions.ini";

    // The sound effects slider also sets the interface volume, the music slider the ambience
    // volume; the range of the total sound elements slider.
    bool s_InterfaceVolumeFollowsSfx = true;
    bool s_AmbienceVolumeFollowsMusic = true;
    int s_SoundElementsMin = 32;
    int s_SoundElementsMax = 120;

    // The string ids the credits page shows one after another ([Credits] text_ids), and how many
    // the list holds.
    constexpr unsigned int MAX_CREDITS_TEXTS = 64;
    int s_CreditsTextIDs[MAX_CREDITS_TEXTS] = {0x6003f, 0x60040, 0x60041, 0x60042, 0x60043,
                                               0x60044, 0x60045, 0x60046, 0x60047, 0x60048};
    unsigned int s_CreditsTextCount = 10;

    const DecompExtended::Key PREFERENCES_KEYS[] = {
        DecompExtended::IntList("Credits", "text_ids", s_CreditsTextIDs, &s_CreditsTextCount,
                              "393279, 393280, 393281, 393282, 393283, 393284, 393285, 393286, "
                              "393287, 393288",
                              DecompExtended::SIDE_CLIENT, "string id",
                              "Texts of the credits page in the options menu, shown one after "
                              "another; up to 64.")
            .Range(0.0, 1048575.0),
        DecompExtended::Bool("Sound", "interface_volume_follows_sfx", &s_InterfaceVolumeFollowsSfx,
                           true, DecompExtended::SIDE_CLIENT,
                           "The sound effects volume slider also sets the interface volume; "
                           "off, the interface volume keeps its value from PerfOptions.ini."),
        DecompExtended::Bool("Sound", "ambience_volume_follows_music", &s_AmbienceVolumeFollowsMusic,
                           true, DecompExtended::SIDE_CLIENT,
                           "The music volume slider also sets the ambience volume; off, the "
                           "ambience volume keeps its value from PerfOptions.ini."),
        DecompExtended::Int("Sound", "sound_elements_min", &s_SoundElementsMin, 32,
                          DecompExtended::SIDE_CLIENT, "sounds",
                          "Lowest setting of the total sound elements slider. The mixer plays at "
                          "least 8 and at most 128 sounds.")
            .Range(8.0, 128.0),
        DecompExtended::Int("Sound", "sound_elements_max", &s_SoundElementsMax, 120,
                          DecompExtended::SIDE_CLIENT, "sounds",
                          "Highest setting of the total sound elements slider. The mixer plays "
                          "at least 8 and at most 128 sounds.")
            .Range(8.0, 128.0),
    };

    DecompExtended::Registration s_PreferencesKeysRegistration(PREFERENCES_KEYS);

    // The ids text (0x40 chars) into the control.
    void SetTextIDs(CWinControl* text, unsigned ids)
    {
        wchar_t buffer[0x40];
        GetIDsStringWWithRawFallback(ids, buffer, (int)_countof(buffer));
        text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(buffer), 0);
    }

    void SetPosition3(CWin3D* control, float x, float y, float z)
    {
        Vector position = {x, y, z};
        control->SetPosition(&position);
    }
} // namespace

CNNPreferences::CNNPreferences()
{
    m_Closed = 0; m_InGame = 0; m_SeedMode = 0; m_SelWidth = 0; m_SelHeight = 0; m_SelColor32 = 0;
    m_BigBox = nullptr; m_Title = nullptr; m_CloseButton = nullptr;
    for (int index = 0; index < PREF_PAGE_BUTTON_COUNT; ++index)
    {
        m_PageButtons[index] = nullptr;
        m_PageTexts[index] = nullptr;
    }
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        m_CommandRows[index] = nullptr; m_KeyRows[index] = nullptr; m_KeyAltRows[index] = nullptr;
        m_KeyBtnRows[index] = nullptr; m_KeyAltBtnRows[index] = nullptr;
    }
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        m_StaticRows[index] = nullptr; m_OptTitleText[index] = nullptr; m_OptText[index] = nullptr;
        m_OptToggle[index] = nullptr; m_OptToggleText[index] = nullptr; m_OptScroll[index] = nullptr;
        m_ScrollTextLeft[index] = nullptr; m_ScrollTextRight[index] = nullptr; m_SmallText[index] = nullptr;
        m_SmallButton[index] = nullptr; m_SmallButtonText[index] = nullptr; m_Snapshot[index] = 0.0f;
    }
    m_KeyScroll = nullptr; m_PrimaryKeyHeading = nullptr; m_SecondaryKeyHeading = nullptr;
    for (int index = 0; index < KEY_GROUP_COUNT; ++index) { m_GroupButtons[index] = nullptr; m_GroupTexts[index] = nullptr; m_GroupNameIDs[index] = 0; }
    m_GroupButtons[3] = nullptr; m_GroupTexts[3] = nullptr; m_SetKeyFrame = nullptr;
    m_DialogText[0] = m_DialogText[1] = m_DialogText[2] = nullptr;
    m_OverwriteButton = nullptr; m_DialogCancelButton = nullptr;
    m_DialogButtonText[0] = m_DialogButtonText[1] = nullptr;
    m_VideoModeCycle = nullptr; m_VideoTextFrame = nullptr; m_VideoCycleFrame = nullptr; m_VideoModeText = nullptr;
    m_StaticBar = nullptr; m_CancelButton = nullptr; m_CancelText = nullptr; m_DefaultsButton = nullptr; m_DefaultsText = nullptr;
    m_CreditsText = nullptr; m_CurPage = PREF_PAGE_KEY_MAP; m_ReqPage = PREF_PAGE_KEY_MAP; m_CurGroup = 0; m_Anim = 0.0;
    m_Dirty = 0; m_Creating = 0; m_ConfirmMode = 0; m_CursorDrawFlag = false; m_KeyCapture = 0; m_VideoConfirm = 0;
    m_CaptureRow = KeyRow();
    m_CaptureAlt = 0; m_ConflictAlt = 0; m_Conflict = 0; m_ConflictRow = 0; m_ConflictCategory = 0; m_ConflictCommand = 0;
    m_FlipAngle = 0.0; m_FlipSpeed = 0.0; m_Flipping = 0; m_FlipHalf = 0; m_ClosingAnim = 0;
    m_CreditsScroll = 0.0; m_CreditsSpeed = 0.0; m_CurWidth = 0; m_CurHeight = 0; m_CurColor32 = 0; m_ConfirmCountdown = 0.0; m_ApplyingPreset = 0;
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        m_Modes[index].Width = 0; m_Modes[index].Height = 0; m_Modes[index].Bpp = 0;
        m_ModeAvail[index] = 0; m_CycleIndex[index] = 0;
    }
    m_ModeCount = 0; m_BigVram = 0;
}

// Retail: 0x004a9600
CNNPreferences::~CNNPreferences()
{
    // The std::vector members free themselves.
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
    // Flush, then every visible child draws; the set-key frame
    // flushes the overlay batch again before it draws.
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

// Finish page transitions before scrolling credits or counting down a video mode preview.
// Retail: 0x004ab6e0
void CNNPreferences::Update()
{
    CWinControl::Update();
    double dt = GetClientFrameTimeCapped();

    // The column buttons and their texts in display order: interface, keymap, video,
    // audio, credits (main menu only -- in game the slot stays unwritten and is never read),
    // main menu.
    CWin3D* buttons[PREF_PAGE_BUTTON_COUNT] = {
        m_PageButtons[PREF_PAGE_INTERFACE], m_PageButtons[PREF_PAGE_KEY_MAP],
        m_PageButtons[PREF_PAGE_VIDEO], m_PageButtons[PREF_PAGE_AUDIO],
        nullptr, m_PageButtons[PREF_PAGE_CLOSE]
    };
    CWin3D* texts[PREF_PAGE_BUTTON_COUNT] = {
        m_PageTexts[PREF_PAGE_INTERFACE], m_PageTexts[PREF_PAGE_KEY_MAP],
        m_PageTexts[PREF_PAGE_VIDEO], m_PageTexts[PREF_PAGE_AUDIO],
        nullptr, m_PageTexts[PREF_PAGE_CLOSE]
    };
    if (m_InGame == 0)
    {
        buttons[4] = m_PageButtons[PREF_PAGE_CREDITS];
        texts[4] = m_PageTexts[PREF_PAGE_CREDITS];
    }

    if (dt > MAX_SLIDE_STEP_SECONDS)
        dt = MAX_SLIDE_STEP_SECONDS;

    bool doClosing = false;
    if (m_Anim < 1.0 && m_InGame == 0)
    {
        if (m_ClosingAnim == 0)
        {
            // The opening slide.
            m_Anim += dt * SLIDE_SPEED;
            for (int step = PREF_PAGE_BUTTON_COUNT, index = 0; step > 0; --step, ++index)
            {
                double const offset = step * SLIDE_BUTTON_STAGGER;
                double const x = offset + m_Anim;
                if (x > 0.0)
                {
                    SetPosition3(buttons[index], 0.0f, 0.0f, 0.0f);
                    SetPosition3(texts[index], 0.0f, 0.0f, 0.0f);
                }
                else
                {
                    SetPosition3(buttons[index], (float)x, 0.0f, 0.0f);
                    SetPosition3(texts[index], (float)(offset + m_Anim), 0.0f, 0.0f);
                }
            }
            if (m_Anim > 0.0)
            {
                EnterInterfacePage();
                EnterInterfacePage();
                SetPosition3(m_BigBox, 0.0f, 0.0f, 0.0f);
                m_Flipping = 0;
                m_Anim = 1.0;
            }
            else
            {
                SetPosition3(m_BigBox, (float)(m_Anim * -1.2), 0.0f, 0.0f);
            }
            if (m_Anim > -0.8 && m_Anim < -0.1)
                PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
        }
        else
        {
            doClosing = true;
        }
    }
    else if (m_ClosingAnim != 0 && m_InGame == 0)
    {
        doClosing = true;
    }

    if (doClosing)
    {
        // The closing slide.
        if (dt > MAX_FLIP_STEP_SECONDS)
            dt = MAX_FLIP_STEP_SECONDS;
        m_Anim -= dt * SLIDE_SPEED;
        for (int step = PREF_PAGE_BUTTON_COUNT, index = 0; step > 0; --step, ++index)
        {
            double const offset = step * SLIDE_BUTTON_STAGGER;
            double const x = offset + m_Anim;
            if (x > 0.0)
            {
                SetPosition3(buttons[index], 0.0f, 0.0f, 0.0f);
                SetPosition3(texts[index], 0.0f, 0.0f, 0.0f);
            }
            else
            {
                SetPosition3(buttons[index], (float)x, 0.0f, 0.0f);
                SetPosition3(texts[index], (float)(offset + m_Anim), 0.0f, 0.0f);
            }
        }
        if (m_Anim + 0.6 > 0.0)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
        if (m_Anim < -1.0)
        {
            for (int index = 0; index < PREF_PAGE_BUTTON_COUNT; ++index)
            {
                buttons[index]->HideAndDeactivate();
                texts[index]->HideAndDeactivate();
            }
            m_Closed = 1;
            g_NNScreenUp = false;
            return;
        }
        SetPosition3(m_BigBox, (float)(m_Anim * -1.2), 0.0f, 0.0f);
    }

    if (m_InGame == 0)
    {
        if (m_Flipping != 0)
        {
            if (dt > MAX_FLIP_STEP_SECONDS)
                dt = MAX_FLIP_STEP_SECONDS;
            m_FlipAngle = dt * m_FlipSpeed + m_FlipAngle;
            if (m_FlipAngle >= 180.0)
            {
                int const page = m_CurPage;
                m_FlipAngle = 0.0;
                switch (page)
                {
                case PREF_PAGE_KEY_MAP: EnterKeyMapPage(); break;
                case PREF_PAGE_INTERFACE: EnterInterfacePage(); break;
                case PREF_PAGE_VIDEO: EnterVideoPage(); break;
                case PREF_PAGE_AUDIO: EnterAudioPage(); break;
                case PREF_PAGE_CREDITS: EnterCreditsPage(); break;
                default: break;
                }
                m_FlipHalf = (unsigned char)(m_FlipHalf == 0);
                m_Flipping = 0;
            }
            double angle = m_FlipAngle;
            if (m_FlipHalf != 0)
                angle += 180.0;
            Vector angles = {(float)angle, 0.0f, 0.0f};
            Matrix rotation = RotateMatrix(angles);
            DALib::g_Engine->SetInstanceOrientation(m_BigBox->GetMeshHolder().EngineInstance,
                                                  &rotation);
            DALib::g_Engine->UpdateInstance(m_BigBox->GetMeshHolder().EngineInstance, 0, 0.0f);
        }
    }
    else
    {
        switch (m_CurPage)
        {
        case PREF_PAGE_KEY_MAP: EnterKeyMapPage(); break;
        case PREF_PAGE_INTERFACE: EnterInterfacePage(); break;
        case PREF_PAGE_VIDEO: EnterVideoPage(); break;
        case PREF_PAGE_AUDIO: EnterAudioPage(); break;
        case PREF_PAGE_CREDITS: EnterCreditsPage(); break;
        default: break;
        }
        m_Flipping = 0;
    }

    // The credits roll.
    if (m_CurPage == PREF_PAGE_CREDITS && m_Flipping == 0)
    {
        m_CreditsScroll = dt * m_CreditsSpeed + m_CreditsScroll;
        m_CreditsText->SetScrollOrigin(0, (int)m_CreditsScroll);
    }

    // The video-mode confirm countdown.
    if (m_VideoConfirm == 0)
        return;

    m_ConfirmCountdown -= dt;
    dt = m_ConfirmCountdown;
    // Less or equal cancels; greater (and unordered) formats.
    if (m_ConfirmCountdown <= 0.0)
    {
        CancelChanges();
        return;
    }
    wchar_t buffer[0x40];
    swprintf(buffer, _countof(buffer), L"%1.0f", dt);
    m_DialogText[2]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(buffer), 0);
}

// Retail: 0x004abdf0
void CNNPreferences::SetRowsHidden(bool hide)
{
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        for (int index = 0; index < PREF_KEY_ROWS; ++index)
        {
            if (hide)
            {
                m_KeyBtnRows[index]->HideAndDeactivate();
                m_KeyAltBtnRows[index]->HideAndDeactivate();
                m_KeyRows[index]->SetProperty(TEXT_PROP_CLICKABLE, 0, 0);
                m_KeyAltRows[index]->SetProperty(TEXT_PROP_CLICKABLE, 0, 0);
                m_CommandRows[index]->HideAndDeactivate();
                m_KeyRows[index]->HideAndDeactivate();
                m_KeyAltRows[index]->HideAndDeactivate();
                m_StaticRows[index]->HideAndDeactivate();
            }
            else
            {
                m_KeyBtnRows[index]->ShowAndActivate();
                m_KeyAltBtnRows[index]->ShowAndActivate();
                m_CommandRows[index]->ShowAndActivate();
                m_KeyRows[index]->ShowAndActivate();
                m_KeyAltRows[index]->ShowAndActivate();
                m_StaticRows[index]->ShowAndActivate();
                m_KeyRows[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
                m_KeyAltRows[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
            }
        }
        if (!hide)
        {
            m_KeyScroll->ShowAndActivate();
            m_StaticRows[PREF_KEY_ROWS]->ShowAndActivate();
            return;
        }
        m_KeyScroll->HideAndDeactivate();
        m_StaticRows[PREF_KEY_ROWS]->HideAndDeactivate();
    }
    else if (m_CurPage == PREF_PAGE_INTERFACE || m_CurPage == PREF_PAGE_VIDEO || m_CurPage == PREF_PAGE_AUDIO)
    {
        for (int index = 0; index < PREF_OPTION_ROWS; ++index)
        {
            if (hide)
            {
                m_OptToggle[index]->HideAndDeactivate();
                m_OptScroll[index]->HideAndDeactivate();
                m_SmallButton[index]->HideAndDeactivate();
                m_SmallButtonText[index]->HideAndDeactivate();
                m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 0, 0);
            }
            else
            {
                m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
            }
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

// The key, settings and video prompts share a frame that takes input from the page.
// Retail: 0x004abfb0
void CNNPreferences::ShowKeyDialog()
{
    SetTextIDs(m_DialogButtonText[0], IDS_CONTINUE);
    SetTextIDs(m_DialogButtonText[1], IDS_DIALOG_CANCEL);
    m_SetKeyFrame->ShowAndActivate();
    SetRowsHidden(true);
    m_OverwriteButton->ShowAndActivate();
    m_DialogCancelButton->ShowAndActivate();
    m_DialogButtonText[0]->ShowAndActivate();
    m_DialogButtonText[1]->ShowAndActivate();
    m_DialogText[0]->ShowAndActivate();
    if (m_VideoConfirm != 0 || m_KeyCapture != 0)
    {
        m_DialogText[1]->ShowAndActivate();
        m_DialogText[2]->ShowAndActivate();
    }
}

void CNNPreferences::MarkKeyMapDirtyAndReload()
{
    m_Dirty = 1;
    m_CancelText->SetTextColour(g_NNPaletteCyan);
    m_CancelButton->SetUseColour(0);
    m_CancelButton->SetButtonState(WIRE_BUTTON_ENABLED);
    LoadKeyList(KEY_LIST_PATH);
    FillKeyRows((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0));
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

void CNNPreferences::EndKeyCapture()
{
    m_KeyCapture = 0;
    CWin3D::RemoveCapture(this);
    HideDialogControls();
    SetRowsHidden(false);
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        m_KeyBtnRows[index]->ShowAndActivate();
        m_KeyAltBtnRows[index]->ShowAndActivate();
        m_StaticRows[index]->ShowAndActivate();
    }
    m_KeyBtnRows[0]->ShowAndActivate();
}

void CNNPreferences::ClearDirty()
{
    m_Dirty = 0;
    m_CancelText->SetTextColour(g_NNPaletteGrey);
    m_CancelButton->SetUseColour(1);
    m_CancelButton->ClearButtonState(WIRE_BUTTON_ENABLED);
}

void CNNPreferences::FinishPageConfirmation()
{
    ClearDirty();
    ShowConfirmDialog(false);
    LeaveCurrentPage();
    if (m_Dirty == 0)
        GotoRequestedPage();
}

void CNNPreferences::ShowControlTip(CWin3D* source)
{
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        for (int index = 0; index < PREF_KEY_ROWS; ++index)
        {
            if (source == m_KeyRows[index] || source == m_KeyAltRows[index])
                NNRolloverShowIDsAtGlobal(IDS_KEYMAP_HELP, 0.0f, 0.2f);
            else if (source == m_CommandRows[index])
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
            if (source == m_OptText[index] || source == m_OptToggle[index] ||
                source == m_OptToggleText[index] || source == m_OptScroll[index] ||
                source == m_SmallText[index] || source == m_SmallButton[index] ||
                source == m_SmallButtonText[index])
            {
                ShowRowTip(index);
            }
        }
    }
}

bool CNNPreferences::HandlePageConfirmation(CWin3D* source)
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
            if (m_VideoConfirm != 0)
            {
                m_CurColor32 = m_SelColor32;
                m_VideoConfirm = 0;
                m_CurWidth = m_SelWidth;
                m_CurHeight = m_SelHeight;
                RefreshRows(IDS_RESOLUTION);
            }
            TakeSnapshot();
        }
        FinishPageConfirmation();
        SavePerfOptions(PERF_OPTIONS_FILE);
        return true;
    }
    if (source == m_DialogCancelButton)
    {
        CancelChanges();
        return true;
    }
    return false;
}

bool CNNPreferences::HandleVideoConfirmation(CWin3D* source)
{
    if (source == m_OverwriteButton)
    {
        m_VideoConfirm = 0;
        HideVideoConfirmDialog();
        m_CurWidth = m_SelWidth;
        m_CurHeight = m_SelHeight;
        m_CurColor32 = m_SelColor32;
    }
    else if (source == m_DialogCancelButton)
    {
        TryApplyVideoMode(m_CurWidth, m_CurHeight, m_CurColor32);
        m_VideoConfirm = 0;
        HideVideoConfirmDialog();
        m_SelWidth = m_CurWidth;
        m_SelHeight = m_CurHeight;
        m_SelColor32 = m_CurColor32;
    }
    else
    {
        return false;
    }
    RefreshRows(IDS_RESOLUTION);
    UpdateDirty(NO_CHANGED_OPTION, NO_CHANGED_VALUE);
    return true;
}

bool CNNPreferences::HandleKeyConfirmation(CWin3D* source)
{
    if (source == m_OverwriteButton)
    {
        KeyBindingLookup const& capKey = m_CaptureAlt != 0 ? m_CaptureRow.Alt : m_CaptureRow.Primary;
        if (m_Conflict != 0)
        {
            std::vector<KeyRow> const group = GetCurGroupRows();
            std::vector<KeyRow> const category = GetCategoryRows(m_ConflictCategory);
            KeyRow const& row = category[m_ConflictRow];
            KeyBindingLookup const& rowKey = m_ConflictAlt != 0 ? row.Alt : row.Primary;
            UpdateKeyCmdBinding(m_CaptureRow.CommandID, rowKey.VirtualKey, rowKey.Modifiers,
                                capKey.VirtualKey, capKey.Modifiers);
            UpdateKeyCmdBinding(m_ConflictCommand, 0, 0, rowKey.VirtualKey, rowKey.Modifiers);
            EndKeyCapture();
            MarkKeyMapDirtyAndReload();
            m_Conflict = 0;
            return true;
        }
        UpdateKeyCmdBinding(m_CaptureRow.CommandID, 0, 0, capKey.VirtualKey, capKey.Modifiers);
        MarkKeyMapDirtyAndReload();
        EndKeyCapture();
        return true;
    }
    if (source != m_DialogCancelButton)
        return false;

    EndKeyCapture();
    return true;
}

int CNNPreferences::ResolutionRow() const
{
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        if (m_InterfaceOptions[index].ID == IDS_RESOLUTION)
            return index;
    }
    return NO_ROW;
}

void CNNPreferences::SelectDefaultResolution()
{
    unsigned long hardwareGeometry = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_GEOMETRY, &hardwareGeometry);
    unsigned long videoMemory = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &videoMemory);
    videoMemory >>= MEGABYTE_SHIFT;
    RefreshRows(REFRESH_ALL_ROWS);

    // Widescreen modes can share a width. Match both dimensions of the 800x600 preset.
    int width = FALLBACK_MODE_WIDTH;
    int height = FALLBACK_MODE_HEIGHT;
    int bpp = 16;
    if (hardwareGeometry != 0)
    {
        width = 1024;
        height = 768;
        bpp = 32;
    }
    else if (videoMemory > SMALL_VIDEO_MEMORY_MB)
    {
        bpp = 32;
    }
    m_SelWidth = width;
    m_SelHeight = height;

    // Fall back to the first 800x600 mode at any depth, then the first listed mode.
    int cycleValue = NOT_IN_CYCLE;
    for (int pass = 0; pass < 2 && cycleValue == NOT_IN_CYCLE; ++pass)
    {
        int const lookWidth = pass == 0 ? width : FALLBACK_MODE_WIDTH;
        int const lookHeight = pass == 0 ? height : FALLBACK_MODE_HEIGHT;
        for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
        {
            if (m_ModeAvail[mode] != 0 && m_Modes[mode].Width == lookWidth &&
                m_Modes[mode].Height == lookHeight && (pass != 0 || m_Modes[mode].Bpp == bpp))
            {
                cycleValue = m_CycleIndex[mode] == NOT_IN_CYCLE ? 0 : m_CycleIndex[mode];
                break;
            }
        }
    }
    if (cycleValue == NOT_IN_CYCLE)
        cycleValue = 0;
    int const row = ResolutionRow();
    if (row >= 0)
    {
        m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(m_ModeCount - 1));
        m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)cycleValue, 0);
        SetSliderOption(IDS_RESOLUTION, cycleValue, row);
    }
}

void CNNPreferences::HandleSliderChange(CWin3D* source, int value)
{
    std::vector<PrefOption> const* options = nullptr;
    switch (m_CurPage)
    {
    case PREF_PAGE_KEY_MAP:
        if (source == m_KeyScroll)
            FillKeyRows(value);
        return;
    case PREF_PAGE_INTERFACE: options = &m_InterfaceOptions; break;
    case PREF_PAGE_VIDEO: options = &m_VideoOptions; break;
    case PREF_PAGE_AUDIO: options = &m_AudioOptions; break;
    default: return;
    }
    // Every section holds at least 15 rows (LoadOptList pads).
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        if (source == m_OptScroll[index])
            SetSliderOption((*options)[index].ID, value, index);
    }
    if (m_CurPage == PREF_PAGE_INTERFACE && source == m_VideoModeCycle)
        SetSliderOption(IDS_RESOLUTION, value, ResolutionRow());
}

void CNNPreferences::HandleKeyMapClick(CWin3D* source)
{
    for (int index = 0; index < KEY_GROUP_COUNT; ++index)
    {
        if (source == m_GroupButtons[index])
            SelectGroup(index);
    }
    char const* const userPath = EnsureUserKeyMapPath();
    char const* const defaultPath = GetKeyMapINIRelPath();
    if (source == m_DefaultsButton)
    {
        LoadUserKeyMapINI(defaultPath);
        MarkKeyMapDirtyAndReload();
    }
    else if (source == m_CancelButton)
    {
        if (LoadUserKeyMapINI(userPath) < 1)
            LoadUserKeyMapINI(defaultPath);
        ClearDirty();
        LoadKeyList(KEY_LIST_PATH);
        FillKeyRows((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0));
    }
    else
    {
        for (int index = 0; index < PREF_KEY_ROWS; ++index)
        {
            if (source == m_KeyBtnRows[index])
                BeginKeyCapture((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0) + index, false);
            else if (source == m_KeyAltBtnRows[index])
                BeginKeyCapture((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0) + index, true);
        }
    }
}

void CNNPreferences::HandleOptionClick(CWin3D* source, std::vector<PrefOption> const& options)
{
    if (source == m_CancelButton)
    {
        Revert(true);
        ClearDirty();
    }
    else if (source == m_DefaultsButton)
    {
        ApplyDefaults(options, true);
        PerfOption* const graphics = FindPerfOption("default_graphics");
        SetSliderOption(IDS_DETAIL, (int)((double)graphics->Applied * PERCENT_PER_UNIT), NO_ROW);
        if (m_CurPage == PREF_PAGE_INTERFACE)
            SelectDefaultResolution();
        else
            RefreshRows(REFRESH_ALL_ROWS);
        UpdateDirty(NO_CHANGED_OPTION, NO_CHANGED_VALUE);
    }
    else
    {
        for (int index = 0; index < PREF_OPTION_ROWS; ++index)
        {
            if (source == m_OptToggle[index])
            {
                int value = 0;
                m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&value), 0);
                SetToggleOption(options[index].ID, value, index);
            }
            else if (m_CurPage == PREF_PAGE_INTERFACE && source == m_SmallButton[index])
            {
                SetToggleOption(options[index].ID, 0, index);
            }
        }
    }
}

void CNNPreferences::RequestPage(int page)
{
    if (m_CurPage == page)
        return;

    m_ReqPage = page;
    LeaveCurrentPage();
    if (m_Dirty == 0)
        GotoRequestedPage();
}

// Handle hover help before the page transition and confirmation checks. Those checks can block
// clicks while tooltips still respond.
// Retail: 0x004ac0a0
intptr_t CNNPreferences::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    CWin3D* const source = reinterpret_cast<CWin3D*>(param2);

    if (msg == WIN_NOTIFY_TEXT_HOVER || msg == WIN_NOTIFY_HOVER)
        ShowControlTip(source);

    if (msg == WIN_NOTIFY_TOOL_TIP && m_Anim < 0.0)
        return 1;
    if (m_Flipping != 0)
        return 0;

    // Each dialog owns the click until the player accepts or cancels it.
    if (m_ConfirmMode != 0)
        return msg == WIN_NOTIFY_CLICK && HandlePageConfirmation(source);
    if (m_VideoConfirm != 0)
        return msg == WIN_NOTIFY_CLICK && HandleVideoConfirmation(source);
    if (m_KeyCapture != 0)
        return msg == WIN_NOTIFY_CLICK && HandleKeyConfirmation(source);

    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        HandleSliderChange(source, (int)param3);
        return 0;
    }

    if (msg == WIN_NOTIFY_RELEASE)
    {
        // A slider released on the audio page stops its preview sound.
        if (m_CurPage != PREF_PAGE_AUDIO)
            return 0;
        for (int index = 0; index < PREF_OPTION_ROWS; ++index)
        {
            if (source != m_OptScroll[index])
                continue;
            if (m_AudioOptions[index].ID == IDS_DIALOGUE_VOLUME)
                StopUISoundSlot(UI_SOUND_VOICE_TEST);
            if (m_AudioOptions[index].ID == IDS_SOUND_EFFECTS_VOLUME)
                StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
            if (m_AudioOptions[index].ID == IDS_MUSIC_VOLUME)
                StopUISoundSlot(UI_SOUND_MUSIC_TEST);
            if (m_AudioOptions[index].ID == IDS_INTERFACE_VOLUME)
                StopUISoundSlot(UI_SOUND_INTERFACE_TEST);
            if (m_AudioOptions[index].ID == IDS_AMBIANCE_VOLUME)
                StopUISoundSlot(UI_SOUND_AMBIANCE_TEST);
        }
        return 0;
    }

    if (msg != WIN_NOTIFY_CLICK)
        return 0;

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
            RequestPage(page);
            break;
        }
    }

    if (source == m_CloseButton || source == m_PageButtons[PREF_PAGE_CLOSE])
        RequestPage(PREF_PAGE_CLOSE);
    return 0;
}

// Bind immediately or ask about the first conflict. Either outcome consumes the key.
// Retail: 0x004ad600
bool CNNPreferences::TryBindKey(int vk, unsigned mods)
{
    for (int index = 0; index < (int)_countof(FORBIDDEN_KEYS); ++index)
    {
        if (vk == FORBIDDEN_KEYS[index])
            return false;
    }
    m_ConflictRow = NO_ROW;
    m_ConflictAlt = 0;
    for (int category = 0; category < KEY_GROUP_COUNT; ++category)
    {
        std::vector<KeyRow> const rows = GetCategoryRows(category);
        for (unsigned index = 0; index < rows.size(); ++index)
        {
            if (m_ConflictRow != NO_ROW)
                continue;
            KeyRow const& row = rows[index];
            if (vk == row.Primary.VirtualKey && row.Primary.Modifiers == mods)
            {
                m_ConflictRow = (int)index;
                m_ConflictCategory = category;
                m_ConflictCommand = row.CommandID;
                m_ConflictAlt = 0;
                m_Conflict = 1;
            }
            else if (vk == row.Alt.VirtualKey && row.Alt.Modifiers == mods)
            {
                m_ConflictRow = (int)index;
                m_ConflictCategory = category;
                m_ConflictCommand = row.CommandID;
                m_ConflictAlt = 1;
                m_Conflict = 1;
            }
        }
    }

    if (m_ConflictRow < 0)
    {
        KeyBindingLookup const& capKey = m_CaptureAlt != 0 ? m_CaptureRow.Alt : m_CaptureRow.Primary;
        UpdateKeyCmdBinding(m_CaptureRow.CommandID, vk, mods, capKey.VirtualKey, capKey.Modifiers);
        MarkKeyMapDirtyAndReload();
        EndKeyCapture();
        return true;
    }

    // Conflict: hide the rows and ask.
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        m_KeyBtnRows[index]->HideAndDeactivate();
        m_KeyAltBtnRows[index]->HideAndDeactivate();
        m_StaticRows[index]->HideAndDeactivate();
    }
    m_KeyBtnRows[0]->HideAndDeactivate();
    KeyRow row;
    {
        std::vector<KeyRow> const rows = GetCategoryRows(m_ConflictCategory);
        row = rows[m_ConflictRow];
    }
    wchar_t name[0x100];
    KeyBindingLookup const& key = m_ConflictAlt != 0 ? row.Alt : row.Primary;
    KeyMapFormatBindingName(&key, name, _countof(name));
    m_DialogText[0]->SetText(name);
    SetTextIDs(m_DialogText[1], IDS_IS_ALREADY_MAPPED_TO);
    SetTextIDs(m_DialogText[2], (unsigned)row.NameIDs);
    SetTextIDs(m_DialogButtonText[0], IDS_CONTINUE);
    ShowKeyDialog();
    return true;
}

// During capture, ignore left clicks and bind other mouse buttons on press.
// Retail: 0x004ada40
bool CNNPreferences::MouseEvent(Win3DMouseEvent const* event)
{
    char text[0x100];
    sprintf(text, "OnButton = %d\n", event->Button);
    OutputDebugStringA(text);
    if (m_KeyCapture == 0)
        return false;
    if (event->Button == WIN3D_MOUSE_LEFT)
        return true;
    if (event->Action != WIN3D_MOUSE_PRESS)
        return true;
    return TryBindKey(event->Button, KEY_MOD_NONE);
}

// Capture uses only the first held modifier in Shift, Ctrl, Alt order. Escape cancels capture.
// Retail: 0x004adac0
bool CNNPreferences::KeyEvent(unsigned key, unsigned char* modifiers)
{
    char text[0x100];
    sprintf(text, "OnKey = %d\n", key);
    OutputDebugStringA(text);

    if (m_KeyCapture != 0)
    {
        if ((modifiers[0] & WIN3D_KEY_PRESSED) == 0)
            return false;
        unsigned const state = KeyMapGetModifierState();
        if (key == VK_F4)
        {
            if (state == KEY_MOD_ALT)
                return false; // Alt+F4 passes through
        }
        else
        {
            if (key == VK_PRINT)
                return false;
            if (key == VK_ESCAPE)
            {
                EndKeyCapture();
                return true;
            }
        }
        unsigned mods = KEY_MOD_NONE;
        if (GetKeyState(VK_SHIFT) < 0)
            mods = KEY_MOD_SHIFT;
        else if (GetKeyState(VK_CONTROL) < 0)
            mods = KEY_MOD_CONTROL;
        else if (GetKeyState(VK_MENU) < 0)
            mods = KEY_MOD_ALT;
        TryBindKey((int)key, mods);
        return true;
    }

    if ((modifiers[0] & WIN3D_KEY_PRESSED) == 0 || key != VK_ESCAPE)
        return false;
    if (m_ConfirmMode != 0)
    {
        CancelChanges();
        return true;
    }
    if (m_CurPage != PREF_PAGE_ESCAPE)
    {
        m_ReqPage = PREF_PAGE_ESCAPE;
        LeaveCurrentPage();
        if (m_Dirty == 0)
            GotoRequestedPage();
    }
    StopUISoundSlot(UI_SOUND_VOICE_TEST);
    StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
    StopUISoundSlot(UI_SOUND_MUSIC_TEST);
    StopUISoundSlot(UI_SOUND_INTERFACE_TEST);
    StopUISoundSlot(UI_SOUND_AMBIANCE_TEST);
    return true;
}

// Retail: 0x004ade00
std::vector<KeyRow> CNNPreferences::GetCategoryRows(int category) const
{
    // A copy of the category's rows; anything but 0..2 -> NN_PREFERENCES_EMPTY_ROWS.
    switch (category)
    {
    case 0: return m_KeyGroups[0];
    case 1: return m_KeyGroups[1];
    case 2: return m_KeyGroups[2];
    default: return NN_PREFERENCES_EMPTY_ROWS;
    }
}

// Retail: 0x004ae030
std::vector<KeyRow> CNNPreferences::GetCurGroupRows() const
{
    // The same switch on m_CurGroup.
    return GetCategoryRows(m_CurGroup);
}

// Changing tabs resets the scroll position and disables rows past the last command.
// Retail: 0x004ae260
void CNNPreferences::SelectGroup(int group)
{
    m_CurGroup = group;
    m_KeyScroll->SetProperty(SCROLL_PROP_SET_VALUE, 0, 0);
    int count = (int)GetCurGroupRows().size();
    m_KeyScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(count - 1));
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        count = (int)GetCurGroupRows().size();
        if (index < count)
        {
            m_KeyBtnRows[index]->SetButtonState(WIRE_BUTTON_ENABLED);
            m_KeyAltBtnRows[index]->SetButtonState(WIRE_BUTTON_ENABLED);
            m_CommandRows[index]->ShowAndActivate();
            m_KeyRows[index]->ShowAndActivate();
            m_KeyAltRows[index]->ShowAndActivate();
        }
        else
        {
            m_KeyBtnRows[index]->ClearButtonState(WIRE_BUTTON_ENABLED);
            m_KeyAltBtnRows[index]->ClearButtonState(WIRE_BUTTON_ENABLED);
            m_CommandRows[index]->HideAndDeactivate();
            m_KeyRows[index]->HideAndDeactivate();
            m_KeyAltRows[index]->HideAndDeactivate();
        }
    }
    FillKeyRows(0);
    unsigned const rows = (unsigned)GetCurGroupRows().size();
    if (rows > PREF_KEY_ROWS)
        m_KeyScroll->ShowAndActivate();
    else
        m_KeyScroll->HideAndDeactivate();
    for (int index = 0; index < KEY_GROUP_COUNT; ++index)
    {
        if (index != group)
            m_GroupTexts[index]->SetTextColour(g_NNPaletteCyan);
    }
    m_GroupTexts[group]->SetTextColour(g_NNPaletteAmber);
}

// The first call starts the flip. The second opens the first group of commands.
// Retail: 0x004ae4b0
void CNNPreferences::EnterKeyMapPage()
{
    if (m_CurPage == PREF_PAGE_KEY_MAP && m_Flipping == 0)
        return;
    if (m_Flipping == 0)
    {
        m_CurPage = PREF_PAGE_KEY_MAP;
        m_Flipping = 1;
        wchar_t unused[0x40];
        GetIDsStringWWithRawFallback(IDS_CONTROLS, unused, (int)_countof(unused));
        m_PageTexts[PREF_PAGE_KEY_MAP]->SetTextColour(g_NNPaletteAmber);
        return;
    }
    SelectGroup(0);
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        m_CommandRows[index]->ShowAndActivate();
        m_KeyRows[index]->ShowAndActivate();
        m_KeyBtnRows[index]->ShowAndActivate();
        m_KeyAltRows[index]->ShowAndActivate();
        m_KeyAltBtnRows[index]->ShowAndActivate();
    }
    for (int index = 0; index < PREF_KEY_SEPARATORS; ++index)
        m_StaticRows[index]->ShowAndActivate();
    for (int index = 0; index < KEY_GROUP_COUNT; ++index)
    {
        m_GroupTexts[index]->ShowAndActivate();
        m_GroupButtons[index]->ShowAndActivate();
    }
    m_PrimaryKeyHeading->ShowAndActivate();
    m_SecondaryKeyHeading->ShowAndActivate();
    m_CancelButton->ShowAndActivate();
    m_CancelText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    SetTextIDs(m_Title, IDS_CONTROL_OPTIONS);
    SetRowsHidden(false);
    m_CreditsText->HideAndDeactivate();
}

// The first call starts the flip. The second populates the new page and captures its
// settings for Cancel after the old page has rotated out of view.
void CNNPreferences::EnterOptionPage(PrefPage page, unsigned titleIDs)
{
    if (m_Flipping == 0)
    {
        if (m_CurPage == page)
            return;
        m_CurPage = page;
        m_Flipping = 1;
        m_PageTexts[page]->SetTextColour(g_NNPaletteAmber);
        return;
    }

    RefreshRows(REFRESH_ALL_ROWS);
    TakeSnapshot();
    ClearDirty();
    m_CancelButton->ShowAndActivate();
    m_CancelText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    if (page == PREF_PAGE_VIDEO)
        m_StaticBar->ShowAndActivate();
    SetTextIDs(m_Title, titleIDs);
    SetRowsHidden(false);
}

// Reuse the display modes collected at window creation when the slide or flip finishes.
// Retail: 0x004ae650
void CNNPreferences::EnterInterfacePage()
{
    EnterOptionPage(PREF_PAGE_INTERFACE, IDS_GENERAL_OPTIONS);
}

// Retail: 0x004ae770
void CNNPreferences::EnterVideoPage()
{
    EnterOptionPage(PREF_PAGE_VIDEO, IDS_PERFORMANCE_OPTIONS);
}

// Retail: 0x004ae890
void CNNPreferences::EnterAudioPage()
{
    EnterOptionPage(PREF_PAGE_AUDIO, IDS_AUDIO_OPTIONS);
}

// After the flip, restart the credits and use the Defaults button for Replay.
// Retail: 0x004ae9a0
void CNNPreferences::EnterCreditsPage()
{
    if (m_CurPage == PREF_PAGE_CREDITS && m_Flipping == 0)
        return;
    if (m_Flipping == 0)
    {
        m_CurPage = PREF_PAGE_CREDITS;
        m_Flipping = 1;
        m_PageTexts[PREF_PAGE_CREDITS]->SetTextColour(g_NNPaletteAmber);
        return;
    }
    SetTextIDs(m_DefaultsText, IDS_REPLAY);
    m_CreditsScroll = 0.0;
    m_CreditsText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    SetTextIDs(m_Title, IDS_CREDITS);
    SetRowsHidden(false);
}

// Retail: 0x004aeab0
void CNNPreferences::LeaveKeyMapPage()
{
    if (m_Dirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        m_CommandRows[index]->HideAndDeactivate();
        m_KeyRows[index]->HideAndDeactivate();
        m_KeyAltRows[index]->HideAndDeactivate();
        m_KeyBtnRows[index]->HideAndDeactivate();
        m_KeyAltBtnRows[index]->HideAndDeactivate();
    }
    for (int index = 0; index < PREF_KEY_SEPARATORS; ++index)
        m_StaticRows[index]->HideAndDeactivate();
    for (int index = 0; index < KEY_GROUP_COUNT; ++index)
    {
        m_GroupTexts[index]->HideAndDeactivate();
        m_GroupButtons[index]->HideAndDeactivate();
    }
    m_PrimaryKeyHeading->HideAndDeactivate();
    m_SecondaryKeyHeading->HideAndDeactivate();
    m_KeyScroll->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_PageTexts[PREF_PAGE_KEY_MAP]->SetTextColour(g_NNPaletteCyan);
}

// The row hides shared by LeaveInterfacePage, LeaveVideoPage and LeaveAudioPage.
void CNNPreferences::HideOptionRow(int index)
{
    m_OptTitleText[index]->HideAndDeactivate();
    m_OptText[index]->HideAndDeactivate();
    m_OptToggle[index]->HideAndDeactivate();
    m_OptScroll[index]->HideAndDeactivate();
    m_SmallText[index]->HideAndDeactivate();
    m_ScrollTextLeft[index]->HideAndDeactivate();
    m_ScrollTextRight[index]->HideAndDeactivate();
    m_SmallButton[index]->HideAndDeactivate();
    m_SmallButtonText[index]->HideAndDeactivate();
    m_OptToggleText[index]->HideAndDeactivate();
}

// Retail: 0x004aebb0
void CNNPreferences::LeaveInterfacePage()
{
    if (m_Dirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        HideOptionRow(index);
        m_OptToggle[index]->SetButtonOptionBits((unsigned char)(m_OptToggle[index]->GetButtonOptionBits() | BUTTON_ENABLED));
    }
    m_VideoModeCycle->HideAndDeactivate();
    m_VideoTextFrame->HideAndDeactivate();
    m_VideoCycleFrame->HideAndDeactivate();
    m_VideoModeText->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_PageTexts[PREF_PAGE_INTERFACE]->SetTextColour(g_NNPaletteCyan);
}

// Retail: 0x004aeca0
void CNNPreferences::LeaveVideoPage()
{
    if (m_Dirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
        HideOptionRow(index);
    m_Title->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_StaticBar->HideAndDeactivate();
    m_PageTexts[PREF_PAGE_VIDEO]->SetTextColour(g_NNPaletteCyan);
}

// Retail: 0x004aed70
void CNNPreferences::LeaveAudioPage()
{
    if (m_Dirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
        HideOptionRow(index);
    m_Title->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_PageTexts[PREF_PAGE_AUDIO]->SetTextColour(g_NNPaletteCyan);
}

void CNNPreferences::LeaveCreditsPage()
{
    m_CreditsText->HideAndDeactivate();
    m_PageTexts[PREF_PAGE_CREDITS]->SetTextColour(g_NNPaletteCyan);
    SetTextIDs(m_DefaultsText, IDS_DEFAULT);
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_Title->HideAndDeactivate();
}

// Pages with unsaved edits keep their controls until the player answers the prompt.
void CNNPreferences::LeaveCurrentPage()
{
    // PREF_PAGE_CLOSE and PREF_PAGE_ESCAPE leave nothing.
    switch (m_CurPage)
    {
    case PREF_PAGE_KEY_MAP: LeaveKeyMapPage(); break;
    case PREF_PAGE_INTERFACE: LeaveInterfacePage(); break;
    case PREF_PAGE_VIDEO: LeaveVideoPage(); break;
    case PREF_PAGE_AUDIO: LeaveAudioPage(); break;
    case PREF_PAGE_CREDITS: LeaveCreditsPage(); break;
    default: break;
    }
}

// In the main menu, Escape skips the closing slide. In game, both exits delete the window.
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
    case PREF_PAGE_KEY_MAP: EnterKeyMapPage(); return;
    case PREF_PAGE_INTERFACE: EnterInterfacePage(); return;
    case PREF_PAGE_VIDEO: EnterVideoPage(); return;
    case PREF_PAGE_AUDIO: EnterAudioPage(); return;
    case PREF_PAGE_CREDITS: EnterCreditsPage(); return;
    case PREF_PAGE_CLOSE:
        if (m_InGame == 0)
        {
            // The main-menu closing slide.
            m_ClosingAnim = 1;
            m_Anim = 0.0;
            int const slide[] = {PREF_PAGE_KEY_MAP, PREF_PAGE_INTERFACE, PREF_PAGE_VIDEO,
                                 PREF_PAGE_AUDIO, PREF_PAGE_CLOSE};
            for (int index = 0; index < (int)_countof(slide); ++index)
            {
                CNNButtonControl* const button = m_PageButtons[slide[index]];
                button->SetButtonOptionBits((unsigned char)(button->GetButtonOptionBits() & ~BUTTON_ENABLED));
            }
            LeaveCurrentPage();
            SavePerfOptions(PERF_OPTIONS_FILE);
            return;
        }
        m_Closed = 1;
        NNModalResumeGame(m_CursorDrawFlag);
        g_NNScreenUp = false;
        SavePerfOptions(PERF_OPTIONS_FILE);
        break;
    case PREF_PAGE_ESCAPE:
        m_Closed = 1;
        g_NNScreenUp = false;
        if (m_InGame == 0)
            return;
        NNModalResumeGame(m_CursorDrawFlag);
        SavePerfOptions(PERF_OPTIONS_FILE);
        break;
    default:
        return;
    }
    CWin3D::DeleteTree(this);
}

// The eight dialog widgets hidden, rows back, every option caption re-enabled.
void CNNPreferences::HideVideoConfirmDialog()
{
    m_DialogText[0]->HideAndDeactivate();
    m_DialogText[1]->HideAndDeactivate();
    m_DialogText[2]->HideAndDeactivate();
    m_DialogButtonText[0]->HideAndDeactivate();
    m_DialogButtonText[1]->HideAndDeactivate();
    m_OverwriteButton->HideAndDeactivate();
    m_DialogCancelButton->HideAndDeactivate();
    m_SetKeyFrame->HideAndDeactivate();
    SetRowsHidden(false);
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
        m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
}

// A zero dimension accepts any size on that axis. A nonpositive depth uses out->ColorBpp.
// Retail: 0x004af120
bool CNNPreferences::FindVideoMode(RenderMode* out, int width, int height, int bpp) const
{
    out->Width = 0;
    out->Height = 0;
    unsigned int count = 0;
    DALib::g_Pipeline->GetDisplayModeCount(&count);
    for (unsigned int index = 0; index < count; ++index)
    {
        PipelineDisplayMode mode;
        if (!ReadDisplayMode(index, mode))
            continue;
        if (width != 0 && width != mode.Width)
            continue;
        if (height != 0 && height != mode.Height)
            continue;
        int const modeBpp = (int)PixelFormatGetDesc(mode.Format)->Bpp;
        if (bpp > 0 ? bpp != modeBpp : out->ColorBpp != modeBpp)
            continue;
        // Every shape is accepted: BuildWidescreenModeTable decides which resolutions are listed,
        // and both callers pass an exact width and height from that list.
        out->Width = mode.Width;
        out->Height = mode.Height;
        break;
    }
    return out->Width != 0 && out->Height != 0;
}

// Rebuild the key groups in file order using the current bindings.
// Retail: 0x004af230
void CNNPreferences::LoadKeyList(char const* path)
{
    m_KeyGroups[0].clear();
    m_KeyGroups[1].clear();
    m_KeyGroups[2].clear();
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not open %s",
              __FILE__, __LINE__, path);
        return;
    }
    int group = 0;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Group"))
        {
            group = NO_KEY_GROUP;
            while (reader.ReadValue())
            {
                if (reader.IsValue("group_num"))
                    group = reader.GetValueInt(0);
                else if (reader.IsValue("name"))
                {
                    // The store is skipped when group is outside the array: group is -1 until
                    // group_num was read, and a group number above 2 is past its end.
                    int const nameIDs = reader.GetValueInt(0);
                    if (group >= 0 && group < KEY_GROUP_COUNT)
                        m_GroupNameIDs[group] = nameIDs;
                }
            }
            if (group == 1)
            {
                // Group 1 opens with the fixed row of the left mouse button ("SELECT / MOVE"),
                // which cannot be rebound.
                KeyRow caption = KeyRow();
                caption.Primary.NicknameID = 0;
                caption.Primary.VirtualKey = MOUSE_KEY_BUTTON0;
                caption.Primary.Modifiers = 0;
                caption.NameIDs = IDS_SELECT_MOVE;
                caption.InfoIDs = IDS_SELECTS_TARGET_TURNS_SHIP;
                caption.CommandID = 0;
                caption.BindingKind = KEY_BINDING_PRIMARY_ONLY;
                caption.Editable = 0;
                m_KeyGroups[1].push_back(caption);
            }
        }
        if (!reader.IsHeader("Key"))
            continue;

        int commandID = NO_KEY_COMMAND;
        while (reader.ReadValue())
        {
            if (reader.IsValue("id"))
            {
                char const* const nickname = reader.GetValueString();
                if (MsvcrtAtoi(nickname) == NO_KEY_COMMAND)
                {
                    commandID = NO_KEY_COMMAND;
                }
                else
                {
                    KeyCmd* const cmd = FindKeyCmdByNickname(nickname);
                    if (cmd != nullptr)
                        commandID = (int)cmd->NicknameID;
                }
            }
            else if (reader.IsValue("name"))
            {
                reader.GetValueInt(0);
            }
        }
        AddKeyRow(commandID, group);
    }
    reader.Close();
}

// Keep blank rows in the list and lock the Pause command against rebinding.
// Retail: 0x004af5c0
void CNNPreferences::AddKeyRow(int commandID, int category)
{
    if (category < 0 || category >= KEY_GROUP_COUNT)
        return;
    KeyRow row = KeyRow();
    row.Editable = 1;
    int nameIDs = NO_KEY_ROW_IDS;
    int infoIDs = NO_KEY_ROW_IDS;
    if (commandID >= 0)
    {
        unsigned const id = (unsigned)commandID;
        KeyBindingLookup lookup;
        lookup.NicknameID = 0;
        lookup.VirtualKey = 0;
        lookup.Modifiers = 0;
        if (KeyMapFindPrimaryBinding(id, &lookup))
        {
            row.Primary = lookup;
            KeyBindingLookup altLookup;
            altLookup.NicknameID = 0;
            altLookup.VirtualKey = 0;
            altLookup.Modifiers = 0;
            bool const alt = KeyMapFindAltBinding(id, &altLookup);
            row.Alt = altLookup;
            row.BindingKind = alt ? KEY_BINDING_PRIMARY_AND_ALT : KEY_BINDING_PRIMARY_ONLY;
        }
        else
        {
            row.Primary.NicknameID = lookup.NicknameID;
            row.BindingKind = KEY_BINDING_NO_PRIMARY;
        }
        if (FindKeyCmdByID(id) != nullptr)
        {
            if (FindKeyCmdByID(id)->IDsName != 0)
            {
                nameIDs = (int)FindKeyCmdByID(id)->IDsName;
                if (id == USER_PAUSE)
                    row.Editable = 0;
            }
            else
            {
                nameIDs = NO_KEY_ROW_IDS;
            }
            if (FindKeyCmdByID(id)->IDsInfo != 0)
                infoIDs = (int)FindKeyCmdByID(id)->IDsInfo;
            else
                infoIDs = NO_KEY_ROW_IDS;
        }
        row.CommandID = id;
    }
    else
    {
        row.BindingKind = KEY_BINDING_NONE;
        row.CommandID = 0;
    }
    row.NameIDs = nameIDs;
    row.InfoIDs = infoIDs;
    m_KeyGroups[category].push_back(row);
}

// Display the scrolled commands, repeating a locked primary binding in both columns.
// Retail: 0x004af900
void CNNPreferences::FillKeyRows(int first)
{
    std::vector<KeyRow> const rows = GetCurGroupRows();
    if ((unsigned)first > (unsigned)((int)rows.size() - PREF_KEY_ROWS))
        return;
    wchar_t name[0x100];
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        bool const inRange =
            (unsigned)(first + index) < (unsigned)GetCurGroupRows().size();
        if (!inRange)
            continue;
        KeyRow const& row = rows[first + index];
        CNNTextControl* const keyText = m_KeyRows[index];
        CNNTextControl* const altText = m_KeyAltRows[index];
        m_CommandRows[index]->SetTextColour(g_NNPaletteCyan);
        m_KeyBtnRows[index]->SetEdgeMask(WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT);
        if (row.Editable != 0)
        {
            keyText->SetTextColour(g_NNPaletteCyan);
            altText->SetTextColour(g_NNPaletteCyan);
        }
        else
        {
            keyText->SetTextColour(g_NNPaletteGrey);
            altText->SetTextColour(g_NNPaletteGrey);
        }
        if (row.BindingKind == KEY_BINDING_PRIMARY_ONLY)
        {
            KeyMapFormatBindingName(&row.Primary, name, _countof(name));
            keyText->SetText(name);
            altText->SetText(row.Editable != 0 ? L"" : name);
        }
        else if (row.BindingKind == KEY_BINDING_PRIMARY_AND_ALT)
        {
            KeyMapFormatBindingName(&row.Primary, name, _countof(name));
            keyText->SetText(name);
            KeyMapFormatBindingName(&row.Alt, name, _countof(name));
            altText->SetText(name);
        }
        else
        {
            keyText->SetText(L"");
            altText->SetText(L"");
        }
        if (row.NameIDs > 0)
            SetTextIDs(m_CommandRows[index], (unsigned)row.NameIDs);
        else
            m_CommandRows[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(L""), 0);
    }
}

// Capture input for the selected binding and offer Clear only if that slot is bound.
// Retail: 0x004afb80
void CNNPreferences::BeginKeyCapture(int row, bool alt)
{
    std::vector<KeyRow> const rows = GetCurGroupRows();
    KeyRow const& entry = rows[row];
    if (entry.BindingKind == KEY_BINDING_NONE || entry.Editable == 0)
        return;
    m_KeyCapture = 1;
    CWin3D::PushCapture(this);
    m_CaptureRow = entry;
    SetTextIDs(m_DialogText[0], IDS_PRESS_NEW_KEY_FOR);
    SetTextIDs(m_DialogText[1], (unsigned)entry.NameIDs);
    SetTextIDs(m_DialogButtonText[0], IDS_CLEAR);
    SetTextIDs(m_DialogButtonText[1], IDS_DIALOG_CANCEL);
    SetRowsHidden(true);
    m_SetKeyFrame->ShowAndActivate();
    m_DialogText[0]->ShowAndActivate();
    m_DialogText[1]->ShowAndActivate();
    m_DialogCancelButton->ShowAndActivate();
    m_DialogButtonText[1]->ShowAndActivate();
    bool overwrite = false;
    if (alt)
    {
        m_CaptureAlt = 1;
        overwrite = entry.BindingKind == KEY_BINDING_PRIMARY_AND_ALT;
    }
    else
    {
        m_CaptureAlt = 0;
        overwrite = entry.BindingKind != KEY_BINDING_NO_PRIMARY;
    }
    if (overwrite)
    {
        m_OverwriteButton->ShowAndActivate();
        m_DialogButtonText[0]->ShowAndActivate();
    }
}

// One "option = id[, info, default, slider, not_in_game[, min, max]]" line; a lone id is a
// header. With seed the matching perf option (FindPerfOptionByIDs) takes
// float(DefaultValue * 0.01) as its value (its value hook, a no-op in every PerfOption, is not
// modelled). The value is a percentage only for sliders: for a toggle or the difficulty row
// (IDS_DIFFICULTY) it is meaningless, and ApplyPercent (the same call as the seed) overwrites
// it through the row's own setter before anything reads it or the file is written. Only rows
// IDS_GAMMA and IDS_ENVIRONMENT_MAPS on a device lacking the matching ability keep the seed
// (their setters return early).
// Retail: 0x004afd80
void PrefOption::ParseLine(INIReader& reader, bool seed)
{
    unsigned const count = reader.GetNumParameters();
    ID = reader.GetValueInt(0);
    if (count > 1)
    {
        InfoIDs = reader.GetValueInt(1);
        DefaultValue = reader.GetValueInt(2);
        Slider = (unsigned char)reader.GetValueBool(3);
        DisabledInGame = (unsigned char)reader.GetValueBool(4);
        if (count > 5)
        {
            Minimum = reader.GetValueInt(5);
            Maximum = reader.GetValueInt(6);
        }
    }
    else
    {
        Header = 1;
    }
    if (!seed)
        return;
    PerfOption* const perf = FindPerfOptionByIDs(ID);
    if (perf == nullptr)
        return;
    perf->Value = (float)(DefaultValue * UNIT_PER_PERCENT);
}

// Helpers local to this file.
namespace
{
    PrefOption BlankOption()
    {
        PrefOption option;
        option.ID = OPTION_FIELD_UNSET;
        option.InfoIDs = OPTION_FIELD_UNSET;
        option.DefaultValue = OPTION_FIELD_UNSET;
        option.Minimum = OPTION_FIELD_UNSET;
        option.Maximum = OPTION_FIELD_UNSET;
        option.Slider = 0;
        option.DisabledInGame = 0;
        option.Header = 0;
        return option;
    }

    // One [Interface] / [Audio] / [Video] section: its options, then blank rows up to 15 when
    // it had 14 or fewer.
    void ReadOptSection(INIReader& reader, std::vector<PrefOption>& options, bool seed)
    {
        int count = 0;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("option"))
                continue;
            PrefOption option = BlankOption();
            option.ParseLine(reader, seed);
            ++count;
            options.push_back(option);
        }
        if (count > PREF_OPTION_ROWS)
            return;
        for (int pad = PREF_OPTION_ROWS + 1 - count; pad != 0; --pad)
            options.push_back(BlankOption());
    }
} // namespace

// Append the option sections. Initial setup also applies the values seeded while parsing.
// Retail: 0x004afe30
bool CNNPreferences::LoadOptList(char const* path)
{
    // The vectors are appended to, never cleared.
    INIReader reader;
    bool const opened = reader.Open(path, false);
    if (!opened)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not open %s",
              __FILE__, __LINE__, path);
        return opened;
    }
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Interface"))
            ReadOptSection(reader, m_InterfaceOptions, m_SeedMode != 0);
        if (reader.IsHeader("Audio"))
            ReadOptSection(reader, m_AudioOptions, m_SeedMode != 0);
        if (reader.IsHeader("Video"))
            ReadOptSection(reader, m_VideoOptions, m_SeedMode != 0);
    }
    reader.Close();
    if (m_SeedMode != 0)
        ApplyChangedPerfOptions();
    return opened;
}

// Remember the displayed settings for Cancel and stop the audio previews.
// Retail: 0x004b0530
void CNNPreferences::TakeSnapshot()
{
    // The current value of each of the 14 rows (headers -1, sliders their scroll value, toggles
    // 0/1), then the five preview sounds stop. The row copy is a local that is only overwritten
    // on the three option pages; it is seeded once (ID -1, bytes 0).
    if (m_SeedMode != 0)
        return;
    PrefOption row = BlankOption();
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        if (m_CurPage == PREF_PAGE_INTERFACE)
            row = m_InterfaceOptions[index];
        else if (m_CurPage == PREF_PAGE_VIDEO)
            row = m_VideoOptions[index];
        else if (m_CurPage == PREF_PAGE_AUDIO)
            row = m_AudioOptions[index];
        if (row.Header != 0)
        {
            m_Snapshot[index] = SNAPSHOT_HEADER_ROW;
        }
        else if (row.Slider != 0)
        {
            CUIScroll* const scroll =
                row.ID == IDS_RESOLUTION ? m_VideoModeCycle : m_OptScroll[index];
            unsigned const value = (unsigned)scroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0);
            m_Snapshot[index] = (float)(long long)value;
        }
        else
        {
            unsigned value = 0;
            m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&value), 0);
            int on = 1;
            if ((double)(long long)value < TOGGLE_ON_THRESHOLD)
                on = 0;
            m_Snapshot[index] = (float)on;
        }
    }
    StopUISoundSlot(UI_SOUND_VOICE_TEST);
    StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
    StopUISoundSlot(UI_SOUND_MUSIC_TEST);
    StopUISoundSlot(UI_SOUND_INTERFACE_TEST);
    StopUISoundSlot(UI_SOUND_AMBIANCE_TEST);
}

// Preview any pending display mode before asking whether to keep the settings.
// Retail: 0x004b2540
void CNNPreferences::ShowConfirmDialog(bool show)
{
    if (m_Creating != 0)
        return;
    m_ConfirmMode = (unsigned char)show;
    if (!show)
    {
        m_DialogText[0]->HideAndDeactivate();
        m_DialogText[1]->HideAndDeactivate();
        m_DialogText[2]->HideAndDeactivate();
        m_DialogButtonText[0]->HideAndDeactivate();
        m_DialogButtonText[1]->HideAndDeactivate();
        m_OverwriteButton->HideAndDeactivate();
        m_DialogCancelButton->HideAndDeactivate();
        m_SetKeyFrame->HideAndDeactivate();
        SetRowsHidden(false);
        return;
    }
    if (m_CurWidth != m_SelWidth || m_CurHeight != m_SelHeight || m_CurColor32 != m_SelColor32)
    {
        if (TryApplyVideoMode(m_SelWidth, m_SelHeight, m_SelColor32))
        {
            m_VideoConfirm = 1;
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
    SetTextIDs(m_DialogButtonText[0], IDS_YES);
    SetTextIDs(m_DialogButtonText[1], IDS_NO);
}

// Restore the key map or page settings before continuing the requested page change.
// Retail: 0x004b2700
void CNNPreferences::CancelChanges()
{
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        char const* const userPath = EnsureUserKeyMapPath();
        char const* const defaultPath = GetKeyMapINIRelPath();
        if (LoadUserKeyMapINI(userPath) < 1)
            LoadUserKeyMapINI(defaultPath);
        LoadKeyList(KEY_LIST_PATH);
        FillKeyRows((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0));
    }
    else
    {
        if (m_VideoConfirm != 0)
        {
            TryApplyVideoMode(m_CurWidth, m_CurHeight, m_CurColor32);
            m_SelColor32 = m_CurColor32;
            m_VideoConfirm = 0;
            m_SelWidth = m_CurWidth;
            m_SelHeight = m_CurHeight;
            RefreshRows(IDS_RESOLUTION);
        }
        Revert(true);
    }
    FinishPageConfirmation();
}

// Helpers local to this file.
namespace
{
    // The perf-option write every setter here uses: Value = value (the value hook, a no-op for
    // every option, is not modelled -- see PerfOption), then when Applied differs from Value
    // (equal skips, unordered applies) Applied = Value and Apply.
    void SetPerfOptionValue(PerfOption* option, float value)
    {
        option->Value = value;
        if (option->Applied == option->Value)
            return;
        option->Applied = option->Value;
        if (option->Apply != nullptr)
            option->Apply(option->Value);
    }

    char const OPT_LIST_PATH[] = "../Data/interface/optlist.ini";
} // namespace

// The widget the "m_OptToggleText[row]" slot resolves to. Row -1, which the seed, defaults and
// preset paths pass, resolves to the member before the array, the last toggle button.
CWinControl* CNNPreferences::ToggleTextSlot(int row)
{
    if (row >= 0)
        return m_OptToggleText[row];
    return m_OptToggle[PREF_OPTION_ROWS + row];
}

// The Defaults button skips headers. First-run seeding visits every row with a default.
void CNNPreferences::ApplyDefaults(std::vector<PrefOption> const& options, bool skipHeaders)
{
    for (unsigned index = 0; index < options.size(); ++index)
    {
        PrefOption const entry = options[index];
        if ((skipHeaders && entry.Header != 0) || entry.DefaultValue == OPTION_FIELD_UNSET)
            continue;
        if (entry.Slider != 0)
            SetSliderOption(entry.ID, entry.DefaultValue, NO_ROW);
        else
            SetToggleOption(entry.ID, entry.DefaultValue, NO_ROW);
    }
}

// Apply the detail preset after all three pages receive their defaults.
// Retail: 0x004b0370
void CNNPreferences::ApplyPercent(int percent)
{
    // The defaults of the three sections, in the order interface, audio, video.
    ApplyDefaults(m_InterfaceOptions, false);
    ApplyDefaults(m_AudioOptions, false);
    ApplyDefaults(m_VideoOptions, false);

    if (percent == PERCENT_FROM_DEFAULT_GRAPHICS)
        percent = (int)((double)FindPerfOption("default_graphics")->Applied * PERCENT_PER_UNIT);
    SetSliderOption(IDS_DETAIL, percent, NO_ROW);

    SetPerfOptionValue(FindPerfOption("advanced_graphics"), 0.0f);
}

// Seed graphics settings from the machine score without creating the window controls.
// Retail: 0x004a9380
bool CNNPreferences::SeedGraphicsDefaults()
{
    // A bare CNNPreferences (no Create) in seed mode (m_SeedMode) reads optlist.ini, which
    // stores every option's default; then the machine score.
    CNNPreferences* const dialog = new CNNPreferences();
    dialog->m_SeedMode = 1;
    dialog->LoadOptList(OPT_LIST_PATH);
    float const score = ProbeMachineGraphicsLevel();

    // Only "less" returns (unordered goes on). The dialog is not deleted on this path.
    if (score < 0.0f)
        return false;

    PerfOption* const defaultObject = FindPerfOption("default_graphics");
    if (defaultObject != nullptr)
        SetPerfOptionValue(defaultObject, score);
    PerfOption* const general = FindPerfOption("general_graphics");
    if (general != nullptr)
        SetPerfOptionValue(general, score);
    PerfOption* const advanced = FindPerfOption("advanced_graphics");
    if (advanced != nullptr)
        SetPerfOptionValue(advanced, 0.0f);

    dialog->ApplyPercent((int)((double)score * PERCENT_PER_UNIT));
    delete dialog;
    return true;
}

// Apply linked options too. A negative row suppresses local feedback such as audio previews.
// Retail: 0x004b1450
void CNNPreferences::SetSliderOption(int id, int value, int row)
{
    if (id == IDS_GAMMA || id == IDS_ENVIRONMENT_MAPS)
    {
        // Gamma (ability 1) and environment maps (ability 8) need the device; without it the call
        // ends here, with no dirty update.
        unsigned long ability = 0;
        DALib::g_Pipeline->QueryDeviceAbility(
            id == IDS_GAMMA ? Render::DEVICE_ABILITY_FULLSCREEN_GAMMA
                            : Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS,
            &ability);
        if (ability == 0)
            return;
    }

    PerfOption* const option = FindPerfOptionByIDs(id);
    if (option != nullptr && id != IDS_DIFFICULTY)
    {
        float const scaled = (float)((double)value * UNIT_PER_PERCENT);
        SetPerfOptionValue(option, scaled);
        // The paired options follow: sfx -> IDS_INTERFACE_VOLUME, music ->
        // IDS_AMBIANCE_VOLUME, asteroids -> IDS_NEBULA_DETAIL and IDS_SUN_EFFECTS.
        if (id == IDS_SOUND_EFFECTS_VOLUME)
        {
            if (s_InterfaceVolumeFollowsSfx)
                SetPerfOptionValue(FindPerfOptionByIDs(IDS_INTERFACE_VOLUME), scaled);
        }
        else if (id == IDS_MUSIC_VOLUME)
        {
            if (s_AmbienceVolumeFollowsMusic)
                SetPerfOptionValue(FindPerfOptionByIDs(IDS_AMBIANCE_VOLUME), scaled);
        }
        else if (id == IDS_SPACE_DETAIL)
        {
            SetPerfOptionValue(FindPerfOptionByIDs(IDS_NEBULA_DETAIL), scaled);
            SetPerfOptionValue(FindPerfOptionByIDs(IDS_SUN_EFFECTS), scaled);
        }
    }

    wchar_t text[0x40];
    if (id == IDS_DIALOGUE_VOLUME)
    {
        if (row >= 0)
            PlayUISoundSlotLooped(UI_SOUND_VOICE_TEST);
    }
    else if (id > (int)IDS_DIALOGUE_VOLUME)
    {
        if (id == IDS_TOTAL_SOUND_ELEMENTS)
        {
            // max_submitted_sounds shows its count.
            swprintf(text, _countof(text), L"%d", value);
            if (row >= 0)
                m_SmallText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
        }
        else if (id == IDS_DETAIL)
        {
            // The graphics preset drives every video row that has a range.
            for (unsigned index = 0; index < m_VideoOptions.size(); ++index)
            {
                PrefOption const entry = m_VideoOptions[index];
                if (entry.Minimum == OPTION_FIELD_UNSET || entry.ID == IDS_DETAIL)
                    continue;
                if (entry.Slider != 0)
                {
                    if (value <= entry.Minimum)
                    {
                        SetSliderOption(entry.ID, 0, NO_ROW);
                    }
                    else if (value >= entry.Maximum)
                    {
                        SetSliderOption(entry.ID, SLIDER_PERCENT_MAX, NO_ROW);
                    }
                    else
                    {
                        double const scale = (double)SLIDER_PERCENT_MAX / (double)(entry.Maximum - entry.Minimum);
                        SetSliderOption(entry.ID,
                                        (int)(scale * (double)(value - entry.Minimum)),
                                        NO_ROW);
                    }
                }
                else
                {
                    SetToggleOption(entry.ID, (value >= entry.Minimum && value <= entry.Maximum) ? 1 : 0, NO_ROW);
                }
            }
            // general_graphics follows the preset.
            SetPerfOptionValue(FindPerfOption("general_graphics"),
                               (float)((double)value * UNIT_PER_PERCENT));
            if (m_SeedMode != 0)
            {
                RefreshRows(IDS_DETAIL);
            }
            else
            {
                m_ApplyingPreset = 1;
                RefreshRows(REFRESH_ALL_ROWS);
                m_ApplyingPreset = 0;
            }
        }
        else if (id == IDS_INTERFACE_VOLUME)
        {
            if (row >= 0)
                PlayUISoundSlotLooped(UI_SOUND_INTERFACE_TEST);
        }
        else if (id == IDS_AMBIANCE_VOLUME)
        {
            if (row >= 0)
                PlayUISoundSlotLooped(UI_SOUND_AMBIANCE_TEST);
        }
    }
    else
    {
        switch (id)
        {
        case IDS_GAMMA:
        {
            // Gamma.
            swprintf(text, _countof(text), L"%3.2f", (double)value * (double)0.01f);
            if (row >= 0)
                m_SmallText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
            break;
        }
        case IDS_RESOLUTION:
        {
            // The video mode cycle; a negative value ends the call (no dirty update).
            if (value < 0)
                return;
            int match = 0;
            for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
            {
                if (m_CycleIndex[mode] == value)
                    match = mode;
            }
            PrefVideoMode const found = m_Modes[match];
            m_SelWidth = found.Width;
            m_SelHeight = found.Height;
            swprintf(text, _countof(text), L"%d x %d", found.Width, found.Height);
            if (m_BigVram != 0)
            {
                m_SelColor32 = (unsigned char)(found.Bpp == 32);
                // The buffer is copied first, then formatted from the copy.
                wchar_t size[0x40];
                wcscpy(size, text);
                swprintf(text, _countof(text), m_SelColor32 != 0 ? L"%ls x 32" : L"%ls x 16", size);
            }
            if (row >= 0)
            {
                m_VideoModeText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
                RefreshRows(IDS_APPLY_RESOLUTION_CHANGE);
            }
            break;
        }
        case IDS_SOUND_EFFECTS_VOLUME:
            if (row >= 0)
                PlayUISoundSlotLooped(UI_SOUND_EFFECTS_TEST);
            break;
        case IDS_MUSIC_VOLUME:
        {
            if (row < 0)
                break;

            // The music preview plays only when no background music plays (none is bound, or
            // it has ended).
            if (!IsClientBackgroundMusicPlaying())
                PlayUISoundSlotLooped(UI_SOUND_MUSIC_TEST);
            break;
        }
        case IDS_DIFFICULTY:
        {
            // DIFFICULTY_SCALE = value * 0.5, only when it differs from
            // PERF_SLOT_DIFFICULTY_SCALE; then the server hears of it. The option is not
            // null-tested.
            float const scale = (float)((double)value * DIFFICULTY_SCALE_PER_LEVEL);
            if (GetPerfOptionSlot(PERF_SLOT_DIFFICULTY_SCALE) != scale)
            {
                SetPerfOptionValue(option, scale);
                unsigned const connection = GetPlayerConnectionID();
                if (g_Server != nullptr && connection != 0)
                    g_Server->ReqDifficultyScale(scale, connection);
            }
            if (row < 0)
                break;

            // A value outside 0..3 blanks the buffer.
            text[0] = 0;
            if ((unsigned)value <= MAX_DIFFICULTY_LEVEL)
                GetIDsStringWWithRawFallback(IDS_DIFFICULTY_GOD_MODE + (unsigned)value, text, (int)_countof(text));
            m_SmallText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
            break;
        }
        default:
            break;
        }
    }

    UpdateDirty(NO_CHANGED_OPTION, NO_CHANGED_VALUE);
}

// Save the current display mode and start a ten-second countdown after switching.
// Retail: 0x004b1c00
bool CNNPreferences::TryApplyVideoMode(int width, int height, unsigned char color32)
{
    // Works on a copy of g_Display. The mode is chosen by its width and height, since the list
    // can hold two modes of one width.
    RenderMode mode = g_Display;
    m_CurWidth = mode.Width;
    m_CurHeight = mode.Height;
    m_CurColor32 = (unsigned char)(mode.ColorBpp == 32);
    int const bpp = color32 != 0 ? 32 : 16;
    mode.Width = 0;
    mode.Height = 0;
    mode.ColorBpp = bpp;
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        if (m_ModeAvail[index] == 0)
            continue;
        if (m_Modes[index].Width != width || m_Modes[index].Height != height || m_Modes[index].Bpp != bpp)
            continue;
        FindVideoMode(&mode, m_Modes[index].Width, m_Modes[index].Height, OUT_MODE_BPP);
        if (m_InGame == 0)
            ResetGameflowRoomLetterbox();
    }
    if (mode.Width == 0 || mode.Height == 0)
        return false;
    SetRenderModeWithFallback(g_ClientGlobals.Window, &mode);
    m_ConfirmCountdown = VIDEO_CONFIRM_SECONDS;
    return true;
}

// The Apply Resolution button also comes through here and opens a timed confirmation.
// Retail: 0x004b1d20
void CNNPreferences::SetToggleOption(int id, int value, int row)
{
    if (id == IDS_GAMMA || id == IDS_ENVIRONMENT_MAPS)
    {
        unsigned long ability = 0;
        DALib::g_Pipeline->QueryDeviceAbility(
            id == IDS_GAMMA ? Render::DEVICE_ABILITY_FULLSCREEN_GAMMA
                            : Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS,
            &ability);
        if (ability == 0)
            return;
    }

    // Only "greater than 0.999" is on.
    int const on = (double)value > TOGGLE_ON_THRESHOLD ? 1 : 0;
    PerfOption* const option = FindPerfOptionByIDs(id);
    if (option != nullptr)
    {
        SetPerfOptionValue(option, (float)on);
        if (m_SeedMode == 0)
        {
            wchar_t text[0x40];
            GetIDsStringWWithRawFallback(on != 0 ? IDS_TIP_ENABLED : IDS_TIP_DISABLED, text, (int)_countof(text));
            ToggleTextSlot(row)->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
        }
    }

    if (id == IDS_APPLY_RESOLUTION_CHANGE)
    {
        // "Apply video mode" -- ask to keep it, or redraw the rows.
        if (TryApplyVideoMode(m_SelWidth, m_SelHeight, m_SelColor32))
        {
            m_VideoConfirm = 1;
            wchar_t text[0x40];
            GetIDsStringWWithRawFallback(IDS_CONFIRM_KEEP_SETTINGS, text, (int)_countof(text));
            m_DialogText[0]->SetText(text);
            GetIDsStringWWithRawFallback(IDS_REVERTING_IN, text, (int)_countof(text));
            m_DialogText[1]->SetText(text);
            ShowKeyDialog();
            for (int index = 0; index < PREF_OPTION_ROWS; ++index)
                m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 0, 0);
        }
        else
        {
            RefreshRows(REFRESH_ALL_ROWS);
        }
    }

    UpdateDirty(id, (float)on);
}

// Enable Cancel for a pending mode or a changed page. The current toggle uses reversed logic.
// Retail: 0x004b1f30
void CNNPreferences::UpdateDirty(int id, float value)
{
    // A pending video mode, or any row that no longer matches its snapshot, makes the page
    // dirty.
    if (m_SeedMode != 0)
        return;
    bool found = m_CurWidth != m_SelWidth || m_CurHeight != m_SelHeight || m_CurColor32 != m_SelColor32;
    // The row copy: ID -1 and the three bytes 0 before the loop, overwritten only on the three
    // option pages.
    PrefOption row = BlankOption();
    for (int index = 0; index < PREF_OPTION_ROWS && !found; ++index)
    {
        if (m_CurPage == PREF_PAGE_INTERFACE)
            row = m_InterfaceOptions[index];
        else if (m_CurPage == PREF_PAGE_VIDEO)
            row = m_VideoOptions[index];
        else if (m_CurPage == PREF_PAGE_AUDIO)
            row = m_AudioOptions[index];
        if (row.Header != 0)
            continue;
        if (row.Slider != 0)
        {
            if (row.ID == IDS_RESOLUTION)
                continue;
            // The scroll value is widened as an unsigned qword before ftol.
            unsigned const scrollValue = (unsigned)m_OptScroll[index]->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0);
            if ((int)m_Snapshot[index] != (int)(long long)scrollValue)
                found = true;
            continue;
        }
        // Toggles count only while visible.
        if (!m_OptToggle[index]->HasFlag(WIN3D_VISIBLE))
            continue;
        if (row.ID == id)
        {
            // Equal marks it, the reverse of the other toggles (unequal or unordered skips).
            if (m_Snapshot[index] == value)
                found = true;
            continue;
        }
        unsigned state = 0;
        m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
        int const on = (double)(long long)state > TOGGLE_ON_THRESHOLD ? 1 : 0;
        if ((float)on != m_Snapshot[index])
            found = true;
    }

    m_Dirty = (unsigned char)found;
    m_CancelText->SetTextColour(found ? g_NNPaletteCyan : g_NNPaletteGrey);
    m_CancelButton->SetUseColour((unsigned char)(!found));
    m_CancelButton->AssignButtonState(WIRE_BUTTON_ENABLED, found);
}

// Helpers local to this file.
namespace
{
    // The rollover record ShowRowTip shows in two places.
    void ShowRowTipRecord(int infoIDs)
    {
        ToolTipHoverInfo record;
        record.Reset();
        record.IDs = infoIDs;
        record.IDsAlt = infoIDs;
        NNRolloverShowHoverAtGlobal(&record, 0.0f, 0.2f);
    }
} // namespace

// Retail: 0x004b2130
void CNNPreferences::ShowRowTip(int row)
{
    // The row's info ids in the rollover.
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        int const first = (int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0);
        // A group outside 0..2 gives 0. SelectGroup only ever stores 0..2.
        int infoIDs = 0;
        switch (m_CurGroup)
        {
        case 0: infoIDs = m_KeyGroups[0][first + row].InfoIDs; break;
        case 1: infoIDs = m_KeyGroups[1][first + row].InfoIDs; break;
        case 2: infoIDs = m_KeyGroups[2][first + row].InfoIDs; break;
        default: break;
        }
        if (infoIDs > 0)
            ShowRowTipRecord(infoIDs);
        return;
    }
    PrefOption entry;
    if (m_CurPage == PREF_PAGE_INTERFACE)
        entry = m_InterfaceOptions[row];
    else if (m_CurPage == PREF_PAGE_VIDEO)
        entry = m_VideoOptions[row];
    else if (m_CurPage == PREF_PAGE_AUDIO)
        entry = m_AudioOptions[row];
    else
        return;
    if (entry.InfoIDs <= 0 || m_KeyCapture != 0 || m_VideoConfirm != 0)
        return;
    ShowRowTipRecord(entry.InfoIDs);
}

// Give each available display mode a consecutive position in the resolution control.
// Retail: 0x004b2440
void CNNPreferences::ProbeModes(int)
{
    // The argument is not read.
    unsigned long videoMemory = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &videoMemory);
    videoMemory >>= MEGABYTE_SHIFT;
    m_BigVram = (unsigned char)(videoMemory >= SMALL_VIDEO_MEMORY_MB + 1);

    // Enumerate the driver's modes once.
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
        m_ModeAvail[index] = 0;
    unsigned int count = 0;
    DALib::g_Pipeline->GetDisplayModeCount(&count);
    for (unsigned int index = 0; index < count; ++index)
    {
        PipelineDisplayMode mode;
        if (!ReadDisplayMode(index, mode))
            continue;
        int const bpp = (int)PixelFormatGetDesc(mode.Format)->Bpp;
        for (int slot = 0; slot < PREF_VIDEO_MODE_COUNT; ++slot)
        {
            PrefVideoMode const& entry = m_Modes[slot];
            if (entry.Width == mode.Width && entry.Height == mode.Height && entry.Bpp == bpp)
                m_ModeAvail[slot] = 1;
        }
    }

    // Keep the control in menu order regardless of the driver's enumeration order.
    m_ModeCount = 0;
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        m_CycleIndex[index] = NOT_IN_CYCLE;
        if (m_ModeAvail[index] == 0)
            continue;
        // 32-bit modes need more than 16 MB of video memory.
        if (m_BigVram == 0 && m_Modes[index].Bpp != 16)
        {
            m_ModeAvail[index] = 0;
            continue;
        }
        m_CycleIndex[index] = m_ModeCount;
        ++m_ModeCount;
    }
}

// Restore sliders from the snapshot and pass the opposite state for visible toggle labels.
// Retail: 0x004b06a0
void CNNPreferences::Revert(bool apply)
{
    // Every row that moved away from its snapshot goes back; with apply the widgets follow and
    // the row index is passed on.
    if (m_SeedMode != 0)
        return;
    PrefOption row = BlankOption();
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        if (m_CurPage == PREF_PAGE_INTERFACE)
            row = m_InterfaceOptions[index];
        else if (m_CurPage == PREF_PAGE_VIDEO)
            row = m_VideoOptions[index];
        else if (m_CurPage == PREF_PAGE_AUDIO)
            row = m_AudioOptions[index];
        if (row.Header != 0)
            continue;
        if (row.Slider != 0)
        {
            if (row.ID == IDS_RESOLUTION)
            {
                // Back to the current video mode, every matching entry (width, height and 32-bit
                // flag).
                if (m_CurWidth == m_SelWidth && m_CurHeight == m_SelHeight && m_CurColor32 == m_SelColor32)
                    continue;
                for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
                {
                    if (m_ModeAvail[mode] == 0 || m_Modes[mode].Width != m_CurWidth ||
                        m_Modes[mode].Height != m_CurHeight)
                        continue;
                    if ((int)m_CurColor32 != (m_Modes[mode].Bpp == 32 ? 1 : 0))
                        continue;
                    if (apply)
                    {
                        m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_CycleIndex[mode], 0);
                        SetSliderOption(IDS_RESOLUTION, m_CycleIndex[mode], index);
                    }
                    else
                    {
                        SetSliderOption(IDS_RESOLUTION, m_CycleIndex[mode], NO_ROW);
                    }
                }
                continue;
            }
            // The scroll value is widened as a qword; equal skips.
            unsigned const scrollValue = (unsigned)m_OptScroll[index]->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0);
            if ((double)(long long)scrollValue == (double)m_Snapshot[index])
                continue;
            int const restored = (int)m_Snapshot[index];
            if (apply)
            {
                m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)restored, 0);
                SetSliderOption(row.ID, restored, index);
            }
            else
            {
                SetSliderOption(row.ID, restored, NO_ROW);
            }
            continue;
        }
        // Toggles only while their text is visible.
        if (!m_OptToggleText[index]->HasFlag(WIN3D_VISIBLE))
            continue;
        // "Less than 0.999" (and unordered) is off; the button and the option get the opposite.
        int const on = (double)m_Snapshot[index] >= TOGGLE_ON_THRESHOLD ? 1 : 0;
        int const state = on == 0 ? 1 : 0;
        m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, (uintptr_t)state, 0);
        SetToggleOption(row.ID, state, apply ? index : NO_ROW);
    }
    StopUISoundSlot(UI_SOUND_VOICE_TEST);
    StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
    StopUISoundSlot(UI_SOUND_MUSIC_TEST);
    StopUISoundSlot(UI_SOUND_INTERFACE_TEST);
    StopUISoundSlot(UI_SOUND_AMBIANCE_TEST);
}

// The colour / state block RefreshRows writes per row, greyed or live.
void CNNPreferences::SetOptionRowGreyed(int index, bool greyed)
{
    ColorRGBA8 const colour = greyed ? g_NNPaletteGrey : g_NNPaletteCyan;
    m_OptText[index]->SetTextColour(colour);
    m_SmallButtonText[index]->SetTextColour(colour);
    CWireButtonControl* const smallObject = m_SmallButton[index];
    if (greyed)
    {
        smallObject->SetUseColour(1);
        smallObject->ClearButtonState(WIRE_BUTTON_ENABLED);
    }
    else
    {
        smallObject->SetUseColour(0);
        smallObject->SetButtonState(WIRE_BUTTON_ENABLED);
    }
    m_OptToggleText[index]->SetTextColour(colour);
    CNNButtonControl* const toggle = m_OptToggle[index];
    if (greyed)
    {
        toggle->SetUseColour(1);
        toggle->SetButtonOptionBits((unsigned char)(toggle->GetButtonOptionBits() & ~BUTTON_ENABLED));
    }
    else
    {
        toggle->SetUseColour(0);
        toggle->SetButtonOptionBits((unsigned char)(toggle->GetButtonOptionBits() | BUTTON_ENABLED));
    }
    m_ScrollTextLeft[index]->SetTextColour(colour);
    m_ScrollTextRight[index]->SetTextColour(colour);
    m_SmallText[index]->SetTextColour(colour);
    m_OptScroll[index]->SetCustomColorField(greyed);
    m_OptScroll[index]->SetActiveField(!greyed);
}

// The video mode cycle, its boxes and its text moved to row index and set to the current
// display mode.
void CNNPreferences::MoveVideoModeCycleToRow(int index)
{
    float const y = (float)((double)(-index) * (double)OPTION_ROW_PITCH);
    SetPosition3(m_VideoModeCycle, 0.0f, y, 0.0f);
    float const y2 = y + y;
    SetPosition3(m_VideoTextFrame, 0.0f, y2, 0.0f);
    SetPosition3(m_VideoCycleFrame, 0.0f, y2, 0.0f);
    SetPosition3(m_VideoModeText, 0.0f, y, 0.0f);
    m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(m_ModeCount - 1));

    // The current display mode's entry by width, height and colour depth (the last match wins).
    wchar_t modeText[0x40];
    bool found = false;
    for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
    {
        if (m_ModeAvail[mode] == 0)
            continue;
        if (g_Display.Width != m_Modes[mode].Width || g_Display.Height != m_Modes[mode].Height ||
            g_Display.ColorBpp != m_Modes[mode].Bpp)
            continue;
        m_CurWidth = m_Modes[mode].Width;
        m_CurHeight = m_Modes[mode].Height;
        m_SelWidth = m_Modes[mode].Width;
        m_SelHeight = m_Modes[mode].Height;
        m_SelColor32 = (unsigned char)(m_Modes[mode].Bpp == 32);
        swprintf(modeText, _countof(modeText), L"%d x %d", m_Modes[mode].Width, m_Modes[mode].Height);
        m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_CycleIndex[mode], 0);
        found = true;
    }
    if (!found)
    {
        // None: the display's own size, cycle at 0.
        m_CurWidth = g_Display.Width;
        m_CurHeight = g_Display.Height;
        m_SelWidth = g_Display.Width;
        m_SelHeight = g_Display.Height;
        m_SelColor32 = (unsigned char)(g_Display.ColorBpp == 32);
        swprintf(modeText, _countof(modeText), L"%d x %d", g_Display.Width, g_Display.Height);
        m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_VALUE, 0, 0);
    }
    if (m_BigVram != 0)
    {
        // The buffer is copied first, then formatted from the copy.
        wchar_t size[0x40];
        wcscpy(size, modeText);
        swprintf(modeText, _countof(modeText), m_SelColor32 != 0 ? L"%ls x 32" : L"%ls x 16", size);
    }
    m_VideoModeText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(modeText), 0);
    m_VideoModeCycle->ShowAndActivate();
    m_VideoTextFrame->ShowAndActivate();
    m_VideoCycleFrame->ShowAndActivate();
    m_VideoModeText->ShowAndActivate();
}

// The "apply" button of row index, live while a different mode is selected.
void CNNPreferences::ShowApplyResolutionButton(int index)
{
    wchar_t text[0x40];
    m_SmallButton[index]->ShowAndActivate();
    m_SmallButtonText[index]->ShowAndActivate();
    GetIDsStringWWithRawFallback(IDS_APPLY, text, (int)_countof(text));
    m_SmallButtonText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
    if (m_SelWidth == m_CurWidth && m_SelHeight == m_CurHeight && m_SelColor32 == m_CurColor32)
    {
        m_SmallButtonText[index]->SetTextColour(g_NNPaletteGrey);
        m_SmallButton[index]->SetUseColour(1);
        m_SmallButton[index]->ClearButtonState(WIRE_BUTTON_ENABLED);
    }
    else
    {
        m_SmallButtonText[index]->SetTextColour(g_NNPaletteCyan);
        m_SmallButton[index]->SetUseColour(0);
        m_SmallButton[index]->SetButtonState(WIRE_BUTTON_ENABLED);
    }
}

// Difficulty 0..3 from DIFFICULTY_SCALE * 2 in row index (the option is not null-tested
// here).
void CNNPreferences::ShowDifficultyRow(int index, PerfOption const* option)
{
    float const applied = option->Applied;
    m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_RANGE, 0, MAX_DIFFICULTY_LEVEL);
    int const level = (int)((double)applied + (double)applied);
    m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)level, 0);
    m_OptScroll[index]->ShowAndActivate();
    // The four names from IDS_DIFFICULTY_GOD_MODE. Any other level blanks the buffer.
    wchar_t levelText[0x40];
    levelText[0] = 0;
    if ((unsigned)level <= MAX_DIFFICULTY_LEVEL)
        GetIDsStringWWithRawFallback(IDS_DIFFICULTY_GOD_MODE + (unsigned)level, levelText, (int)_countof(levelText));
    m_SmallText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(levelText), 0);
    m_SmallText[index]->ShowAndActivate();
}

// Row index as the voice count slider: max_submitted_sounds, sound_elements_min to
// sound_elements_max.
void CNNPreferences::ShowSoundElementsRow(int index)
{
    m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_RANGE, (uintptr_t)s_SoundElementsMin,
                                    (uintptr_t)s_SoundElementsMax);
    float const count = (float)GetMaxSubmittedSounds();
    m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)(int)count, 0);
    m_OptScroll[index]->ShowAndActivate();
    wchar_t countText[0x40];
    swprintf(countText, _countof(countText), L"%1.0f", (double)count);
    m_SmallText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(countText), 0);
    m_SmallText[index]->ShowAndActivate();
}

// Row index as the graphics preset row, with a longer slider and a larger caption.
void CNNPreferences::ShowDetailPresetRow(int index)
{
    m_OptScroll[index]->SetSize(0.353f, 0.018f);
    SetPosition3(m_OptScroll[index], -0.11f, 0.0f, 0.0f);
    if (m_ApplyingPreset == 0)
    {
        PerfOption* const general = FindPerfOption("general_graphics");
        m_OptScroll[index]->SetProperty(
            SCROLL_PROP_SET_VALUE, (uintptr_t)(int)((double)general->Applied * PERCENT_PER_UNIT), 0);
    }
    m_OptScroll[index]->ShowAndActivate();
    m_OptText[index]->SetWidth(0.185f);
    m_OptText[index]->SetFontByName("PageHeader");
}

// Refresh one option or the whole page for ID -1. The first row can hold the detail preset.
// Retail: 0x004b0920
void CNNPreferences::RefreshRows(int id)
{
    // Lay the 14 rows of the current page out from its section; id -1 does
    // every row, anything else only the row(s) with that option id.
    if (m_SeedMode == 0)
    {
        // Row 0's slider and caption back to their defaults (the preset row changes them below).
        m_OptScroll[0]->SetSize(0.24f, 0.014f);
        SetPosition3(m_OptScroll[0], 0.0f, 0.0f, 0.0f);
        m_OptText[0]->SetFontByName("SubHeader");
        m_OptText[0]->SetWidth(0.215f);
    }

    PrefOption row = BlankOption();
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        bool disabled = false;
        if (m_SeedMode == 0)
            m_OptToggle[index]->SetButtonOptionBits((unsigned char)(m_OptToggle[index]->GetButtonOptionBits() | BUTTON_ENABLED));
        // Only the id and the three bytes are reset; pages 1..3 copy the row.
        row.ID = OPTION_FIELD_UNSET;
        row.Slider = 0;
        row.DisabledInGame = 0;
        row.Header = 0;
        if (m_CurPage == PREF_PAGE_INTERFACE || m_CurPage == PREF_PAGE_VIDEO || m_CurPage == PREF_PAGE_AUDIO)
        {
            if (m_CurPage == PREF_PAGE_INTERFACE)
                row = m_InterfaceOptions[index];
            else if (m_CurPage == PREF_PAGE_VIDEO)
                row = m_VideoOptions[index];
            else
                row = m_AudioOptions[index];
            if (row.ID == IDS_GAMMA || row.ID == IDS_ENVIRONMENT_MAPS)
            {
                unsigned long ability = 0;
                DALib::g_Pipeline->QueryDeviceAbility(
                    row.ID == IDS_GAMMA ? Render::DEVICE_ABILITY_FULLSCREEN_GAMMA
                                        : Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS,
                    &ability);
                disabled = ability == 0;
            }
            else if (row.ID == IDS_16_BIT_DITHER)
            {
                // Dithering is pointless in 32-bit colour.
                disabled = g_Display.ColorBpp == 32;
            }
            else if (row.ID == IDS_DIFFICULTY)
            {
                disabled = !SinglePlayer();
            }
        }
        int const rowID = row.ID;
        if (id != REFRESH_ALL_ROWS && id != rowID)
            continue;

        m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_RANGE, 0, SLIDER_PERCENT_MAX);
        m_OptToggle[index]->HideAndDeactivate();
        m_OptTitleText[index]->HideAndDeactivate();
        m_OptScroll[index]->HideAndDeactivate();
        m_SmallText[index]->HideAndDeactivate();
        m_ScrollTextLeft[index]->HideAndDeactivate();
        m_ScrollTextRight[index]->HideAndDeactivate();
        m_SmallButton[index]->HideAndDeactivate();
        m_SmallButtonText[index]->HideAndDeactivate();
        m_OptToggleText[index]->HideAndDeactivate();
        if (rowID == OPTION_FIELD_UNSET)
        {
            m_OptText[index]->HideAndDeactivate();
            continue;
        }

        wchar_t text[0x40];
        if (row.Header != 0)
        {
            // A header row is its title only.
            m_OptText[index]->HideAndDeactivate();
            GetIDsStringWWithRawFallback((unsigned)rowID, text, (int)_countof(text));
            m_OptTitleText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
            m_OptTitleText[index]->ShowAndActivate();
            continue;
        }
        if (disabled)
            continue;

        // "Not in game" rows (DisabledInGame) are greyed while the window is open in game.
        SetOptionRowGreyed(index, row.DisabledInGame != 0 && m_InGame != 0);
        m_OptText[index]->ShowAndActivate();
        GetIDsStringWWithRawFallback((unsigned)rowID, text, (int)_countof(text));
        m_OptText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);

        PerfOption* const option = FindPerfOptionByIDs(rowID);
        if (option != nullptr)
        {
            if (row.Slider != 0)
            {
                m_OptScroll[index]->SetProperty(
                    SCROLL_PROP_SET_VALUE, (uintptr_t)(int)((double)option->Applied * PERCENT_PER_UNIT), 0);
                m_OptScroll[index]->ShowAndActivate();
            }
            else
            {
                // Only "greater than 0.999" is on.
                int const on = (double)option->Applied > TOGGLE_ON_THRESHOLD ? 1 : 0;
                m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, (uintptr_t)on, 0);
                m_OptToggle[index]->ShowAndActivate();
                GetIDsStringWWithRawFallback(on != 0 ? IDS_TIP_ENABLED : IDS_TIP_DISABLED, text, (int)_countof(text));
                m_OptToggleText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
                m_OptToggleText[index]->ShowAndActivate();
            }
        }

        switch (rowID)
        {
        case IDS_GAMMA:
        {
            // Gamma.
            if (option == nullptr)
                break;
            wchar_t value[0x40];
            swprintf(value, _countof(value), L"%3.2f", (double)option->Applied);
            m_SmallText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(value), 0);
            m_SmallText[index]->ShowAndActivate();
            break;
        }
        case IDS_RESOLUTION:
            MoveVideoModeCycleToRow(index);
            break;
        case IDS_APPLY_RESOLUTION_CHANGE:
            ShowApplyResolutionButton(index);
            break;
        case IDS_DIFFICULTY:
            ShowDifficultyRow(index, option);
            break;
        case IDS_TOTAL_SOUND_ELEMENTS:
            if (option == nullptr)
                break;
            ShowSoundElementsRow(index);
            break;
        case IDS_DETAIL:
            ShowDetailPresetRow(index);
            break;
        default:
        {
            // A row without a perf option shows its caption only.
            if (option != nullptr)
                break;
            m_OptText[index]->HideAndDeactivate();
            GetIDsStringWWithRawFallback((unsigned)rowID, text, (int)_countof(text));
            m_OptText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
            m_OptText[index]->ShowAndActivate();
            break;
        }
        }
    }
}

void CNNPreferences::CreatePageColumn()
{
    float columnX = -0.3f;
    float columnY = 0.205f;
    float step = 0.077f;
    if (m_InGame == 0)
    {
        columnX = -0.33f;
        columnY = 0.21f;
        step = 0.085f;
    }

    // Row offsets are rounded before positioning the button and its caption.
    struct PageButton
    {
        PrefPage Page;
        char const* Button;
        char const* Caption;
        unsigned IDs;
        double Offset;
    };
    unsigned const closeIDs = m_InGame != 0 ? IDS_RETURN_TO_GAME : IDS_OPTIONS_MAIN_MENU;
    PageButton const pages[] = {
        {PREF_PAGE_INTERFACE, "interfaceButton", "InterfaceText", IDS_GENERAL, 0.0},
        {PREF_PAGE_KEY_MAP, "keymapButton", "keymapText", IDS_CONTROLS, step},
        {PREF_PAGE_VIDEO, "VideoButton", "VideoText", IDS_PERFORMANCE, (float)((double)step + step)},
        {PREF_PAGE_AUDIO, "AudioButton", "AudioText", IDS_AUDIO, (float)((double)step * 3.0)},
        {PREF_PAGE_CREDITS, "CreditsButton", "CreditsText", IDS_CREDITS, (double)step * 4.0},
        {PREF_PAGE_CLOSE, "MainMenuButton", "mainMenuText", closeIDs, (float)((double)step * 6.0)}
    };

    // The captions sit above the buttons in the control list, so create all buttons first.
    char const BUTTON_MESH[] = "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";
    Vector const buttonExtents = {0.13f, 0.026f, 0.0f};
    Vector const keymapExtents = {0.13f, 0.025f, 0.0f};
    for (PageButton const& entry : pages)
    {
        if (entry.Page == PREF_PAGE_CREDITS && m_InGame != 0)
            continue;
        Vector const position = {columnX, (float)((double)columnY - entry.Offset), 0.0f};
        Vector const* const extents = entry.Page == PREF_PAGE_KEY_MAP ? &keymapExtents : &buttonExtents;
        m_PageButtons[entry.Page] = CreateButtonControl(
            BUTTON_FLAGS_NONE, entry.Button, BUTTON_MESH, nullptr, "ui_select_item", nullptr,
            &position, nullptr, extents, NO_TOOL_TIP, NO_TOOL_TIP, NO_COMMAND);
        if (entry.Page != PREF_PAGE_CREDITS)
            m_PageButtons[entry.Page]->SetMontageMode(1);
    }

    double const textBase = (double)columnY + 0.015;
    for (PageButton const& entry : pages)
    {
        if (entry.Page == PREF_PAGE_CREDITS && m_InGame != 0)
            continue;
        Vector const position = {(float)((double)columnX - 0.13), (float)(textBase - entry.Offset), 0.0f};
        m_PageTexts[entry.Page] = CreateTextControl(
            entry.Caption, "ButtonText", &position, nullptr, 0.258f, 0.03f, 1.25f, entry.IDs,
            FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_PageTexts[entry.Page]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }
    m_PageTexts[PREF_PAGE_CLOSE]->SetTextColour(g_NNPaletteCyan);
}

void CNNPreferences::CreateOptionRows()
{
    float rowY = 0.195f;
    if (m_InGame == 0)
        rowY = 0.205f;
    LoadOptList(OPT_LIST_PATH);
    float const scrollRowY = (float)((double)rowY + (double)0.007f);

    char name[0x100];
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        float const offset = (float)((double)index * (double)OPTION_ROW_PITCH);
        float const rowTextY = (float)((double)rowY - (double)offset);

        sprintf(name, "opt_titleText %d", index);
        Vector const titleRow = {-0.03f, rowTextY, 0.0f};
        m_OptTitleText[index] = CreateTextControl(name, "PageHeader", &titleRow, nullptr, 0.215f,
                                                  0.03f, 1.43f, NO_TEXT, FONT_ALIGN_START,
                                                  NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_text %d", index);
        Vector const textRow = {0.0f, rowTextY, 0.0f};
        m_OptText[index] = CreateTextControl(name, "SubHeader", &textRow, nullptr, 0.215f, 0.03f,
                                             1.0f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                             TEXT_ANCHOR_CENTER);
        m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
        m_OptText[index]->SetHoverPulse(0);

        sprintf(name, "opt_toggle %d", index);
        Vector const togglePosition = {0.415f, rowTextY, 0.0f};
        Vector const toggleExtents = {0.015f, 0.015f, 0.0f};
        m_OptToggle[index] = CreateToggleButtonControl(
            BUTTON_FLAGS_NONE, name, "Interface\\NeuroNet\\Inventory\\check.3db",
            "Interface\\NeuroNet\\Inventory\\repairblackbox.3db", "ui_shipview_select", nullptr,
            &togglePosition, nullptr, &toggleExtents, IDS_TIP_ENABLED, IDS_TIP_DISABLED);
        m_OptToggle[index]->SetProperty(BUTTON_PROP_GLOW, 1, 0);
        m_OptToggle[index]->SetColour(g_NNPaletteGrey);

        sprintf(name, "opt_toggleText %d", index);
        float const toggleTextY = (float)((double)rowTextY - (double)0.003f);
        Vector const toggleTextRow = {0.28f, toggleTextY, 0.0f};
        m_OptToggleText[index] = CreateTextControl(name, "SubHeader", &toggleTextRow, nullptr,
                                                   0.22f, 0.03f, 0.9f, NO_TEXT, FONT_ALIGN_END,
                                                   NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_scroll %d", index);
        Vector const scrollPosition = {
            0.19f,
            (float)((double)scrollRowY - (double)offset),
            -1.0f};
        m_OptScroll[index] = CreateUIScroll(name, &scrollPosition, 0.24f, 0.014f, 0, SLIDER_PERCENT_MAX, 1,
                                            WIN_HORIZONTAL);
        m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_RANGE, 0, SLIDER_PERCENT_MAX);
        m_OptScroll[index]->SetStepMode(true);
        m_OptScroll[index]->SetPageField(1.0f);

        sprintf(name, "opt_smallText %d", index);
        Vector const smallRow = {0.133f, rowTextY, 0.0f};
        m_SmallText[index] = CreateTextControl(name, "HudSmall", &smallRow, nullptr, 0.11f, 0.02f,
                                               0.8f, NO_TEXT, FONT_ALIGN_END, NO_TOOL_TIP,
                                               TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_scrollTextLeft %d", index);
        float const scrollTextY = (float)((double)rowTextY + (double)0.017f);
        Vector const leftRow = {0.26f, scrollTextY, 0.0f};
        m_ScrollTextLeft[index] = CreateTextControl(name, "ToolTip", &leftRow, nullptr, 0.11f,
                                                    0.02f, 0.8f, NO_TEXT, FONT_ALIGN_START,
                                                    NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_scrollTextRight %d", index);
        Vector const rightRow = {0.359f, scrollTextY, 0.0f};
        m_ScrollTextRight[index] = CreateTextControl(name, "ToolTip", &rightRow, nullptr, 0.11f,
                                                     0.02f, 0.8f, NO_TEXT, FONT_ALIGN_END,
                                                     NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_smallBtn %d", index);
        Vector const smallButtonRow = {0.32f, rowTextY, 0.0f};
        Vector const smallButtonExtents = {0.09f, 0.011f, 0.0f};
        m_SmallButton[index] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                       &smallButtonRow, &smallButtonExtents,
                                                       NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
        m_SmallButton[index]->SetColour(g_NNPaletteGrey);
        m_SmallButton[index]->SetFlushFlags(WIRE2_FLUSH_BATCHERS);

        sprintf(name, "opt_smallBtnText %d", index);
        Vector const smallButtonTextRow = {0.32f, toggleTextY, 0.0f};
        m_SmallButtonText[index] = CreateTextControl(name, "ItemName", &smallButtonTextRow, nullptr,
                                                     0.18f, 0.03f, 0.9f, NO_TEXT, FONT_ALIGN_CENTER,
                                                     NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    Vector const barPosition = {0.31f, 0.31f, -1.0f};
    Vector const barExtents = {0.53f, 0.0295f, 0.0f};
    m_StaticBar = CreateWireStaticControl(WIRE_FLAGS_NONE, "opt_static_bar", &barPosition,
                                          &barExtents, NO_TOOL_TIP, WIRE_EDGE_TOP);
}

void CNNPreferences::CreateOptionButtons()
{
    Vector const wireExtents = {0.07f, 0.015f, 0.0f};
    Vector const cancelPosition = {0.301f, -0.295f, 0.0f};
    m_CancelButton = CreateWireButtonControl(WIRE_FLAGS_NONE, "opt_cancel_btn",
                                             "ui_select_item", &cancelPosition, &wireExtents,
                                             NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    Vector const defaultsPosition = {-0.015f, -0.295f, 0.0f};
    m_DefaultsButton = CreateWireButtonControl(
        WIRE_FLAGS_NONE, "opt_set_defaults_btn", "ui_select_item", &defaultsPosition,
        &wireExtents, NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
    m_CancelButton->SetColour(g_NNPaletteGrey);
    m_DefaultsButton->SetColour(g_NNPaletteGrey);

    Vector const cancelTextPosition = {0.301f, -0.297f, 0.0f};
    m_CancelText = CreateTextControl("opt_cancel_txt", "ItemName", &cancelTextPosition, nullptr,
                                     0.27f, 0.03f, 1.0f, IDS_DIALOG_CANCEL, FONT_ALIGN_CENTER,
                                     NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    Vector const defaultsTextPosition = {-0.015f, -0.297f, 0.0f};
    m_DefaultsText = CreateTextControl(
        "opt_set_defaults_txt", "ItemName", &defaultsTextPosition, nullptr, 0.27f, 0.03f, 1.0f,
        IDS_DEFAULT, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
}

void CNNPreferences::CreateResolutionControl()
{
    Vector const cyclePosition = {0.415f, 0.219f, -1.0f};
    m_VideoModeCycle = CreateUICycle("video_mode_cycle", &cyclePosition, 0.012f, 0.025f, 0, 0,
                                     0, WIN_VERTICAL);
    Vector const boxPosition = {0.604f, 0.412f, -1.0f};
    Vector const boxExtents = {0.22f, 0.025f, 0.0f};
    m_VideoTextFrame = CreateWireStaticControl(WIRE_FLAGS_NONE, "video_mode_box", &boxPosition,
                                         &boxExtents, NO_TOOL_TIP, WIRE_EDGE_ALL);
    Vector const box2Position = {0.842f, 0.412f, -1.0f};
    Vector const box2Extents = {0.013f, 0.025f, 0.0f};
    m_VideoCycleFrame = CreateWireStaticControl(WIRE_FLAGS_NONE, "video_mode_box2", &box2Position,
                                          &box2Extents, NO_TOOL_TIP, WIRE_EDGE_ALL);
    Vector const textPosition = {0.301f, 0.202f, 0.0f};
    m_VideoModeText = CreateTextControl("video_mode_text", "ItemName", &textPosition, nullptr,
                                        0.219f, 0.03f, 0.9f, NO_TEXT, FONT_ALIGN_CENTER,
                                        NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    m_VideoModeCycle->SetStepMode(true);
    m_VideoModeCycle->SetPageField(1.0f);
    m_VideoModeText->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
}

void CNNPreferences::CreateKeyMapControls()
{
    LoadKeyList(KEY_LIST_PATH);
    Vector const scrollPosition = {0.415f, 0.135f, -1.0f};
    m_KeyScroll = CreateUIScroll("keymap_scroll", &scrollPosition, 0.015f, 0.39f, 0,
                                 (int)m_KeyGroups[0].size(), PREF_KEY_ROWS, WIN_VERTICAL);

    char name[0x100];
    for (int group = 0; group < KEY_GROUP_COUNT; ++group)
    {
        sprintf(name, "IGroup_Btn_Row%d", group);
        Vector const tabPosition = {
            (float)((double)group * 0.175 - 0.03), 0.19f,
            0.0f};
        Vector const tabExtents = {0.07f, 0.015f, 0.0f};
        m_GroupButtons[group] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                        &tabPosition, &tabExtents, NO_TOOL_TIP,
                                                        NO_COMMAND, WIRE_EDGE_ALL);
        m_GroupButtons[group]->ClearWireState(WIRE_PULSE_WHILE_HOVERED);
    }

    {
        float const tabTextWidth = 0.125f;
        float const tabTextHeight = 0.0295f;
        float const tabTextScale = 0.9f;
        Vector position = {-0.028f, 0.1875f, 0.0f};
        m_GroupTexts[0] = CreateTextControl(
            "IGroup_Txt_Row1", "ItemName", &position, nullptr, tabTextWidth, tabTextHeight,
            tabTextScale, IDS_SHIP_CONTROLS, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        position.x = 0.148f;
        m_GroupTexts[1] = CreateTextControl(
            "IGroup_Txt_Row2", "ItemName", &position, nullptr, tabTextWidth, tabTextHeight,
            tabTextScale, IDS_USER_INTERFACE, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        position.x = 0.324f;
        m_GroupTexts[2] = CreateTextControl(
            "IGroup_Txt_Row3", "ItemName", &position, nullptr, tabTextWidth, tabTextHeight,
            tabTextScale, IDS_MULTIPLAYER, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        for (int group = 0; group < KEY_GROUP_COUNT; ++group)
            m_GroupTexts[group]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    for (int row = 0; row < PREF_KEY_ROWS; ++row)
    {
        float const buttonY = (float)(KEY_ROW_TOP_Y - (double)(row - 1) * KEY_ROW_PITCH);
        Vector const rowExtents = {0.15f, 0.0295f, 0.0f};

        sprintf(name, "IBtn_Row%d", row);
        Vector const buttonPosition = {0.34f, buttonY, -1.0f};
        m_KeyBtnRows[row] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                    &buttonPosition, &rowExtents, NO_TOOL_TIP,
                                                    NO_COMMAND, WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT);
        m_KeyBtnRows[row]->ClearWireState(WIRE_PULSE_WHILE_HOVERED);

        sprintf(name, "IBtn_alt_Row%d", row);
        Vector const altPosition = {0.64f, buttonY, -1.0f};
        m_KeyAltBtnRows[row] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                       &altPosition, &rowExtents, NO_TOOL_TIP,
                                                       NO_COMMAND, WIRE_EDGE_DEFAULT);
        m_KeyAltBtnRows[row]->SetEdgeMask(0);

        double const captionOffset = ((double)row + 0.5) * (double)0.0295f;

        sprintf(name, "ICommand_Row%d", row);
        Vector const commandPosition = {
            -0.014f,
            (float)((double)0.128f - captionOffset),
            0.0f};
        m_CommandRows[row] = CreateTextControl(name, "ItemName", &commandPosition, nullptr, 0.196f,
                                               0.03f, 1.1f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                               TEXT_ANCHOR_CENTER);
        m_CommandRows[row]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
        m_CommandRows[row]->SetHoverPulse(0);

        float const keyY = (float)((double)0.133f - captionOffset);
        sprintf(name, "IKey_Row%d", row);
        Vector const keyPosition = {0.17f, keyY, 0.0f};
        m_KeyRows[row] = CreateTextControl(name, "ItemName", &keyPosition, nullptr, 0.145f, 0.017f,
                                           1.1f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                           TEXT_ANCHOR_CENTER);
        sprintf(name, "IKey_alt_Row%d", row);
        Vector const keyAltPosition = {0.316f, keyY, 0.0f};
        m_KeyAltRows[row] = CreateTextControl(name, "ItemName", &keyAltPosition, nullptr, 0.145f,
                                              0.017f, 1.1f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                              TEXT_ANCHOR_CENTER);
        m_KeyRows[row]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
        m_KeyAltRows[row]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    {
        Vector position = {0.17f, 0.153f, 0.0f};
        m_PrimaryKeyHeading = CreateTextControl("keymap_col1", "ItemName", &position, nullptr, 0.145f,
                                         0.017f, 1.1f, IDS_PRIMARY, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                         TEXT_ANCHOR_CENTER);
        position.x = 0.316f;
        m_SecondaryKeyHeading = CreateTextControl("keymap_col2", "ItemName", &position, nullptr, 0.145f,
                                         0.017f, 1.1f, IDS_SECONDARY, FONT_ALIGN_CENTER,
                                         NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    for (int row = 0; row < PREF_KEY_SEPARATORS; ++row)
    {
        sprintf(name, "Istatics_Row%d", row);
        Vector const staticPosition = {
            0.287f,
            (float)(KEY_ROW_TOP_Y - (double)(row - 1) * KEY_ROW_PITCH), -1.0f};
        Vector const staticExtents = {0.53f, 0.0295f, 0.0f};
        m_StaticRows[row] = CreateWireStaticControl(WIRE_FLAGS_NONE, name, &staticPosition,
                                                    &staticExtents, NO_TOOL_TIP, WIRE_EDGE_TOP);
    }

    m_StaticRows[PREF_KEY_ROWS]->SetFlushFlags(WIRE2_FLUSH_BATCHERS);
    FillKeyRows(0);
    LeaveKeyMapPage();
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
        float const dialogScale = 1.5f;
        Vector position = {-0.011f, 0.08f, 0.0f};
        m_DialogText[0] = CreateTextControl(
            "SetKeyFrameText1", "ConfirmText", &position, nullptr, dialogWidth, dialogHeight,
            dialogScale, IDS_PRESS_NEW_KEY_FOR, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        position.y = 0.04f;
        m_DialogText[1] = CreateTextControl("SetKeyFrameText2", "ConfirmText", &position, nullptr,
                                            dialogWidth, dialogHeight, dialogScale, NO_TEXT,
                                            FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        position.y = -0.006f;
        m_DialogText[2] = CreateTextControl("SetKeyFrameText3", "ConfirmText", &position, nullptr,
                                            dialogWidth, dialogHeight, dialogScale, NO_TEXT,
                                            FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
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
        m_DialogCancelButton->SetFlushFlags(WIRE2_FLUSH_BATCHERS);
        m_DialogButtonText[0] = CreateTextControl(
            "keymap_keyBtnText1", "ButtonText", &leftPosition, nullptr, 0.27f, 0.03f, 1.5f,
            IDS_CONTINUE, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        m_DialogButtonText[1] = CreateTextControl(
            "keymap_keyBtnText2", "ButtonText", &rightPosition, nullptr, 0.27f, 0.03f, 1.5f,
            IDS_DIALOG_CANCEL, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    HideDialogControls();
}

// Build the shared pages for either the main menu or the in-game pause window.
// Retail: 0x004a9790
bool CNNPreferences::Create(CWin3D* newParent, void* data)
{
    m_Creating = 1;
    m_SeedMode = 0;
    m_FlipAngle = 0.0;
    m_FlipSpeed = 360.0;
    m_Flipping = 0;
    m_FlipHalf = 0;
    m_ClosingAnim = 0;
    m_Anim = -2.0;
    m_BigVram = 0;
    m_KeyCapture = 0;
    m_VideoConfirm = 0;
    m_Closed = 0;
    m_ApplyingPreset = 0;
    m_Dirty = 0;
    m_Conflict = 0;
    m_ConfirmMode = 0;

    BuildWidescreenModeTable(m_Modes);
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        m_ModeAvail[index] = 0;
        m_CycleIndex[index] = NOT_IN_CYCLE;
    }
    m_ModeCount = 0;
    ProbeModes(-1);

    // A null payload means opened in game (the game is paused).
    m_InGame = (unsigned char)(data == nullptr);
    m_CurGroup = 0;
    g_NNScreenUp = true;
    if (m_InGame != 0)
        m_CursorDrawFlag = NNModalPauseGame();
    m_CurPage = PREF_PAGE_KEY_MAP;

    Vector const zero = {0.0f, 0.0f, 0.0f};
    if (m_InGame != 0)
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

    // Low-memory devices present a 32-bit display mode as 16-bit.
    m_SelWidth = 0;
    m_SelHeight = 0;
    m_CurWidth = 0;
    m_CurHeight = 0;
    m_CurColor32 = g_Display.ColorBpp == 32 && m_BigVram != 0;
    m_SelColor32 = m_CurColor32;

    Vector titlePosition = {-0.09f, 0.0f, 0.0f};
    if (m_InGame != 0)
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
                                0.06f, 1.75f, IDS_OPTIONS, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                TEXT_ANCHOR_TOP_LEFT);
    m_Title->SetTextColour(g_NNPaletteCyan);

    CreatePageColumn();
    CreateOptionRows();
    CreateOptionButtons();
    CreateResolutionControl();
    ClearDirty();
    LeaveAudioPage();
    LeaveVideoPage();
    CreateKeyMapControls();

    // Start the credits below the viewport with twenty blank paragraphs.
    RenderDisplayList credits;
    Vector const creditsOffset = {-0.113f, 0.208f, -1.0f};
    m_CreditsText = CreateRichTextWin("CreditsMessageText", 0.5f, 0.44f, &creditsOffset,
                                      RICH_TEXT_NO_AUTO_SCROLLBAR);
    m_CreditsText->ClearContent();
    m_CreditsSpeed = 20.0;
    for (int index = 0; index < CREDITS_LEAD_IN_PARAGRAPHS; ++index)
    {
        CParagraphNode para;
        m_CreditsText->AppendNode(para);
    }
    for (unsigned int index = 0; index < s_CreditsTextCount; ++index)
        LoadIDsIntoRdl((unsigned)s_CreditsTextIDs[index], credits);
    m_CreditsText->AppendContent(credits);
    if (m_InGame == 0)
        LeaveCreditsPage();

    CreateConfirmationDialog();
    SetRowsHidden(false);
    SetRowsHidden(true);
    LeaveInterfacePage();
    if (m_InGame != 0)
        EnterInterfacePage();

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    DrawLayer = NN_LAYER_PANEL;
    DrawSubLayer = 6;
    m_Creating = 0;
    bool const ok = CWin3D::Create(newParent, data);
    if (!ok)
        m_Closed = 1;
    return ok;
}
