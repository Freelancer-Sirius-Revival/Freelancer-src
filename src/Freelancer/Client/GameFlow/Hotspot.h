// A rectangle on the screen through which an object of a room reacts to the mouse.
//
// Retail: freelancer.exe, Client\supt\Hotspot.cpp.

#pragma once

// All hotspots are in one global list. The mouse handling in GF.cpp sends the events. Characters
// (CCharacterHotspot) are the only users.

#include "Common/RichText.h"

#include <list>

struct CRoomObject;

enum HotspotEvent : int
{
    HOTSPOT_EVENT_NONE = -1,  // ignored by SendEvent
    HOTSPOT_EVENT_ENTER = 1,
    HOTSPOT_EVENT_LEAVE = 2,
    HOTSPOT_EVENT_CLICK = 3,
};

class CHotspot
{
public:
    // Adds itself to the list.
    CHotspot();

    // Removes itself from the list and from the mouse handling.
    virtual ~CHotspot();

    // Calls the function of the owner for the event.
    void SendEvent(HotspotEvent event, int const* point);

    CRoomObject* Owner;
    unsigned long Cookie;   // passed to the owner
    bool Enabled;
    bool Hovered;          // the mouse is over it
    Rect ScreenRect;        // in pixels
};

// point is x, y. When several enabled hotspots contain it, the one whose centre is nearest wins,
// relative to its size. outHotspot is null when there is none.
bool FindHotspotAt(int const* point, CHotspot** outHotspot);

// Logs a warning for each hotspot that still exists. True when there is none.
bool ReportLeakedHotspots();
