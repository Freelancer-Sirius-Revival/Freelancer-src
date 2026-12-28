// The camera of a room: projection, viewport and view volume, with the adjustment for wide screens
// (Widescreen.h).
//
// Retail: freelancer.exe, the room camera class.

#include "RoomCamera.h"

#include "Common/Csys.h"
#include "Common/RichText.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"
#include "Space/Letterbox.h"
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
    float HorPlusScale(CRoomCamera const* camera, bool originalPicture, float widestScale)
    {
        int const width =
            camera->GetViewportEdge(VIEWPORT_RIGHT) - camera->GetViewportEdge(VIEWPORT_LEFT) + 1;
        double const scale = CameraHorPlusScale(width, originalPicture);
        return (float)(originalPicture ? scale : LimitRoomWideScale(scale, widestScale));
    }
} // namespace

// Retail: 0x005564b0
CRoomCamera::CRoomCamera(ViewRect const& viewport)
    : m_ZNear(1.0f)
    , m_ZFar(DEFAULT_ZFAR)
    , m_RefCount(1)
{
    TransformSetIdentity(m_WorldXform);
    TransformSetIdentity(m_View);

    SetViewportEdges(viewport);
    SetProjection(DEFAULT_HALF_FOV_X_DEG, DEFAULT_ASPECT);
}

// Retail: 0x00556bd0
CRoomCamera::~CRoomCamera()
{
}

void CRoomCamera::SetViewportEdges(ViewRect const& viewport)
{
    m_Viewport[VIEWPORT_LEFT] = viewport.Left;
    m_Viewport[VIEWPORT_TOP] = viewport.Top;
    m_Viewport[VIEWPORT_RIGHT] = viewport.Right;
    m_Viewport[VIEWPORT_BOTTOM] = viewport.Bottom;
    m_HalfWidth = (float)(viewport.Right - viewport.Left) * 0.5f;
    m_HalfHeight = (float)(viewport.Bottom - viewport.Top) * 0.5f;
}

void CRoomCamera::SetViewport(Rect const& bounds)
{
    // The projection reads the width of the viewport.
    SetViewportEdges(RectToViewRect(bounds));
    SetProjection(m_HalfFovXDeg, (float)bounds.RectWidth / bounds.RectHeight);
}

// Decomp-only: the original does not widen the tangent.
void CRoomCamera::SetProjection(float halfFovXDeg, float aspect)
{
    m_HalfFovXDeg = halfFovXDeg;
    m_TanHalfFovX = tanf(halfFovXDeg * DEGREES_TO_RADIANS_FLOAT) *
                    HorPlusScale(this, m_OriginalPicture, m_WidestScale);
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
int const* DACOM_API CRoomCamera::GetViewport() const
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
    Vector const local = InverseTransformPoint(m_WorldXform, *world);

    if (local.z > -m_ZNear)
        return false;

    double const k = -1.0 / local.z;
    *outX = (float)(local.x * m_XScale * k + m_Viewport[VIEWPORT_LEFT] + m_HalfWidth);
    *outY = (float)(local.y * m_YScale * k + m_Viewport[VIEWPORT_TOP] + m_HalfHeight);
    *outZ = -local.z;
    return true;
}

// The offset from the camera to the pixel on the near plane, in world space. The result of a mouse
// click depends on it, so keep the order of the sums and the float values in between.
// Retail: 0x00556950
void DACOM_API CRoomCamera::Unproject(Vector* outWorld, float screenX, float screenY)
{
    float const a = (screenX - (m_Viewport[VIEWPORT_LEFT] + m_HalfWidth)) / m_XScale;
    float const b = (screenY - (m_Viewport[VIEWPORT_TOP] + m_HalfHeight)) / m_YScale;
    Matrix const& m = *GetOrientation();

    float const xOfA = m.e[0][0] * a;
    float const xOfB = m.e[0][1] * b;
    float const zOfA = m.e[2][0] * a;
    float const x = xOfA + xOfB;
    float const y = m.e[1][0] * a + m.e[1][1] * b;
    float const z = zOfA + m.e[2][1] * b;
    Vector const offset = {x - m.e[0][2], y - m.e[1][2], z - m.e[2][2]};
    *outWorld = offset * m_ZNear;
}

