// The option pages of the options window: optlist.ini, the rows and the values of the options.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#include "NNPreferencesInternal.h"
#include "Decomp/MsvcrtCompat.h"

#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Core/PerfOptions.h"
#include "Render/PixelFormat.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Decomp/TextBuffer.h"
#include "Interface/Win3D.h"
#include "Interface/Controls/WireControls.h"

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
#include "Resources/StringIDs.h"

#include <algorithm>
#include <memory>
#include <stdio.h>
#include <wchar.h>
#include <windows.h>

namespace
{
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

    // [Sound] interface_volume_follows_sfx, ambience_volume_follows_music: the effects slider also
    // sets the volume of the interface, the music slider that of the ambience.
    // [Sound] sound_elements_min, sound_elements_max: the range of the slider for the sound
    // elements.
    bool s_InterfaceVolumeFollowsSfx = true;
    bool s_AmbienceVolumeFollowsMusic = true;
    int s_SoundElementsMin = 32;
    int s_SoundElementsMax = 120;

    const DecompExtended::Key SOUND_KEYS[] = {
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

    DecompExtended::Registration s_SoundKeysRegistration(SOUND_KEYS);
} // namespace

void StopPreviewSounds()
{
    StopUISoundSlot(UI_SOUND_VOICE_TEST);
    StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
    StopUISoundSlot(UI_SOUND_MUSIC_TEST);
    StopUISoundSlot(UI_SOUND_INTERFACE_TEST);
    StopUISoundSlot(UI_SOUND_AMBIANCE_TEST);
}

namespace
{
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

    ModeOptionTexts const MODE_OPTION_TEXTS[] = {
        {OPTION_WINDOWED, DecompStrings::WINDOWED, DecompStrings::WINDOWED_TIP},
        {OPTION_BORDERLESS, DecompStrings::BORDERLESS, DecompStrings::BORDERLESS_TIP},
    };
} // namespace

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

namespace
{
    bool IsModeOption(int id)
    {
        return FindModeOptionTexts(id) != nullptr;
    }

    bool GetModeOption(int id)
    {
        DisplayModeOptions const options = RenderMgrGetModeOptions();
        return id == OPTION_WINDOWED ? options.Windowed : options.Borderless;
    }

    void GetOptionCaption(int id, wchar_t (&text)[0x40])
    {
        ModeOptionTexts const* const texts = FindModeOptionTexts(id);
        if (texts != nullptr)
            swprintf(text, _countof(text), L"%ls", DecompStrings::Get(texts->Caption));
        else
            GetIDsStringWWithRawFallback((unsigned)id, text, (int)_countof(text));
    }
} // namespace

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
    void ReadOptSection(INIReader& reader, std::vector<PrefOption>& options, bool seed)
    {
        while (reader.ReadValue())
        {
            if (!reader.IsValue("option"))
                continue;
            PrefOption option;
            option.ParseLine(reader, seed);
            options.push_back(option);
        }
    }

    PrefOption ModeOption(int id, bool on)
    {
        PrefOption option;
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
                                      { return row.ID == PrefOption::UNSET; }),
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
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not open %s",
              __FILE__, __LINE__, path);
        FillOptionPages();
        return false;
    }
    reader.WarnUnknownNames();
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
    FillOptionPages();
    return true;
}

