// The fade of the whole screen.
//
// Retail: freelancer.exe, Client\cmn\FadeToBlack.cpp.

#include "FadeToBlack.h"

#include "Core/RenderMgr.h"
#include "Space/Cameras/SpaceCamera.h"
#include "OpenGL.h"

#include <algorithm>

namespace
{
    const float DEFAULT_FADE_SECONDS = 1.0f;
    const float DEFAULT_FADE_SPEED = 1.0f;

    // In pixels, so that the edges are covered.
    const float FADE_QUAD_OUTSET = 0.5f;

    float s_FadeLevel = FADE_LEVEL_COVERED;

    // The first fade starts with the program.
    bool  s_FadeAnimating = true;
    float s_FadeTarget = FADE_LEVEL_CLEAR;
    // Levels per second.
    float s_FadeSpeed = DEFAULT_FADE_SPEED;
    float s_FadeDuration = DEFAULT_FADE_SECONDS;
    bool  s_FadeSkipStep = false;

    ColorRGB s_FadeColour = {0.0f, 0.0f, 0.0f};
    const ColorRGB FADE_DEFAULT_COLOUR = {0.0f, 0.0f, 0.0f};

    const float MAX_FADE_STEP_SECONDS = 0.1f;

    // From here on the screen counts as covered.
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
    return s_FadeLevel >= FADE_OPAQUE_THRESHOLD;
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
    s_FadeTarget = target;
    s_FadeAnimating = true;
    s_FadeSpeed = speed;
    s_FadeSkipStep = true;
}

// Retail: 0x00412070
void SetFadeImmediate(float level)
{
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
    s_FadeDuration = DEFAULT_FADE_SECONDS;
    ResetColourToDefault();
    s_FadeLevel = FADE_LEVEL_CLEAR;
    s_FadeTarget = FADE_LEVEL_COVERED;
    s_FadeAnimating = true;
    s_FadeSkipStep = true;
    s_FadeSpeed = DEFAULT_FADE_SPEED;
}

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
    s_FadeSpeed = 1.0f / s_FadeDuration;
}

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
    s_FadeSpeed = 1.0f / s_FadeDuration;
}

// Retail: 0x00412360
void UpdateFade(float deltaSeconds)
{
    if (s_FadeSkipStep)
    {
        s_FadeSkipStep = false;
        deltaSeconds = 0.0f;
    }
    else if (deltaSeconds > MAX_FADE_STEP_SECONDS)
    {
        deltaSeconds = MAX_FADE_STEP_SECONDS;
    }

    if (!s_FadeAnimating)
        return;

    if (s_FadeLevel < s_FadeTarget)
        s_FadeLevel = std::min<float>(s_FadeLevel + s_FadeSpeed * deltaSeconds, s_FadeTarget);
    else
        s_FadeLevel = std::max<float>(s_FadeLevel - s_FadeSpeed * deltaSeconds, s_FadeTarget);
    if (s_FadeLevel == s_FadeTarget)
        s_FadeAnimating = false;
}

// Retail: 0x00412430
void DrawFade(const ICamera* cam)
{
    const float level = s_FadeLevel;
    if (level <= FADE_LEVEL_CLEAR)
        return;

    Win3DSetOrtho2D();
    Win3DSetViewport(nullptr, __FILE__, __LINE__);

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
    Win3DSetDepthWrite(false);

    int left = 0;
    int top = 0;
    int right = (int)g_RenderSurfaceWidth;
    int bottom = (int)g_RenderSurfaceHeight;
    if (cam != nullptr)
    {
        const int* const rect = cam->GetViewport();
        left = rect[0];
        top = rect[1];
        right = rect[2];
        bottom = rect[3];
    }

    Win3DColor4f(s_FadeColour.r, s_FadeColour.g, s_FadeColour.b, level);

    Win3DBegin(WIN3D_QUADS);
    Win3DVertex3f((float)left - FADE_QUAD_OUTSET, (float)top - FADE_QUAD_OUTSET, 0.0f);
    Win3DVertex3f((float)right + FADE_QUAD_OUTSET, (float)top - FADE_QUAD_OUTSET, 0.0f);
    Win3DVertex3f((float)right + FADE_QUAD_OUTSET, (float)bottom + FADE_QUAD_OUTSET, 0.0f);
    Win3DVertex3f((float)left - FADE_QUAD_OUTSET, (float)bottom + FADE_QUAD_OUTSET, 0.0f);
    Win3DEnd();

    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
}
