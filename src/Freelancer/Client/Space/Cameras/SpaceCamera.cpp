// The base class of the in-flight cameras, and the part of CSpaceApp that switches between them.
//
// Retail: freelancer.exe, the camera base class and Client\space\space.cpp (the mode dispatch,
// the install and the camera accessors).

#include "SpaceCamera.h"
#include "ThirdPersonCamera.h"
#include "FirstPersonCamera.h"
#include "TurretCamera.h"
#include "RearViewCamera.h"
#include "ScriptCamera.h"
#include "StaticCamera.h"
#include "DockingCamera.h"
#include "DeathCamera.h"
#include "Space/SpaceApp.h"
#include "Space/PlayerSpawn.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Network/ServerConnect.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Mouse.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Space/PlayerBehavior.h"
#include "Space/Environment/StarSys.h"
#include "Core/Widescreen.h"      // Hor+

#include "DACOM/DACOM.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    const double RADIANS_TO_DEGREES = 57.29577791868205;
    const float  HALF_FOV_X_DEGREES = 35.0f;
    const float  DEFAULT_ASPECT = 1.3333334f;
    const float  DEFAULT_Z_NEAR = 3.0f;
    const float  DEFAULT_Z_FAR = 250000.0f;
    const float  DEFAULT_HALF_WIDTH = 320.0f;
    const float  DEFAULT_HALF_HEIGHT = 240.0f;

    // The properties "fovx" and "fovy" give the full angle.
    const double FULL_FOV_TO_HALF = 0.5;

    float TangentToDegrees(double tangent)
    {
        return (float)(atan(tangent) * RADIANS_TO_DEGREES);
    }
} // namespace

CGameCamera* CSpaceApp::CameraForSlot(SpaceCameraMode slot)
{
    switch (slot)
    {
    case SPACE_CAMERA_FIRST_PERSON: return &g_SpaceApp.m_FirstPerson;
    case SPACE_CAMERA_THIRD_PERSON: return &g_SpaceApp.m_ThirdPerson;
    case SPACE_CAMERA_TURRET:      return &g_SpaceApp.m_Turret;
    case SPACE_CAMERA_REARVIEW:    return &g_SpaceApp.m_RearView;
    case SPACE_CAMERA_SCRIPT:      return &g_SpaceApp.m_Script;
    case SPACE_CAMERA_STATIC:      return &g_SpaceApp.m_Static;
    case SPACE_CAMERA_DOCKING:     return &g_SpaceApp.m_Docking;
    case SPACE_CAMERA_DEATH:       return &g_SpaceApp.m_Death;
    default:                      return nullptr;
    }
}

// The scales become pixel positions, so the tangents stay double.
void CSpaceCamera::RebuildPlaneX(double tanX)
{
    PlaneX = Normalize({1.0f, 0.0f, (float)tanX});
    if (tanX > 0.0)
        XScale = (float)(HalfWidth / tanX);
}

void CSpaceCamera::RebuildPlaneY(double tanY)
{
    PlaneY = Normalize({0.0f, 1.0f, (float)tanY});
    if (tanY > 0.0)
        YScale = (float)(-HalfHeight / tanY);
}

void CSpaceCamera::RebuildProjection()
{
    // HalfFovXDeg is the angle on a 4:3 screen; the frustum is wider on a wide screen.
    double const tanX = tan((double)HalfFovXDeg * DEGREES_TO_RADIANS_FLOAT) *
                        SpaceCameraHorPlusScale(this);
    float const tanY = (float)(tanX / Aspect);
    FovYDeg = TangentToDegrees(tanY);

    RebuildPlaneX(tanX);
    RebuildPlaneY(tanY);
}

double SpaceCameraHorPlusScale(const CSpaceCamera* cam)
{
    // The edges are inclusive.
    return WidescreenHorPlusScale((long long)cam->Viewport[VIEW_RECT_RIGHT] -
                                  cam->Viewport[VIEW_RECT_LEFT] + 1);
}

// Retail: 0x0040f8c0
void CSpaceCamera::SetHalfFovX(float halfFovXDeg)
{
    HalfFovXDeg = halfFovXDeg;
    RebuildProjection();
}

