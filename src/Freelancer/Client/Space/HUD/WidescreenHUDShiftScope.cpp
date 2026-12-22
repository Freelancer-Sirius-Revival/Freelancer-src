// Corner-window shear for the in-flight HUD on a widescreen surface.
//
// The mechanism and the list of windows are described in WidescreenHUDShiftScope.h.
//
// Decomp-only: the in-flight HUD's corner windows at the edges of a widescreen surface; nothing
// here exists in retail.

#include "WidescreenHUDShiftScope.h"

#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/ButtonMover.h"
#include "HUDComm.h"
#include "Common/Mouse.h"
#include "NeuroNet/NNMainButton.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Pages/TypeSelect.h"
#include "Core/Widescreen.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3DRenderables.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The shift on the Win3D camera now, and the camera state it replaced.
    float s_HUDShift = 0.0f;
    float s_BaseScreenCenterX = 0.0f;
    Matrix s_BaseView = {};
    Vector s_BaseViewPos = {};

    // Children that stay centred inside a shifted window: CHUD_Status's special-mode captions
    // (HUD_Status.cpp) span the whole screen from x = -0.513; CNNMainButton's
    // "ScaledBackground" grows into the frame of the centred NeuroNet screen.
    bool IsCentredChild(CWin3D const* object)
    {
        return strcmp(object->GetName(), "SpecialModeText") == 0 ||
               strcmp(object->GetName(), "SpecialModeTextCancel") == 0 ||
               strcmp(object->GetName(), "ScaledBackground") == 0;
    }

    // Search the object and its ancestors up to, but excluding, the root.
    bool ChainContains(CWin3D const* object, CWin3D const* root, CWin3D const* wanted)
    {
        if (wanted == nullptr)
            return false;
        for (CWin3D const* walk = object; walk != nullptr && walk != root; walk = walk->GetParent())
        {
            if (walk == wanted)
                return true;
        }
        return false;
    }

    // The NeuroNet buttons (top right). The bar sits at the edge; a button that opens a panel
    // flies from the bar into the header of the centred NeuroNet screen (the panel window is
    // reparented under it, NNMainButton.cpp), so its share of the shift runs out
    // with the move, and a closing one gets it back on the way home. Returns that share.
    float NeuroNetShare(CNNMainButton const* main, CWin3D const* object)
    {
        CButtonMover const* const mover = main;
        if (ChainContains(object, main, main->GetOpenButton()))
            return mover->IsActive() ? 1.0f - mover->GetProgress() : 0.0f;
        if (ChainContains(object, main, main->GetClosingButton()))
            return mover->IsActive() ? mover->GetProgress() : 0.0f;
        return 1.0f;
    }

    // The signed share of the spare width object moves by: +1 right, -1 left, 0 not in a corner
    // window (root is object's root).
    float CornerShare(CWin3D const* root, CWin3D const* object)
    {
        if (strcmp(root->GetName(), "HUD_Status") == 0)
            return 1.0f;
        if (strcmp(root->GetName(), "HUD_Target") == 0 || strcmp(root->GetName(), "HUD_ContactList") == 0)
            return -1.0f;
        if (dynamic_cast<CHUD_Receiver const*>(root) != nullptr)
            return -1.0f;
        if (CNNMainButton const* const main = dynamic_cast<CNNMainButton const*>(root))
            return NeuroNetShare(main, object);

        // The main menu column: the buttons to the left, the "Version" caption to the right.
        if (dynamic_cast<CTypeSelect const*>(root) == nullptr)
            return 0.0f;

        for (CWin3D const* walk = object; walk != nullptr && walk != root; walk = walk->GetParent())
        {
            if (strcmp(walk->GetName(), "Version") == 0)
                return 1.0f;
        }
        return -1.0f;
    }

    void RestoreCamera(CSpaceCamera* cam)
    {
        cam->ViewXform.rotation = s_BaseView;
        cam->ViewXform.translation = s_BaseViewPos;
        cam->ScreenCenterX = s_BaseScreenCenterX;
        // Rebuilt from the untouched world transform on the next read, in case the camera
        // moved while it was shifted.
        cam->MarkViewDirty();
    }

    // Restore the original camera before applying a nested shift. Shifts are absolute pixels.
    void SetShift(float shiftPx)
    {
        CSpaceCamera* const cam = Win3DGetCamera();
        if (s_HUDShift != 0.0f)
            RestoreCamera(cam);
        s_HUDShift = shiftPx;
        if (shiftPx == 0.0f)
            return;

        // The view is rebuilt first when dirty, then kept clean while sheared: v = V*w + T with
        // the rows as output components, so x' = x - s*z is row 0 minus s times
        // row 2. A point at depth d = -z moves s*d sideways, which XScale (pixels per unit at
        // depth 1) turns into shiftPx on screen at every depth.
        cam->GetViewTransform();
        s_BaseView = cam->ViewXform.rotation;
        s_BaseViewPos = cam->ViewXform.translation;
        s_BaseScreenCenterX = cam->ScreenCenterX;

        double const s = (double)shiftPx / (double)cam->XScale;
        cam->ShearView(s);
        // Project and Unproject go through the world transform and the screen centre.
        cam->ScreenCenterX = (float)((double)cam->ScreenCenterX + shiftPx);
    }

    // The world-space immediate batch and the montage buttons are flushed at the end of the
    // frame with whatever view is current then; what was queued under the outgoing state goes
    // out now.
    void FlushQueuedWin3DBatches()
    {
        Win3DImmedBatchFlushAll();
        Win3DImmedBatchReset();
        NNMontageFlushButtons();
        ButtonMontageEnsure();
    }
} // namespace

