// The options window: its pages, the key map and the video mode.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#include "NNPreferences.h"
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
#include "Decomp/DecompStrings.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"
#include "EngBase/EngBase.h"
#include "SoundManager/SoundManager.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <math.h>
#include <memory>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

CWinfactory<CNNPreferences> g_NNPreferencesFactory("NN_Preferences");

namespace
{
    // The longest step of the opening slide, and of the closing slide and the page flip.
    constexpr double MAX_SLIDE_STEP_SECONDS = 0.2;
    constexpr double MAX_FLIP_STEP_SECONDS = 0.03;
    // The change of m_Anim in a second. Each button of the column starts SLIDE_BUTTON_STAGGER after
    // the one below it.
    constexpr double SLIDE_SPEED = 1.5;
    constexpr double SLIDE_BUTTON_STAGGER = 0.1;

    // For a device without hardware geometry, and when the chosen mode is not available.
    constexpr int FALLBACK_MODE_WIDTH = 800;
    constexpr int FALLBACK_MODE_HEIGHT = 600;
    // More than SMALL_VIDEO_MEMORY_MB offers the 32-bit modes.
    constexpr int MEGABYTE_SHIFT = 20;
    constexpr unsigned long SMALL_VIDEO_MEMORY_MB = 16;
    // m_CycleIndex of a mode that the resolution control does not list.
    constexpr int NOT_IN_CYCLE = -1;
    // FindVideoMode takes the colour depth of the mode passed in.
    constexpr int OUT_MODE_BPP = -1;
    // A new video mode is reverted after this time without an answer.
    constexpr double VIDEO_CONFIRM_SECONDS = 10.0;

    // Sets an option without changing a control or playing a preview sound. Also stands for no
    // resolution row and no conflict.
    constexpr int NO_ROW = -1;
    constexpr int REFRESH_ALL_ROWS = -1;
    // UpdateDirty without a changed option.
    constexpr int NO_CHANGED_OPTION = -1;
    constexpr float NO_CHANGED_VALUE = -1.0f;
    // A field that the line in optlist.ini does not give.
    constexpr int OPTION_FIELD_UNSET = -1;
    constexpr float SNAPSHOT_HEADER_ROW = -1.0f;
    // The sliders show percent, the options hold the fraction.
    constexpr int SLIDER_PERCENT_MAX = 100;
    constexpr double PERCENT_PER_UNIT = 100.0;
    constexpr double UNIT_PER_PERCENT = 0.01;
    // ApplyPercent takes the value of default_graphics.
    constexpr int PERCENT_FROM_DEFAULT_GRAPHICS = -1;
    constexpr double TOGGLE_ON_THRESHOLD = 0.999;
    constexpr unsigned MAX_DIFFICULTY_LEVEL = 3;
    constexpr double DIFFICULTY_SCALE_PER_LEVEL = 0.5;

    // Before the group_num line of a [Group] section.
    constexpr int NO_KEY_GROUP = -1;
    // A blank row of the key list, and the ids of a command without texts.
    constexpr int NO_KEY_COMMAND = -1;
    constexpr int NO_KEY_ROW_IDS = -1;

    constexpr float OPTION_ROW_PITCH = 0.035f;
    // The first row of the key map and the distance between its rows.
    constexpr float KEY_ROW_TOP_Y = 0.1745f;
    constexpr float KEY_ROW_PITCH = 0.059f;

    // Empty paragraphs before the credits, which so start below the window.
    constexpr int CREDITS_LEAD_IN_PARAGRAPHS = 20;
} // namespace

namespace
{
    // The largest value of the key map's scroll bar. The value is the command in the first row,
    // so the last page ends with the last command.
    int LastFirstKeyRow(std::vector<KeyRow> const& rows)
    {
        int const count = (int)rows.size();
        return count > PREF_KEY_ROWS ? count - PREF_KEY_ROWS : 0;
    }

    // Keys that cannot be bound.
    int const FORBIDDEN_KEYS[] = {
        VK_SHIFT, VK_CONTROL, VK_MENU, VK_ESCAPE, VK_F1, WIN3D_MOUSE_LEFT, VK_LWIN, VK_RWIN
    };

    char const KEY_LIST_PATH[] = "../Data/interface/keylist.ini";
    char const PERF_OPTIONS_FILE[] = "PerfOptions.ini";

    // [Sound] interface_volume_follows_sfx, ambience_volume_follows_music: the effects slider also
    // sets the volume of the interface, the music slider that of the ambience.
    // [Sound] sound_elements_min, sound_elements_max: the range of the slider for the sound
    // elements.
    bool s_InterfaceVolumeFollowsSfx = true;
    bool s_AmbienceVolumeFollowsMusic = true;
    int s_SoundElementsMin = 32;
    int s_SoundElementsMax = 120;

    // [Credits] text_ids: the texts of the credits page.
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
                          "least 8 and at most 128 sounds. Original: 8.")
            .Range(8.0, 128.0),
        DecompExtended::Int("Sound", "sound_elements_max", &s_SoundElementsMax, 120,
                          DecompExtended::SIDE_CLIENT, "sounds",
                          "Highest setting of the total sound elements slider. The mixer plays at "
                          "least 8 and at most 128 sounds. Original: 32.")
            .Range(8.0, 128.0),
    };

    DecompExtended::Registration s_PreferencesKeysRegistration(PREFERENCES_KEYS);

    void StopPreviewSounds()
    {
        StopUISoundSlot(UI_SOUND_VOICE_TEST);
        StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
        StopUISoundSlot(UI_SOUND_MUSIC_TEST);
        StopUISoundSlot(UI_SOUND_INTERFACE_TEST);
        StopUISoundSlot(UI_SOUND_AMBIANCE_TEST);
    }

    void SetPosition3(CWin3D* control, float x, float y, float z)
    {
        Vector position = {x, y, z};
        control->SetPosition(&position);
    }

    // Places the column for the slide position anim. A control stops at x 0.
    void SlidePageColumn(CWin3D* const* buttons, CWin3D* const* texts, double anim)
    {
        for (int step = PREF_PAGE_BUTTON_COUNT, index = 0; step > 0; --step, ++index)
        {
            double x = step * SLIDE_BUTTON_STAGGER + anim;
            if (x > 0.0)
                x = 0.0;
            SetPosition3(buttons[index], (float)x, 0.0f, 0.0f);
            SetPosition3(texts[index], (float)x, 0.0f, 0.0f);
        }
    }

    bool DeviceSupportsOption(int id)
    {
        if (id != IDS_GAMMA && id != IDS_ENVIRONMENT_MAPS)
            return true;
        unsigned long ability = 0;
        DALib::g_Pipeline->QueryDeviceAbility(
            id == IDS_GAMMA ? Render::DEVICE_ABILITY_FULLSCREEN_GAMMA
                            : Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS,
            &ability);
        return ability != 0;
    }

    bool IsOptionUnavailable(int id)
    {
        // Dithering is pointless in 32-bit colour.
        if (id == IDS_16_BIT_DITHER)
            return g_Display.ColorBpp == 32;
        if (id == IDS_DIFFICULTY)
            return !SinglePlayer();
        return !DeviceSupportsOption(id);
    }

    // Decomp-only: the options for the display mode. No text of the game has such an id.
    constexpr int OPTION_WINDOWED = 0x7fff0000;
    constexpr int OPTION_BORDERLESS = 0x7fff0001;

    struct ModeOptionTexts
    {
        int ID;
        DecompStrings::Text Caption;
        DecompStrings::Text Tip;
    };

    ModeOptionTexts const MODE_OPTION_TEXTS[] = {
        {OPTION_WINDOWED, DecompStrings::WINDOWED, DecompStrings::WINDOWED_TIP},
        {OPTION_BORDERLESS, DecompStrings::BORDERLESS, DecompStrings::BORDERLESS_TIP},
    };

    // Null for an option of the game.
    ModeOptionTexts const* FindModeOptionTexts(int id)
    {
        for (ModeOptionTexts const& texts : MODE_OPTION_TEXTS)
        {
            if (texts.ID == id)
                return &texts;
        }
        return nullptr;
    }

    bool IsModeOption(int id)
    {
        return FindModeOptionTexts(id) != nullptr;
    }

    bool GetModeOption(int id)
    {
        DisplayModeOptions const options = RenderMgrGetModeOptions();
        return id == OPTION_WINDOWED ? options.Windowed : options.Borderless;
    }

    bool IsSameModeOptions(DisplayModeOptions const& a, DisplayModeOptions const& b)
    {
        return a.Windowed == b.Windowed && a.Borderless == b.Borderless;
    }

    void GetOptionCaption(int id, wchar_t (&text)[0x40])
    {
        ModeOptionTexts const* const texts = FindModeOptionTexts(id);
        if (texts != nullptr)
            swprintf(text, _countof(text), L"%ls", DecompStrings::Get(texts->Caption));
        else
            GetIDsStringWWithRawFallback((unsigned)id, text, (int)_countof(text));
    }

    // The list can hold two heights of one width, for example 1280x720 and 1280x960.
    bool IsSameMode(PrefVideoMode const& a, PrefVideoMode const& b)
    {
        return a.Width == b.Width && a.Height == b.Height && a.Bpp == b.Bpp;
    }

    PrefVideoMode DisplayedMode()
    {
        return {g_Display.Width, g_Display.Height, g_Display.ColorBpp == 32 ? 32 : 16};
    }

    void AppendColourDepth(wchar_t (&text)[0x40], int bpp)
    {
        // The source of swprintf must be another buffer.
        wchar_t size[0x40];
        wcscpy(size, text);
        swprintf(text, _countof(text), L"%ls x %d", size, bpp);
    }
} // namespace