// fovYDeg: half the vertical angle.
// Retail: 0x0040fa10
void CSpaceCamera::SetFovY(float fovYDeg)
{
    FovYDeg = fovYDeg;
    double const tanY = tan((double)fovYDeg * DEGREES_TO_RADIANS_FLOAT);
    double const tanX = tanY * Aspect;
    // The angle on a 4:3 screen.
    HalfFovXDeg = TangentToDegrees(tanX / SpaceCameraHorPlusScale(this));
    RebuildPlaneX(tanX);
    RebuildPlaneY(tanY);
}

// Retail: 0x0040fb60
void CSpaceCamera::SetNearFar(float zNear, float zFar)
{
    ZNear = zNear;
    ZFar = zFar;
}

// viewRect4: inclusive pixel edges. The horizontal angle stays.
// Retail: 0x0040fd60
bool CSpaceCamera::SetViewport(const int* viewRect4)
{
    Viewport[VIEW_RECT_LEFT] = viewRect4[VIEW_RECT_LEFT];
    Viewport[VIEW_RECT_TOP] = viewRect4[VIEW_RECT_TOP];
    Viewport[VIEW_RECT_RIGHT] = viewRect4[VIEW_RECT_RIGHT];
    Viewport[VIEW_RECT_BOTTOM] = viewRect4[VIEW_RECT_BOTTOM];

    const int width = Viewport[VIEW_RECT_RIGHT] - Viewport[VIEW_RECT_LEFT] + 1;
    const int height = Viewport[VIEW_RECT_BOTTOM] - Viewport[VIEW_RECT_TOP] + 1;

    Aspect = (float)width / (float)height;
    HalfWidth = (float)width * 0.5f;
    HalfHeight = (float)height * 0.5f;
    ScreenCenterX = (float)Viewport[VIEW_RECT_LEFT] + HalfWidth;
    ScreenCenterY = (float)Viewport[VIEW_RECT_TOP] + HalfHeight;

    RebuildProjection();
    return true;
}

// Retail: 0x0040fb80
void CSpaceCamera::SetViewportEx(const int* viewRect4, int)
{
    SetViewport(viewRect4);
}

// Retail: 0x0040f150
CSpaceCamera::CSpaceCamera()
    : ViewDirty(true)
    , ScreenCenterX(0.0f)
    , ScreenCenterY(0.0f)
    , HalfWidth(DEFAULT_HALF_WIDTH)
    , HalfHeight(DEFAULT_HALF_HEIGHT)
    , HalfFovXDeg(HALF_FOV_X_DEGREES)
    , Aspect(DEFAULT_ASPECT)
    , ZNear(DEFAULT_Z_NEAR)
    , ZFar(DEFAULT_Z_FAR)
    , Viewport{}
    , Cut(false)
{
    TransformSetIdentity(WorldXform);
    TransformSetIdentity(ViewXform);
    RebuildProjection();
}

const float SPACE_CAMERA_CUT_COSINE = 0.95f;

bool SpaceCameraIsHardCut(Matrix const& oldOrientation, Matrix const& newOrientation,
                          bool hadNoPreviousCamera)
{
    // The first camera counts as a cut.
    float const cosine =
        Dot(GetMatrixColumn(oldOrientation, 2), GetMatrixColumn(newOrientation, 2));
    return cosine < SPACE_CAMERA_CUT_COSINE || hadNoPreviousCamera;
}

