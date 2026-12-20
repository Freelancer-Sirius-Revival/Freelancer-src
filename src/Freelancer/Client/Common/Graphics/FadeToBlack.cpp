// The full-screen fade: its setters and queries and the per-frame tick that moves the level
// toward the target.
//
// The state and the meaning of each global are described in FadeToBlack.h.
//
// Retail: freelancer.exe, Client\cmn\FadeToBlack.cpp.

#include "FadeToBlack.h"

#include "Core/RenderMgr.h"
#include "Space/Cameras/SpaceCamera.h"
#include "OpenGL.h"

// Helpers local to this file.
namespace
{
    // The fade levels of a covered and a clear screen.
    const float FADE_LEVEL_COVERED = 1.0f;
    const float FADE_LEVEL_CLEAR = 0.0f;

    // The duration of a fade that is given none, and its speed (1.0 / duration).
    const float DEFAULT_FADE_SECONDS = 1.0f;
    const float DEFAULT_FADE_SPEED = 1.0f;

    // How far DrawFade pushes each corner of its quad outward, in pixels.
    const float FADE_QUAD_OUTSET = 0.5f;

    // The client boots with the screen covered.
    float s_FadeLevel = FADE_LEVEL_COVERED;

    // With the level covered and the target clear the client boots already animating, so the
    // first ticks fade the covered screen in on their own.
    bool  s_FadeAnimating = true;
    float s_FadeTarget = FADE_LEVEL_CLEAR;
    // 1.0 / duration.
    float s_FadeSpeed = DEFAULT_FADE_SPEED;
    float s_FadeDuration = DEFAULT_FADE_SECONDS;
    bool  s_FadeSkipStep = false;

    // The live colour and the default. Nothing writes the default, so it stays black -- but
    // the setters still copy it every time, which is what clears a colour a previous
    // FadeInColoured left behind.
    ColorRGB s_FadeColour = {0.0f, 0.0f, 0.0f};
    const ColorRGB FADE_DEFAULT_COLOUR = {0.0f, 0.0f, 0.0f};

    // The per-tick clamp is compared as the double 0.1 and stored as the float 0.1f.
    const double MAX_FADE_STEP_COMPARE = 0.1;
    const float MAX_FADE_STEP_SECONDS = 0.1f;

    // IsFadeOpaque's threshold is the double 0.999; DrawFade's blend test compares against
    // the float 0.999f.
    const double FADE_OPAQUE_COMPARE = 0.999;
    const float FADE_OPAQUE_THRESHOLD = 0.999f;

    void ResetColourToDefault()
    {
        s_FadeColour.r = FADE_DEFAULT_COLOUR.r;
        s_FadeColour.g = FADE_DEFAULT_COLOUR.g;
        s_FadeColour.b = FADE_DEFAULT_COLOUR.b;
    }

    void CopyColour(const float* colour3)
    {
        s_FadeColour.r = colour3[0];
        s_FadeColour.g = colour3[1];
        s_FadeColour.b = colour3[2];
    }
} // namespace

// Retail: 0x00412010
bool IsFadeOpaque()
{
    // Unordered answers false.
    return (double)s_FadeLevel >= FADE_OPAQUE_COMPARE;
}

// Retail: 0x00412030
float GetFadeLevel()
{
    return s_FadeLevel;
}

// Retail: 0x00412040
float GetFadeTarget()
{
    return s_FadeTarget;
}

float GetFadeDuration()
{
    return s_FadeDuration;
}

const float* GetFadeColour()
{
    return &s_FadeColour.r;
}

// Retail: 0x00412050
void SetFadeTarget(float target, float speed)
{
    // Note it does NOT touch the level or the colour -- it only redirects a fade
    // that is already in whatever state it is in.
    s_FadeTarget = target;
    s_FadeAnimating = true;
    s_FadeSpeed = speed;
    s_FadeSkipStep = true;
}

// Retail: 0x00412070
void SetFadeImmediate(float level)
{
    // The hard cut: level and target both land on the argument and the animation
    // is switched off, so the next tick has nothing to do.
    s_FadeTarget = level;
    s_FadeLevel = level;
    s_FadeDuration = DEFAULT_FADE_SECONDS;
    s_FadeAnimating = false;
    ResetColourToDefault();
    s_FadeSpeed = DEFAULT_FADE_SPEED;
}

// Retail: 0x004120d0
void FadeIn(bool startOpaque)
{
    // The flag is the only conditional part; everything below it runs either way.
    if (startOpaque)
        s_FadeLevel = FADE_LEVEL_COVERED;

    s_FadeDuration = DEFAULT_FADE_SECONDS;
    ResetColourToDefault();
    s_FadeTarget = FADE_LEVEL_CLEAR;
    s_FadeAnimating = true;
    s_FadeSkipStep = true;
    s_FadeSpeed = DEFAULT_FADE_SPEED;
}

// Retail: 0x00412170
void FadeOut()
{
    // Unlike FadeIn this one always forces the starting level, because fading out
    // from a partly covered screen would shorten the fade.
    s_FadeDuration = DEFAULT_FADE_SECONDS;
    ResetColourToDefault();
    s_FadeLevel = FADE_LEVEL_CLEAR;
    s_FadeTarget = FADE_LEVEL_COVERED;
    s_FadeAnimating = true;
    s_FadeSkipStep = true;
    s_FadeSpeed = DEFAULT_FADE_SPEED;
}