void KeyRowControls::SetTextsShown(bool shown)
{
    for (CNNTextControl* const control : {Command, Key, AltKey})
        control->SetShown(shown);
}

void KeyRowControls::SetButtonsShown(bool shown)
{
    KeyButton->SetShown(shown);
    AltKeyButton->SetShown(shown);
}

void OptionRowControls::HideAllButCaption()
{
    for (CNNTextControl* const text :
         {Title, ToggleText, SliderTextLeft, SliderTextRight, Value, ButtonText})
        text->HideAndDeactivate();
    Toggle->HideAndDeactivate();
    Slider->HideAndDeactivate();
    Button->HideAndDeactivate();
}

void OptionRowControls::Hide()
{
    HideAllButCaption();
    Caption->HideAndDeactivate();
}

// The first state of the button is on.
void OptionRowControls::ShowToggle(bool on)
{
    wchar_t text[0x40];
    GetIDsStringWWithRawFallback(on ? IDS_TIP_ENABLED : IDS_TIP_DISABLED, text, (int)_countof(text));
    Toggle->SetSecondState(!on);
    Toggle->ShowAndActivate();
    ToggleText->SetText(text);
    ToggleText->ShowAndActivate();
}

// The buttons of a greyed line do not react to the mouse.
void OptionRowControls::SetGreyed(bool greyed)
{
    ColorRGBA8 const colour = greyed ? g_NNPaletteGrey : g_NNPaletteCyan;
    for (CNNTextControl* const text :
         {Caption, ToggleText, SliderTextLeft, SliderTextRight, Value, ButtonText})
        text->SetTextColour(colour);
    Button->SetUseColour(greyed);
    Button->Clickable = !greyed;
    Toggle->SetUseColour(greyed);
    Toggle->Clickable = !greyed;
    Slider->SetCustomColorField(greyed);
    Slider->SetActiveField(!greyed);
}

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

// Retail: 0x004ab6e0
void CNNPreferences::Update()
{
    CWinControl::Update();
    double dt = GetClientFrameTimeCapped();

    // In display order. The credits slot is null in the game, where the slides do not run.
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
    if (!m_InGame)
    {
        buttons[4] = m_PageButtons[PREF_PAGE_CREDITS];
        texts[4] = m_PageTexts[PREF_PAGE_CREDITS];
    }

    if (dt > MAX_SLIDE_STEP_SECONDS)
        dt = MAX_SLIDE_STEP_SECONDS;

    bool doClosing = false;
    if (m_Anim < 1.0 && !m_InGame)
    {
        if (!m_ClosingAnim)
        {
            m_Anim += dt * SLIDE_SPEED;
            SlidePageColumn(buttons, texts, m_Anim);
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
        else
        {
            doClosing = true;
        }
    }
    else if (m_ClosingAnim && !m_InGame)
    {
        doClosing = true;
    }

    if (doClosing)
    {
        if (dt > MAX_FLIP_STEP_SECONDS)
            dt = MAX_FLIP_STEP_SECONDS;
        m_Anim -= dt * SLIDE_SPEED;
        SlidePageColumn(buttons, texts, m_Anim);
        if (m_Anim + 0.6 > 0.0)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
        if (m_Anim < -1.0)
        {
            for (int index = 0; index < PREF_PAGE_BUTTON_COUNT; ++index)
            {
                buttons[index]->HideAndDeactivate();
                texts[index]->HideAndDeactivate();
            }
            m_Closed = true;
            g_NNScreenUp = false;
            return;
        }
        SetPosition3(m_BigBox, (float)(m_Anim * -1.2), 0.0f, 0.0f);
    }

    if (!m_InGame)
    {
        if (m_Flipping)
        {
            if (dt > MAX_FLIP_STEP_SECONDS)
                dt = MAX_FLIP_STEP_SECONDS;
            m_FlipAngle = dt * m_FlipSpeed + m_FlipAngle;
            if (m_FlipAngle >= 180.0)
            {
                m_FlipAngle = 0.0;
                ShowCurrentPage();
                m_FlipHalf = !m_FlipHalf;
                m_Flipping = false;
            }
            double angle = m_FlipAngle;
            if (m_FlipHalf)
                angle += 180.0;
            Vector angles = {(float)angle, 0.0f, 0.0f};
            Matrix rotation = RotateMatrix(angles);
            DALib::g_Engine->SetInstanceOrientation(m_BigBox->GetMeshHolder().EngineInstance,
                                                  &rotation);
            DALib::g_Engine->UpdateInstance(m_BigBox->GetMeshHolder().EngineInstance, 0, 0.0f);
        }
    }
    else if (m_Flipping)
    {
        ShowCurrentPage();
        m_Flipping = false;
    }

    if (m_CurPage == PREF_PAGE_CREDITS && !m_Flipping)
    {
        m_CreditsScroll = dt * m_CreditsSpeed + m_CreditsScroll;
        m_CreditsText->SetScrollOrigin(0, (int)m_CreditsScroll);
    }

    FollowDisplayChange();
    if (!m_VideoConfirm)
        return;

    m_ConfirmCountdown -= dt;
    dt = m_ConfirmCountdown;
    if (m_ConfirmCountdown <= 0.0)
    {
        CancelChanges();
        return;
    }
    wchar_t buffer[0x40];
    swprintf(buffer, _countof(buffer), L"%1.0f", dt);
    m_DialogText[2]->SetText(buffer);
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

void CNNPreferences::MarkKeyMapDirtyAndReload()
{
    m_Dirty = true;
    m_CancelText->SetTextColour(g_NNPaletteCyan);
    m_CancelButton->SetUseColour(false);
    m_CancelButton->Clickable = true;
    LoadKeyList(KEY_LIST_PATH);
    FillKeyRows((int)m_KeyScroll->GetValue());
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
    m_KeyCapture = false;
    CWin3D::RemoveCapture(this);
    HideDialogControls();
    SetRowsHidden(false);
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        m_KeyRows[index].SetButtonsShown(true);
        m_StaticRows[index]->ShowAndActivate();
    }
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

bool CNNPreferences::HandlePageConfirmation(CWin3D const* source)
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
        return true;
    }
    if (source == m_DialogCancelButton)
    {
        CancelChanges();
        return true;
    }
    return false;
}

bool CNNPreferences::HandleVideoConfirmation(CWin3D const* source)
{
    if (source == m_OverwriteButton)
    {
        m_VideoConfirm = false;
        HideVideoConfirmDialog();
        m_CurrentMode = m_SelectedMode;
    }
    else if (source == m_DialogCancelButton)
    {
        TryApplyVideoMode(m_CurrentMode);
        m_VideoConfirm = false;
        HideVideoConfirmDialog();
        m_SelectedMode = m_CurrentMode;
    }
    else
    {
        return false;
    }
    RefreshRows(IDS_RESOLUTION);
    UpdateDirty(NO_CHANGED_OPTION, NO_CHANGED_VALUE);
    return true;
}