// Retail: 0x00549bc0
void CSpaceApp::InstallCamera(CGameCamera* newCam, bool force)
{
    if (g_SpaceApp.m_ActiveCamera == newCam && !force)
        return;

    // Only the orientation is used, by the test for a cut.
    Transform saved;
    if (g_SpaceApp.m_ActiveCamera != nullptr)
        saved = AsCamera(g_SpaceApp.m_ActiveCamera)->GetTransform();
    else
        TransformSetIdentity(saved);

    bool wasNone = false;
    if (g_SpaceApp.m_ActiveCamera != nullptr)
    {
        g_SpaceApp.m_ActiveCamera->Deactivate();
        g_SpaceApp.m_ActiveCamera = nullptr;
        SetClientSoundListenerObject(nullptr);
    }
    else
    {
        wasNone = true;
    }

    if (newCam != nullptr)
    {
        // With inclusive edges.
        RECT client;
        GetClientRect(g_ClientGlobals.Window, &client);
        int view[VIEW_RECT_EDGE_COUNT];
        view[VIEW_RECT_LEFT] = 0;
        view[VIEW_RECT_TOP] = 0;
        view[VIEW_RECT_RIGHT] = client.right - 1;
        view[VIEW_RECT_BOTTOM] = client.bottom - 1;

        newCam->Attach(GetPlayerObjRW());

        // A window without a size takes the size of the surface.
        if (view[VIEW_RECT_RIGHT] <= 0 || view[VIEW_RECT_BOTTOM] <= 0)
        {
            view[VIEW_RECT_RIGHT] = (int)g_RenderSurfaceWidth - 1;
            view[VIEW_RECT_BOTTOM] = (int)g_RenderSurfaceHeight - 1;
        }
        newCam->Activate(view);

        // The picture starts in the fog colour of the camera's position.
        unsigned char fog[4];
        StarSysGetFogColor(AsCamera(newCam)->GetPosition(), fog);
        CGameCamera* const game = newCam;
        game->SetClearColor(fog);
        game->SetFlags(GAME_CAMERA_CLEAR_COLOUR | GAME_CAMERA_CLEAR_DEPTH);
        game->Clear();
    }

    g_SpaceApp.m_ActiveCamera = newCam;
    SetClientSoundListenerObject(newCam);

    Transform current;
    if (newCam != nullptr)
        current = AsCamera(newCam)->GetTransform();
    else
        TransformSetIdentity(current);

    // Null after a switch to no camera.
    if (SpaceCameraIsHardCut(saved.rotation, current.rotation, wasNone) &&
        g_SpaceApp.m_ActiveCamera != nullptr)
        g_SpaceApp.m_ActiveCamera->RaiseCut();
}

bool CSpaceApp::LoadCockpitCameras(const char* cockpitINIPath)
{
    // All four read the same file.
    bool ok = true;
    g_SpaceApp.m_FirstPerson.Load(cockpitINIPath);
    ok = g_SpaceApp.m_ThirdPerson.Load(cockpitINIPath) && ok;
    ok = g_SpaceApp.m_Turret.Load(cockpitINIPath) && ok;
    ok = g_SpaceApp.m_RearView.Load(cockpitINIPath) && ok;
    return ok;
}

// Script mode activates the script camera again when it is already active.
// Retail: 0x00549e70
CGameCamera* CSpaceApp::SwitchCameraMode(const char* modeName, IObjRW* attachTarget)
{
    // A name is cut after 31 characters.
    char name[0x20];
    name[0] = 0;
    if (modeName != nullptr)
    {
        unsigned i = 0;
        while (i + 1 < sizeof(name) && modeName[i] != 0)
        {
            name[i] = modeName[i];
            ++i;
        }
        name[i] = 0;
    }

    bool script = false;

    SpaceCameraMode selected = SPACE_CAMERA_NONE;
    bool crosshair = false;

    if (strcmp(name, "player") == 0)
    {
        CloseRearAndTurretViewsForDocking();
        if (g_SpaceApp.m_PlayerPreference == SPACE_CAMERA_FIRST_PERSON)
            selected = SPACE_CAMERA_FIRST_PERSON;
        else if (g_SpaceApp.m_PlayerPreference == SPACE_CAMERA_THIRD_PERSON)
            selected = SPACE_CAMERA_THIRD_PERSON;
        crosshair = true;
    }
    else if (strcmp(name, "first_person") == 0)
    {
        CloseRearAndTurretViewsForDocking();
        g_SpaceApp.m_PlayerPreference = SPACE_CAMERA_FIRST_PERSON;
        selected = SPACE_CAMERA_FIRST_PERSON;
        crosshair = true;
    }
    else if (strcmp(name, "third_person") == 0)
    {
        CloseRearAndTurretViewsForDocking();
        g_SpaceApp.m_PlayerPreference = SPACE_CAMERA_THIRD_PERSON;
        selected = SPACE_CAMERA_THIRD_PERSON;
        crosshair = true;
    }
    else if (strcmp(name, "turret") == 0)
    {
        selected = SPACE_CAMERA_TURRET;
        crosshair = true;
    }
    else if (strcmp(name, "rearview") == 0)
    {
        selected = SPACE_CAMERA_REARVIEW;
        crosshair = true;
    }
    else if (strcmp(name, "death") == 0)
    {
        selected = SPACE_CAMERA_DEATH;
    }
    else if (strcmp(name, "script") == 0)
    {
        script = true;
        selected = SPACE_CAMERA_SCRIPT;
    }
    else if (strcmp(name, "static") == 0)
    {
        selected = SPACE_CAMERA_STATIC;
    }
    else if (strcmp(name, "docking") == 0)
    {
        selected = SPACE_CAMERA_DOCKING;
    }
    else
    {
        // An unknown name changes nothing.
        return nullptr;
    }

    if (crosshair)
    {
        // The modes in which the player flies show the crosshair, also when "player" selects no
        // camera.
        MouseSetCursor("Cross", true);
        SetClientMouseCursorDrawFlag(true);
    }
    else
    {
        SetClientMouseCursorDrawFlag(false);
    }

    // "player" selects no camera when the stored preference is neither first nor third person.
    if (selected == SPACE_CAMERA_NONE)
        return nullptr;

    CGameCamera* cam = CameraForSlot(selected);

    InstallCamera(cam, script);

    if (attachTarget != nullptr)
    {
        cam->Attach(attachTarget);
    }

    return cam;
}

