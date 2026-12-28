// The black bars around the picture while a Thorn script has the camera.
//
// Retail: freelancer.exe, the letterbox globals and functions.

#pragma once

// The picture between the bars has the aspect ratio [Cinematics] letterbox_aspect, 1.85 by
// default. A wider surface gets no bars, except for a camera with the picture of the original.
//
// The scenes of the original are made for the part of a 4:3 surface between its bars. On a wide
// surface people wait or appear beside this part, and the near plane cuts objects open there. With
// [Cinematics] original_picture a camera with OriginalPicture shows only this part, as large as
// possible: over the whole width up to letterbox_aspect, with bars at the sides on a wider surface.
//
// The amount runs from 0 (no bars) to 1. The update also sets the viewport when the camera is not
// the one of the last update, so the bars stay when the camera changes.

struct CSpaceCamera;
class CRoomCamera;

constexpr float LETTERBOX_AMOUNT_NONE = 0.0f;
constexpr float LETTERBOX_AMOUNT_FULL = 1.0f;
// Per second.
constexpr float LETTERBOX_SLIDE_SPEED = 3.0f;

// speed is per second. Behind a closed fade the bars jump to the target.
void SetLetterboxTarget(float target, float speed);

// The next update sets the viewport again. Needed after a reset of the viewport, which removes
// the bars.
void ForgetLetterboxCamera();

bool IsLetterboxVisible();
float GetLetterboxAmount();
float GetLetterboxTarget();

// Once per frame. Without a camera only the amount advances.
void UpdateLetterbox(CSpaceCamera* cam, float deltaSeconds);

// In pixels.
int GetLetterboxBarHeight(float amount);

// How much wider the view of a camera with this viewport is than on 4:3. viewportWidth is in pixels.
double CameraHorPlusScale(int viewportWidth, bool originalPicture);