bool CNNPreferences::HandleKeyConfirmation(CWin3D const* source)
{
    if (source == m_OverwriteButton)
    {
        KeyBindingLookup const& capKey = m_CaptureAlt ? m_CaptureRow.Alt : m_CaptureRow.Primary;
        if (m_Conflict)
        {
            KeyRow const& row = m_KeyGroups[m_ConflictCategory][m_ConflictRow];
            KeyBindingLookup const& rowKey = m_ConflictAlt ? row.Alt : row.Primary;
            UpdateKeyCmdBinding(m_CaptureRow.CommandID, rowKey.VirtualKey, rowKey.Modifiers,
                                capKey.VirtualKey, capKey.Modifiers);
            UpdateKeyCmdBinding(m_ConflictCommand, 0, 0, rowKey.VirtualKey, rowKey.Modifiers);
            EndKeyCapture();
            MarkKeyMapDirtyAndReload();
            m_Conflict = false;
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

std::vector<PrefOption> const* CNNPreferences::CurrentOptions() const
{
    switch (m_CurPage)
    {
    case PREF_PAGE_INTERFACE: return &m_InterfaceOptions;
    case PREF_PAGE_VIDEO:     return &m_VideoOptions;
    case PREF_PAGE_AUDIO:     return &m_AudioOptions;
    default:                  return nullptr;
    }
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

    // Widescreen modes can share a width, so both dimensions are compared.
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
    m_SelectedMode.Width = width;
    m_SelectedMode.Height = height;

    // Without the preset, the first 800x600 mode of any depth is chosen, then the first listed
    // mode.
    int cycleValue = NOT_IN_CYCLE;
    for (int pass = 0; pass < 2 && cycleValue == NOT_IN_CYCLE; ++pass)
    {
        int const lookWidth = pass == 0 ? width : FALLBACK_MODE_WIDTH;
        int const lookHeight = pass == 0 ? height : FALLBACK_MODE_HEIGHT;
        for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
        {
            if (m_ModeAvail[mode] && m_Modes[mode].Width == lookWidth &&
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
        m_VideoModeCycle->SetScrollRange(0, m_ModeCount - 1);
        m_VideoModeCycle->SetScrollValue(cycleValue);
        SetSliderOption(IDS_RESOLUTION, cycleValue, row);
    }
}

void CNNPreferences::HandleSliderChange(CWin3D const* source, int value)
{
    if (m_CurPage == PREF_PAGE_KEY_MAP && source == m_KeyScroll)
        FillKeyRows(value);

    std::vector<PrefOption> const* const options = CurrentOptions();
    if (options == nullptr)
        return;
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        if (source == m_OptionRows[index].Slider)
            SetSliderOption((*options)[index].ID, value, index);
    }
    if (m_CurPage == PREF_PAGE_INTERFACE && source == m_VideoModeCycle)
        SetSliderOption(IDS_RESOLUTION, value, ResolutionRow());
}

void CNNPreferences::HandleKeyMapClick(CWin3D const* source)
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
        if (!LoadUserKeyMapINI(userPath))
            LoadUserKeyMapINI(defaultPath);
        ClearDirty();
        LoadKeyList(KEY_LIST_PATH);
        FillKeyRows((int)m_KeyScroll->GetValue());
    }
    else
    {
        for (int index = 0; index < PREF_KEY_ROWS; ++index)
        {
            if (source == m_KeyRows[index].KeyButton)
                BeginKeyCapture((int)m_KeyScroll->GetValue() + index, false);
            else if (source == m_KeyRows[index].AltKeyButton)
                BeginKeyCapture((int)m_KeyScroll->GetValue() + index, true);
        }
    }
}

void CNNPreferences::HandleOptionClick(CWin3D const* source, std::vector<PrefOption> const& options)
{
    if (source == m_CancelButton)
    {
        Revert(true);
        ClearDirty();
    }
    else if (source == m_DefaultsButton)
    {
        ApplyDefaults(options, true);
        PerfOption const* const graphics = FindPerfOption("default_graphics");
        SetSliderOption(IDS_DETAIL, (int)(graphics->Applied * PERCENT_PER_UNIT), NO_ROW);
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
            if (source == m_OptionRows[index].Toggle)
            {
                bool const on = m_OptionRows[index].Toggle->IsInSecondState();
                SetToggleOption(options[index].ID, on, index);
            }
            else if (m_CurPage == PREF_PAGE_INTERFACE && source == m_OptionRows[index].Button)
            {
                SetToggleOption(options[index].ID, 0, index);
            }
        }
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

void CNNPreferences::StopTestSound(CWin3D const* slider)
{
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        if (slider != m_OptionRows[index].Slider)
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

// True when the key is used, also when it only starts the question about a conflict.
// Retail: 0x004ad600
bool CNNPreferences::TryBindKey(int vk, unsigned mods)
{
    for (int index = 0; index < (int)_countof(FORBIDDEN_KEYS); ++index)
    {
        if (vk == FORBIDDEN_KEYS[index])
            return false;
    }
    m_ConflictRow = NO_ROW;
    m_ConflictAlt = false;
    for (int category = 0; category < KEY_GROUP_COUNT; ++category)
    {
        std::vector<KeyRow> const& rows = m_KeyGroups[category];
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
                m_ConflictAlt = false;
                m_Conflict = true;
            }
            else if (vk == row.Alt.VirtualKey && row.Alt.Modifiers == mods)
            {
                m_ConflictRow = (int)index;
                m_ConflictCategory = category;
                m_ConflictCommand = row.CommandID;
                m_ConflictAlt = true;
                m_Conflict = true;
            }
        }
    }

    if (m_ConflictRow < 0)
    {
        KeyBindingLookup const& capKey = m_CaptureAlt ? m_CaptureRow.Alt : m_CaptureRow.Primary;
        UpdateKeyCmdBinding(m_CaptureRow.CommandID, vk, mods, capKey.VirtualKey, capKey.Modifiers);
        MarkKeyMapDirtyAndReload();
        EndKeyCapture();
        return true;
    }

    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        m_KeyRows[index].SetButtonsShown(false);
        m_StaticRows[index]->HideAndDeactivate();
    }
    KeyRow const& row = m_KeyGroups[m_ConflictCategory][m_ConflictRow];
    wchar_t name[0x100];
    KeyBindingLookup const& key = m_ConflictAlt ? row.Alt : row.Primary;
    KeyMapFormatBindingName(&key, name, _countof(name));
    m_DialogText[0]->SetText(name);
    m_DialogText[1]->SetTextIDs(IDS_IS_ALREADY_MAPPED_TO);
    m_DialogText[2]->SetTextIDs((unsigned)row.NameIDs);
    m_DialogButtonText[0]->SetTextIDs(IDS_CONTINUE);
    ShowKeyDialog();
    return true;
}

// During the capture, the left button is ignored and the other mouse buttons are bound on press.
// Retail: 0x004ada40
bool CNNPreferences::MouseEvent(Win3DMouseEvent const* event)
{
    char text[0x100];
    sprintf(text, "OnButton = %d\n", event->Button);
    OutputDebugStringA(text);
    if (!m_KeyCapture)
        return false;
    if (event->Button == WIN3D_MOUSE_LEFT)
        return true;
    if (event->Action != WIN3D_MOUSE_PRESS)
        return true;
    return TryBindKey(event->Button, KEY_MOD_NONE);
}

// Only one modifier is used: Shift before Ctrl before Alt. Escape ends the capture.
// Retail: 0x004adac0
bool CNNPreferences::KeyEvent(unsigned key, unsigned char const* modifiers)
{
    char text[0x100];
    sprintf(text, "OnKey = %d\n", key);
    OutputDebugStringA(text);

    if (m_KeyCapture)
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
    if (m_ConfirmMode)
    {
        CancelChanges();
        return true;
    }
    RequestPage(PREF_PAGE_ESCAPE);
    StopPreviewSounds();
    return true;
}

// Retail: 0x004ae030
std::vector<KeyRow> const& CNNPreferences::CurrentKeyGroup() const
{
    return m_KeyGroups[m_CurGroup];
}

// Retail: 0x004ae260
void CNNPreferences::SelectGroup(int group)
{
    m_CurGroup = group;
    std::vector<KeyRow> const& rows = CurrentKeyGroup();
    int const count = (int)rows.size();
    m_KeyScroll->SetScrollValue(0);
    m_KeyScroll->SetScrollRange(0, LastFirstKeyRow(rows));
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        bool const used = index < count;
        m_KeyRows[index].KeyButton->Clickable = used;
        m_KeyRows[index].AltKeyButton->Clickable = used;
        m_KeyRows[index].SetTextsShown(used);
    }
    FillKeyRows(0);
    if (count > PREF_KEY_ROWS)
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

// Retail: 0x004ae4b0
void CNNPreferences::ShowKeyMapPage()
{
    SelectGroup(0);
    for (KeyRowControls& controls : m_KeyRows)
    {
        controls.SetTextsShown(true);
        controls.SetButtonsShown(true);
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
    m_Title->SetTextIDs(IDS_CONTROL_OPTIONS);
    SetRowsHidden(false);
    m_CreditsText->HideAndDeactivate();
}

// Also takes the snapshot for Cancel.
// Retail: 0x004ae650
void CNNPreferences::ShowOptionPage(unsigned titleIDs)
{
    RefreshRows(REFRESH_ALL_ROWS);
    TakeSnapshot();
    ClearDirty();
    m_CancelButton->ShowAndActivate();
    m_CancelText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    if (m_CurPage == PREF_PAGE_VIDEO)
        m_StaticBar->ShowAndActivate();
    m_Title->SetTextIDs(titleIDs);
    SetRowsHidden(false);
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

// Retail: 0x004aeab0
void CNNPreferences::LeaveKeyMapPage()
{
    if (m_Dirty)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (KeyRowControls& controls : m_KeyRows)
    {
        controls.SetTextsShown(false);
        controls.SetButtonsShown(false);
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

// Retail: 0x004aebb0
void CNNPreferences::LeaveOptionPage(PrefPage page)
{
    if (m_Dirty)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (OptionRowControls& controls : m_OptionRows)
        controls.Hide();
    if (page == PREF_PAGE_INTERFACE)
    {
        for (OptionRowControls& controls : m_OptionRows)
            controls.Toggle->Clickable = true;
        m_VideoModeCycle->HideAndDeactivate();
        m_VideoTextFrame->HideAndDeactivate();
        m_VideoCycleFrame->HideAndDeactivate();
        m_VideoModeText->HideAndDeactivate();
    }
    if (page == PREF_PAGE_VIDEO)
        m_StaticBar->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_PageTexts[page]->SetTextColour(g_NNPaletteCyan);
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

void CNNPreferences::HideVideoConfirmDialog()
{
    HideDialogControls();
    SetRowsHidden(false);
    for (OptionRowControls& controls : m_OptionRows)
        controls.Caption->SetClickable(true);
}

// A width or height of 0 accepts any size. A bpp of 0 or less uses out->ColorBpp.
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
        // Both callers pass a size from the list of BuildWidescreenModeTable, so the shape is not
        // tested.
        out->Width = mode.Width;
        out->Height = mode.Height;
        break;
    }
    return out->Width != 0 && out->Height != 0;
}

// Retail: 0x004af230
void CNNPreferences::LoadKeyList(char const* path)
{
    for (std::vector<KeyRow>& group : m_KeyGroups)
        group.clear();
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
            }
            if (group == 1)
            {
                // Group 1 starts with the fixed row of the left mouse button, "SELECT / MOVE".
                KeyRow caption = KeyRow();
                caption.Primary.NicknameID = 0;
                caption.Primary.VirtualKey = MOUSE_KEY_BUTTON0;
                caption.Primary.Modifiers = 0;
                caption.NameIDs = IDS_SELECT_MOVE;
                caption.InfoIDs = IDS_SELECTS_TARGET_TURNS_SHIP;
                caption.CommandID = 0;
                caption.BindingKind = KEY_BINDING_PRIMARY_ONLY;
                caption.Editable = false;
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
                    KeyCmd const* const cmd = FindKeyCmdByNickname(nickname);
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

// A command id of NO_KEY_COMMAND makes a blank row. The Pause command cannot be bound again.
// Retail: 0x004af5c0
void CNNPreferences::AddKeyRow(int commandID, int category)
{
    if (category < 0 || category >= KEY_GROUP_COUNT)
        return;
    KeyRow row = KeyRow();
    row.Editable = true;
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
                    row.Editable = false;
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

// A row that is not editable shows its key in both columns.
// Retail: 0x004af900
void CNNPreferences::FillKeyRows(int first)
{
    std::vector<KeyRow> const& rows = CurrentKeyGroup();
    if ((unsigned)first > (unsigned)((int)rows.size() - PREF_KEY_ROWS))
        return;
    wchar_t name[0x100];
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        if ((unsigned)(first + index) >= (unsigned)rows.size())
            continue;
        KeyRow const& row = rows[first + index];
        KeyRowControls& controls = m_KeyRows[index];
        controls.Command->SetTextColour(g_NNPaletteCyan);
        controls.KeyButton->SetEdgeMask(WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT);
        ColorRGBA8 const keyColour = row.Editable ? g_NNPaletteCyan : g_NNPaletteGrey;
        controls.Key->SetTextColour(keyColour);
        controls.AltKey->SetTextColour(keyColour);
        if (row.BindingKind == KEY_BINDING_PRIMARY_ONLY)
        {
            KeyMapFormatBindingName(&row.Primary, name, _countof(name));
            controls.Key->SetText(name);
            controls.AltKey->SetText(row.Editable ? L"" : name);
        }
        else if (row.BindingKind == KEY_BINDING_PRIMARY_AND_ALT)
        {
            KeyMapFormatBindingName(&row.Primary, name, _countof(name));
            controls.Key->SetText(name);
            KeyMapFormatBindingName(&row.Alt, name, _countof(name));
            controls.AltKey->SetText(name);
        }
        else
        {
            controls.Key->SetText(L"");
            controls.AltKey->SetText(L"");
        }
        if (row.NameIDs > 0)
            controls.Command->SetTextIDs((unsigned)row.NameIDs);
        else
            controls.Command->SetText(L"");
    }
}

// Clear is offered only when the binding exists.
// Retail: 0x004afb80
void CNNPreferences::BeginKeyCapture(int row, bool alt)
{
    std::vector<KeyRow> const& rows = CurrentKeyGroup();
    KeyRow const& entry = rows[row];
    if (entry.BindingKind == KEY_BINDING_NONE || !entry.Editable)
        return;
    m_KeyCapture = true;
    CWin3D::PushCapture(this);
    m_CaptureRow = entry;
    m_DialogText[0]->SetTextIDs(IDS_PRESS_NEW_KEY_FOR);
    m_DialogText[1]->SetTextIDs((unsigned)entry.NameIDs);
    m_DialogButtonText[0]->SetTextIDs(IDS_CLEAR);
    m_DialogButtonText[1]->SetTextIDs(IDS_DIALOG_CANCEL);
    SetRowsHidden(true);
    m_SetKeyFrame->ShowAndActivate();
    m_DialogText[0]->ShowAndActivate();
    m_DialogText[1]->ShowAndActivate();
    m_DialogCancelButton->ShowAndActivate();
    m_DialogButtonText[1]->ShowAndActivate();
    bool overwrite = false;
    if (alt)
    {
        m_CaptureAlt = true;
        overwrite = entry.BindingKind == KEY_BINDING_PRIMARY_AND_ALT;
    }
    else
    {
        m_CaptureAlt = false;
        overwrite = entry.BindingKind != KEY_BINDING_NO_PRIMARY;
    }
    if (overwrite)
    {
        m_OverwriteButton->ShowAndActivate();
        m_DialogButtonText[0]->ShowAndActivate();
    }
}

// option = id, info, default, slider, not_in_game, min, max. A line with only the id is a header.
// With seed, default * 0.01 becomes the value of the option. This is a percentage only for sliders;
// ApplyPercent sets the other options again before their value is used.
// Retail: 0x004afd80
void PrefOption::ParseLine(INIReader const& reader, bool seed)
{
    unsigned const count = reader.GetNumParameters();
    ID = reader.GetValueInt(0);
    if (count > 1)
    {
        InfoIDs = reader.GetValueInt(1);
        DefaultValue = reader.GetValueInt(2);
        Slider = reader.GetValueBool(3);
        DisabledInGame = reader.GetValueBool(4);
        if (count > 5)
        {
            Minimum = reader.GetValueInt(5);
            Maximum = reader.GetValueInt(6);
        }
    }
    else
    {
        Header = true;
    }
    if (!seed)
        return;
    PerfOption* const perf = FindPerfOptionByIDs(ID);
    if (perf == nullptr)
        return;
    perf->Value = (float)(DefaultValue * UNIT_PER_PERCENT);
}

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
        option.Slider = false;
        option.DisabledInGame = false;
        option.Header = false;
        return option;
    }

    void ReadOptSection(INIReader& reader, std::vector<PrefOption>& options, bool seed)
    {
        while (reader.ReadValue())
        {
            if (!reader.IsValue("option"))
                continue;
            PrefOption option = BlankOption();
            option.ParseLine(reader, seed);
            options.push_back(option);
        }
    }

    PrefOption ModeOption(int id, bool on)
    {
        PrefOption option = BlankOption();
        option.ID = id;
        option.InfoIDs = id;
        option.DefaultValue = on ? 1 : 0;
        return option;
    }

    // Decomp-only: puts the options for the display mode below the resolution. On a page without
    // room for them, they take the place of the blank rows; a page that is still too long does not
    // get them.
    void AddModeOptions(std::vector<PrefOption>& options)
    {
        std::vector<PrefOption> rows = options;
        std::vector<PrefOption>::iterator const resolution =
            std::find_if(rows.begin(), rows.end(),
                         [](PrefOption const& row) { return row.ID == IDS_RESOLUTION; });
        if (resolution == rows.end())
            return;
        DisplayModeOptions const defaults = RenderMgrGetDefaultModeOptions();
        rows.insert(resolution + 1, {ModeOption(OPTION_WINDOWED, defaults.Windowed),
                                     ModeOption(OPTION_BORDERLESS, defaults.Borderless)});
        if (rows.size() > (size_t)PREF_OPTION_ROWS)
        {
            rows.erase(std::remove_if(rows.begin(), rows.end(),
                                      [](PrefOption const& row)
                                      { return row.ID == OPTION_FIELD_UNSET; }),
                       rows.end());
        }
        if (rows.size() <= (size_t)PREF_OPTION_ROWS)
            options = rows;
    }
} // namespace

// Retail: 0x004afe30
bool CNNPreferences::LoadOptList(char const* path)
{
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
            ReadOptSection(reader, m_InterfaceOptions, m_SeedMode);
        if (reader.IsHeader("Audio"))
            ReadOptSection(reader, m_AudioOptions, m_SeedMode);
        if (reader.IsHeader("Video"))
            ReadOptSection(reader, m_VideoOptions, m_SeedMode);
    }
    reader.Close();
    if (m_SeedMode)
        ApplyChangedPerfOptions();
    else
        AddModeOptions(m_InterfaceOptions);
    // Every row of a page exists.
    for (std::vector<PrefOption>* const options :
         {&m_InterfaceOptions, &m_AudioOptions, &m_VideoOptions})
    {
        while (options->size() < (size_t)PREF_OPTION_ROWS)
            options->push_back(BlankOption());
    }
    return opened;
}

// Retail: 0x004b0530
void CNNPreferences::TakeSnapshot()
{
    // A header has SNAPSHOT_HEADER_ROW, a slider its scroll value, a toggle the state of its
    // button. Also stops the preview sounds.
    if (m_SeedMode)
        return;
    std::vector<PrefOption> const* const options = CurrentOptions();
    for (int index = 0; options != nullptr && index < PREF_OPTION_ROWS; ++index)
    {
        PrefOption const& row = (*options)[index];
        if (row.Header)
        {
            m_Snapshot[index] = SNAPSHOT_HEADER_ROW;
        }
        else if (row.Slider)
        {
            CUIScroll const* const scroll =
                row.ID == IDS_RESOLUTION ? m_VideoModeCycle : m_OptionRows[index].Slider;
            m_Snapshot[index] = (float)(int)scroll->GetValue();
        }
        else
        {
            bool const on = m_OptionRows[index].Toggle->IsInSecondState();
            m_Snapshot[index] = (float)on;
        }
    }
    StopPreviewSounds();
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
    // Calls Apply only for a changed value.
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

// skipHeaders is set by the Defaults button.
void CNNPreferences::ApplyDefaults(std::vector<PrefOption> const& options, bool skipHeaders)
{
    for (PrefOption const entry : options)
    {
        if ((skipHeaders && entry.Header) || entry.DefaultValue == OPTION_FIELD_UNSET)
            continue;
        if (entry.Slider)
            SetSliderOption(entry.ID, entry.DefaultValue, NO_ROW);
        else
            SetToggleOption(entry.ID, entry.DefaultValue, NO_ROW);
    }
}

// Retail: 0x004b0370
void CNNPreferences::ApplyPercent(int percent)
{
    ApplyDefaults(m_InterfaceOptions, false);
    ApplyDefaults(m_AudioOptions, false);
    ApplyDefaults(m_VideoOptions, false);

    if (percent == PERCENT_FROM_DEFAULT_GRAPHICS)
        percent = (int)(FindPerfOption("default_graphics")->Applied * PERCENT_PER_UNIT);
    SetSliderOption(IDS_DETAIL, percent, NO_ROW);

    SetPerfOptionValue(FindPerfOption("advanced_graphics"), 0.0f);
}

// Sets the graphics options from the machine score, without the controls of the window.
// Retail: 0x004a9380
bool CNNPreferences::SeedGraphicsDefaults()
{
    std::unique_ptr<CNNPreferences> const dialog = std::make_unique<CNNPreferences>();
    dialog->m_SeedMode = true;
    dialog->LoadOptList(OPT_LIST_PATH);
    float const score = ProbeMachineGraphicsLevel();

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

    dialog->ApplyPercent((int)(score * PERCENT_PER_UNIT));
    return true;
}

void CNNPreferences::ApplyDetailPreset(int value)
{
    for (PrefOption const entry : m_VideoOptions)
    {
        if (entry.Minimum == OPTION_FIELD_UNSET || entry.ID == IDS_DETAIL)
            continue;
        if (!entry.Slider)
        {
            SetToggleOption(entry.ID, (value >= entry.Minimum && value <= entry.Maximum) ? 1 : 0, NO_ROW);
        }
        else if (value <= entry.Minimum)
        {
            SetSliderOption(entry.ID, 0, NO_ROW);
        }
        else if (value >= entry.Maximum)
        {
            SetSliderOption(entry.ID, SLIDER_PERCENT_MAX, NO_ROW);
        }
        else
        {
            double const scale = (double)SLIDER_PERCENT_MAX / (entry.Maximum - entry.Minimum);
            SetSliderOption(entry.ID, (int)(scale * (value - entry.Minimum)), NO_ROW);
        }
    }
    SetPerfOptionValue(FindPerfOption("general_graphics"),
                       (float)(value * UNIT_PER_PERCENT));
    if (m_SeedMode)
    {
        RefreshRows(IDS_DETAIL);
    }
    else
    {
        m_ApplyingPreset = true;
        RefreshRows(REFRESH_ALL_ROWS);
        m_ApplyingPreset = false;
    }
}

void CNNPreferences::SelectVideoMode(int value, int row)
{
    int match = 0;
    for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
    {
        if (m_CycleIndex[mode] == value)
            match = mode;
    }
    PrefVideoMode const found = m_Modes[match];
    m_SelectedMode.Width = found.Width;
    m_SelectedMode.Height = found.Height;
    wchar_t text[0x40];
    swprintf(text, _countof(text), L"%d x %d", found.Width, found.Height);
    if (m_BigVram)
    {
        m_SelectedMode.Bpp = found.Bpp;
        AppendColourDepth(text, found.Bpp);
    }
    if (row >= 0)
    {
        m_VideoModeText->SetText(text);
        RefreshRows(IDS_APPLY_RESOLUTION_CHANGE);
    }
}

// With a negative row, no control of the row changes and no preview sound plays.
// Retail: 0x004b1450
void CNNPreferences::SetSliderOption(int id, int value, int row)
{
    if (!DeviceSupportsOption(id))
        return;

    PerfOption* const option = FindPerfOptionByIDs(id);
    if (option != nullptr && id != IDS_DIFFICULTY)
    {
        float const scaled = (float)(value * UNIT_PER_PERCENT);
        SetPerfOptionValue(option, scaled);
        // These options have no slider of their own and follow another one.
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
    switch (id)
    {
    case IDS_GAMMA:
        swprintf(text, _countof(text), L"%3.2f", (float)value * 0.01f);
        if (row >= 0)
            m_OptionRows[row].Value->SetText(text);
        break;
    case IDS_RESOLUTION:
        if (value < 0)
            return;
        SelectVideoMode(value, row);
        break;
    case IDS_TOTAL_SOUND_ELEMENTS:
        swprintf(text, _countof(text), L"%d", value);
        if (row >= 0)
            m_OptionRows[row].Value->SetText(text);
        break;
    case IDS_DETAIL:
        ApplyDetailPreset(value);
        break;
    case IDS_DIALOGUE_VOLUME:
        if (row >= 0)
            PlayUISoundSlotLooped(UI_SOUND_VOICE_TEST);
        break;
    case IDS_SOUND_EFFECTS_VOLUME:
        if (row >= 0)
            PlayUISoundSlotLooped(UI_SOUND_EFFECTS_TEST);
        break;
    case IDS_INTERFACE_VOLUME:
        if (row >= 0)
            PlayUISoundSlotLooped(UI_SOUND_INTERFACE_TEST);
        break;
    case IDS_AMBIANCE_VOLUME:
        if (row >= 0)
            PlayUISoundSlotLooped(UI_SOUND_AMBIANCE_TEST);
        break;
    case IDS_MUSIC_VOLUME:
        // The preview plays only while no background music plays.
        if (row >= 0 && !IsClientBackgroundMusicPlaying())
            PlayUISoundSlotLooped(UI_SOUND_MUSIC_TEST);
        break;
    case IDS_DIFFICULTY:
    {
        // The server is told about a changed difficulty.
        float const scale = (float)(value * DIFFICULTY_SCALE_PER_LEVEL);
        if (GetPerfOptionSlot(PERF_SLOT_DIFFICULTY_SCALE) != scale)
        {
            SetPerfOptionValue(option, scale);
            unsigned const connection = GetPlayerConnectionID();
            if (g_Server != nullptr && connection != 0)
                g_Server->ReqDifficultyScale(scale, connection);
        }
        if (row < 0)
            break;

        // Another value shows no text.
        text[0] = 0;
        if ((unsigned)value <= MAX_DIFFICULTY_LEVEL)
            GetIDsStringWWithRawFallback(IDS_DIFFICULTY_GOD_MODE + (unsigned)value, text, (int)_countof(text));
        m_OptionRows[row].Value->SetText(text);
        break;
    }
    default:
        break;
    }

    UpdateDirty(NO_CHANGED_OPTION, NO_CHANGED_VALUE);
}

// Retail: 0x004b1c00
bool CNNPreferences::TryApplyVideoMode(PrefVideoMode wanted)
{
    m_CurrentMode = DisplayedMode();
    RenderMode mode = g_Display;
    mode.Width = 0;
    mode.Height = 0;
    mode.ColorBpp = wanted.Bpp;
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        if (!m_ModeAvail[index] || !IsSameMode(m_Modes[index], wanted))
            continue;
        FindVideoMode(&mode, wanted.Width, wanted.Height, OUT_MODE_BPP);
        if (!m_InGame)
            ResetGameflowRoomLetterbox();
    }
    if (mode.Width == 0 || mode.Height == 0)
        return false;
    SetRenderModeWithFallback(g_ClientGlobals.Window, &mode);
    m_ConfirmCountdown = VIDEO_CONFIRM_SECONDS;
    return true;
}

// IDS_APPLY_RESOLUTION_CHANGE is the button that applies the selected video mode.
// Retail: 0x004b1d20
void CNNPreferences::SetToggleOption(int id, int value, int row)
{
    if (!DeviceSupportsOption(id))
        return;

    bool const on = value > TOGGLE_ON_THRESHOLD;
    PerfOption* const option = FindPerfOptionByIDs(id);
    if (option != nullptr)
    {
        SetPerfOptionValue(option, (float)on);
        if (row >= 0)
        {
            wchar_t text[0x40];
            GetIDsStringWWithRawFallback(on ? IDS_TIP_ENABLED : IDS_TIP_DISABLED, text, (int)_countof(text));
            m_OptionRows[row].ToggleText->SetText(text);
        }
    }
    else if (IsModeOption(id))
    {
        SetModeOption(id, on);
    }

    if (id == IDS_APPLY_RESOLUTION_CHANGE)
    {
        if (TryApplyVideoMode(m_SelectedMode))
        {
            m_VideoConfirm = true;
            wchar_t text[0x40];
            GetIDsStringWWithRawFallback(IDS_CONFIRM_KEEP_SETTINGS, text, (int)_countof(text));
            m_DialogText[0]->SetText(text);
            GetIDsStringWWithRawFallback(IDS_REVERTING_IN, text, (int)_countof(text));
            m_DialogText[1]->SetText(text);
            ShowKeyDialog();
            for (OptionRowControls& controls : m_OptionRows)
                controls.Caption->SetClickable(false);
        }
        else
        {
            RefreshRows(REFRESH_ALL_ROWS);
        }
    }

    UpdateDirty(id, (float)on);
}

// Retail: 0x004b1f30
void CNNPreferences::UpdateDirty(int id, float value)
{
    if (m_SeedMode)
        return;
    bool found = !IsSameMode(m_CurrentMode, m_SelectedMode);
    std::vector<PrefOption> const* const options = CurrentOptions();
    for (int index = 0; options != nullptr && index < PREF_OPTION_ROWS && !found; ++index)
    {
        PrefOption const& row = (*options)[index];
        if (row.Header)
            continue;
        if (row.Slider)
        {
            if (row.ID == IDS_RESOLUTION)
                continue;
            if ((int)m_Snapshot[index] != (int)m_OptionRows[index].Slider->GetValue())
                found = true;
            continue;
        }
        if (!m_OptionRows[index].Toggle->HasFlag(WIN3D_VISIBLE))
            continue;
        if (row.ID == id)
        {
            // The click is reported before the button changes its state, so an equal value means a
            // change.
            if (m_Snapshot[index] == value)
                found = true;
            continue;
        }
        bool const on = m_OptionRows[index].Toggle->IsInSecondState();
        if ((float)on != m_Snapshot[index])
            found = true;
    }

    m_Dirty = found;
    m_CancelText->SetTextColour(found ? g_NNPaletteCyan : g_NNPaletteGrey);
    m_CancelButton->SetUseColour(!found);
    m_CancelButton->Clickable = found;
}

// The next Update shows the new state in the rows, or the old one after a failure.
void CNNPreferences::SetModeOption(int id, bool on)
{
    DisplayModeOptions options = RenderMgrGetModeOptions();
    if (id == OPTION_WINDOWED)
        options.Windowed = on;
    else
        options.Borderless = on;
    RenderMgrSetModeOptions(options);
    m_DisplayListed = false;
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

void CNNPreferences::BuildModeList()
{
    m_ListedDisplay = DisplayedMode();
    m_ListedOptions = RenderMgrGetModeOptions();
    m_DisplayListed = true;
    BuildWidescreenModeTable(m_Modes);
    ProbeModes();
}

void CNNPreferences::FollowDisplayChange()
{
    // A dialog hides the rows, and that for the resolution compares the old mode with the new one.
    if (m_VideoConfirm || m_ConfirmMode)
        return;
    if (m_DisplayListed && IsSameMode(m_ListedDisplay, DisplayedMode()) &&
        IsSameModeOptions(m_ListedOptions, RenderMgrGetModeOptions()))
        return;

    BuildModeList();
    // During a page change ShowOptionPage does this.
    if (m_CurPage != PREF_PAGE_INTERFACE || m_Flipping)
        return;
    for (int const id :
         {(int)IDS_RESOLUTION, (int)IDS_APPLY_RESOLUTION_CHANGE, OPTION_WINDOWED, OPTION_BORDERLESS})
        RefreshRows(id);
    UpdateDirty(NO_CHANGED_OPTION, NO_CHANGED_VALUE);
}

// Gives each available mode its position in the resolution control.
// Retail: 0x004b2440
void CNNPreferences::ProbeModes()
{
    unsigned long videoMemory = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &videoMemory);
    videoMemory >>= MEGABYTE_SHIFT;
    m_BigVram = videoMemory >= SMALL_VIDEO_MEMORY_MB + 1;

    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
        m_ModeAvail[index] = false;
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
                m_ModeAvail[slot] = true;
        }
    }

    // The control keeps the order of m_Modes, not that of the driver.
    m_ModeCount = 0;
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        m_CycleIndex[index] = NOT_IN_CYCLE;
        if (!m_ModeAvail[index])
            continue;
        if (!m_BigVram && m_Modes[index].Bpp != 16)
        {
            m_ModeAvail[index] = false;
            continue;
        }
        m_CycleIndex[index] = m_ModeCount;
        ++m_ModeCount;
    }
}

