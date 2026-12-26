// Decomp-only: the resolutions of the options page. The original always lists five.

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

namespace
{
    constexpr int MIN_MODE_WIDTH = 800;
    constexpr int MIN_MODE_HEIGHT = 600;

    constexpr int NO_RESOLUTION = -1;
} // namespace

namespace
{
    // 1366x768 and 1360x768 are within 0.4 % of 16:9; 1280x800 is 10 % away.
    constexpr double PREF_DESKTOP_ASPECT_TOLERANCE = 0.01;

    // The resolutions that the original lists.
    const int PREF_CLASSIC_RESOLUTIONS[][2] = {
        {800, 600}, {1024, 768}, {1152, 864}, {1280, 960}, {1600, 1200}};

    bool HasResolution(const std::vector<PrefVideoMode>& list, int width, int height)
    {
        for (const PrefVideoMode& mode : list)
        {
            if (mode.Width == width && mode.Height == height)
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

    // A window with its frame must fit; the resolution is the size inside the frame.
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

    // Smallest first.
    std::vector<PrefVideoMode> FindDesktopShapedModes(bool windowed)
    {
        std::vector<PrefVideoMode> modes;
        int desktopWidth = 0;
        int desktopHeight = 0;
        if (!WidescreenGetDesktopSize(&desktopWidth, &desktopHeight) ||
            desktopWidth * 3 < desktopHeight * 4)
            return modes;

        const double desktopAspect = (double)desktopWidth / desktopHeight;
        unsigned int count = 0;
        DALib::g_Pipeline->GetDisplayModeCount(&count);
        for (unsigned int index = 0; index < count; ++index)
        {
            PipelineDisplayMode mode;
            if (!ReadDisplayMode(index, mode))
                continue;
            if (mode.Width < MIN_MODE_WIDTH || mode.Height < MIN_MODE_HEIGHT)
                continue;
            const double aspect = (double)mode.Width / mode.Height;
            if (fabs(aspect / desktopAspect - 1.0) > PREF_DESKTOP_ASPECT_TOLERANCE)
                continue;
            if (windowed && !FitsWorkArea(mode.Width, mode.Height))
                continue;
            if (!HasResolution(modes, mode.Width, mode.Height))
                AddResolution(modes, mode.Width, mode.Height);
        }
        std::sort(modes.begin(), modes.end(),
                  [](const PrefVideoMode& a, const PrefVideoMode& b)
                  { return a.Width != b.Width ? a.Width < b.Width : a.Height < b.Height; });
        return modes;
    }

    // Drops the smallest modes of desktopShape until the list fits.
    std::vector<PrefVideoMode> MergeModes(const std::vector<PrefVideoMode>& desktopShape,
                                          const std::vector<PrefVideoMode>& extra)
    {
        const size_t cap = (size_t)PREF_VIDEO_RESOLUTION_COUNT;
        size_t keep = desktopShape.size() < cap ? desktopShape.size() : cap;
        std::vector<PrefVideoMode> list;
        for (;;)
        {
            list.assign(desktopShape.end() - (ptrdiff_t)keep, desktopShape.end());
            for (const PrefVideoMode& mode : extra)
            {
                if (!HasResolution(list, mode.Width, mode.Height))
                    list.push_back(mode);
            }
            if (list.size() <= cap || keep == 0)
                break;
            --keep;
        }
        return list;
    }
} // namespace

void BuildWidescreenModeTable(PrefVideoMode* modes)
{
    const bool windowed = g_Display.Fullscreen == 0;
    const bool borderless = RenderMgrIsBorderless();

    std::vector<PrefVideoMode> desktopShape;
    if (!borderless)
        desktopShape = FindDesktopShapedModes(windowed);

    std::vector<PrefVideoMode> extra;
    for (int index = 0; index < (int)_countof(PREF_CLASSIC_RESOLUTIONS) && !borderless; ++index)
    {
        const int width = PREF_CLASSIC_RESOLUTIONS[index][0];
        const int height = PREF_CLASSIC_RESOLUTIONS[index][1];
        if (windowed && !FitsWorkArea(width, height))
            continue;
        AddResolution(extra, width, height);
    }
    if (g_Display.Width > 0 && g_Display.Height > 0 &&
        !HasResolution(extra, g_Display.Width, g_Display.Height))
        AddResolution(extra, g_Display.Width, g_Display.Height);

    const std::vector<PrefVideoMode> list = MergeModes(desktopShape, extra);

    unsigned long videoMemory = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &videoMemory);
    const bool has32 = (videoMemory >> BYTES_TO_MB_SHIFT) >= MIN_32_BIT_VIDEO_MEMORY_MB;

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
        const bool running16 = g_Display.ColorBpp == 16 && low.Width == g_Display.Width &&
                                low.Height == g_Display.Height;
        if (has32 && !running16)
        {
            low.Width = NO_RESOLUTION;
            low.Height = NO_RESOLUTION;
        }
    }
}
