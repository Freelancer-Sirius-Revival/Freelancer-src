// CSpaceCamera, the base class of the in-flight cameras.
//
// Retail: freelancer.exe, the camera base class.

#pragma once

#include "Common/CmnMisc.h"
#include "Math/Math3D.h"

struct CSpaceCamera;
struct CGameCamera;
struct IObjRW;

// The edges of a view rectangle, inclusive pixels.
enum ViewRectEdge
{
    VIEW_RECT_LEFT = 0,
    VIEW_RECT_TOP = 1,
    VIEW_RECT_RIGHT = 2,
    VIEW_RECT_BOTTOM = 3,
    VIEW_RECT_EDGE_COUNT = 4
};

// A camera with a perspective view.
struct CSpaceCamera : ICamera
{
    Genresult DACOM_API QueryInterface(char const* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    const Vector* DACOM_API GetPosition() const override;
    const Matrix* DACOM_API GetOrientation() const override;
    int const* DACOM_API GetViewport() const override;
    float DACOM_API GetHalfFovXDeg() const override;
    float DACOM_API GetFovYDeg() const override;
    float DACOM_API GetZNear() const override;
    float DACOM_API GetZFar() const override;
    float DACOM_API GetAspect() const override;
    double DACOM_API GetXScaleOverNear() const override;
    double DACOM_API GetYScaleOverNear() const override;
    bool DACOM_API Project(float* outX, float* outY, float* outZ, const Vector* worldPoint) override;
    void DACOM_API Unproject(Vector* outWorld3, float screenX, float screenY) override;
    int DACOM_API ClassifySphere(const Vector* center, float radius) override;
    const Transform* DACOM_API GetViewTransform() override;
    bool DACOM_API ProjectVec(Vector* out3, const Vector* worldPoint) override;
    void GetVelocity(Vector* out3) override;
    bool SetProperty(char const* key, char const* value) override;

    // Places the camera. The next use computes ViewXform again.
    void SetView(Matrix const& rotation, Vector const& position)
    {
        WorldXform.rotation = rotation;
        WorldXform.translation = position;
        ViewDirty = true;
    }
    void SetView(Transform const& view) { SetView(view.rotation, view.translation); }
    void MarkViewDirty() { ViewDirty = true; }
    // Shifts the view sideways in proportion to the depth: x' = x - shear * z.
    void ShearView(float shear);
    void RaiseCut() { Cut = true; }
    void ClearCut() { Cut = false; }

    Transform WorldXform;
    bool ViewDirty;            // ViewXform must be computed again
    // The inverse of WorldXform.
    Transform ViewXform;
    float  ScreenCenterX;       // set by SetViewport
    float  ScreenCenterY;
    float  HalfWidth;
    float  HalfHeight;
    float  XScale;
    float  YScale;
    Vector  PlaneX;           // normal of the right edge of the frustum, in the frame of the camera
    Vector  PlaneY;           // normal of the top edge
    float  HalfFovXDeg;         // half the horizontal angle, in degrees, on a 4:3 screen
    float  FovYDeg;             // half the vertical angle, in degrees
    float  Aspect;
    float  ZNear;
    float  ZFar;
    // Indexed by ViewRectEdge.
    int    Viewport[4];
    // The view jumped in this frame. Cleared after the scene is drawn.
    bool Cut;
    // For cutscenes: on a wide surface only the part of the scene that 4:3 shows (Letterbox.h).
    bool OriginalPicture = false;

    // At the origin, half the horizontal angle 35 degrees, aspect 4:3.
    CSpaceCamera();

    // Half the horizontal angle, in degrees. The vertical one follows from the aspect.
    void SetHalfFovX(float halfFovXDeg);

    // Half the vertical angle, in degrees. The horizontal one follows from the aspect.
    void SetFovY(float fovYDeg);

    // viewRect4: ViewRectEdge. The aspect comes from the rectangle, the horizontal angle stays.
    void SetViewport(const int* viewRect4);

    void SetNearFar(float zNear, float zFar);

    // The sun and other effects around the draw of the cockpit.
    void EnvFXBeginCockpitPass();
    void EnvFXEndCockpitPass();

    // The point on the near plane under a pixel, in the frame of the camera.
    void ScreenToNearPlane(Vector& out, float screenX, float screenY) const;

private:
    // From HalfFovXDeg, Aspect and the half sizes.
    void RebuildProjection();
    void RebuildPlaneX(double tanX);
    void RebuildPlaneY(double tanY);
};

inline ICamera* AsCamera(CSpaceCamera* cam) { return cam; }

// The view of this camera is wider than on a 4:3 screen by this factor (Widescreen.h).
double SpaceCameraHorPlusScale(const CSpaceCamera* cam);

// The cameras of CSpaceApp.
enum SpaceCameraMode
{
    SPACE_CAMERA_PLAYER = -2,  // only for a switch: first or third person, as the player has chosen
    SPACE_CAMERA_NONE = -1,
    SPACE_CAMERA_FIRST_PERSON = 0,
    SPACE_CAMERA_THIRD_PERSON = 1,
    SPACE_CAMERA_TURRET      = 2,
    SPACE_CAMERA_REARVIEW    = 3,
    SPACE_CAMERA_DEATH       = 4,
    SPACE_CAMERA_SCRIPT      = 5,
    SPACE_CAMERA_STATIC      = 6,
    SPACE_CAMERA_DOCKING     = 7,
    SPACE_CAMERA_COUNT       = 8
};

CGameCamera* GetFirstPersonSpaceCamera();
CGameCamera* GetThirdPersonSpaceCamera();
CGameCamera* GetTurretSpaceCamera();

// SpaceCommand::ActivateSubOp
enum ActivateSubOp
{
    ACTIVATE_SUB_OP_DEACTIVATE = 0,
    ACTIVATE_SUB_OP_ACTIVATE = 1,
    ACTIVATE_SUB_OP_TOGGLE = 2,
    ACTIVATE_SUB_OP_EXCLUSIVE = 3,  // every other equipment of the type is switched off
    ACTIVATE_SUB_OP_SYNC_TYPE = 4   // every equipment of the type gets the state of this one
};

// A command to the camera, the HUD and the ship.
struct SpaceCommand
{
    int ID;                        // USER_*
    union
    {
        WorldObjectID ObjectID;    // USER_SET_TARGET
        struct
        {
            // USER_USE_ITEM and USER_ACTIVATE_ITEM. No equipment when both halves are 0.
            unsigned short EquipID;
            unsigned short EquipIDHigh;
        };
    };
    union
    {
        unsigned SubObjectID;      // USER_SET_TARGET
        // USER_ACTIVATE_ITEM: an ActivateSubOp.
        int ActivateSubOp;
    };
    Vector TargetPos;              // USER_USE_ITEM
};

// Offers the command to the active camera, then to the ship. True when it was taken, and for every
// id above USER_EVENTS.
bool SpaceSendCommand(SpaceCommand* command);

bool SpaceSendSetTarget(WorldObjectID objectID, unsigned subObjectID);

bool SpaceSendActivateItem(unsigned short equipID, ActivateSubOp subOp);

bool IsFirstPersonCameraCurrent();

// Makes the player's ship invincible while the view belongs to a cutscene.
void NotifyCinematicView(bool active);

// A turn of the view by more than about 18 degrees is a cut.
extern const float SPACE_CAMERA_CUT_COSINE;

// True for a cut: the view turned too far or there was no camera before.
bool SpaceCameraIsHardCut(Matrix const& oldOrientation, Matrix const& newOrientation,
                          bool hadNoPreviousCamera);