// A fade from opaque defaults to one second. A continuing fade keeps its previous duration
// unless the caller supplies a positive duration.
// Retail: 0x004121d0
void FadeInColoured(const float* colour3, float duration, bool startOpaque)
{
    if (startOpaque)
    {
        s_FadeDuration = DEFAULT_FADE_SECONDS;
        s_FadeLevel = FADE_LEVEL_COVERED;
    }

    CopyColour(colour3);

    if (duration > 0.0f)
        s_FadeDuration = duration;

    s_FadeTarget = FADE_LEVEL_CLEAR;
    s_FadeAnimating = true;
    s_FadeSkipStep = true;
    s_FadeSpeed = static_cast<float>(1.0 / (double)s_FadeDuration);
}

// Start from a clear screen with a default duration of one second.
// Retail: 0x004122a0
void FadeOutColoured(const float* colour3, float duration)
{
    s_FadeDuration = DEFAULT_FADE_SECONDS;
    s_FadeLevel = FADE_LEVEL_CLEAR;

    CopyColour(colour3);

    if (duration > 0.0f)
        s_FadeDuration = duration;

    s_FadeTarget = FADE_LEVEL_COVERED;
    s_FadeAnimating = true;
    s_FadeSkipStep = true;
    s_FadeSpeed = static_cast<float>(1.0 / (double)s_FadeDuration);
}

// Retail: 0x00412360
void UpdateFade(float deltaSeconds)
{
    // The frame a fade is started on advances it by nothing at all, which stops a long load
    // frame from swallowing the whole fade.
    if (s_FadeSkipStep)
    {
        s_FadeSkipStep = false;
        deltaSeconds = 0.0f;
    }
    else if ((double)deltaSeconds > MAX_FADE_STEP_COMPARE)
    {
        deltaSeconds = MAX_FADE_STEP_SECONDS;
    }

    if (!s_FadeAnimating)
        return;

    // Unordered compares take the falling branch.
    if (s_FadeLevel < s_FadeTarget)
    {
        // One rounding at the store (x87).
        s_FadeLevel = (float)((double)s_FadeSpeed * deltaSeconds + (double)s_FadeLevel);
        if (!(s_FadeLevel >= s_FadeTarget))
            return;
        s_FadeLevel = s_FadeTarget;
        s_FadeAnimating = false;
        return;
    }

    // Equal or unordered stops the animation with the level left as it is.
    if (!(s_FadeLevel > s_FadeTarget))
    {
        s_FadeAnimating = false;
        return;
    }

    // One rounding at the store (x87).
    s_FadeLevel = (float)((double)s_FadeLevel - (double)s_FadeSpeed * deltaSeconds);
    if (!(s_FadeLevel <= s_FadeTarget))
        return;
    s_FadeLevel = s_FadeTarget;
    s_FadeAnimating = false;
}

// Cover the camera viewport or the whole surface. Leave blending and culling as drawn.
// Retail: 0x00412430
void DrawFade(ICamera* cam)
{
    // A NaN level draws nothing.
    const float level = s_FadeLevel;
    if (!(level > FADE_LEVEL_CLEAR))
        return;

    Win3DSetOrtho2D();
    Win3DSetViewport(nullptr, __FILE__, __LINE__);

    // Blending goes on only while the fade is see-through.
    if (level < FADE_OPAQUE_THRESHOLD)
    {
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    }
    else
    {
        Win3DDisable(WIN3D_BLEND);
    }

    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(0);

    // A null camera covers the surface RenderMgr last laid out (g_RenderSurfaceWidth /
    // g_RenderSurfaceHeight) -- not the options object's requested mode.
    int left = 0;
    int top = 0;
    int right = (int)g_RenderSurfaceWidth;
    int bottom = (int)g_RenderSurfaceHeight;
    if (cam != nullptr)
    {
        // The space camera from the space frame, the room camera from the room frame.
        const int* const rect = cam->GetViewport();
        left = rect[0];
        top = rect[1];
        right = rect[2];
        bottom = rect[3];
    }

    Win3DColor4f(s_FadeColour.r, s_FadeColour.g, s_FadeColour.b, level);

    // Each corner pushed half a pixel outward.
    Win3DBegin(WIN3D_QUADS);
    Win3DVertex3f((float)left - FADE_QUAD_OUTSET, (float)top - FADE_QUAD_OUTSET, 0.0f);
    Win3DVertex3f((float)right + FADE_QUAD_OUTSET, (float)top - FADE_QUAD_OUTSET, 0.0f);
    Win3DVertex3f((float)right + FADE_QUAD_OUTSET, (float)bottom + FADE_QUAD_OUTSET, 0.0f);
    Win3DVertex3f((float)left - FADE_QUAD_OUTSET, (float)bottom + FADE_QUAD_OUTSET, 0.0f);
    Win3DEnd();

    // Depth test and write go back on; culling and blending are NOT restored.
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
}
