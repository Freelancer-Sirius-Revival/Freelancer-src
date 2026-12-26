// The camera of a room: projection, viewport and view volume, with the adjustment for wide screens
// (Widescreen.h).
//
// Retail: freelancer.exe, the room camera class.

#include "RoomCamera.h"

#include "Common/Csys.h"
#include "Common/RichText.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

namespace
{
    // Indices of m_Viewport.
    constexpr int VIEWPORT_LEFT = 0;
    constexpr int VIEWPORT_TOP = 1;
    constexpr int VIEWPORT_RIGHT = 2;
    constexpr int VIEWPORT_BOTTOM = 3;
    // The viewport without a ViewRect.
    constexpr int DEFAULT_VIEWPORT_RIGHT = 639;
    constexpr int DEFAULT_VIEWPORT_BOTTOM = 479;
    // Values until the owner sets its own.
    constexpr float DEFAULT_ZFAR = 100000.0f;
    constexpr float DEFAULT_ASPECT = 4.0f / 3.0f;
    constexpr float DEFAULT_HALF_FOV_X_DEG = 45.0f;
    // Angle in degrees.
    constexpr float ROOM_CAMERA_HALF_FOV_X_DEG = 35.0f;
    constexpr float ROOM_CAMERA_ZNEAR = 0.25f;
    constexpr float ROOM_CAMERA_ZFAR = 1000000.0f;
} // namespace

namespace
{
    // Below this depth ClassifySphere does not test the size.
    constexpr float CLASSIFY_EPSILON = 0.0001f;

    // Decomp-only: m_HalfFovXDeg is the angle of a 4:3 surface; the tangent that is used for
    // drawing is multiplied by this factor.
    double HorPlusScale(const CRoomCamera* camera)
    {
        return WidescreenHorPlusScale((long long)camera->GetViewportEdge(VIEWPORT_RIGHT) -
                                      camera->GetViewportEdge(VIEWPORT_LEFT) + 1);
    }
} // namespace

CRoomCamera::CRoomCamera(const ViewRect& viewport)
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
void CRoomCamera::InitFromViewRect(const int* viewRect4)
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

    m_HalfWidth = (float)(m_Viewport[VIEWPORT_RIGHT] - m_Viewport[VIEWPORT_LEFT]) * 0.5f;
    m_HalfHeight = (float)(m_Viewport[VIEWPORT_BOTTOM] - m_Viewport[VIEWPORT_TOP]) * 0.5f;
    SetProjection(DEFAULT_HALF_FOV_X_DEG, DEFAULT_ASPECT);
}

