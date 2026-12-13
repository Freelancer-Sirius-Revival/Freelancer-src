// The cinematic letterbox: setting the target, per-frame update for a space camera and for the
// room camera, and the queries.
//
// The globals and the mechanism are described in Letterbox.h.
//
// Retail: freelancer.exe, the letterbox functions.

#include "Letterbox.h"

#include "Common/Graphics/FadeToBlack.h"
#include "Core/RenderMgr.h"
#include "GameFlow/RoomCamera.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Core/Widescreen.h"

#include "Common/DecompExtended.h"
#include "Common/RichText.h"

#include <math.h>

// Helpers local to this file.
namespace
{
    // All zero at start except the speed, which holds 3.0f -- the same speed every caller
    // passes.
    float       s_LetterboxAmount = 0.0f;
    float       s_LetterboxTarget = 0.0f;
    float       s_LetterboxSpeed = 3.0f;
    bool        s_LetterboxAnimating = false;
    // ONE slot shared by both updates: the space camera update and the room camera update
    // store and compare the same pointer, so switching between the two kinds of camera also
    // counts as a camera change.
    void const* s_LetterboxLastCamera = nullptr;

    // The cinema aspect the bars converge on.
    float s_CinemaAspect = 1.85f;

    const DecompExtended::Key LETTERBOX_KEYS[] = {
        DecompExtended::Float("Cinematics", "letterbox_aspect", &s_CinemaAspect, 1.85f,
                            DecompExtended::SIDE_CLIENT, "width / height",
                            "Aspect ratio of the picture between the letterbox bars of a "
                            "cutscene; a screen at least this wide gets no bars.")
            .AtLeast(0.1),
    };

    DecompExtended::Registration s_LetterboxKeysRegistration(LETTERBOX_KEYS);

    // pi/360 (float) and 180/pi (double), the two constants the room camera update turns the
    // half-angle into a tangent and back with.
    const float PI_OVER360 = 0.008726646192371845f;
    const double RAD_TO_DEG = 57.29577791868205;

    // Read as signed ints: the surface size ApplyGameWindowLayout records, not the requested
    // display mode.
    void GetSurfaceSize(int* outWidth, int* outHeight)
    {
        *outWidth = (int)g_RenderSurfaceWidth;
        *outHeight = (int)g_RenderSurfaceHeight;
    }

    // The head both updates share.
    // Returns true whenever the amount was animating on entry, whether or not it has now
    // arrived. Arriving is NOT a return -- every path falls through to the camera part, which
    // is what re-applies the viewport on every tick of the slide.
    //
    // x87: the sum/difference stays on the FPU after the store, so the arrival test compares
    // the UNROUNDED value with the target.
    bool StepLetterboxAmount(float deltaSeconds)
    {
        if (!s_LetterboxAnimating)
            return false;

        if (s_LetterboxAmount < s_LetterboxTarget)
        {
            const double sum = (double)s_LetterboxSpeed * deltaSeconds + (double)s_LetterboxAmount;
            s_LetterboxAmount = (float)sum;
            // Still less, or unordered, keeps the animation going.
            if (!(sum >= (double)s_LetterboxTarget))
                return true;
            s_LetterboxAmount = s_LetterboxTarget;
        }
        else if (s_LetterboxAmount > s_LetterboxTarget)
        {
            const double difference = (double)s_LetterboxAmount -
                                      (double)s_LetterboxSpeed * deltaSeconds;
            s_LetterboxAmount = (float)difference;
            // Still greater, or unordered, keeps the animation going.
            if (!(difference <= (double)s_LetterboxTarget))
                return true;
            s_LetterboxAmount = s_LetterboxTarget;
        }
        // else: equal, or unordered -- the flag is simply dropped.

        s_LetterboxAnimating = false;
        return true;
    }
} // namespace