void CSpaceApp::ReleaseCameraParts()
{
    g_SpaceApp.m_FirstPerson.ReleaseMesh();
}

CGameCamera* CSpaceApp::GetActiveCamera()
{
    return g_SpaceApp.m_ActiveCamera;
}

// Retail: 0x0054bd50
void CSpaceApp::RaiseActiveCameraCut()
{
    if (g_SpaceApp.m_ActiveCamera != nullptr)
        g_SpaceApp.m_ActiveCamera->RaiseCut();
}

bool CSpaceApp::IsCameraControllerReady()
{
    return g_SpaceApp.m_CameraReady;
}

// A filter takes a command by setting its id to 0, a handler by returning true.
// Retail: 0x0054bcb0
bool SpaceSendCommand(SpaceCommand* command)
{
    if (!CSpaceApp::IsCameraControllerReady())
        return false;

    // A command can switch the camera, so the active one is read again before every use.
    CGameCamera* camera = CSpaceApp::GetActiveCamera();
    if (camera != nullptr)
    {
        camera->FilterCommand(command);
        if (command->ID == 0)
            return true;

        camera = CSpaceApp::GetActiveCamera();
        if (camera->HandleCommand(command))
            return true;

        camera = CSpaceApp::GetActiveCamera();
    }

    if (command->ID <= (int)USER_EVENTS)
        return false;

    if (camera == nullptr)
        return true;

    // The ship carries out the rest.
    CClientGameobj* const object = static_cast<CClientGameobj*>(WatchedObject(camera->GetWatched()));
    if (object != nullptr && object->GetManagerKind() == ClientGameobjKind::SHIP)
        static_cast<CClientShipGameobj*>(object)->HandleEquipMsg(command);

    return true;
}

bool SpaceSendSetTarget(unsigned objectID, unsigned subObjectID)
{
    SpaceCommand command = {};
    command.ID = USER_SET_TARGET;
    command.ObjectID = objectID;
    command.SubObjectID = subObjectID;
    return SpaceSendCommand(&command);
}

bool SpaceSendActivateItem(unsigned short equipID, ActivateSubOp subOp)
{
    SpaceCommand command = {};
    command.ID = USER_ACTIVATE_ITEM;
    command.EquipID = equipID;
    command.ActivateSubOp = subOp;
    return SpaceSendCommand(&command);
}

// Retail: 0x0054bd40
bool CSpaceApp::IsInitInProgress()
{
    return g_SpaceApp.m_InitInProgress;
}

// Retail: 0x0054bc30
CGameCamera* GetFirstPersonSpaceCamera()
{
    return CSpaceApp::CameraForSlot(SPACE_CAMERA_FIRST_PERSON);
}

// Retail: 0x0054bc40
CGameCamera* GetThirdPersonSpaceCamera()
{
    return CSpaceApp::CameraForSlot(SPACE_CAMERA_THIRD_PERSON);
}

// Retail: 0x0054bc50
CGameCamera* GetTurretSpaceCamera()
{
    return CSpaceApp::CameraForSlot(SPACE_CAMERA_TURRET);
}

// Retail: 0x0054bc80
bool IsFirstPersonCameraCurrent()
{
    return GetClientSoundListenerObject() ==
           static_cast<ICamera*>(CSpaceApp::CameraForSlot(SPACE_CAMERA_FIRST_PERSON));
}

// Retail: 0x0054bca0
bool CSpaceApp::IsDockingCameraCurrent()
{
    return GetClientSoundListenerObject() == static_cast<ICamera*>(&g_SpaceApp.m_Docking);
}