float WidescreenHUDShiftPixelsFor(CWin3D const* object)
{
    if (object == nullptr)
        return 0.0f;
    CWin3D const* root = object;
    for (CWin3D const* walk = object; walk != nullptr; walk = walk->GetParent())
    {
        if (IsCentredChild(walk))
            return 0.0f;
        root = walk;
    }
    float const share = CornerShare(root, object);
    if (share == 0.0f)
        return 0.0f;
    // Half of the width the 4:3 interface leaves free, in whole pixels.
    double const spare = ((double)g_RenderSurfaceWidth -
                          WidescreenEquivalentSurfaceWidth()) * 0.5;
    if (!(spare >= 1.0))
        return 0.0f;
    return (float)floor((double)share * floor(spare) + 0.5);
}

float WidescreenHUDCurrentShift()
{
    return s_HUDShift;
}

// Apply the same shear to a model-view supplied directly by a control. Leave out
// untouched when the camera is unshifted.
bool WidescreenHUDShearModelview(Transform const* in, Transform* out)
{
    if (s_HUDShift == 0.0f)
        return false;
    CSpaceCamera const* const cam = Win3DGetCamera();
    double const s = (double)s_HUDShift / (double)cam->XScale;
    *out = *in;
    for (int column = 0; column < 3; ++column)
    {
        out->rotation.e[0][column] = (float)((double)in->rotation.e[0][column] -
                                                        s * (double)in->rotation.e[2][column]);
    }
    out->translation.x = (float)((double)in->translation.x -
                                            s * (double)in->translation.z);
    return true;
}

void WidescreenHUDCursorRay(Vector* outRay)
{
    // The mouse-move ray of the Win3D input handler: the cursor onto the near
    // plane, through the camera orientation, normalised.
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    CSpaceCamera* const cam = Win3DGetCamera();
    Vector local;
    cam->ScreenToNearPlane(local, (float)cursorX, (float)cursorY);
    Matrix orientation = cam->WorldXform.rotation;
    Vector const world = RotateVector(orientation, local);
    double const length = sqrt((double)world.x * world.x +
                               (double)world.y * world.y +
                               (double)world.z * world.z);
    double const inverse = length > 0.0 ? 1.0 / length : 0.0;
    outRay->x = (float)(world.x * inverse);
    outRay->y = (float)(world.y * inverse);
    outRay->z = (float)(world.z * inverse);
}

// Flush pending draws under the old camera. Input-only scopes skip the renderer.
WidescreenHUDShiftScope::WidescreenHUDShiftScope(float shiftPx, bool drawIn)
    : m_PreviousShift(s_HUDShift)
    , m_Draw(drawIn)
    , m_Changed(shiftPx != s_HUDShift)
{
    if (!m_Changed)
        return;
    if (m_Draw)
        FlushQueuedWin3DBatches();
    SetShift(shiftPx);
    if (m_Draw)
        Win3DApplyCamera(AsCamera(Win3DGetCamera()));
}

WidescreenHUDShiftScope::~WidescreenHUDShiftScope()
{
    if (!m_Changed)
        return;
    if (m_Draw)
        FlushQueuedWin3DBatches();
    SetShift(m_PreviousShift);
    if (m_Draw)
        Win3DApplyCamera(AsCamera(Win3DGetCamera()));
}
