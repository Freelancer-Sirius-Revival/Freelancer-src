// CUIWinDeform: building, posing, camera and drawing of the PAGE_*.page character preview.
// Declared in UIWinDeform.h.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#include "UIWinDeform.h"
#include "Render/IRenderPipeline.h"

#include "Core/FrameTimer.h"
#include "Space/HUD/HUD.h"
#include "Space/SceneObjDraw.h"
#include "UIPage.h"
#include "UIPageDesc.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "Common/Reputation.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <stdio.h>
#include <string.h>

// Constants local to this file.
namespace
{
    // The longest animation step Update hands the body, in seconds.
    constexpr float MAX_ANIMATION_STEP_SECONDS = 0.2f;
} // namespace

// Retail: 0x0059aca0
CUIWinDeform::CUIWinDeform()
    : Width(0.0f)
    , Height(0.0f)
    , PoseZ(-5.0f)
    , PoseHeight(-1.0f)
{
    Camera.Construct();

    // The preview camera takes the Win3D scene camera's viewport, near / far and half
    // horizontal fov.
    CSpaceCamera* const scene = Win3DGetCamera();
    Camera.SetViewport(scene->Viewport);
    Camera.SetNearFar(scene->ZNear, scene->ZFar);
    Camera.SetHalfFovX(scene->HalfFovXDeg);
}

// Retail: 0x0059ae60
CUIWinDeform::~CUIWinDeform()
{
    if (Body.GetDeformable() != nullptr)
        Body.Reset();
}

// Retail: 0x0059bb40
void CUIWinDeform::SetPosition(Vector const* newPosition)
{
    Placement.translation = *newPosition;

    if (Body.GetDeformable() == nullptr)
        return;
    PoseBody();
}

// Centre the body in the widget and project the corners to obtain the preview viewport.
// Retail: 0x0059b8f0
void CUIWinDeform::SetTransform(Transform const* newXform)
{
    Transform local = *newXform;

    // The widget's centre offset, turned by the incoming rotation.
    Vector halfExtent;
    halfExtent.x = Width * 0.5f;
    halfExtent.y = Height * -0.5f;
    halfExtent.z = 0.0f;

    Vector rotated;
    UIWidgetMathEngine()->TransformMatrix(rotated,
                                          newXform->rotation,
                                          halfExtent);

    local.translation.x = rotated.x + newXform->translation.x;
    local.translation.y = rotated.y + newXform->translation.y;
    local.translation.z = rotated.z + newXform->translation.z;

    // Virtual calls, so this class's SetPosition poses the body.
    SetOrientation(&local.rotation);
    SetPosition(&local.translation);

    // The top-left and bottom-right corners through the new orientation + position (Placement).
    Transform const& xform = Placement;
    Vector corner;
    corner.x = Width * -0.5f;
    corner.y = Height * 0.5f;
    corner.z = 0.0f;
    Vector topLeft;
    UIWidgetMathEngine()->TransformXform(topLeft, xform, corner);

    corner.x = Width * 0.5f;
    corner.y = Height * -0.5f;
    corner.z = 0.0f;
    Vector bottomRight;
    UIWidgetMathEngine()->TransformXform(bottomRight, xform, corner);

    // Both corners projected by the Win3D scene camera; the results are not tested.
    ICamera* const scene = AsCamera(Win3DGetCamera());
    float x1;
    float y1;
    float z1;
    scene->Project(&x1, &y1, &z1, &topLeft);
    float x2;
    float y2;
    float z2;
    scene->Project(&x2, &y2, &z2, &bottomRight);

    // Truncated into {left, top, right, bottom}: the preview camera's viewport.
    int rect[4];
    rect[0] = (int)x1;
    rect[1] = (int)y1;
    rect[2] = (int)x2;
    rect[3] = (int)y2;
    Camera.SetViewportEx(rect, 1);
}

// Retail: 0x0059b8a0
bool CUIWinDeform::Create(CWin3D* newParent, void* payload)
{
    CWin3D::Create(newParent, payload);

    if (payload != nullptr)
    {
        UIPayloadBounds const* const bounds = static_cast<UIPayloadBounds const*>(payload);
        Width = bounds->Right;
        Height = bounds->Bottom;
    }
    return true;
}

