// Decomp-only: moves the windows in the corners to the edges of a wide screen. See
// WidescreenHUDShiftScope.h.

#include "WidescreenHUDShiftScope.h"

#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/ButtonMover.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "HUDComm.h"
#include "Common/Mouse.h"
#include "NeuroNet/Chat/MsgWin.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "NeuroNet/NNArrivalText.h"
#include "NeuroNet/NNMainButton.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Pages/PageOptions.h"
#include "Interface/Pages/PageServerSelect.h"
#include "Interface/Pages/TypeSelect.h"
#include "Core/Widescreen.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3DRenderables.h"
#include "Math/VectorX87.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The present shift, and the camera without it.
    float s_HUDShift = 0.0f;
    float s_BaseScreenCenterX = 0.0f;
    Matrix s_BaseView = {};
    Vector s_BaseViewPos = {};

    // These stay in the middle, although their window is moved.
    bool IsCentredChild(const CWin3D* object)
    {
        return strcmp(object->GetName(), "SpecialModeText") == 0 ||
               strcmp(object->GetName(), "SpecialModeTextCancel") == 0 ||
               strcmp(object->GetName(), "LootButton") == 0 ||
               strcmp(object->GetName(), "ScaledBackground") == 0;
    }

    // wanted is object or one of its parents below root.
    bool ChainContains(const CWin3D* object, const CWin3D* root, const CWin3D* wanted)
    {
        if (wanted == nullptr)
            return false;
        for (const CWin3D* walk = object; walk != nullptr && walk != root; walk = walk->GetParent())
        {
            if (walk == wanted)
                return true;
        }
        return false;
    }

    // Part of the shift of a NeuroNet button. A button that opens a panel flies from the edge to
    // the middle and loses the shift on its way; a closing one gets it back.
    float NeuroNetShare(const CNNMainButton* main, const CWin3D* object)
    {
        const CButtonMover* const mover = main;
        if (ChainContains(object, main, main->GetOpenButton()))
            return mover->IsActive() ? 1.0f - mover->GetProgress() : 0.0f;
        if (ChainContains(object, main, main->GetClosingButton()))
            return mover->IsActive() ? mover->GetProgress() : 0.0f;
        return 1.0f;
    }

    // object or one of its parents below root has this name.
    bool ChainHasName(const CWin3D* object, const CWin3D* root, const char* name)
    {
        for (const CWin3D* walk = object; walk != nullptr && walk != root; walk = walk->GetParent())
        {
            if (strcmp(walk->GetName(), name) == 0)
                return true;
        }
        return false;
    }

    // 1 moves to the right, -1 to the left, 0 not at all.
    float CornerShare(const CWin3D* root, const CWin3D* object)
    {
        if (strcmp(root->GetName(), "HUD_Status") == 0)
            return 1.0f;
        if (strcmp(root->GetName(), "HUD_Target") == 0 || strcmp(root->GetName(), "HUD_ContactList") == 0)
            return -1.0f;
        if (dynamic_cast<const CHUD_Receiver*>(root) != nullptr)
            return -1.0f;
        if (dynamic_cast<const CNNArrivalText*>(root) != nullptr)
            return -1.0f;
        if (const CMsgWin* const messages = dynamic_cast<const CMsgWin*>(root))
            return messages->IsAtScreenEdge() ? -1.0f : 0.0f;
        if (const CNNRolloverControl* const rollover = dynamic_cast<const CNNRolloverControl*>(root))
            return rollover->IsAtScreenEdge() ? -1.0f : 0.0f;
        if (const CNNMainButton* const main = dynamic_cast<const CNNMainButton*>(root))
            return NeuroNetShare(main, object);

        // The icon of the mission log flies between the middle and its button. The class of the
        // way out derives from that of the way in, so it is tested first.
        if (const CMissionLogMoveFromNNWindow* const out = dynamic_cast<const CMissionLogMoveFromNNWindow*>(root))
            return 1.0f - out->GetProgress();
        if (const CMissionLogMoveToNNWindow* const in = dynamic_cast<const CMissionLogMoveToNNWindow*>(root))
            return in->GetProgress();

        if (dynamic_cast<const CPageServerSelect*>(root) != nullptr ||
            dynamic_cast<const CPageOptions*>(root) != nullptr)
            return ChainHasName(object, root, "Version") ? 1.0f : 0.0f;
        if (dynamic_cast<const CTypeSelect*>(root) != nullptr)
            return -1.0f;
        return 0.0f;
    }

    void RestoreCamera(CSpaceCamera* cam)
    {
        cam->ViewXform.rotation = s_BaseView;
        cam->ViewXform.translation = s_BaseViewPos;
        cam->ScreenCenterX = s_BaseScreenCenterX;
        // The camera can have moved in the meantime.
        cam->MarkViewDirty();
    }

    // shiftPx is not added to the present shift.
    void SetShift(float shiftPx)
    {
        CSpaceCamera* const cam = Win3DGetCamera();
        if (s_HUDShift != 0.0f)
            RestoreCamera(cam);
        s_HUDShift = shiftPx;
        if (shiftPx == 0.0f)
            return;

        // Moves a point by an amount that grows with its depth, so that all points move by
        // shiftPx on the screen.
        cam->GetViewTransform();
        s_BaseView = cam->ViewXform.rotation;
        s_BaseViewPos = cam->ViewXform.translation;
        s_BaseScreenCenterX = cam->ScreenCenterX;

        cam->ShearView(shiftPx / cam->XScale);
        // For projections that do not use the view matrix.
        cam->ScreenCenterX += shiftPx;
    }

    // Queued parts are drawn with the camera of the flush, so they must be drawn before the
    // camera changes.
    void FlushQueuedWin3DBatches()
    {
        Win3DImmedBatchFlushAll();
        Win3DImmedBatchReset();
        NNMontageFlushButtons();
        ButtonMontageEnsure();
    }
} // namespace

