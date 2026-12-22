// The fade of the whole screen at transitions. The level is 0 for a clear and 1 for a covered
// screen; the game starts covered and fades in.
//
// Retail: freelancer.exe, Client\cmn\FadeToBlack.cpp.

#pragma once

// True from 0.999.
// screen. This is what lets the letterbox snap instead of animating: nobody can see the change.
bool IsFadeOpaque();

float GetFadeLevel();
float GetFadeTarget();

// In seconds.
float GetFadeDuration();

constexpr float FADE_LEVEL_COVERED = 1.0f;
constexpr float FADE_LEVEL_CLEAR = 0.0f;

// speed is in levels per second. The colour stays.
void SetFadeTarget(float target, float speed);

// Set the level at once; the colour becomes black.
void SetFadeImmediate(float level);

// Fade in for one second, in black. With startOpaque from a covered screen, otherwise from the
// present level.
void FadeIn(bool startOpaque);

// Fade out for one second, in black, from a clear screen.
void FadeOut();

// duration is in seconds. Zero or less means one second, or for FadeInColoured without startOpaque
// the duration of the fade before.
void FadeInColoured(const float* colour3, float duration, bool startOpaque);
void FadeOutColoured(const float* colour3, float duration);

// The first call after the start of a fade does not advance it, and no call advances it by more
// than 0.1 s, so that a long load does not skip the fade.
void UpdateFade(float deltaSeconds);

// R, G, B.
const float* GetFadeColour();

// Draw the fade over the viewport of cam, or over the whole surface without a camera. Blending and
// culling are not restored.
struct ICamera;
void DrawFade(ICamera* cam);