// Advance the preview animation in steps of at most MAX_ANIMATION_STEP_SECONDS.
// Retail: 0x0059bc30
void CUIWinDeform::Update()
{
    CWin3D::Update();

    if (Body.GetDeformable() == nullptr)
        return;

    // The frame time is kept as a float; the test is on the double (unordered -> out).
    double const frameTime = GetClientFrameTimeCapped();
    float remaining = (float)frameTime;
    if (!(frameTime > 0.0))
        return;

    for (;;)
    {
        // The step is MAX_ANIMATION_STEP_SECONDS when remaining is not below it or unordered.
        float const step =
            (remaining < MAX_ANIMATION_STEP_SECONDS) ? remaining : MAX_ANIMATION_STEP_SECONDS;

        Body.Advance(step);

        // Loop while the unrounded difference is > 0.
        double const left = (double)remaining - (double)step;
        remaining = (float)left;
        if (!(left > 0.0))
            break;
    }
}

// Restore the scene camera and viewport after drawing the body and before drawing children.
// Retail: 0x0059bda0
void CUIWinDeform::Draw()
{
    // While g_UIPageLayoutFrames is set, the layout frame centred on the placement,
    // (-Width / 2, Height / 2)..(Width / 2, -Height / 2).
    if (g_UIPageLayoutFrames != 0)
        UIPageDrawLayoutFrame(&Placement, Width * -0.5f, Height * 0.5f, Width * 0.5f,
                              Height * -0.5f);

    if (Body.GetDeformable() != nullptr)
    {
        int zeros[4] = {0, 0, 0, 0};
        int outLOD = 0;

        Win3DApplyCamera(AsCamera(&Camera));
        Win3DSetViewport(AsCamera(&Camera), __FILE__, __LINE__);

        DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
        DALib::g_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

        DALib::g_Deform->SetLOD(Body.GetDeformable(), 0.0f, zeros);
        DALib::g_Deform->Draw(Body.GetDeformable(), &Camera, zeros, nullptr, &outLOD, 0);

        // The scene camera back.
        Win3DApplyCamera(AsCamera(Win3DGetCamera()));
        Win3DSetViewport(AsCamera(Win3DGetCamera()), __FILE__, __LINE__);
    }

    CWin3D::Draw();
}

// Discard the previous body before looking up and posing its replacement.
// Retail: 0x0059b020
void CUIWinDeform::SetCostume(char const* name)
{
    if (Body.GetDeformable() != nullptr)
        Body.Reset();

    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    if (descs == nullptr)
        return;
    CostumeEntry const* const found = descs->FindCostume(name);
    if (found == nullptr || found->ID == 0)
        return;

    Costume local;
    local.PartIDs[COSTUME_HEAD] = 0;
    local.PartIDs[COSTUME_BODY] = 0;
    local.PartIDs[COSTUME_LEFT_HAND] = 0;
    local.PartIDs[COSTUME_RIGHT_HAND] = 0;
    local.AccessoryCount = 0;
    descs->GetCostume((int)found->ID, local);

    if (!Body.Build(local))
    {
        char message[0x2000];
        _snprintf(message, sizeof(message), "Failed to create costume \"%s\".\n", name);
        message[sizeof(message) - 1] = '\0';
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, __LINE__, message);
        return;
    }

    if (Body.GetDeformable() == nullptr)
        return;
    PoseBody();
}

void CUIWinDeform::PoseBody()
{
    Matrix rotation(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    HUDMatrixRotationY(&rotation, PI_FLOAT);
    HUDMatrixRotateRows12(&rotation, 0.0f);
    HUDMatrixRotateRows01(&rotation, 0.0f);

    if (Body.GetDeformable() != nullptr)
        DALib::g_Deform->SetHeight(Body.GetDeformable(), PoseHeight);

    Vector pose = {0.0f, 0.0f, PoseZ};
    DALib::g_Deform->SetPosePos(Body.GetDeformable(), &pose);

    DALib::g_Deform->SetPoseOri(Body.GetDeformable(), &rotation);
}

CWinfactory<CUIWinDeform> g_UIWinDeformFactory("UIWinDeform");