float WidescreenHUDShiftPixelsFor(const CWin3D* object)
{
    if (object == nullptr)
        return 0.0f;
    const CWin3D* root = object;
    for (const CWin3D* walk = object; walk != nullptr; walk = walk->GetParent())
    {
        if (IsCentredChild(walk))
            return 0.0f;
        root = walk;
    }
    const float share = CornerShare(root, object);
    if (share == 0.0f)
        return 0.0f;
    // Half of the width beside the 4:3 interface, in whole pixels.
    const double spare = (g_RenderSurfaceWidth - WidescreenEquivalentSurfaceWidth()) * 0.5;
    if (spare < 1.0)
        return 0.0f;
    return (float)floor(share * floor(spare) + 0.5);
}

float WidescreenHUDCurrentShift()
{
    return s_HUDShift;
}

// For a control that supplies its matrix itself.
bool WidescreenHUDShearModelview(const Transform* in, Transform* out)
{
    if (s_HUDShift == 0.0f)
        return false;
    const CSpaceCamera* const cam = Win3DGetCamera();
    const float s = s_HUDShift / cam->XScale;
    *out = *in;
    for (int column = 0; column < 3; ++column)
    {
        out->rotation.e[0][column] -= s * in->rotation.e[2][column];
    }
    out->translation.x -= s * in->translation.z;
    return true;
}

void WidescreenHUDCursorRay(Vector* outRay)
{
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    CSpaceCamera* const cam = Win3DGetCamera();
    Vector local;
    cam->ScreenToNearPlane(local, (float)cursorX, (float)cursorY);
    *outRay = RotateVector(cam->WorldXform.rotation, local);
    if (LengthSquaredX87(*outRay) > 0.0)
        NormalizeX87(*outRay);
}

// Queued parts belong to the camera before the shift. With draw false nothing is drawn.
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
