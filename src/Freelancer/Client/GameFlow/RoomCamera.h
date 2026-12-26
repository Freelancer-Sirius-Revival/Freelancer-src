// The camera of a room. Scripts move it too.
//
// Retail: freelancer.exe, the room camera class.

#pragma once

#include "Common/CmnMisc.h"

struct Rect;
struct ViewRect;

class CRoomCamera : public ICamera
{
public:
    // Identity orientation at the origin.
    explicit CRoomCamera(const ViewRect& viewport);
    virtual ~CRoomCamera();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    const Vector* DACOM_API GetPosition() const override;
    const Matrix* DACOM_API GetOrientation() const override;
    const int* DACOM_API GetViewport() const override;
    float DACOM_API GetHalfFovXDeg() const override;
    float DACOM_API GetFovYDeg() const override; // half of the vertical angle
    float DACOM_API GetZNear() const override;
    float DACOM_API GetZFar() const override;
    float DACOM_API GetAspect() const override;
    double DACOM_API GetXScaleOverNear() const override;
    double DACOM_API GetYScaleOverNear() const override;
    bool DACOM_API Project(float* outX, float* outY, float* outZ,
                           const Vector* world) override;
    void DACOM_API Unproject(Vector* outWorld3, float screenX,
                             float screenY) override;
    int DACOM_API ClassifySphere(const Vector* center,
                                 float radius) override;
    const Transform* DACOM_API GetViewTransform() override;

    bool DACOM_API ProjectVec(Vector* out3, const Vector* world) override;
    void GetVelocity(Vector* out3) override;
    bool SetProperty(const char* key, const char* value) override;

    void SetPosition(const Vector* pos3);
    void SetOrientation(const Matrix* orient9);
    void SetTransform(const Transform* transform);

    // Null selects 0, 0, 639, 479.
    void InitFromViewRect(const int* viewRect4);
    // aspect is width / height.
    void SetProjection(float halfFovXDeg, float aspect);
    // From m_TanHalfFovX.
    void RebuildPlaneX();
    // From m_TanHalfFovY.
    void RebuildPlaneY();

    int GetViewportEdge(int index) const { return m_Viewport[index]; }

    static CRoomCamera* Create(const Vector& position, const Matrix& orientation,
                               const Rect& viewport, float halfFovXDeg, float zNear,
                               float zFar);
    // Used by the camera entities of scripts.
    void SetHalfFovXValue(const float* halfFovXDeg);
    void SetZNearValue(const float* zNear);
    void SetZFarValue(const float* zFar);

    // Moves the black bars and adapts the viewport of the camera to them. Without a camera only the
    // bars move. Defined in Letterbox.cpp.
    static void UpdateLetterbox(CRoomCamera* cam, float deltaSeconds);

private:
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
    Vector m_PlaneX;
    Vector m_PlaneY;
    unsigned long m_RefCount;
    Transform m_WorldXform;
    Transform m_View;              // result of GetViewTransform

};

// What a camera shows.
struct RoomCameraView
{
    Transform Pose;
    float HalfFovXDeg;
    float ZNear;
    float ZFar;
};

// A camera for the whole surface.
CRoomCamera* RoomCameraCreate();

// Ignores the reference count.
void RoomCameraDestroy(CRoomCamera* camera);

void RoomCameraSetPosition(CRoomCamera* camera, const Vector* pos3);
void RoomCameraSetOrientation(CRoomCamera* camera, const Matrix* orient9);
void RoomCameraSetTransform(CRoomCamera* camera, const Transform* transform);

void RoomCameraSetHalfFovX(CRoomCamera* camera, float halfFovXDeg);
void RoomCameraSetZNear(CRoomCamera* camera, float zNear);
void RoomCameraSetZFar(CRoomCamera* camera, float zFar);

RoomCameraView RoomCameraGetView(const ICamera* camera);
void RoomCameraSetView(CRoomCamera* camera, const RoomCameraView& view);