// An opaque fade hides the transition, so the next viewport uses the final amount.
// Retail: 0x0041a0f0
void SetLetterboxTarget(float target, float speed)
{
    // The fade test comes FIRST and assigns the TARGET to the amount, not the
    // other way round -- so a covered screen gets the finished bars immediately.
    if (IsFadeOpaque())
        s_LetterboxAmount = target;

    s_LetterboxTarget = target;
    s_LetterboxSpeed = speed;
    s_LetterboxAnimating = true;

    // The camera is forgotten, so the very next update reapplies the viewport even when the
    // amount landed on its target above and nothing is left to animate.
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
    // Strictly positive.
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

// Interpolate the aspect ratio before rounding each bar's height to whole pixels.
int GetLetterboxBarHeight(float amount)
{
    int width = 0;
    int height = 0;
    GetSurfaceSize(&width, &height);

    // Every intermediate stays on the x87 stack, so nothing is rounded to float on the way.
    const double surfaceAspect = (double)width / (double)height;
    const double divisor =
        ((double)s_CinemaAspect - surfaceAspect) * amount + surfaceAspect;
    const double bars =
        ((double)height - (double)width / divisor) * 0.5 + 0.5;

    // floor then conversion to int, so the +0.5 above makes it round-half-up rather than a
    // truncation. On a surface wider than s_CinemaAspect the formula goes negative and the
    // "bars" would grow the viewport past the surface; such a surface gets no bars (the
    // original never sees one and returns floor(bars) as it is).
    const int barHeight = (int)floor(bars);
    return barHeight > 0 ? barHeight : 0;
}

// A camera change reapplies the bars even after the animation stops.
// Retail: 0x0041a420
void UpdateLetterbox(CSpaceCamera* cam, float deltaSeconds)
{
    // Merely BEING animated counts as a change, so the bars are applied on every
    // tick of the slide.
    const bool stepped = StepLetterboxAmount(deltaSeconds);

    // A null camera is not an error -- the amount has been advanced and that is all this call
    // can do.
    if (cam == nullptr)
        return;

    // The camera is compared and stored before the change test.
    const bool cameraChanged = (s_LetterboxLastCamera != cam);
    s_LetterboxLastCamera = cam;
    if (!stepped && !cameraChanged)
        return;

    int width = 0;
    int height = 0;
    GetSurfaceSize(&width, &height);

    const int bars = GetLetterboxBarHeight(s_LetterboxAmount);

    // Built as extents and converted to inclusive edges before it reaches the camera.
    Rect bounds;
    bounds.Left = 0;
    bounds.Top = bars;
    bounds.RectWidth = width;
    bounds.RectHeight = height - bars * 2;

    const ViewRect view = RectToViewRect(bounds);

    // The flag argument is dead.
    cam->SetViewportEx(&view.Left, 0);
}

// Rebuild the room projection from the previous horizontal angle and the cropped viewport.
// Retail: 0x0041a140
void CRoomCamera::UpdateLetterbox(CRoomCamera* cam, float deltaSeconds)
{
    // The room camera has no two-argument viewport setter, so the viewport and
    // the projection fields are rebuilt inline.
    const bool stepped = StepLetterboxAmount(deltaSeconds);

    if (cam == nullptr)
        return;

    const bool cameraChanged = (s_LetterboxLastCamera != cam);
    s_LetterboxLastCamera = cam;
    if (!stepped && !cameraChanged)
        return;

    int width = 0;
    int height = 0;
    GetSurfaceSize(&width, &height);

    const int bars = GetLetterboxBarHeight(s_LetterboxAmount);

    Rect bounds;
    bounds.Left = 0;
    bounds.Top = bars;
    bounds.RectWidth = width;
    bounds.RectHeight = height - bars * 2;

    const ViewRect view = RectToViewRect(bounds);

    // Read BEFORE the viewport is stored.
    const float halfFovXDeg = cam->GetHalfFovXDeg();

    cam->m_Viewport[0] = view.Left;
    cam->m_Viewport[1] = view.Top;
    cam->m_Viewport[2] = view.Right;
    cam->m_Viewport[3] = view.Bottom;

    // Half extents from the edges, NO +1.
    cam->m_HalfWidth = (float)(cam->m_Viewport[2] - cam->m_Viewport[0]) * 0.5f;
    cam->m_HalfHeight = (float)(cam->m_Viewport[3] - cam->m_Viewport[1]) * 0.5f;

    // Both scales against the tangents the camera had BEFORE this call. Both are overwritten
    // below and nothing reads them in between; as in the original, the stores are still made.
    cam->m_XScale = cam->m_HalfWidth / cam->m_TanHalfFovX;
    cam->m_YScale = -(cam->m_HalfHeight / cam->m_TanHalfFovY);

    // The X side plane is normalised through RoomVec3Normalize.
    const double tanX =
        tan(((double)halfFovXDeg + (double)halfFovXDeg) * PI_OVER360);
    // Hor+ widescreen, as in RoomCamera.cpp: m_HalfFovXDeg keeps the 4:3 angle; the full-width
    // rectangle widens m_TanHalfFovX and the X plane, so the bars only crop height (the
    // original uses tanX itself).
    const double tanXWide = tanX * WidescreenHorPlusScale(bounds.RectWidth);
    cam->m_TanHalfFovX = (float)tanXWide;
    cam->m_HalfFovXDeg = (float)(atan2(tanX, 1.0) * RAD_TO_DEG);
    cam->m_PlaneX = {1.0f, 0.0f, (float)tanXWide};
    RoomVec3Normalize(&cam->m_PlaneX);

    cam->m_XScale = cam->m_HalfWidth / cam->m_TanHalfFovX;

    // The aspect is the RECTANGLE's, not the edges'; it stays unrounded for the division below.
    const double aspect = (double)bounds.RectWidth / (double)bounds.RectHeight;
    cam->m_Aspect = (float)aspect;

    // tanY from the stored tanX.
    const double tanY = (double)cam->m_TanHalfFovX / aspect;
    cam->m_TanHalfFovY = (float)tanY;
    cam->m_HalfFovYDeg = (float)(atan2(tanY, 1.0) * RAD_TO_DEG);
    cam->m_PlaneY = {0.0f, 1.0f, (float)tanY};
    RoomVec3Normalize(&cam->m_PlaneY);

    cam->m_YScale = -(cam->m_HalfHeight / cam->m_TanHalfFovY);
}
