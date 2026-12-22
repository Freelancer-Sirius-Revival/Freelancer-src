// The room camera: projection, viewport and frustum setup of the ICamera each CRoomRuntime owns,
// including the decomp's Hor+ widescreen adjustment. Declared in RoomCamera.h.
//
// Retail: freelancer.exe, the room camera class.

#include "RoomCamera.h"

#include "Common/Csys.h"
#include "Common/RichText.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"   // decomp-only (Hor+)
#include "X86Math/X86Math.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// Constants local to this file.
namespace
{
    // The ViewRect edges in m_Viewport.
    constexpr int VIEWPORT_LEFT = 0;
    constexpr int VIEWPORT_TOP = 1;
    constexpr int VIEWPORT_RIGHT = 2;
    constexpr int VIEWPORT_BOTTOM = 3;
    // InitFromViewRect without a ViewRect: the right and bottom edges of a 640 x 480 surface.
    constexpr int DEFAULT_VIEWPORT_RIGHT = 639;
    constexpr int DEFAULT_VIEWPORT_BOTTOM = 479;
    // InitFromViewRect's provisional far plane, aspect and horizontal half-angle in degrees.
    constexpr float DEFAULT_ZFAR = 100000.0f;
    constexpr float DEFAULT_ASPECT = 4.0f / 3.0f;
    constexpr float DEFAULT_HALF_FOV_X_DEG = 45.0f;
    // RoomCameraCreate: the horizontal half-angle in degrees, the near and the far plane.
    constexpr float ROOM_CAMERA_HALF_FOV_X_DEG = 35.0f;
    constexpr float ROOM_CAMERA_ZNEAR = 0.25f;
    constexpr float ROOM_CAMERA_ZFAR = 1000000.0f;
} // namespace

// Helpers local to this file.
namespace
{
    // ClassifySphere's "centre on the eye plane" epsilon.
    constexpr float CLASSIFY_EPSILON = 0.0001f;

    // Decomp-only Hor+ (Widescreen.h): m_HalfFovXDeg keeps the horizontal half-angle on a 4:3
    // surface, m_TanHalfFovX / the X plane / m_XScale take its tangent times this factor.
    double HorPlusScale(CRoomCamera const* camera)
    {
        return WidescreenHorPlusScale((long long)camera->GetViewportEdge(VIEWPORT_RIGHT) -
                                      camera->GetViewportEdge(VIEWPORT_LEFT) + 1);
    }
} // namespace

CRoomCamera::CRoomCamera(ViewRect const& viewport)
    : m_RefCount(1)
{
    TransformSetIdentity(m_WorldXform);
    TransformSetIdentity(m_View);

    InitFromViewRect(&viewport.Left);
}

// Retail: 0x00556bd0
CRoomCamera::~CRoomCamera()
{
}

// Retail: 0x005564b0
void CRoomCamera::InitFromViewRect(int const* viewRect4)
{
    m_ZNear = 1.0f;
    m_ZFar = DEFAULT_ZFAR;
    if (viewRect4 != nullptr)
    {
        m_Viewport[VIEWPORT_LEFT] = viewRect4[VIEWPORT_LEFT];
        m_Viewport[VIEWPORT_TOP] = viewRect4[VIEWPORT_TOP];
        m_Viewport[VIEWPORT_RIGHT] = viewRect4[VIEWPORT_RIGHT];
        m_Viewport[VIEWPORT_BOTTOM] = viewRect4[VIEWPORT_BOTTOM];
    }
    else
    {
        m_Viewport[VIEWPORT_LEFT] = 0;
        m_Viewport[VIEWPORT_TOP] = 0;
        m_Viewport[VIEWPORT_RIGHT] = DEFAULT_VIEWPORT_RIGHT;
        m_Viewport[VIEWPORT_BOTTOM] = DEFAULT_VIEWPORT_BOTTOM;
    }

    // The extents are right-left and bottom-top, no +1 here.
    m_HalfWidth = (float)(m_Viewport[VIEWPORT_RIGHT] - m_Viewport[VIEWPORT_LEFT]) * 0.5f;
    m_HalfHeight = (float)(m_Viewport[VIEWPORT_BOTTOM] - m_Viewport[VIEWPORT_TOP]) * 0.5f;
    SetProjection(DEFAULT_HALF_FOV_X_DEG, DEFAULT_ASPECT);
}