void CNNPreferences::RevertVideoMode(int row)
{
    if (IsSameMode(m_CurrentMode, m_SelectedMode))
        return;
    for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
    {
        if (!m_ModeAvail[mode] || !IsSameMode(m_Modes[mode], m_CurrentMode))
            continue;
        if (row >= 0)
            m_VideoModeCycle->SetScrollValue(m_CycleIndex[mode]);
        SetSliderOption(IDS_RESOLUTION, m_CycleIndex[mode], row);
    }
}

// Retail: 0x004b06a0
void CNNPreferences::Revert(bool apply)
{
    // With apply, the controls follow.
    if (m_SeedMode)
        return;
    std::vector<PrefOption> const* const options = CurrentOptions();
    for (int index = 0; options != nullptr && index < PREF_OPTION_ROWS; ++index)
    {
        PrefOption const& row = (*options)[index];
        if (row.Header)
            continue;
        if (row.Slider)
        {
            if (row.ID == IDS_RESOLUTION)
            {
                RevertVideoMode(apply ? index : NO_ROW);
                continue;
            }
            if ((float)(int)m_OptionRows[index].Slider->GetValue() == m_Snapshot[index])
                continue;
            int const restored = (int)m_Snapshot[index];
            if (apply)
                m_OptionRows[index].Slider->SetScrollValue(restored);
            SetSliderOption(row.ID, restored, apply ? index : NO_ROW);
            continue;
        }
        if (!m_OptionRows[index].ToggleText->HasFlag(WIN3D_VISIBLE))
            continue;
        // The snapshot holds the state of the button, which is the opposite of the option.
        bool const on = m_Snapshot[index] >= TOGGLE_ON_THRESHOLD;
        int const state = on ? 0 : 1;
        m_OptionRows[index].Toggle->SetSecondState(!state);
        SetToggleOption(row.ID, state, apply ? index : NO_ROW);
    }
    StopPreviewSounds();
}