// The player's ship is invincible during a cutscene.
void NotifyCinematicView(bool active)
{
    IObjRW* const ship = GetPlayerObjRW();
    if (ship == nullptr)
        return;

    const unsigned connection = GetPlayerConnectionID();
    const unsigned shipID = ship->GetID();
    GetLocalServerInterface()
        ->SPRequestInvincibility(shipID, active, INVINCIBILITY_CAMERA, connection);
}

// Retail: 0x0054bb90
void CSpaceApp::SetDockingCameraTransform(const Transform* csys)
{
    // Also without a controller.
    CSpaceCamera* const docking = &g_SpaceApp.m_Docking;
    docking->WorldXform.rotation = csys->rotation;
    docking->WorldXform.translation = csys->translation;
    docking->MarkViewDirty();

    if (g_SpaceApp.m_CameraReady)
        SwitchCameraMode("docking", nullptr);
}

// Retail: 0x0054bbd0
void CSpaceApp::BeginDockingCameraSequence(float seconds)
{
    // Logs an error when another camera is active, but starts the sequence.
    if (g_SpaceApp.m_ActiveCamera != &g_SpaceApp.m_Docking)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "static docking camera must be the active camera before setting the fade out "
              "timer");
    }
    g_SpaceApp.m_Docking.BeginSequence(seconds);
}

// Retail: 0x0054bb10
void CSpaceApp::SetupScriptCamera(IObjRW* object, const Transform* transform, const char* scriptName)
{
    g_SpaceApp.m_Script.Setup(scriptName, object, transform);

    if (g_SpaceApp.m_CameraReady)
        SwitchCameraMode("script", nullptr);

    g_SpaceApp.m_ScriptCameraLatch = true;
}

// Retail: 0x0054bc90
bool CSpaceApp::GetScriptCameraLatch()
{
    return g_SpaceApp.m_ScriptCameraLatch;
}

// Retail: 0x0054bc10
void CSpaceApp::RequestCameraMode(const char* modeName)
{
    if (!g_SpaceApp.m_CameraReady)
        return;
    SwitchCameraMode(modeName, nullptr);
}

// Retail: 0x0040f350
Genresult DACOM_API CSpaceCamera::QueryInterface(char const* iid, void** out)
{
    *out = nullptr;
    return GR_GENERIC;
}

// Retail: 0x0040f360
unsigned long DACOM_API CSpaceCamera::AddRef()
{
    return 1;
}

unsigned long DACOM_API CSpaceCamera::Release()
{
    return 1;
}

// Retail: 0x0040f370
const Vector* DACOM_API CSpaceCamera::GetPosition()
{
    return &this->WorldXform.translation;
}

// Retail: 0x0040f380
const Matrix* DACOM_API CSpaceCamera::GetOrientation()
{
    return &this->WorldXform.rotation;
}

// Retail: 0x0040f470
int const* DACOM_API CSpaceCamera::GetViewport()
{
    return Viewport;
}

// Retail: 0x0040f480
float DACOM_API CSpaceCamera::GetHalfFovXDeg()
{ return HalfFovXDeg; }

// Retail: 0x0040f490
float DACOM_API CSpaceCamera::GetFovYDeg()
{ return FovYDeg; }

// Retail: 0x0040f4a0
float DACOM_API CSpaceCamera::GetZNear()
{ return ZNear; }

// Retail: 0x0040f4b0
float DACOM_API CSpaceCamera::GetZFar()
{ return ZFar; }

// Retail: 0x0040f4c0
float DACOM_API CSpaceCamera::GetAspect()
{ return Aspect; }

// Retail: 0x0040f4d0
double DACOM_API CSpaceCamera::GetXScaleOverNear()
{
    return (double)XScale / ZNear;
}

// Retail: 0x0040f4e0
double DACOM_API CSpaceCamera::GetYScaleOverNear()
{
    return (double)YScale / ZNear;
}

// Reject points closer than the near plane without writing any output coordinates.
// Retail: 0x0040ff50
bool DACOM_API CSpaceCamera::Project(float* outX, float* outY, float* outZ, const Vector* world)
{
    Vector const local = InverseTransformPoint(WorldXform, *world);

    // A point exactly on the near plane is projected.
    if (!(-ZNear >= local.z))
        return false;

    // The rounding of the coordinates decides the pixel.
    double const invZ = -1.0 / local.z;
    *outX = (float)((double)local.x * XScale * invZ + ScreenCenterX);
    *outY = (float)((double)local.y * YScale * invZ + ScreenCenterY);
    *outZ = -local.z;
    return true;
}