// Decomp-only: the original does not widen the tangent.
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
Genresult DACOM_API CRoomCamera::QueryInterface(const char* iid, void** out)
{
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
const Vector* DACOM_API CRoomCamera::GetPosition() const
{
    return &m_WorldXform.translation;
}

// Retail: 0x00556a90
const Matrix* DACOM_API CRoomCamera::GetOrientation() const
{
    return &m_WorldXform.rotation;
}

// Retail: 0x0040f380
const int* DACOM_API CRoomCamera::GetViewport() const
{
    return m_Viewport;
}

// Retail: 0x00556630
float DACOM_API CRoomCamera::GetHalfFovXDeg() const
{
    return m_HalfFovXDeg;
}

// Half of the vertical angle in degrees.
// Retail: 0x00556640
float DACOM_API CRoomCamera::GetFovYDeg() const
{
    return m_HalfFovYDeg;
}

// Retail: 0x00556650
float DACOM_API CRoomCamera::GetZNear() const
{
    return m_ZNear;
}

// Retail: 0x00556660
float DACOM_API CRoomCamera::GetZFar() const
{
    return m_ZFar;
}

// Retail: 0x00556670
float DACOM_API CRoomCamera::GetAspect() const
{
    return m_Aspect;
}

// Retail: 0x00556680
double DACOM_API CRoomCamera::GetXScaleOverNear() const
{
    return m_XScale / m_ZNear;
}

// Retail: 0x00556690
double DACOM_API CRoomCamera::GetYScaleOverNear() const
{
    return m_YScale / m_ZNear;
}

// False for a point in front of the near plane; the results are not set then.
// Retail: 0x005568b0
bool DACOM_API CRoomCamera::Project(float* outX, float* outY, float* outZ, const Vector* world)
{
    const Vector local = InverseTransformPoint(m_WorldXform, *world);

    if (local.z > -m_ZNear)
        return false;

    const double k = -1.0 / local.z;
    *outX = (float)(local.x * m_XScale * k + m_Viewport[VIEWPORT_LEFT] + m_HalfWidth);
    *outY = (float)(local.y * m_YScale * k + m_Viewport[VIEWPORT_TOP] + m_HalfHeight);
    *outZ = -local.z;
    return true;
}

// The offset from the camera to the pixel on the near plane, in world space. The result of a mouse
// click depends on it, so keep the order of the sums and the float values in between.
// Retail: 0x00556950
void DACOM_API CRoomCamera::Unproject(Vector* outWorld3, float screenX, float screenY)
{
    const float a = (screenX - (m_Viewport[VIEWPORT_LEFT] + m_HalfWidth)) / m_XScale;
    const float b = (screenY - (m_Viewport[VIEWPORT_TOP] + m_HalfHeight)) / m_YScale;
    const Matrix& m = *GetOrientation();

    const float xOfA = m.e[0][0] * a;
    const float xOfB = m.e[0][1] * b;
    const float zOfA = m.e[2][0] * a;
    const float x = xOfA + xOfB;
    const float y = m.e[1][0] * a + m.e[1][1] * b;
    const float z = zOfA + m.e[2][1] * b;
    const Vector offset = {x - m.e[0][2], y - m.e[1][2], z - m.e[2][2]};
    *outWorld3 = offset * m_ZNear;
}

// center is in camera space, with -z forward.
// Retail: 0x00556780
int DACOM_API CRoomCamera::ClassifySphere(const Vector* center, float radius)
{
    const float z = center->z;
    if (z - radius > -m_ZNear || z + radius < -m_ZFar)
        return SPHERE_OUTSIDE;
    // Distance of the centre from the nearer side planes; positive is outside.
    const float distX = fabsf(center->x) * m_PlaneX.x + z * m_PlaneX.z;
    const float distY = fabsf(center->y) * m_PlaneY.y + z * m_PlaneY.z;
    if (distX > radius || distY > radius)
        return SPHERE_OUTSIDE;

    int result = SPHERE_INSIDE;
    if (z + radius >= -m_ZNear || z - radius <= -m_ZFar || distX >= -radius || distY >= -radius)
        result = SPHERE_STRADDLING;

    if (fabsf(z) < CLASSIFY_EPSILON)
        return result;

    // The size of the sphere on the screen in pixels.
    const float share = radius / z;
    const float area = -m_YScale * m_XScale * share * share * PI_FLOAT;
    if (area < 1.0f)
        return SPHERE_TOO_SMALL;
    return result;
}

// The result is valid until the next call.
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
    // Not used by a room camera.
    return false;
}

void CRoomCamera::GetVelocity(Vector* /*Out3*/)
{
    // Not used by a room camera.
}

bool CRoomCamera::SetProperty(const char* /*Key*/, const char* /*Value*/)
{
    // Not used by a room camera.
    return false;
}

// Retail: 0x00556b70
void CRoomCamera::SetPosition(const Vector* pos3)
{
    m_WorldXform.translation = *pos3;
}

// Retail: 0x00556b90
void CRoomCamera::SetOrientation(const Matrix* orient9)
{
    m_WorldXform.rotation = *orient9;
}

// Retail: 0x00556bb0
void CRoomCamera::SetTransform(const Transform* transform)
{
    m_WorldXform.rotation = transform->rotation;
    m_WorldXform.translation = transform->translation;
}

// Retail: 0x00556280
CRoomCamera* CRoomCamera::Create(const Vector& position, const Matrix& orientation,
                                 const Rect& viewport, float halfFovXDeg, float zNear,
                                 float zFar)
{
    const ViewRect edges = RectToViewRect(viewport);
    CRoomCamera* cam = new CRoomCamera(edges);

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
void RoomCameraSetPosition(CRoomCamera* camera, const Vector* pos3)
{
    camera->SetPosition(pos3);
}

// Retail: 0x00556cc0
void RoomCameraSetOrientation(CRoomCamera* camera, const Matrix* orient9)
{
    camera->SetOrientation(orient9);
}

// Retail: 0x00556cd0
void RoomCameraSetTransform(CRoomCamera* camera, const Transform* transform)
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
    // The edges are inclusive.
    const int width = m_Viewport[VIEWPORT_RIGHT] - m_Viewport[VIEWPORT_LEFT] + 1;
    const int height = m_Viewport[VIEWPORT_BOTTOM] - m_Viewport[VIEWPORT_TOP] + 1;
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

RoomCameraView RoomCameraGetView(const ICamera* camera)
{
    return {camera->GetTransform(), camera->GetHalfFovXDeg(), camera->GetZNear(), camera->GetZFar()};
}

void RoomCameraSetView(CRoomCamera* camera, const RoomCameraView& view)
{
    RoomCameraSetTransform(camera, &view.Pose);
    RoomCameraSetHalfFovX(camera, view.HalfFovXDeg);
    RoomCameraSetZNear(camera, view.ZNear);
    RoomCameraSetZFar(camera, view.ZFar);
}
