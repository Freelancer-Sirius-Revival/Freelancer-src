// The resolution of the options window: the modes of the device, their choice and the question
// after a change.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#include "NNPreferencesInternal.h"
#include "Decomp/MsvcrtCompat.h"

#include "GameFlow/GF.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Common/Fonts/IDsStrings.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Render/PixelFormat.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Core/Widescreen.h"
#include "Decomp/TextBuffer.h"
#include "Interface/Win3D.h"
#include "Interface/Controls/WireControls.h"

#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <wchar.h>
#include <windows.h>

namespace
{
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

    bool IsSameModeOptions(DisplayModeOptions const& a, DisplayModeOptions const& b)
    {
        return a.Windowed == b.Windowed && a.Borderless == b.Borderless;
    }
} // namespace

PrefVideoMode DisplayedMode()
{
    return {g_Display.Width, g_Display.Height, g_Display.ColorBpp == 32 ? 32 : 16};
}

namespace
{
    void AppendColourDepth(wchar_t (&text)[0x40], int bpp)
    {
        wchar_t depth[0x10];
        FormatToBuffer(depth, L" x %d", bpp);
        AppendToBuffer(text, depth);
    }
} // namespace

void CNNPreferences::CountDownVideoConfirmation(double dt)
{
    m_ConfirmCountdown -= dt;
    if (m_ConfirmCountdown <= 0.0)
    {
        // The question of a page change is about all changes of the page.
        if (m_ConfirmMode)
            CancelChanges();
        else
            RestoreVideoMode();
        return;
    }
    wchar_t seconds[0x40];
    FormatToBuffer(seconds, L"%1.0f", m_ConfirmCountdown);
    m_DialogText[2]->SetText(seconds);
}

void CNNPreferences::HandleVideoConfirmation(CWin3D const* source)
{
    if (source == m_OverwriteButton)
        KeepVideoMode();
    else if (source == m_DialogCancelButton)
        RestoreVideoMode();
}

void CNNPreferences::KeepVideoMode()
{
    m_CurrentMode = m_SelectedMode;
    CloseVideoConfirmation();
}

void CNNPreferences::RestoreVideoMode()
{
    TryApplyVideoMode(m_CurrentMode);
    m_SelectedMode = m_CurrentMode;
    CloseVideoConfirmation();
}

void CNNPreferences::CloseVideoConfirmation()
{
    m_VideoConfirm = false;
    HideDialogControls();
    SetRowsHidden(false);
    for (OptionRowControls& controls : m_OptionRows)
        controls.Caption->SetClickable(true);
    RefreshRows(IDS_RESOLUTION);
    UpdateDirty(NO_CHANGED_OPTION, NO_CHANGED_VALUE);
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