// Decomp-only Hor+: m_HalfFovXDeg keeps the 4:3 angle, m_TanHalfFovX and the X plane the
// widened tangent (the original uses the tangent itself).
void CRoomCamera::SetProjection(float halfFovXDeg, float aspect)
{
    m_HalfFovXDeg = halfFovXDeg;
    m_TanHalfFovX = tanf(halfFovXDeg * DEGREES_TO_RADIANS_FLOAT) * (float)HorPlusScale(this);
    RebuildPlaneX();

    m_Aspect = aspect;
    m_TanHalfFovY = m_TanHalfFovX / aspect;
    m_HalfFovYDeg = atanf(m_TanHalfFovY) * RADIANS_TO_DEGREES_FLOAT;
    RebuildPlaneY();
}

// Retail: 0x005566a0
void CRoomCamera::RebuildPlaneX()
{
    m_PlaneX = Normalize({1.0f, 0.0f, m_TanHalfFovX});
    m_XScale = m_HalfWidth / m_TanHalfFovX;
}

// Retail: 0x00556710
void CRoomCamera::RebuildPlaneY()
{
    m_PlaneY = Normalize({0.0f, 1.0f, m_TanHalfFovY});
    m_YScale = -(m_HalfHeight / m_TanHalfFovY);
}

// Retail: 0x00558600
Genresult DACOM_API CRoomCamera::QueryInterface(char const* iid, void** out)
{
    // ICamera is the only interface.
    if (strcmp(IID_ICamera, iid) == 0)
    {
        AddRef();
        *out = this;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// Retail: 0x005586b0
unsigned long DACOM_API CRoomCamera::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// Retail: 0x005586c0
unsigned long DACOM_API CRoomCamera::Release()
{
    // The decrement stops at zero; at zero the count is set back to 1 and the camera deleted.
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount == 0)
    {
        m_RefCount = 1;
        delete this;
        return 0;
    }
    return m_RefCount;
}

// Retail: 0x00556a80
const Vector* DACOM_API CRoomCamera::GetPosition()
{
    return &m_WorldXform.translation;
}

// Retail: 0x00556a90
const Matrix* DACOM_API CRoomCamera::GetOrientation()
{
    return &m_WorldXform.rotation;
}

// Retail: 0x0040f380
int const* DACOM_API CRoomCamera::GetViewport()
{
    return m_Viewport;
}

// Retail: 0x00556630
float DACOM_API CRoomCamera::GetHalfFovXDeg()
{
    return m_HalfFovXDeg;
}

// The room camera returns the vertical half-angle in degrees.
// Retail: 0x00556640
float DACOM_API CRoomCamera::GetFovYDeg()
{
    return m_HalfFovYDeg;
}

// Retail: 0x00556650
float DACOM_API CRoomCamera::GetZNear()
{
    return m_ZNear;
}

// Retail: 0x00556660
float DACOM_API CRoomCamera::GetZFar()
{
    return m_ZFar;
}

// Retail: 0x00556670
float DACOM_API CRoomCamera::GetAspect()
{
    return m_Aspect;
}

// Retail: 0x00556680
double DACOM_API CRoomCamera::GetXScaleOverNear()
{
    return m_XScale / m_ZNear;
}

// Retail: 0x00556690
double DACOM_API CRoomCamera::GetYScaleOverNear()
{
    return m_YScale / m_ZNear;
}

// Write pixel coordinates and positive depth only for points on or beyond the near plane.
// Retail: 0x005568b0
bool DACOM_API CRoomCamera::Project(float* outX, float* outY, float* outZ, const Vector* world)
{
    // The world point in camera space.
    Vector const local = InverseTransformPoint(m_WorldXform, *world);

    if (local.z > -m_ZNear)
        return false;

    double const k = -1.0 / local.z;
    *outX = (float)(local.x * m_XScale * k + m_Viewport[VIEWPORT_LEFT] + m_HalfWidth);
    *outY = (float)(local.y * m_YScale * k + m_Viewport[VIEWPORT_TOP] + m_HalfHeight);
    *outZ = -local.z;
    return true;
}

// Return a world-space offset from the eye to the near plane at the given pixel. The mouse is
// tested against the result, so the order of the sums and the floats in between stay.
// Retail: 0x00556950
void DACOM_API CRoomCamera::Unproject(Vector* outWorld3, float screenX, float screenY)
{
    float const a = (screenX - (m_Viewport[VIEWPORT_LEFT] + m_HalfWidth)) / m_XScale;
    float const b = (screenY - (m_Viewport[VIEWPORT_TOP] + m_HalfHeight)) / m_YScale;
    Matrix const& m = *GetOrientation();

    // m * (a, b, -1)
    float const xOfA = m.e[0][0] * a;
    float const xOfB = m.e[0][1] * b;
    float const zOfA = m.e[2][0] * a;
    float const x = xOfA + xOfB;
    float const y = m.e[1][0] * a + m.e[1][1] * b;
    float const z = zOfA + m.e[2][1] * b;
    Vector const offset = {x - m.e[0][2], y - m.e[1][2], z - m.e[2][2]};
    *outWorld3 = offset * m_ZNear;
}

// Test a camera-space sphere against the frustum, then reject projected areas under one pixel.
// Retail: 0x00556780
int DACOM_API CRoomCamera::ClassifySphere(const Vector* center, float radius)
{
    // Centre is already in camera space (-Z forward). SPHERE_TOO_SMALL means too small on
    // screen, SPHERE_STRADDLING straddling a plane.
    float const z = center->z;
    if (z - radius > -m_ZNear || z + radius < -m_ZFar)
        return SPHERE_OUTSIDE;
    // How far the centre is outside of the nearer X and Y side planes.
    float const distX = fabsf(center->x) * m_PlaneX.x + z * m_PlaneX.z;
    float const distY = fabsf(center->y) * m_PlaneY.y + z * m_PlaneY.z;
    if (distX > radius || distY > radius)
        return SPHERE_OUTSIDE;

    int result = SPHERE_INSIDE;
    if (z + radius >= -m_ZNear || z - radius <= -m_ZFar || distX >= -radius || distY >= -radius)
        result = SPHERE_STRADDLING;

    // |z| below 1e-4 skips the size test.
    if (fabsf(z) < CLASSIFY_EPSILON)
        return result;

    // The projected area in pixels (m_YScale is negative).
    float const share = radius / z;
    float const area = -m_YScale * m_XScale * share * share * PI_FLOAT;
    if (area < 1.0f)
        return SPHERE_TOO_SMALL;
    return result;
}

// Rebuild the inverse camera transform in storage shared by successive calls.
// Retail: 0x00556aa0
const Transform* DACOM_API CRoomCamera::GetViewTransform()
{
    m_View.rotation.e[0][0] = m_WorldXform.rotation.e[0][0];
    m_View.rotation.e[0][1] = m_WorldXform.rotation.e[1][0];
    m_View.rotation.e[0][2] = m_WorldXform.rotation.e[2][0];
    m_View.rotation.e[1][0] = m_WorldXform.rotation.e[0][1];
    m_View.rotation.e[1][1] = m_WorldXform.rotation.e[1][1];
    m_View.rotation.e[1][2] = m_WorldXform.rotation.e[2][1];
    m_View.rotation.e[2][0] = m_WorldXform.rotation.e[0][2];
    m_View.rotation.e[2][1] = m_WorldXform.rotation.e[1][2];
    m_View.rotation.e[2][2] = m_WorldXform.rotation.e[2][2];
    m_View.translation = -InverseRotateVector(m_WorldXform.rotation, m_WorldXform.translation);
    return &m_View;
}

bool DACOM_API CRoomCamera::ProjectVec(Vector* /*Out3*/, const Vector* /*World*/)
{
    // A stub the room camera does not use.
    return false;
}

void CRoomCamera::GetVelocity(Vector* /*Out3*/)
{
    // A stub the room camera does not use.
}

bool CRoomCamera::SetProperty(char const* /*Key*/, char const* /*Value*/)
{
    // A stub the room camera does not use.
    return false;
}

// Retail: 0x00556b70
void CRoomCamera::SetPosition(Vector const* pos3)
{
    m_WorldXform.translation.x = pos3->x;
    m_WorldXform.translation.y = pos3->y;
    m_WorldXform.translation.z = pos3->z;
}

// Retail: 0x00556b90
void CRoomCamera::SetOrientation(Matrix const* orient9)
{
    m_WorldXform.rotation = *orient9;
}

// Retail: 0x00556bb0
void CRoomCamera::SetTransform(Transform const* transform)
{
    m_WorldXform.rotation = transform->rotation;
    m_WorldXform.translation = transform->translation;
}

// Retail: 0x00556280
CRoomCamera* CRoomCamera::Create(Vector const& position, Matrix const& orientation,
                                 Rect const& viewport, float halfFovXDeg, float zNear,
                                 float zFar)
{
    const ViewRect edges = RectToViewRect(viewport);
    CRoomCamera* cam = new CRoomCamera(edges);

    // The aspect of the Rect argument (extents, not edges).
    cam->SetProjection(halfFovXDeg, (float)viewport.RectWidth / viewport.RectHeight);
    cam->m_ZNear = zNear;
    cam->m_ZFar = zFar;

    cam->SetPosition(&position);
    cam->SetOrientation(&orientation);
    return cam;
}

// Retail: 0x00556be0
CRoomCamera* RoomCameraCreate()
{
    const Vector position = {0.0f, 0.0f, 0.0f};
    Matrix orientation;
    MatrixSetIdentity(orientation);
    const Rect viewport(0, 0, (int)g_RenderSurfaceWidth,
                        (int)g_RenderSurfaceHeight);
    return CRoomCamera::Create(position, orientation, viewport, ROOM_CAMERA_HALF_FOV_X_DEG,
                              ROOM_CAMERA_ZNEAR, ROOM_CAMERA_ZFAR);
}

// Retail: 0x00556ca0
void RoomCameraDestroy(CRoomCamera* camera)
{
    delete camera;
}

// Retail: 0x00556cb0
void RoomCameraSetPosition(CRoomCamera* camera, Vector const* pos3)
{
    camera->SetPosition(pos3);
}

// Retail: 0x00556cc0
void RoomCameraSetOrientation(CRoomCamera* camera, Matrix const* orient9)
{
    camera->SetOrientation(orient9);
}

// Retail: 0x00556cd0
void RoomCameraSetTransform(CRoomCamera* camera, Transform const* transform)
{
    camera->SetTransform(transform);
}

// Retail: 0x00556ce0
void RoomCameraSetHalfFovX(CRoomCamera* camera, float halfFovXDeg)
{
    camera->SetHalfFovXValue(&halfFovXDeg);
}

void CRoomCamera::SetHalfFovXValue(const float* halfFovXDeg)
{
    // Inclusive edges, so both extents get +1 here.
    int const width = m_Viewport[VIEWPORT_RIGHT] - m_Viewport[VIEWPORT_LEFT] + 1;
    int const height = m_Viewport[VIEWPORT_BOTTOM] - m_Viewport[VIEWPORT_TOP] + 1;
    SetProjection(*halfFovXDeg, (float)width / height);
}

// Retail: 0x00556e00
void RoomCameraSetZNear(CRoomCamera* camera, float zNear)
{
    camera->SetZNearValue(&zNear);
}

void CRoomCamera::SetZNearValue(const float* zNear)
{
    m_ZNear = *zNear;
}

// Retail: 0x00556f10
void RoomCameraSetZFar(CRoomCamera* camera, float zFar)
{
    camera->SetZFarValue(&zFar);
}

void CRoomCamera::SetZFarValue(const float* zFar)
{
    m_ZFar = *zFar;
}
