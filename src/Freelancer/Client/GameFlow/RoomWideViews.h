// Decomp-only: the room views whose set is made for 4:3 only. The other views show as much more at
// the sides as the surface is wider (Widescreen.h).

#pragma once

#include <string>

// The WidestScale of a view that every surface can show in full.
constexpr float ROOM_VIEW_NO_LIMIT = 100.0f;

struct RoomWideView
{
    // How much wider than on 4:3 the set can be shown. A wider surface shows less at the top and
    // bottom instead.
    float WidestScale;
    // The near plane cuts a wall open at the edge of a wide picture.
    bool CutByNearPlane;
};

// Null for a view that needs no change. setScript is the path of the set script.
RoomWideView const* FindRoomWideView(std::string const& setScript, std::string const& camera);

// The largest scale for the view on a surface whose own scale is surfaceScale.
double LimitRoomWideScale(double surfaceScale, float widestScale);

// The WidestScale during a camera movement. t runs from 0 to 1.
float BlendWidestScale(float from, float to, float t);
