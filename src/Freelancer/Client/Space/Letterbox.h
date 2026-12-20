// The cinematic letterbox: the black bars that slide in when a Thorn script takes the camera
// and slide out again when it gives it back.
//
// Retail: freelancer.exe, the letterbox globals and functions.

#pragma once

// The bars crop the camera viewport vertically to the configured cinema aspect (1.85 by
// default). A surface already that wide or wider keeps its full height.
//
// The state (Letterbox.cpp):
//
//   s_LetterboxAmount      from no bars at 0 to the full crop at 1.
//   s_LetterboxTarget      where the amount is heading
//   s_LetterboxSpeed       amount units per second
//   s_LetterboxAnimating   whether the amount is still moving
//   s_LetterboxLastCamera  the camera the current bars were applied to
//
// The last camera is what makes the effect survive a camera switch: the update reapplies
// the viewport whenever the camera it is handed differs from the one it saw last, even if the
// amount has not moved at all.

struct CSpaceCamera;
class CRoomCamera;

// The two ends of the amount: no bars, and the full crop.
constexpr float LETTERBOX_AMOUNT_NONE = 0.0f;
constexpr float LETTERBOX_AMOUNT_FULL = 1.0f;
// The speed every cinematic camera and screen moves the bars at: a third of a second from one
// end to the other.
constexpr float LETTERBOX_SLIDE_SPEED = 3.0f;

// Aim the bars at Target, moving at Speed per second. ScriptCamera calls this with
// (LETTERBOX_AMOUNT_FULL, LETTERBOX_SLIDE_SPEED) when a script takes over and
// (LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED) when it lets go.
//
// If the screen is already covered by the fade (IsFadeOpaque), the amount JUMPS to the target
// instead of animating -- there is nothing to see, so there is no reason to spend the third of
// a second. The fade is tested first, before anything else is stored.
void SetLetterboxTarget(float target, float speed);

// Forgets which camera the bars were last applied to, which forces the next update
// to reapply them. CGameCamera::ApplyViewport calls this straight after it resets the viewport,
// because that reset has just wiped the bars out of the camera.
void ForgetLetterboxCamera();

bool IsLetterboxVisible();          // strictly positive amount
float GetLetterboxAmount();
float GetLetterboxTarget();

// Advances the amount and, when anything changed, recomputes the camera's viewport. Called once
// a frame from CGameCamera::Update with the capped frame time. A null camera advances the
// amount and nothing more.
void UpdateLetterbox(CSpaceCamera* cam, float deltaSeconds);

// CRoomCamera::UpdateLetterbox is the room camera's twin of the above and shares
// s_LetterboxLastCamera with it.

// Height of one bar in pixels, rounded to the nearest pixel and clamped at zero.
int GetLetterboxBarHeight(float amount);