// The direction reaches the near plane. In world space.
// Retail: 0x0040f520
void DACOM_API CSpaceCamera::Unproject(Vector* outDir, float screenX, float screenY)
{
    Vector local;
    local.x = (screenX - ScreenCenterX) * (ZNear / XScale);
    local.y = (screenY - ScreenCenterY) * (ZNear / YScale);
    local.z = -ZNear;
    *outDir = RotateVector(WorldXform.rotation, local);
}

// Test a camera-space sphere against all six frustum planes.
// Retail: 0x0040ffe0
int DACOM_API CSpaceCamera::ClassifySphere(const Vector* center, float radius)
{
    // The camera looks along -z. The distances stay in double, because the result decides which
    // objects are drawn and picked.
    const float nearEdge = -center->z - radius;
    const float farEdge = radius - center->z;

    int result = SPHERE_INSIDE;

    if (farEdge < ZNear)
        return SPHERE_OUTSIDE;
    if (nearEdge < ZNear)
        result = SPHERE_STRADDLING;

    // Left and right.
    const double distX = (double)fabsf(center->x) * PlaneX.x +
                         (double)PlaneX.z * center->z;
    if (distX > radius)
        return SPHERE_OUTSIDE;
    if (distX > -radius)
        result = SPHERE_STRADDLING;

    // Top and bottom.
    const double distY = (double)fabsf(center->y) * PlaneY.y +
                         (double)PlaneY.z * center->z;
    if (distY > radius)
        return SPHERE_OUTSIDE;
    if (distY > -radius)
        result = SPHERE_STRADDLING;

    if (nearEdge > ZFar)
        return SPHERE_OUTSIDE;
    if (farEdge > ZFar)
        result = SPHERE_STRADDLING;

    return result;
}

// Retail: 0x0040f390
const Transform* DACOM_API CSpaceCamera::GetViewTransform()
{
    if (!ViewDirty)
        return &ViewXform;

    ViewXform.rotation = Transpose(WorldXform.rotation);
    ViewXform.translation = -InverseRotateVector(WorldXform.rotation, WorldXform.translation);

    ViewDirty = false;
    return &ViewXform;
}

// Retail: 0x0040f4f0
bool DACOM_API CSpaceCamera::ProjectVec(Vector* outXYZ, const Vector* world)
{
    return Project(&outXYZ->x, &outXYZ->y, &outXYZ->z, world);
}

// Retail: 0x0040f5d0
void CSpaceCamera::GetVelocity(Vector* out)
{
    *out = {0.0f, 0.0f, 0.0f};
}

// False for an unknown key.
// Retail: 0x0040f5f0
bool CSpaceCamera::SetProperty(char const* key, char const* value)
{
    if (_stricmp(key, "fovx") == 0)
    {
        // The cached view does not depend on the angle.
        SetHalfFovX((float)(atof(value) * FULL_FOV_TO_HALF));
        return true;
    }

    if (_stricmp(key, "fovy") == 0)
    {
        SetFovY((float)(atof(value) * FULL_FOV_TO_HALF));
        return true;
    }

    // The planes do not depend on it.
    if (_stricmp(key, "znear") == 0)
    {
        ZNear = (float)atof(value);
        return true;
    }
    if (_stricmp(key, "zfar") == 0)
    {
        ZFar = (float)atof(value);
        return true;
    }

    return false;
}

// Retail: 0x004bdd40
void CSpaceCamera::ScreenToNearPlane(Vector& out, float screenX, float screenY) const
{
    double const nearValue = (double)ZNear;
    out.x = (float)(((double)screenX - ScreenCenterX) * (nearValue / XScale));
    out.y = (float)(((double)screenY - ScreenCenterY) * (nearValue / YScale));
    out.z = (float)(-nearValue);
}

void CSpaceCamera::ShearView(double shear)
{
    // Moves the HUD on a wide screen.
    for (int column = 0; column < 3; ++column)
    {
        ViewXform.rotation.e[0][column] -= (float)shear * ViewXform.rotation.e[2][column];
    }
    ViewXform.translation.x -= (float)shear * ViewXform.translation.z;
}
