// The camera of a room. Scripts move it too.
//
// Retail: freelancer.exe, the room camera class.

#pragma once

#include "Common/CmnMisc.h"
#include "GameFlow/RoomWideViews.h"

struct Rect;
struct ViewRect;

// What a camera shows.
struct RoomCameraView
{
    Transform Pose;
    float HalfFovXDeg;
    float ZNear;
    float ZFar;
    // Decomp-only: see RoomWideView::WidestScale.
    float WidestScale;
};

class CRoomCamera : public ICamera
{
public:
    // Identity orientation at the origin.
    explicit CRoomCamera(ViewRect const& viewport);
    virtual ~CRoomCamera();

    Genresult DACOM_API QueryInterface(char const* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    const Vector* DACOM_API GetPosition() const override;
    const Matrix* DACOM_API GetOrientation() const override;
    int const* DACOM_API GetViewport() const override;
    float DACOM_API GetHalfFovXDeg() const override;
    float DACOM_API GetFovYDeg() const override; // half of the vertical angle
    float DACOM_API GetZNear() const override;
    float DACOM_API GetZFar() const override;
    float DACOM_API GetAspect() const override;
    double DACOM_API GetXScaleOverNear() const override;
    double DACOM_API GetYScaleOverNear() const override;
    bool DACOM_API Project(float* outX, float* outY, float* outZ,
                           const Vector* world) override;
    void DACOM_API Unproject(Vector* outWorld, float screenX,
                             float screenY) override;
    int DACOM_API ClassifySphere(const Vector* center,
                                 float radius) override;
    const Transform* DACOM_API GetViewTransform() override;

    bool DACOM_API ProjectVec(Vector* out, const Vector* world) override;
    void GetVelocity(Vector* out) override;
    bool SetProperty(char const* key, char const* value) override;

    void SetPosition(Vector const& position);
    void SetOrientation(Matrix const& orientation);
    void SetTransform(Transform const& transform);
    void SetHalfFovX(float halfFovXDeg);
    void SetZNear(float zNear);
    void SetZFar(float zFar);
    // For cutscenes: on a wide surface only the part of the scene that 4:3 shows (Letterbox.h).
    void SetOriginalPicture(bool originalPicture);
    RoomCameraView GetView() const;
    void SetView(RoomCameraView const& view);

    // Keeps the horizontal angle.
    void SetViewport(Rect const& bounds);

    int GetViewportEdge(int index) const { return m_Viewport[index]; }

    static CRoomCamera* Create(Vector const& position, Matrix const& orientation,
                               Rect const& viewport, float halfFovXDeg, float zNear,
                               float zFar);
    // A camera for the whole surface. The owner deletes it, whatever the reference count is.
    static CRoomCamera* CreateForSurface();

    // Moves the black bars and adapts the viewport of the camera to them. Without a camera only the
    // bars move. Defined in Letterbox.cpp.
    static void UpdateLetterbox(CRoomCamera* cam, float deltaSeconds);

private:
    void SetViewportEdges(ViewRect const& viewport);
    // aspect is width / height.
    void SetProjection(float halfFovXDeg, float aspect);
    // From m_TanHalfFovX.
    void RebuildPlaneX();
    // From m_TanHalfFovY.
    void RebuildPlaneY();

    int m_Viewport[4];             // left, top, right, bottom
    float m_HalfFovXDeg;
    float m_HalfFovYDeg;
    float m_ZNear;
    float m_ZFar;
    float m_TanHalfFovX;
    float m_TanHalfFovY;
    float m_Aspect;
    float m_HalfWidth;
    float m_HalfHeight;
    float m_XScale;
    float m_YScale;
    bool m_OriginalPicture = false;
    // The scripts that enter or leave a room keep it, so the picture does not jump.
    float m_WidestScale = ROOM_VIEW_NO_LIMIT;
    Vector m_PlaneX;
    Vector m_PlaneY;
    unsigned long m_RefCount;
    Transform m_WorldXform;
    Transform m_View;              // result of GetViewTransform
};
