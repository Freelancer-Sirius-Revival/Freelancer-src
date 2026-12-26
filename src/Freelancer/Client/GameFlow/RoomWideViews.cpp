// Decomp-only: the room views whose set is made for 4:3 only.

#include "RoomWideViews.h"

#include "Core/Widescreen.h"

#include <algorithm>
#include <string.h>

namespace
{
    // The scale of a 16:9 surface.
    constexpr double SCALE_16_9 = 4.0 / 3.0;

    struct NamedRoomWideView
    {
        const char* SetScript; // without the folder
        const char* Camera;
        RoomWideView View;
    };

    const NamedRoomWideView WIDE_VIEWS[] = {
        // Beyond this scale the walls, the ground or the sky end inside the picture.
        {"br_01_cityscape_hardpoint_01.thn", "Camera_0", {1.30f, false}},
        {"br_02_cityscape_hardpoint_01.thn", "Camera_0", {1.16f, false}},
        {"br_03_bar_hardpoint_01.thn", "Camera_0", {1.28f, false}},
        {"br_03_cityscape_hardpoint_01.thn", "Camera_0", {1.32f, false}},
        {"br_04_bar_hardpoint_01.thn", "Camera_0", {1.38f, false}},
        {"br_04_deck_hardpoint_01.thn", "Camera_0", {1.03f, false}},
        {"br_05_deck_hardpoint_01.thn", "Camera_0", {1.67f, false}},
        {"bw_01_bar_hardpoint_01.thn", "Camera_0", {1.39f, false}},
        {"cv_01_bar_hardpoint_01.thn", "Camera_0", {1.57f, false}},
        {"ku_01_bar_hardpoint_01.thn", "Camera_0", {1.10f, false}},
        {"ku_01_cityscape_hardpoint_01.thn", "Camera_0", {1.26f, false}},
        {"ku_02_bar_hardpoint_01.thn", "Camera_0", {1.19f, false}},
        {"ku_02_cityscape_hardpoint_01.thn", "Camera_0", {1.26f, false}},
        {"ku_04_deck_hardpoint_01.thn", "Camera_0", {1.26f, false}},
        {"li_02_bar_hardpoint_01.thn", "Camera_0", {1.27f, false}},
        {"li_03_bar_hardpoint_01.thn", "Camera_0", {1.59f, false}},
        {"li_05_bar_hardpoint_01.thn", "Camera_0", {1.69f, false}},
        {"li_07_deck_hardpoint_01.thn", "Camera_0", {1.65f, false}},
        {"rh_01_bar_hardpoint_01.thn", "Camera_0", {1.10f, false}},
        {"rh_01_cityscape_hardpoint_01.thn", "Camera_0", {1.30f, false}},
        {"rh_02_bar_hardpoint_01.thn", "Camera_0", {1.14f, false}},
        {"rh_02_cityscape_hardpoint_01.thn", "Camera_0", {1.48f, false}},
        {"rh_03_cityscape_hardpoint_01.thn", "Camera_0", {1.21f, false}},
        {"rh_06_deck_hardpoint_01.thn", "Camera_0", {1.67f, false}},

        // The wall or column at the left edge is close to the camera.
        {"br_08_bar_hardpoint_01.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"br_08_bar_hardpoint_r5.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"br_08_bar_hardpoint_r6.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"br_08_bar_hardpoint_s028x.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"ku_08_bar_hardpoint_r5.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"ku_08_bar_hardpoint_r6.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"li_09_bar_hardpoint_r5.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"li_09_bar_hardpoint_r6.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"li_09_bar_hardpoint_s020x.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"pl_01_bar_hardpoint_01.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"pl_07_bar_hardpoint_01.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"pl_08_bar_hardpoint_01.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"pl_10_bar_hardpoint_01.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"rh_08_bar_hardpoint_r5.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
        {"rh_08_bar_hardpoint_r6.thn", "Camera_0", {ROOM_VIEW_NO_LIMIT, true}},
    };
} // namespace

const RoomWideView* FindRoomWideView(const std::string& setScript, const std::string& camera)
{
    // Without a folder, npos + 1 is the start of the text.
    const char* const fileName = setScript.c_str() + (setScript.find_last_of("\\/") + 1);
    for (const NamedRoomWideView& entry : WIDE_VIEWS)
    {
        if (_stricmp(entry.SetScript, fileName) == 0 && _stricmp(entry.Camera, camera.c_str()) == 0)
            return &entry.View;
    }
    return nullptr;
}

double LimitRoomWideScale(double surfaceScale, float widestScale)
{
    // Between 4:3 and 16:9 the picture is higher in relation to its width, so the corners reach the
    // end of the set earlier.
    const double share = (std::min<double>(surfaceScale, SCALE_16_9) - 1.0) / (SCALE_16_9 - 1.0);
    return std::min<double>(surfaceScale, 1.0 + (widestScale - 1.0) * share);
}

float BlendWidestScale(float from, float to, float t)
{
    // A larger limit has no effect, and the movement would jump at its end.
    const double largest =
        std::max<double>(WidescreenHorPlusScale((long long)g_RenderSurfaceWidth), SCALE_16_9);
    const double start = std::min<double>(from, largest);
    const double end = std::min<double>(to, largest);
    return (float)(start + (end - start) * t);
}