// center is in camera space, with -z forward.
// Retail: 0x00556780
int DACOM_API CRoomCamera::ClassifySphere(const Vector* center, float radius)
{
    float const z = center->z;
    if (z - radius > -m_ZNear || z + radius < -m_ZFar)
        return SPHERE_OUTSIDE;
    // Distance of the centre from the nearer side planes; positive is outside.
    float const distX = fabsf(center->x) * m_PlaneX.x + z * m_PlaneX.z;
    float const distY = fabsf(center->y) * m_PlaneY.y + z * m_PlaneY.z;
    if (distX > radius || distY > radius)
        return SPHERE_OUTSIDE;

    int result = SPHERE_INSIDE;
    if (z + radius >= -m_ZNear || z - radius <= -m_ZFar || distX >= -radius || distY >= -radius)
        result = SPHERE_STRADDLING;

    if (fabsf(z) < CLASSIFY_EPSILON)
        return result;

    // The size of the sphere on the screen in pixels.
    float const share = radius / z;
    float const area = -m_YScale * m_XScale * share * share * PI_FLOAT;
    if (area < 1.0f)
        return SPHERE_TOO_SMALL;
    return result;
}

// The result is valid until the next call.
// Retail: 0x00556aa0
const Transform* DACOM_API CRoomCamera::GetViewTransform()
{
    m_View.rotation = Transpose(m_WorldXform.rotation);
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

bool CRoomCamera::SetProperty(char const* /*Key*/, char const* /*Value*/)
{
    // Not used by a room camera.
    return false;
}

// Retail: 0x00556b70
void CRoomCamera::SetPosition(Vector const& position)
{
    m_WorldXform.translation = position;
}

// Retail: 0x00556b90
void CRoomCamera::SetOrientation(Matrix const& orientation)
{
    m_WorldXform.rotation = orientation;
}

// Retail: 0x00556bb0
void CRoomCamera::SetTransform(Transform const& transform)
{
    m_WorldXform = transform;
}

// Retail: 0x00556280
CRoomCamera* CRoomCamera::Create(Vector const& position, Matrix const& orientation,
                                 Rect const& viewport, float halfFovXDeg, float zNear,
                                 float zFar)
{
    const ViewRect edges = RectToViewRect(viewport);
    CRoomCamera* cam = new CRoomCamera(edges);

    cam->SetProjection(halfFovXDeg, (float)viewport.RectWidth / viewport.RectHeight);
    cam->m_ZNear = zNear;
    cam->m_ZFar = zFar;

    cam->SetPosition(position);
    cam->SetOrientation(orientation);
    return cam;
}

// Retail: 0x00556be0
CRoomCamera* CRoomCamera::CreateForSurface()
{
    const Vector position = {0.0f, 0.0f, 0.0f};
    Matrix orientation;
    MatrixSetIdentity(orientation);
    const Rect viewport(0, 0, (int)g_RenderSurfaceWidth,
                        (int)g_RenderSurfaceHeight);
    return Create(position, orientation, viewport, ROOM_CAMERA_HALF_FOV_X_DEG, ROOM_CAMERA_ZNEAR,
                  ROOM_CAMERA_ZFAR);
}

// Retail: 0x00556ce0
void CRoomCamera::SetHalfFovX(float halfFovXDeg)
{
    // The edges are inclusive.
    int const width = m_Viewport[VIEWPORT_RIGHT] - m_Viewport[VIEWPORT_LEFT] + 1;
    int const height = m_Viewport[VIEWPORT_BOTTOM] - m_Viewport[VIEWPORT_TOP] + 1;
    SetProjection(halfFovXDeg, (float)width / height);
}

// Retail: 0x00556e00
void CRoomCamera::SetZNear(float zNear)
{
    m_ZNear = zNear;
}

// Retail: 0x00556f10
void CRoomCamera::SetZFar(float zFar)
{
    m_ZFar = zFar;
}

void CRoomCamera::SetOriginalPicture(bool originalPicture)
{
    if (m_OriginalPicture == originalPicture)
        return;
    m_OriginalPicture = originalPicture;
    SetHalfFovX(m_HalfFovXDeg);
    // The bars at the sides come or go with the next update.
    ForgetLetterboxCamera();
}

RoomCameraView CRoomCamera::GetView() const
{
    return {m_WorldXform, m_HalfFovXDeg, m_ZNear, m_ZFar, m_WidestScale};
}

void CRoomCamera::SetView(RoomCameraView const& view)
{
    SetTransform(view.Pose);
    m_WidestScale = view.WidestScale;
    SetHalfFovX(view.HalfFovXDeg);
    SetZNear(view.ZNear);
    SetZFar(view.ZFar);
}
