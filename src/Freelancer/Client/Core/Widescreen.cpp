// Decomp-only: the options page's resolution list, built from the device's modes and the
// desktop's shape. Declared in Widescreen.h.
//
// Decomp-only: the original writes five fixed 4:3 resolutions.

#include "Widescreen.h"
#include "Globals.h"
#include "RenderMgr.h"
#include "NeuroNet/NNPreferences.h"

#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"

#include <algorithm>
#include <math.h>
#include <stddef.h>
#include <vector>
#include <windows.h>

// Constants local to this file.
namespace
{
    // The smallest device mode the list takes.
    constexpr int MIN_MODE_WIDTH = 800;
    constexpr int MIN_MODE_HEIGHT = 600;

    // The width and height of an entry without a resolution.
    constexpr int NO_RESOLUTION = -1;
} // namespace

// Helpers local to this file.
namespace
{
    // Decomp-only: how far a resolution's aspect ratio may be from the desktop's and still count as
    // the desktop's shape. 1366x768 and 1360x768 are within 0.4 % of 16:9; 1280x800 is 10 % away.
    constexpr double PREF_DESKTOP_ASPECT_TOLERANCE = 0.01;

    // The five classic 4:3 resolutions.
    int const PREF_CLASSIC_RESOLUTIONS[][2] = {
        {800, 600}, {1024, 768}, {1152, 864}, {1280, 960}, {1600, 1200}};

    bool HasResolution(std::vector<PrefVideoMode> const& list, int width, int height)
    {
        for (size_t index = 0; index < list.size(); ++index)
        {
            if (list[index].Width == width && list[index].Height == height)
                return true;
        }
        return false;
    }

    void AddResolution(std::vector<PrefVideoMode>& list, int width, int height)
    {
        PrefVideoMode entry;
        entry.Width = width;
        entry.Height = height;
        entry.Bpp = 0;
        list.push_back(entry);
    }

    // In a window the resolution is the client area; true when the window with the frame of
    // the windowed style ApplyGameWindowLayout sets fits the desktop's work area.
    bool FitsWorkArea(int width, int height)
    {
        RECT workArea;
        if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &workArea, 0))
            return true;
        RECT frame = {0, 0, width, height};
        AdjustWindowRectEx(&frame, (DWORD)g_GameWindowedStyle, FALSE, 0);
        return frame.right - frame.left <= workArea.right - workArea.left &&
               frame.bottom - frame.top <= workArea.bottom - workArea.top;
    }

    // The display modes of the desktop's shape, smallest first; none for a desktop narrower than
    // 4:3. In a window only those that fit the work area.
    std::vector<PrefVideoMode> FindDesktopShapedModes(bool windowed)
    {
        std::vector<PrefVideoMode> modes;
        int desktopWidth = 0;
        int desktopHeight = 0;
        if (!WidescreenGetDesktopSize(&desktopWidth, &desktopHeight) ||
            desktopWidth * 3 < desktopHeight * 4)
            return modes;

        double const desktopAspect =
            (double)desktopWidth / (double)desktopHeight;
        unsigned int count = 0;
        DALib::g_Pipeline->GetDisplayModeCount(&count);
        for (unsigned int index = 0; index < count; ++index)
        {
            PipelineDisplayMode mode;
            if (!ReadDisplayMode(index, mode))
                continue;
            if (mode.Width < MIN_MODE_WIDTH || mode.Height < MIN_MODE_HEIGHT)
                continue;
            double const aspect =
                (double)mode.Width / (double)mode.Height;
            if (fabs(aspect / desktopAspect - 1.0) > PREF_DESKTOP_ASPECT_TOLERANCE)
                continue;
            if (windowed && !FitsWorkArea(mode.Width, mode.Height))
                continue;
            if (!HasResolution(modes, mode.Width, mode.Height))
                AddResolution(modes, mode.Width, mode.Height);
        }
        std::sort(modes.begin(), modes.end(),
                  [](PrefVideoMode const& a, PrefVideoMode const& b)
                  { return a.Width != b.Width ? a.Width < b.Width : a.Height < b.Height; });
        return modes;
    }

    // The desktop-shaped modes followed by the extra ones they do not hold. The smallest
    // desktop-shaped modes are dropped until the list fits PREF_VIDEO_RESOLUTION_COUNT.
    std::vector<PrefVideoMode> MergeModes(std::vector<PrefVideoMode> const& desktopShape,
                                          std::vector<PrefVideoMode> const& extra)
    {
        size_t const cap = (size_t)PREF_VIDEO_RESOLUTION_COUNT;
        size_t keep = desktopShape.size() < cap ? desktopShape.size() : cap;
        std::vector<PrefVideoMode> list;
        for (;;)
        {
            list.assign(desktopShape.end() - (ptrdiff_t)keep, desktopShape.end());
            for (size_t index = 0; index < extra.size(); ++index)
            {
                if (!HasResolution(list, extra[index].Width, extra[index].Height))
                    list.push_back(extra[index]);
            }
            if (list.size() <= cap || keep == 0)
                break;
            --keep;
        }
        return list;
    }
} // namespace

// Reserve space for the running resolution and keep the 16-bit and 32-bit lists aligned.
void BuildWidescreenModeTable(PrefVideoMode* modes)
{
    bool const windowed = g_Display.Fullscreen == 0;
    // The borderless window runs at its monitor's size: the list holds that size alone.
    bool const borderless = RenderMgrIsBorderless();

    std::vector<PrefVideoMode> desktopShape;
    if (!borderless)
        desktopShape = FindDesktopShapedModes(windowed);

    // The candidates of groups 2 and 3: the five classic ones (those that fit), then the running
    // mode when it is not one of them.
    std::vector<PrefVideoMode> extra;
    for (int index = 0; index < (int)_countof(PREF_CLASSIC_RESOLUTIONS) && !borderless; ++index)
    {
        int const width = PREF_CLASSIC_RESOLUTIONS[index][0];
        int const height = PREF_CLASSIC_RESOLUTIONS[index][1];
        if (windowed && !FitsWorkArea(width, height))
            continue;
        AddResolution(extra, width, height);
    }
    if (g_Display.Width > 0 && g_Display.Height > 0 &&
        !HasResolution(extra, g_Display.Width, g_Display.Height))
        AddResolution(extra, g_Display.Width, g_Display.Height);

    std::vector<PrefVideoMode> const list = MergeModes(desktopShape, extra);

    // The test ProbeModes uses for m_BigVram: 32-bit modes need MIN_32_BIT_VIDEO_MEMORY_MB.
    unsigned long videoMemory = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &videoMemory);
    bool const has32 = (videoMemory >> BYTES_TO_MB_SHIFT) >= MIN_32_BIT_VIDEO_MEMORY_MB;

    for (int index = 0; index < PREF_VIDEO_RESOLUTION_COUNT; ++index)
    {
        PrefVideoMode& low = modes[index];
        PrefVideoMode& high = modes[index + PREF_VIDEO_RESOLUTION_COUNT];
        if ((size_t)index < list.size())
        {
            high.Width = list[index].Width;
            high.Height = list[index].Height;
        }
        else
        {
            high.Width = NO_RESOLUTION;
            high.Height = NO_RESOLUTION;
        }
        high.Bpp = 32;
        low.Width = high.Width;
        low.Height = high.Height;
        low.Bpp = 16;
        bool const running16 = g_Display.ColorBpp == 16 && low.Width == g_Display.Width &&
                                low.Height == g_Display.Height;
        if (has32 && !running16)
        {
            low.Width = NO_RESOLUTION;
            low.Height = NO_RESOLUTION;
        }
    }
}
