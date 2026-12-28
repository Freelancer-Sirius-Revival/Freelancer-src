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

#include <algorithm>
#include <stdio.h>
#include <vector>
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
    constexpr int NOT_IN_LIST = -1;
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
    int position = NOT_IN_LIST;
    for (int index = 0; index < (int)m_AvailableModes.size() && position == NOT_IN_LIST; ++index)
    {
        if (IsSameMode(m_AvailableModes[index], {width, height, bpp}))
            position = index;
    }
    for (int index = 0; index < (int)m_AvailableModes.size() && position == NOT_IN_LIST; ++index)
    {
        PrefVideoMode const& mode = m_AvailableModes[index];
        if (mode.Width == FALLBACK_MODE_WIDTH && mode.Height == FALLBACK_MODE_HEIGHT)
            position = index;
    }
    if (position == NOT_IN_LIST)
        position = 0;
    int const row = ResolutionRow();
    if (row >= 0)
    {
        m_VideoModeCycle->SetScrollRange(0, (int)m_AvailableModes.size() - 1);
        m_VideoModeCycle->SetScrollValue(position);
        SetSliderOption(IDS_RESOLUTION, position, row);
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
    if (value < 0 || value >= (int)m_AvailableModes.size())
        return;
    PrefVideoMode const found = m_AvailableModes[value];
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
    bool const listed =
        std::any_of(m_AvailableModes.begin(), m_AvailableModes.end(),
                    [&wanted](PrefVideoMode const& entry) { return IsSameMode(entry, wanted); });
    if (listed)
    {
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

namespace
{
    std::vector<PrefVideoMode> ReadDeviceModes()
    {
        std::vector<PrefVideoMode> modes;
        unsigned int count = 0;
        DALib::g_Pipeline->GetDisplayModeCount(&count);
        for (unsigned int index = 0; index < count; ++index)
        {
            PipelineDisplayMode mode;
            if (ReadDisplayMode(index, mode))
                modes.push_back({mode.Width, mode.Height, (int)PixelFormatGetDesc(mode.Format)->Bpp});
        }
        return modes;
    }
} // namespace

// Retail: 0x004b2440
void CNNPreferences::BuildModeList()
{
    m_ListedDisplay = DisplayedMode();
    m_ListedOptions = RenderMgrGetModeOptions();
    m_DisplayListed = true;

    unsigned long videoMemory = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &videoMemory);
    videoMemory >>= MEGABYTE_SHIFT;
    m_BigVram = videoMemory > SMALL_VIDEO_MEMORY_MB;

    // The control keeps the order of the table, not that of the driver.
    PrefVideoMode table[PREF_VIDEO_MODE_COUNT];
    BuildWidescreenModeTable(table);
    std::vector<PrefVideoMode> const deviceModes = ReadDeviceModes();
    m_AvailableModes.clear();
    for (PrefVideoMode const& entry : table)
    {
        bool const available =
            std::any_of(deviceModes.begin(), deviceModes.end(),
                        [&entry](PrefVideoMode const& mode) { return IsSameMode(mode, entry); });
        if (available && (m_BigVram || entry.Bpp == 16))
            m_AvailableModes.push_back(entry);
    }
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

void CNNPreferences::RevertVideoMode(int row)
{
    if (IsSameMode(m_CurrentMode, m_SelectedMode))
        return;
    for (int position = 0; position < (int)m_AvailableModes.size(); ++position)
    {
        if (!IsSameMode(m_AvailableModes[position], m_CurrentMode))
            continue;
        if (row >= 0)
            m_VideoModeCycle->SetScrollValue(position);
        SetSliderOption(IDS_RESOLUTION, position, row);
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
    m_VideoModeCycle->SetScrollRange(0, (int)m_AvailableModes.size() - 1);

    // The last match wins. A mode that the list does not have shows the first position.
    int shown = 0;
    for (int position = 0; position < (int)m_AvailableModes.size(); ++position)
    {
        if (IsSameMode(m_AvailableModes[position], DisplayedMode()))
            shown = position;
    }
    m_VideoModeCycle->SetScrollValue(shown);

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
    controls.Button->ShowAndActivate();
    controls.ButtonText->ShowAndActivate();
    controls.ButtonText->SetTextIDs(IDS_APPLY);
    SetButtonEnabled(controls.Button, controls.ButtonText,
                     !IsSameMode(m_SelectedMode, m_CurrentMode));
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