void CNNPreferences::MoveVideoModeCycleToRow(int index)
{
    float const y = (float)-index * OPTION_ROW_PITCH;
    SetPosition3(m_VideoModeCycle, 0.0f, y, 0.0f);
    float const y2 = y + y;
    SetPosition3(m_VideoTextFrame, 0.0f, y2, 0.0f);
    SetPosition3(m_VideoCycleFrame, 0.0f, y2, 0.0f);
    SetPosition3(m_VideoModeText, 0.0f, y, 0.0f);
    m_VideoModeCycle->SetScrollRange(0, m_ModeCount - 1);

    // The last match wins. A mode that the list does not have shows the first position.
    int cycleValue = 0;
    for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
    {
        if (m_ModeAvail[mode] && IsSameMode(m_Modes[mode], DisplayedMode()))
            cycleValue = m_CycleIndex[mode];
    }
    m_VideoModeCycle->SetScrollValue(cycleValue);

    m_SelectedMode = DisplayedMode();
    m_CurrentMode = m_SelectedMode;
    wchar_t modeText[0x40];
    swprintf(modeText, _countof(modeText), L"%d x %d", m_SelectedMode.Width, m_SelectedMode.Height);
    if (m_BigVram)
        AppendColourDepth(modeText, m_SelectedMode.Bpp);
    m_VideoModeText->SetText(modeText);
    m_VideoModeCycle->ShowAndActivate();
    m_VideoTextFrame->ShowAndActivate();
    m_VideoCycleFrame->ShowAndActivate();
    m_VideoModeText->ShowAndActivate();
}

