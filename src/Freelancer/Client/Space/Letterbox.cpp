// The black bars around the picture of a cutscene.
//
// Retail: freelancer.exe, the letterbox functions.

#include "Letterbox.h"

#include "Common/Graphics/FadeToBlack.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"
#include "GameFlow/RoomCamera.h"
#include "Space/Cameras/SpaceCamera.h"

#include "Common/DecompExtended.h"
#include "Common/RichText.h"

#include <algorithm>
#include <math.h>

namespace
{
    float       s_LetterboxAmount = LETTERBOX_AMOUNT_NONE;
    float       s_LetterboxTarget = LETTERBOX_AMOUNT_NONE;
    float       s_LetterboxSpeed = LETTERBOX_SLIDE_SPEED;
    bool        s_LetterboxAnimating = false;
    // Shared by the space and the room camera, so a change between the two also counts as a new
    // camera.
    void const* s_LetterboxLastCamera = nullptr;

    float s_CinemaAspect = 1.85f;
    bool s_OriginalPicture = true;

    const DecompExtended::Key LETTERBOX_KEYS[] = {
        DecompExtended::Float("Cinematics", "letterbox_aspect", &s_CinemaAspect, 1.85f,
                            DecompExtended::SIDE_CLIENT, "width / height",
                            "Aspect ratio of the picture between the letterbox bars of a "
                            "cutscene. A wider screen gets bars at the sides, or none with "
                            "original_picture off. 1.333 shows the whole 4:3 picture.")
            .AtLeast(0.1),
        DecompExtended::Bool("Cinematics", "original_picture", &s_OriginalPicture, true,
                           DecompExtended::SIDE_CLIENT,
                           "On a wide screen a cutscene shows the same part of the scene as on 4:3, "
                           "with bars at the sides when the screen is wider than letterbox_aspect. "
                           "Off, it shows more at both sides. The scenes are made for 4:3, so "
                           "people can then appear, vanish or wait at the edges, and near objects "
                           "can be cut open."),
    };

    DecompExtended::Registration s_LetterboxKeysRegistration(LETTERBOX_KEYS);

    void GetSurfaceSize(int* outWidth, int* outHeight)
    {
        *outWidth = (int)g_RenderSurfaceWidth;
        *outHeight = (int)g_RenderSurfaceHeight;
    }

    // True when the amount was moving, also in the frame in which it arrives. The viewport must
    // be set in that frame, too.
    bool StepLetterboxAmount(float deltaSeconds)
    {
        if (!s_LetterboxAnimating)
            return false;

        if (s_LetterboxAmount < s_LetterboxTarget)
        {
            s_LetterboxAmount += s_LetterboxSpeed * deltaSeconds;
            if (s_LetterboxAmount < s_LetterboxTarget)
                return true;
            s_LetterboxAmount = s_LetterboxTarget;
        }
        else if (s_LetterboxAmount > s_LetterboxTarget)
        {
            s_LetterboxAmount -= s_LetterboxSpeed * deltaSeconds;
            if (s_LetterboxAmount > s_LetterboxTarget)
                return true;
            s_LetterboxAmount = s_LetterboxTarget;
        }

        s_LetterboxAnimating = false;
        return true;
    }

    // True when cam needs a new viewport: while the bars move and after a change of the camera.
    // Without a camera only the amount advances.
    bool StepLetterbox(void const* cam, float deltaSeconds)
    {
        const bool stepped = StepLetterboxAmount(deltaSeconds);
        if (cam == nullptr)
            return false;
        const bool cameraChanged = (s_LetterboxLastCamera != cam);
        s_LetterboxLastCamera = cam;
        return stepped || cameraChanged;
    }

    // The width in which a camera with OriginalPicture shows the horizontal angle of a 4:3 surface.
    double GetOriginalPictureWidth()
    {
        double const width = g_RenderSurfaceWidth;
        double const height = g_RenderSurfaceHeight;
        return std::min<double>(width, height * std::max<double>(s_CinemaAspect, 4.0 / 3.0));
    }

    // In pixels.
    int GetLetterboxSideBarWidth(bool originalPicture)
    {
        if (!originalPicture || !s_OriginalPicture)
            return 0;
        double const bars = (g_RenderSurfaceWidth - GetOriginalPictureWidth()) * 0.5;
        return (int)(bars * s_LetterboxAmount + 0.5);
    }

    // The picture between the bars, in pixels.
    Rect GetLetterboxBounds(bool originalPicture)
    {
        int width = 0;
        int height = 0;
        GetSurfaceSize(&width, &height);
        const int bars = GetLetterboxBarHeight(s_LetterboxAmount);
        const int sideBars = GetLetterboxSideBarWidth(originalPicture);

        Rect bounds;
        bounds.Left = sideBars;
        bounds.Top = bars;
        bounds.RectWidth = width - sideBars * 2;
        bounds.RectHeight = height - bars * 2;
        return bounds;
    }
} // namespace

// Retail: 0x0041a0f0
void SetLetterboxTarget(float target, float speed)
{
    // Behind a closed fade the bars jump to their end.
    if (IsFadeOpaque())
        s_LetterboxAmount = target;

    s_LetterboxTarget = target;
    s_LetterboxSpeed = speed;
    s_LetterboxAnimating = true;

    s_LetterboxLastCamera = nullptr;
}

// Retail: 0x0041a3d0
void ForgetLetterboxCamera()
{
    s_LetterboxLastCamera = nullptr;
}

// Retail: 0x0041a3e0
bool IsLetterboxVisible()
{
    return s_LetterboxAmount > 0.0f;
}

// Retail: 0x0041a400
float GetLetterboxAmount()
{
    return s_LetterboxAmount;
}

// Retail: 0x0041a410
float GetLetterboxTarget()
{
    return s_LetterboxTarget;
}

// In pixels.
int GetLetterboxBarHeight(float amount)
{
    int width = 0;
    int height = 0;
    GetSurfaceSize(&width, &height);

    const double surfaceAspect = (double)width / height;
    const double aspect = (s_CinemaAspect - surfaceAspect) * amount + surfaceAspect;
    const double bars = (height - width / aspect) * 0.5 + 0.5;

    // Rounded to the nearest pixel. A picture wider than s_CinemaAspect gives a negative value
    // and gets no bars.
    const int barHeight = (int)floor(bars);
    return barHeight > 0 ? barHeight : 0;
}

double CameraHorPlusScale(int viewportWidth, bool originalPicture)
{
    if (!originalPicture || !s_OriginalPicture)
        return WidescreenHorPlusScale(viewportWidth);
    bool const spansSurface = viewportWidth == (int)g_RenderSurfaceWidth;
    if (!spansSurface && viewportWidth != GetLetterboxBounds(originalPicture).RectWidth)
        return 1.0;
    // The bars cover a part of the picture and do not change its size.
    return viewportWidth / GetOriginalPictureWidth();
}

// Retail: 0x0041a420
void UpdateLetterbox(CSpaceCamera* cam, float deltaSeconds)
{
    if (!StepLetterbox(cam, deltaSeconds))
        return;

    const ViewRect view = RectToViewRect(GetLetterboxBounds(cam->OriginalPicture));

    cam->SetViewport(&view.Left);
}

// Retail: 0x0041a140
void CRoomCamera::UpdateLetterbox(CRoomCamera* cam, float deltaSeconds)
{
    if (StepLetterbox(cam, deltaSeconds))
        cam->SetViewport(GetLetterboxBounds(cam->m_OriginalPicture));
}
