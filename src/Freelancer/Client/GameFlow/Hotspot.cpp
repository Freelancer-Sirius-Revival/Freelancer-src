// Hotspot: the global list of hotspots and their construction, destruction and lookup. The
// class is declared in Hotspot.h.
//
// Retail: freelancer.exe, Client\supt\Hotspot.cpp.

#include "Hotspot.h"

#include "GF.h"
#include "RoomControl.h"

#include "DACOM/DACOM.h"

namespace
{
    // Does not own the hotspots.
    std::list<CHotspot*> s_Hotspots;
} // namespace

// Retail: 0x00555db0
CHotspot::CHotspot()
    : Owner(nullptr)
    , Cookie(0xffffffff)
    , Enabled(false)
    , Hovered(false)
{
    ScreenRect.Left = 0;
    ScreenRect.Top = 0;
    ScreenRect.RectWidth = 0;
    ScreenRect.RectHeight = 0;
    s_Hotspots.push_back(this);
}

// Retail: 0x00555ea0
CHotspot::~CHotspot()
{
    ClearHoveredHotspotIf(this);

    for (std::list<CHotspot*>::iterator it = s_Hotspots.begin(); it != s_Hotspots.end(); ++it)
    {
        if (*it == this)
        {
            s_Hotspots.erase(it);
            break;
        }
    }
}

// Retail: 0x00555f00
void CHotspot::SendEvent(HotspotEvent event, const int* point)
{
    if (Owner == nullptr)
        return;
    if (event == HOTSPOT_EVENT_ENTER)
        Owner->OnHotspotEnter(Cookie, point);
    else if (event == HOTSPOT_EVENT_LEAVE)
        Owner->OnHotspotLeave(Cookie, point);
    else if (event == HOTSPOT_EVENT_CLICK)
        Owner->OnHotspotClick(Cookie, point);
}

// Retail: 0x00556090
bool FindHotspotAt(const int* point, CHotspot** outHotspot)
{
    CHotspot* best = nullptr;
    float bestScore = 0.0f;

    for (CHotspot* const hotspot : s_Hotspots)
    {
        if (!hotspot->Enabled)
            continue;
        if (!hotspot->ScreenRect.PointIsInside(point[0], point[1]))
            continue;

        const Rect copy = hotspot->ScreenRect;
        int centerX = 0;
        int centerY = 0;
        copy.GetCenter(&centerX, &centerY);

        double score = 1.0;
        if (copy.RectWidth > 0 && copy.RectHeight > 0)
        {
            const double dx = (point[0] - centerX) / (double)copy.RectWidth;
            const double dy = (point[1] - centerY) / (double)copy.RectHeight;
            score = dy * dy + dx * dx;
        }

        if (best == nullptr || score < bestScore)
        {
            bestScore = (float)score;
            best = hotspot;
        }
    }

    if (best != nullptr)
    {
        *outHotspot = best;
        return true;
    }
    *outHotspot = nullptr;
    return false;
}

// Retail: 0x00556200
bool ReportLeakedHotspots()
{
    for (const CHotspot* const hotspot : s_Hotspots)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: hotspot = %p id = %d not freed\n", __FILE__, __LINE__, hotspot, hotspot->Cookie);
    }
    return s_Hotspots.size() == 0;
}