// The button is enabled while another mode is selected.
void CNNPreferences::ShowApplyResolutionButton(OptionRowControls& controls)
{
    wchar_t text[0x40];
    controls.Button->ShowAndActivate();
    controls.ButtonText->ShowAndActivate();
    GetIDsStringWWithRawFallback(IDS_APPLY, text, (int)_countof(text));
    controls.ButtonText->SetText(text);
    if (IsSameMode(m_SelectedMode, m_CurrentMode))
    {
        controls.ButtonText->SetTextColour(g_NNPaletteGrey);
        controls.Button->SetUseColour(true);
        controls.Button->Clickable = false;
    }
    else
    {
        controls.ButtonText->SetTextColour(g_NNPaletteCyan);
        controls.Button->SetUseColour(false);
        controls.Button->Clickable = true;
    }
}

void CNNPreferences::ShowDifficultyRow(OptionRowControls& controls, PerfOption const* option)
{
    float const applied = option->Applied;
    controls.Slider->SetScrollRange(0, MAX_DIFFICULTY_LEVEL);
    int const level = (int)(applied * 2.0);
    controls.Slider->SetScrollValue(level);
    controls.Slider->ShowAndActivate();
    wchar_t levelText[0x40];
    levelText[0] = 0;
    if ((unsigned)level <= MAX_DIFFICULTY_LEVEL)
        GetIDsStringWWithRawFallback(IDS_DIFFICULTY_GOD_MODE + (unsigned)level, levelText, (int)_countof(levelText));
    controls.Value->SetText(levelText);
    controls.Value->ShowAndActivate();
}