// Every row of a page exists, also without optlist.ini.
void CNNPreferences::FillOptionPages()
{
    for (std::vector<PrefOption>* const options :
         {&m_InterfaceOptions, &m_AudioOptions, &m_VideoOptions})
    {
        if (options->size() < (size_t)PREF_OPTION_ROWS)
            options->resize(PREF_OPTION_ROWS);
    }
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
    for (PrefOption const& entry : options)
    {
        if ((skipHeaders && entry.Header) || entry.DefaultValue == PrefOption::UNSET)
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
    for (PrefOption const& entry : m_VideoOptions)
    {
        if (entry.Minimum == PrefOption::UNSET || entry.ID == IDS_DETAIL)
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
            GameClientID const connection = GetPlayerConnectionID();
            if (g_Server != nullptr && connection != NO_CLIENT_ID)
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

    // A default value for the button does not press it.
    if (id == IDS_APPLY_RESOLUTION_CHANGE && row >= 0)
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

void CNNPreferences::RefreshRow(int index, PrefOption const& row)
{
    OptionRowControls& controls = m_OptionRows[index];
    int const rowID = row.ID;
    wchar_t text[0x40];
    if (row.Header)
    {
        controls.Caption->HideAndDeactivate();
        GetIDsStringWWithRawFallback((unsigned)rowID, text, (int)_countof(text));
        controls.Title->SetText(text);
        controls.Title->ShowAndActivate();
        return;
    }
    if (IsOptionUnavailable(rowID))
        return;

    controls.SetGreyed(row.DisabledInGame && m_InGame);
    controls.Caption->ShowAndActivate();
    GetOptionCaption(rowID, text);
    controls.Caption->SetText(text);
    if (IsModeOption(rowID))
    {
        controls.ShowToggle(GetModeOption(rowID));
        return;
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
        PrefOption const row = options != nullptr ? (*options)[index] : PrefOption();
        int const rowID = row.ID;
        if (id != REFRESH_ALL_ROWS && id != rowID)
            continue;

        controls.Slider->SetScrollRange(0, SLIDER_PERCENT_MAX);
        controls.HideAllButCaption();
        if (rowID == PrefOption::UNSET)
        {
            controls.Caption->HideAndDeactivate();
            continue;
        }
        RefreshRow(index, row);
    }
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

        FormatToBuffer(name, "opt_titleText %d", index);
        Vector const titleRow = {-0.03f, rowTextY, 0.0f};
        controls.Title = CreateTextControl(name, "PageHeader", &titleRow, nullptr, 0.215f,
                                           0.03f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                           TEXT_ANCHOR_CENTER);

        FormatToBuffer(name, "opt_text %d", index);
        Vector const textRow = {0.0f, rowTextY, 0.0f};
        controls.Caption = CreateTextControl(name, "SubHeader", &textRow, nullptr, 0.215f, 0.03f,
                                             NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                             TEXT_ANCHOR_CENTER);
        controls.Caption->SetClickable(true);
        controls.Caption->SetHoverPulse(false);

        FormatToBuffer(name, "opt_toggle %d", index);
        Vector const togglePosition = {0.415f, rowTextY, 0.0f};
        Vector const toggleExtents = {0.015f, 0.015f, 0.0f};
        controls.Toggle = CreateToggleButtonControl(
            BUTTON_FLAGS_NONE, name, "Interface\\NeuroNet\\Inventory\\check.3db",
            "Interface\\NeuroNet\\Inventory\\repairblackbox.3db", "ui_shipview_select", nullptr,
            &togglePosition, nullptr, &toggleExtents, IDS_TIP_ENABLED, IDS_TIP_DISABLED);
        controls.Toggle->SetGlow(true);
        controls.Toggle->SetColour(g_NNPaletteGrey);

        FormatToBuffer(name, "opt_toggleText %d", index);
        float const toggleTextY = rowTextY - 0.003f;
        Vector const toggleTextRow = {0.28f, toggleTextY, 0.0f};
        controls.ToggleText = CreateTextControl(name, "SubHeader", &toggleTextRow, nullptr,
                                                0.22f, 0.03f, NO_TEXT, FONT_ALIGN_END,
                                                NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

        FormatToBuffer(name, "opt_scroll %d", index);
        Vector const scrollPosition = {
            0.19f,
            scrollRowY - offset,
            -1.0f};
        controls.Slider = CreateUIScroll(name, &scrollPosition, 0.24f, 0.014f, 0, SLIDER_PERCENT_MAX, 1,
                                         WIN_HORIZONTAL);
        controls.Slider->SetScrollRange(0, SLIDER_PERCENT_MAX);
        controls.Slider->SetStepMode(true);
        controls.Slider->SetPageField(1.0f);

        FormatToBuffer(name, "opt_smallText %d", index);
        Vector const smallRow = {0.133f, rowTextY, 0.0f};
        controls.Value = CreateTextControl(name, "HudSmall", &smallRow, nullptr, 0.11f, 0.02f,
                                           NO_TEXT, FONT_ALIGN_END, NO_TOOL_TIP,
                                           TEXT_ANCHOR_CENTER);

        FormatToBuffer(name, "opt_scrollTextLeft %d", index);
        float const scrollTextY = rowTextY + 0.017f;
        Vector const leftRow = {0.26f, scrollTextY, 0.0f};
        controls.SliderTextLeft = CreateTextControl(name, "ToolTip", &leftRow, nullptr, 0.11f,
                                                    0.02f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                                    TEXT_ANCHOR_CENTER);

        FormatToBuffer(name, "opt_scrollTextRight %d", index);
        Vector const rightRow = {0.359f, scrollTextY, 0.0f};
        controls.SliderTextRight = CreateTextControl(name, "ToolTip", &rightRow, nullptr, 0.11f,
                                                     0.02f, NO_TEXT, FONT_ALIGN_END, NO_TOOL_TIP,
                                                     TEXT_ANCHOR_CENTER);

        FormatToBuffer(name, "opt_smallBtn %d", index);
        Vector const smallButtonRow = {0.32f, rowTextY, 0.0f};
        Vector const smallButtonExtents = {0.09f, 0.011f, 0.0f};
        controls.Button = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                  &smallButtonRow, &smallButtonExtents,
                                                  NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);
        controls.Button->SetColour(g_NNPaletteGrey);
        controls.Button->FlushLines = true;

        FormatToBuffer(name, "opt_smallBtnText %d", index);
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
