// The black bars above and below the picture of a cutscene.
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
    float       s_LetterboxAmount = LETTERBOX_AMOUNT_NONE;
    float       s_LetterboxTarget = LETTERBOX_AMOUNT_NONE;
    float       s_LetterboxSpeed = LETTERBOX_SLIDE_SPEED;
    bool        s_LetterboxAnimating = false;
    // Shared by the space and the room camera, so a change between the two also counts as a new
    // camera.
    void const* s_LetterboxLastCamera = nullptr;

    float s_CinemaAspect = 1.85f;

    const DecompExtended::Key LETTERBOX_KEYS[] = {
        DecompExtended::Float("Cinematics", "letterbox_aspect", &s_CinemaAspect, 1.85f,
                            DecompExtended::SIDE_CLIENT, "width / height",
                            "Aspect ratio of the picture between the letterbox bars of a "
                            "cutscene; a screen at least this wide gets no bars.")
            .AtLeast(0.1),
    };

    DecompExtended::Registration s_LetterboxKeysRegistration(LETTERBOX_KEYS);

    const float PI_OVER360 = 0.008726646192371845f;
    const double RAD_TO_DEG = 57.29577791868205;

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
            const double sum = (double)s_LetterboxSpeed * deltaSeconds + s_LetterboxAmount;
            s_LetterboxAmount = (float)sum;
            if (!(sum >= s_LetterboxTarget))
                return true;
            s_LetterboxAmount = s_LetterboxTarget;
        }
        else if (s_LetterboxAmount > s_LetterboxTarget)
        {
            const double difference = s_LetterboxAmount - (double)s_LetterboxSpeed * deltaSeconds;
            s_LetterboxAmount = (float)difference;
            if (!(difference <= s_LetterboxTarget))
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

    // The picture between the bars, in pixels.
    Rect GetLetterboxBounds()
    {
        int width = 0;
        int height = 0;
        GetSurfaceSize(&width, &height);
        const int bars = GetLetterboxBarHeight(s_LetterboxAmount);

        Rect bounds;
        bounds.Left = 0;
        bounds.Top = bars;
        bounds.RectWidth = width;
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

// Retail: 0x0041a420
void UpdateLetterbox(CSpaceCamera* cam, float deltaSeconds)
{
    if (!StepLetterbox(cam, deltaSeconds))
        return;

    const ViewRect view = RectToViewRect(GetLetterboxBounds());

    cam->SetViewportEx(&view.Left, 0);
}

// Keeps the horizontal angle.
// Retail: 0x0041a140
void CRoomCamera::UpdateLetterbox(CRoomCamera* cam, float deltaSeconds)
{
    if (!StepLetterbox(cam, deltaSeconds))
        return;

    const Rect bounds = GetLetterboxBounds();
    const ViewRect view = RectToViewRect(bounds);

    const float halfFovXDeg = cam->GetHalfFovXDeg();

    cam->m_Viewport[0] = view.Left;
    cam->m_Viewport[1] = view.Top;
    cam->m_Viewport[2] = view.Right;
    cam->m_Viewport[3] = view.Bottom;

    cam->m_HalfWidth = (float)(cam->m_Viewport[2] - cam->m_Viewport[0]) * 0.5f;
    cam->m_HalfHeight = (float)(cam->m_Viewport[3] - cam->m_Viewport[1]) * 0.5f;

    const double tanX = tan(halfFovXDeg * 2.0 * PI_OVER360);
    // m_HalfFovXDeg is the angle of a 4:3 picture. A wider picture shows more at the sides, and
    // the bars only take away height.
    const double tanXWide = tanX * WidescreenHorPlusScale(bounds.RectWidth);
    cam->m_TanHalfFovX = (float)tanXWide;
    cam->m_HalfFovXDeg = (float)(atan2(tanX, 1.0) * RAD_TO_DEG);
    cam->m_PlaneX = Normalize({1.0f, 0.0f, (float)tanXWide});

    cam->m_XScale = cam->m_HalfWidth / cam->m_TanHalfFovX;

    const double aspect = (double)bounds.RectWidth / bounds.RectHeight;
    cam->m_Aspect = (float)aspect;

    const double tanY = cam->m_TanHalfFovX / aspect;
    cam->m_TanHalfFovY = (float)tanY;
    cam->m_HalfFovYDeg = (float)(atan2(tanY, 1.0) * RAD_TO_DEG);
    cam->m_PlaneY = Normalize({0.0f, 1.0f, (float)tanY});

    cam->m_YScale = -(cam->m_HalfHeight / cam->m_TanHalfFovY);
}