void CNNPreferences::ShowSoundElementsRow(OptionRowControls& controls)
{
    controls.Slider->SetScrollRange(s_SoundElementsMin, s_SoundElementsMax);
    float const count = (float)GetMaxSubmittedSounds();
    controls.Slider->SetScrollValue((int)count);
    controls.Slider->ShowAndActivate();
    wchar_t countText[0x40];
    swprintf(countText, _countof(countText), L"%1.0f", count);
    controls.Value->SetText(countText);
    controls.Value->ShowAndActivate();
}

// The preset row has a longer slider and a larger caption.
void CNNPreferences::ShowDetailPresetRow(OptionRowControls& controls)
{
    controls.Slider->SetSize(0.353f, 0.018f);
    SetPosition3(controls.Slider, -0.11f, 0.0f, 0.0f);
    if (!m_ApplyingPreset)
    {
        PerfOption const* const general = FindPerfOption("general_graphics");
        controls.Slider->SetScrollValue((int)(general->Applied * PERCENT_PER_UNIT));
    }
    controls.Slider->ShowAndActivate();
    controls.Caption->SetWidth(0.185f);
    controls.Caption->SetFontByName("PageHeader");
}

// id is REFRESH_ALL_ROWS or one option.
// Retail: 0x004b0920
void CNNPreferences::RefreshRows(int id)
{
    if (!m_SeedMode)
    {
        // ShowDetailPresetRow can have changed these.
        OptionRowControls& controls = m_OptionRows[0];
        controls.Slider->SetSize(0.24f, 0.014f);
        SetPosition3(controls.Slider, 0.0f, 0.0f, 0.0f);
        controls.Caption->SetFontByName("SubHeader");
        controls.Caption->SetWidth(0.215f);
    }

    std::vector<PrefOption> const* const options = CurrentOptions();
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        OptionRowControls& controls = m_OptionRows[index];
        if (!m_SeedMode)
            controls.Toggle->Clickable = true;
        PrefOption const row = options != nullptr ? (*options)[index] : BlankOption();
        int const rowID = row.ID;
        if (id != REFRESH_ALL_ROWS && id != rowID)
            continue;

        controls.Slider->SetScrollRange(0, SLIDER_PERCENT_MAX);
        controls.HideAllButCaption();
        if (rowID == OPTION_FIELD_UNSET)
        {
            controls.Caption->HideAndDeactivate();
            continue;
        }

        wchar_t text[0x40];
        if (row.Header)
        {
            controls.Caption->HideAndDeactivate();
            GetIDsStringWWithRawFallback((unsigned)rowID, text, (int)_countof(text));
            controls.Title->SetText(text);
            controls.Title->ShowAndActivate();
            continue;
        }
        if (IsOptionUnavailable(rowID))
            continue;

        controls.SetGreyed(row.DisabledInGame && m_InGame);
        controls.Caption->ShowAndActivate();
        GetOptionCaption(rowID, text);
        controls.Caption->SetText(text);
        if (IsModeOption(rowID))
        {
            controls.ShowToggle(GetModeOption(rowID));
            continue;
        }

        PerfOption const* const option = FindPerfOptionByIDs(rowID);
        if (option != nullptr)
        {
            if (row.Slider)
            {
                controls.Slider->SetScrollValue((int)(option->Applied * PERCENT_PER_UNIT));
                controls.Slider->ShowAndActivate();
            }
            else
            {
                controls.ShowToggle(option->Applied > TOGGLE_ON_THRESHOLD);
            }
        }

        switch (rowID)
        {
        case IDS_GAMMA:
        {
            if (option == nullptr)
                break;
            wchar_t value[0x40];
            swprintf(value, _countof(value), L"%3.2f", option->Applied);
            controls.Value->SetText(value);
            controls.Value->ShowAndActivate();
            break;
        }
        case IDS_RESOLUTION:
            MoveVideoModeCycleToRow(index);
            break;
        case IDS_APPLY_RESOLUTION_CHANGE:
            ShowApplyResolutionButton(controls);
            break;
        case IDS_DIFFICULTY:
            ShowDifficultyRow(controls, option);
            break;
        case IDS_TOTAL_SOUND_ELEMENTS:
            if (option == nullptr)
                break;
            ShowSoundElementsRow(controls);
            break;
        case IDS_DETAIL:
            ShowDetailPresetRow(controls);
            break;
        default:
        {
            // Only the caption.
            if (option != nullptr)
                break;
            controls.Caption->HideAndDeactivate();
            GetIDsStringWWithRawFallback((unsigned)rowID, text, (int)_countof(text));
            controls.Caption->SetText(text);
            controls.Caption->ShowAndActivate();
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

void CNNPreferences::CreateOptionRows()
{
    float rowY = 0.195f;
    if (!m_InGame)
        rowY = 0.205f;
    LoadOptList(OPT_LIST_PATH);
    float const scrollRowY = rowY + 0.007f;

    char name[0x100];
    for (int index = 0; index < PREF_OPTION_ROWS; ++index)
    {
        OptionRowControls& controls = m_OptionRows[index];
        float const offset = (float)index * OPTION_ROW_PITCH;
        float const rowTextY = rowY - offset;

        sprintf(name, "opt_titleText %d", index);
        Vector const titleRow = {-0.03f, rowTextY, 0.0f};
        controls.Title = CreateTextControl(name, "PageHeader", &titleRow, nullptr, 0.215f,
                                           0.03f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                           TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_text %d", index);
        Vector const textRow = {0.0f, rowTextY, 0.0f};
        controls.Caption = CreateTextControl(name, "SubHeader", &textRow, nullptr, 0.215f, 0.03f,
                                             NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                             TEXT_ANCHOR_CENTER);
        controls.Caption->SetClickable(true);
        controls.Caption->SetHoverPulse(false);

        sprintf(name, "opt_toggle %d", index);
        Vector const togglePosition = {0.415f, rowTextY, 0.0f};
        Vector const toggleExtents = {0.015f, 0.015f, 0.0f};
        controls.Toggle = CreateToggleButtonControl(
            BUTTON_FLAGS_NONE, name, "Interface\\NeuroNet\\Inventory\\check.3db",
            "Interface\\NeuroNet\\Inventory\\repairblackbox.3db", "ui_shipview_select", nullptr,
            &togglePosition, nullptr, &toggleExtents, IDS_TIP_ENABLED, IDS_TIP_DISABLED);
        controls.Toggle->SetGlow(true);
        controls.Toggle->SetColour(g_NNPaletteGrey);

        sprintf(name, "opt_toggleText %d", index);
        float const toggleTextY = rowTextY - 0.003f;
        Vector const toggleTextRow = {0.28f, toggleTextY, 0.0f};
        controls.ToggleText = CreateTextControl(name, "SubHeader", &toggleTextRow, nullptr,
                                                0.22f, 0.03f, NO_TEXT, FONT_ALIGN_END,
                                                NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_scroll %d", index);
        Vector const scrollPosition = {
            0.19f,
            scrollRowY - offset,
            -1.0f};
        controls.Slider = CreateUIScroll(name, &scrollPosition, 0.24f, 0.014f, 0, SLIDER_PERCENT_MAX, 1,
                                         WIN_HORIZONTAL);
        controls.Slider->SetScrollRange(0, SLIDER_PERCENT_MAX);
        controls.Slider->SetStepMode(true);
        controls.Slider->SetPageField(1.0f);

        sprintf(name, "opt_smallText %d", index);
        Vector const smallRow = {0.133f, rowTextY, 0.0f};
        controls.Value = CreateTextControl(name, "HudSmall", &smallRow, nullptr, 0.11f, 0.02f,
                                           NO_TEXT, FONT_ALIGN_END, NO_TOOL_TIP,
                                           TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_scrollTextLeft %d", index);
        float const scrollTextY = rowTextY + 0.017f;
        Vector const leftRow = {0.26f, scrollTextY, 0.0f};
        controls.SliderTextLeft = CreateTextControl(name, "ToolTip", &leftRow, nullptr, 0.11f,
                                                    0.02f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                                    TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_scrollTextRight %d", index);
        Vector const rightRow = {0.359f, scrollTextY, 0.0f};
        controls.SliderTextRight = CreateTextControl(name, "ToolTip", &rightRow, nullptr, 0.11f,
                                                     0.02f, NO_TEXT, FONT_ALIGN_END, NO_TOOL_TIP,
                                                     TEXT_ANCHOR_CENTER);

        sprintf(name, "opt_smallBtn %d", index);
        Vector const smallButtonRow = {0.32f, rowTextY, 0.0f};
        Vector const smallButtonExtents = {0.09f, 0.011f, 0.0f};
        controls.Button = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                  &smallButtonRow, &smallButtonExtents,
                                                  NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
        controls.Button->SetColour(g_NNPaletteGrey);
        controls.Button->FlushLines = true;

        sprintf(name, "opt_smallBtnText %d", index);
        Vector const smallButtonTextRow = {0.32f, toggleTextY, 0.0f};
        controls.ButtonText = CreateTextControl(name, "ItemName", &smallButtonTextRow, nullptr,
                                                0.18f, 0.03f, NO_TEXT, FONT_ALIGN_CENTER,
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
                                     0.27f, 0.03f, IDS_DIALOG_CANCEL, FONT_ALIGN_CENTER,
                                     NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    Vector const defaultsTextPosition = {-0.015f, -0.297f, 0.0f};
    m_DefaultsText = CreateTextControl(
        "opt_set_defaults_txt", "ItemName", &defaultsTextPosition, nullptr, 0.27f, 0.03f,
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
                                        0.219f, 0.03f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                        TEXT_ANCHOR_CENTER);
    m_VideoModeCycle->SetStepMode(true);
    m_VideoModeCycle->SetPageField(1.0f);
    m_VideoModeText->SetClickable(true);
}

void CNNPreferences::CreateKeyMapControls()
{
    LoadKeyList(KEY_LIST_PATH);
    Vector const scrollPosition = {0.415f, 0.135f, -1.0f};
    m_KeyScroll = CreateUIScroll("keymap_scroll", &scrollPosition, 0.015f, 0.39f, 0,
                                 LastFirstKeyRow(m_KeyGroups[0]), PREF_KEY_ROWS, WIN_VERTICAL);

    char name[0x100];
    for (int group = 0; group < KEY_GROUP_COUNT; ++group)
    {
        sprintf(name, "IGroup_Btn_Row%d", group);
        Vector const tabPosition = {(float)group * 0.175f - 0.03f, 0.19f, 0.0f};
        Vector const tabExtents = {0.07f, 0.015f, 0.0f};
        m_GroupButtons[group] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                        &tabPosition, &tabExtents, NO_TOOL_TIP,
                                                        NO_COMMAND, WIRE_EDGE_ALL);
        m_GroupButtons[group]->PulseWhileHovered = false;
    }

    {
        float const tabTextWidth = 0.125f;
        float const tabTextHeight = 0.0295f;
        Vector position = {-0.028f, 0.1875f, 0.0f};
        m_GroupTexts[0] = CreateTextControl(
            "IGroup_Txt_Row1", "ItemName", &position, nullptr, tabTextWidth, tabTextHeight,
            IDS_SHIP_CONTROLS, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        position.x = 0.148f;
        m_GroupTexts[1] = CreateTextControl(
            "IGroup_Txt_Row2", "ItemName", &position, nullptr, tabTextWidth, tabTextHeight,
            IDS_USER_INTERFACE, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        position.x = 0.324f;
        m_GroupTexts[2] = CreateTextControl(
            "IGroup_Txt_Row3", "ItemName", &position, nullptr, tabTextWidth, tabTextHeight,
            IDS_MULTIPLAYER, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        for (int group = 0; group < KEY_GROUP_COUNT; ++group)
            m_GroupTexts[group]->SetClickable(true);
    }

    for (int row = 0; row < PREF_KEY_ROWS; ++row)
    {
        KeyRowControls& controls = m_KeyRows[row];
        float const buttonY = KEY_ROW_TOP_Y - (float)(row - 1) * KEY_ROW_PITCH;
        Vector const rowExtents = {0.15f, 0.0295f, 0.0f};

        sprintf(name, "IBtn_Row%d", row);
        Vector const buttonPosition = {0.34f, buttonY, -1.0f};
        controls.KeyButton = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                     &buttonPosition, &rowExtents, NO_TOOL_TIP,
                                                     NO_COMMAND, WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT);
        controls.KeyButton->PulseWhileHovered = false;

        sprintf(name, "IBtn_alt_Row%d", row);
        Vector const altPosition = {0.64f, buttonY, -1.0f};
        controls.AltKeyButton = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                        &altPosition, &rowExtents, NO_TOOL_TIP,
                                                        NO_COMMAND, WIRE_EDGE_DEFAULT);
        controls.AltKeyButton->SetEdgeMask(0);

        float const captionOffset = ((float)row + 0.5f) * 0.0295f;

        sprintf(name, "ICommand_Row%d", row);
        Vector const commandPosition = {
            -0.014f,
            0.128f - captionOffset,
            0.0f};
        controls.Command = CreateTextControl(name, "ItemName", &commandPosition, nullptr, 0.196f,
                                             0.03f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                             TEXT_ANCHOR_CENTER);
        controls.Command->SetClickable(true);
        controls.Command->SetHoverPulse(false);

        float const keyY = 0.133f - captionOffset;
        sprintf(name, "IKey_Row%d", row);
        Vector const keyPosition = {0.17f, keyY, 0.0f};
        controls.Key = CreateTextControl(name, "ItemName", &keyPosition, nullptr, 0.145f, 0.017f,
                                         NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                         TEXT_ANCHOR_CENTER);
        sprintf(name, "IKey_alt_Row%d", row);
        Vector const keyAltPosition = {0.316f, keyY, 0.0f};
        controls.AltKey = CreateTextControl(name, "ItemName", &keyAltPosition, nullptr, 0.145f,
                                            0.017f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                            TEXT_ANCHOR_CENTER);
        controls.Key->SetClickable(true);
        controls.AltKey->SetClickable(true);
    }

    {
        Vector position = {0.17f, 0.153f, 0.0f};
        m_PrimaryKeyHeading = CreateTextControl("keymap_col1", "ItemName", &position, nullptr,
                                         0.145f, 0.017f, IDS_PRIMARY, FONT_ALIGN_CENTER,
                                         NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        position.x = 0.316f;
        m_SecondaryKeyHeading = CreateTextControl("keymap_col2", "ItemName", &position, nullptr,
                                         0.145f, 0.017f, IDS_SECONDARY, FONT_ALIGN_CENTER,
                                         NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    for (int row = 0; row < PREF_KEY_SEPARATORS; ++row)
    {
        sprintf(name, "Istatics_Row%d", row);
        Vector const staticPosition = {
            0.287f,
            KEY_ROW_TOP_Y - (float)(row - 1) * KEY_ROW_PITCH, -1.0f};
        Vector const staticExtents = {0.53f, 0.0295f, 0.0f};
        m_StaticRows[row] = CreateWireStaticControl(WIRE_FLAGS_NONE, name, &staticPosition,
                                                    &staticExtents, NO_TOOL_TIP, WIRE_EDGE_TOP);
    }

    m_StaticRows[PREF_KEY_ROWS]->FlushLines = true;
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

// Retail: 0x004a9790
bool CNNPreferences::Create(CWin3D* newParent, void* data)
{
    m_Creating = true;
    m_SeedMode = false;
    m_FlipAngle = 0.0;
    m_FlipSpeed = 360.0;
    m_Flipping = false;
    m_FlipHalf = false;
    m_ClosingAnim = false;
    m_Anim = -2.0;
    m_BigVram = false;
    m_KeyCapture = false;
    m_VideoConfirm = false;
    m_Closed = false;
    m_ApplyingPreset = false;
    m_Dirty = false;
    m_Conflict = false;
    m_ConfirmMode = false;

    BuildModeList();

    m_InGame = data == nullptr;
    m_CurGroup = 0;
    g_NNScreenUp = true;
    if (m_InGame)
        m_CursorDrawFlag = NNModalPauseGame();
    m_CurPage = PREF_PAGE_KEY_MAP;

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

    // A device with little video memory shows 16-bit colour, even in a 32-bit mode.
    m_CurrentMode = {0, 0, m_BigVram ? DisplayedMode().Bpp : 16};
    m_SelectedMode = m_CurrentMode;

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

    CreatePageColumn();
    CreateOptionRows();
    CreateOptionButtons();
    CreateResolutionControl();
    ClearDirty();
    LeaveOptionPage(PREF_PAGE_AUDIO);
    LeaveOptionPage(PREF_PAGE_VIDEO);
    CreateKeyMapControls();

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
