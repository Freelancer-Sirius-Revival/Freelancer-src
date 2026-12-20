// The first-person (cockpit) camera: ctor, ini loader, attach, mesh release, per-frame update
// and the cockpit scene draw.
//
// The class is declared in FirstPersonCamera.h.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp.

#include "FirstPersonCamera.h"

#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Core/Globals.h"
#include "Space/Effects/JumpEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/HUD/HUDTarget.h"
#include "Core/PerfOptions.h"
#include "Space/SceneObjDraw.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"

#include <cstddef>

#include <math.h>
#include <string.h>

// Written only by the [Cockpit] head_turn loader; nothing reads them.
float g_CockpitHeadTurnX = 30.0f;
float g_CockpitHeadTurnY = 25.0f;

// The lazily-filled math engine cache the cockpit cameras share.
CI3DMathEngine* g_FirstPersonMathEngine = nullptr;

// Helpers local to this file.
namespace
{
    const double EXPECTED_ASPECT = 1.333;
    const double ASPECT_TOLERANCE = 0.05;

    // The capacity of both strings the loader collects.
    const unsigned INI_STRING_CAPACITY = 0x104;

    // A perf option value above this counts as on: the "cockpit" option draws the cockpit mesh
    // and keeps the head lag and roll, the effect option admits dynamic lights.
    constexpr double PERF_OPTION_ON = 0.999;

    // The head lag moves this fraction of the way to its target per update, by at most
    // HEAD_LAG_MAX_RATE per second.
    constexpr double HEAD_LAG_EASE = 0.01;
    constexpr double HEAD_LAG_MAX_RATE = 3.0;

    // The cockpit mesh pass: its near and far planes, and the depth range split between the
    // world [0, COCKPIT_DEPTH_SPLIT] and the cockpit [COCKPIT_DEPTH_SPLIT, 1].
    constexpr float COCKPIT_Z_NEAR = 0.05f;
    constexpr float COCKPIT_Z_FAR = 500.0f;
    constexpr float COCKPIT_DEPTH_SPLIT = 0.75f;

    // The CompoundInstanceAnalyze result when no part of the cockpit mesh is a camera part.
    constexpr long NO_COCKPIT_CAMERA_PART = -1;

    // Update()'s head-motion state and tuning, each read only by that update.
    float s_CockpitLastForwardSpeed = 0.0f;
    float s_CockpitHeadLag = 0.0f;
    float s_CockpitLagScale = 0.3f;
    float s_CockpitHeadPivot = 1.5f;
    float s_CockpitRollPerSpin = -4.0f;
    float s_CockpitRollLimit = 4.0f;

    CI3DMathEngine* FirstPersonMathEngine()
    {
        return MathEngineCached(g_FirstPersonMathEngine);
    }

    // The CompoundInstanceAnalyze callback. Asks the engine for the part's name, treats a null
    // name as "", and records the part in the context when the name contains "cam". No early
    // out: a later match overwrites an earlier one.
    // Retail: 0x00517130
    void __cdecl FindCockpitCameraPart(long instance, void* context)
    {
        NameKey name;
        const char* text =
            DALib::g_Engine->GetInstanceName(&name, instance)->Name;
        if (text == nullptr)
            text = "";
        if (strstr(text, "cam") != nullptr)
            *static_cast<long*>(context) = instance;
    }
} // namespace

// Retail: 0x00517180
void CFirstPersonCamera::Construct()
{
    CHUDCamera::Construct();

    // Constructs the cockpit mesh holder in place.
    m_Mesh.Construct();

    // Three transforms, each a zero position and an identity matrix.
    m_CockpitHPPosition = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_CockpitHPOrientation);

    m_HeadPosition = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_HeadOrientation);

    m_EyePosition = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_EyeOrientation);

    m_JustAttached = 1;
}

// Retail: 0x00517330
const char* FirstPersonCameraGetName()
{
    return "FirstPerson";
}

// Retail: 0x005183e0
bool CFirstPersonCamera::OnEvent(unsigned msgID)
{
    // A blocked mouse pick -> false; otherwise CHUDCamera's handler, its answer normalised to
    // 0 / 1.
    if (HUDIsMousePickBlocked())
        return false;
    return CHUDCamera::OnEvent(msgID) != false;
}

// Retail: 0x00518410
void CFirstPersonCamera::ReleaseMesh()
{
    m_Mesh.Release();
}

// Place the eye at the mesh camera part relative to HpCockpit.
// Retail: 0x005178e0
void CFirstPersonCamera::Attach(IObjRW* object)
{
    CHUDCamera::Attach(object);

    CSpaceCamera* const space = SpaceCameraOf(this);

    IObjRW* const watched = GameCameraGetTarget(this);
    if (watched != nullptr)
    {
        IObjInspect* const inspect = watched;

        // The whole transform goes into the world rotation + position.
        Transform const& objectXform = inspect->GetTransform();
        space->MarkViewDirty();
        space->WorldXform.rotation = objectXform.rotation;
        space->WorldXform.translation = objectXform.translation;

        long handle = 0;
        HardpointInfo info;
        if (FindHardpointPS(inspect->GetIndex(), "HpCockpit", handle, info))
        {
            m_CockpitHPPosition.x = info.Position.x;
            m_CockpitHPPosition.y = info.Position.y;
            m_CockpitHPPosition.z = info.Position.z;
            m_CockpitHPOrientation = info.Orient;
        }
        else
        {
            // No cockpit hardpoint: NO_COCKPIT_HARDPOINT_Z along z, identity.
            m_CockpitHPPosition = {0.0f, 0.0f, NO_COCKPIT_HARDPOINT_Z};
            MatrixSetIdentity(m_CockpitHPOrientation);
        }
    }

    // The watcher is tested again.
    IObjRW* const again = GameCameraGetTarget(this);
    if (again != nullptr)
    {
        CI3DMathEngine* const math = FirstPersonMathEngine();

        // The head's base orientation in world space; kept in a second copy.
        Matrix product;
        math->MulMatrix(product, space->WorldXform.rotation, m_CockpitHPOrientation);
        Matrix const head = product;

        Vector const& objectPosition = static_cast<IObjInspect*>(again)->GetPosition();
        Vector position = {objectPosition.x, objectPosition.y, objectPosition.z};

        // + world rotation x hardpoint position.
        Vector offset;
        FirstPersonMathEngine()->TransformMatrix(offset, space->WorldXform.rotation,
                                                 m_CockpitHPPosition);
        position.x = offset.x + position.x;
        position.y = offset.y + position.y;
        position.z = offset.z + position.z;

        // + head orientation x the cockpit mesh's camera-part position.
        FirstPersonMathEngine()->TransformMatrix(offset, head, m_HeadPosition);
        position.x = offset.x + position.x;
        position.y = offset.y + position.y;
        position.z = offset.z + position.z;

        // m_EyePosition keeps the eye point; world = {head orientation, eye point}.
        m_EyePosition = position;
        space->MarkViewDirty();
        space->WorldXform.rotation = head;
        space->WorldXform.translation = position;
    }

    m_JustAttached = 1;
}

// The mesh follows the ship rigidly. Only the eye receives head lag, roll and shake.
// Retail: 0x00517ba0
void CFirstPersonCamera::Update(float deltaSeconds)
{
    CSpaceCamera* const space = SpaceCameraOf(this);

    // Only with a watched client ship.
    if (GameCameraWatchedShip(this) != nullptr)
    {
        IObjRW* const object = GameCameraGetTarget(this);

        // The ship's rotation is read through this reference for the rest of the function.
        Transform const& shipXform = object->GetTransform();
        Matrix const& shipRot = shipXform.rotation;

        // Ship rotation x cockpit hardpoint orientation -> this frame's mesh rotation.
        Matrix cockpitRot;
        FirstPersonMathEngine()->MulMatrix(cockpitRot, shipRot, m_CockpitHPOrientation);
        Matrix meshRot = cockpitRot;

        Vector const& shipPos = object->GetPosition();
        Vector eye = {shipPos.x, shipPos.y, shipPos.z};

        // On the first update after an attach, back to the normal camera mode.
        IBehaviorManager* const manager = GetBehaviorManager(object);
        if (m_JustAttached != 0 && manager != nullptr)
            manager->SetCameraMode(IBehaviorManager::CAMERA_MODE_NORMAL);

        // + ship rotation x cockpit hardpoint position, kept in m_EyePosition.
        Vector offset;
        FirstPersonMathEngine()->TransformMatrix(offset, shipRot, m_CockpitHPPosition);
        eye.x = offset.x + eye.x;
        m_EyePosition.x = eye.x;
        eye.y = offset.y + eye.y;
        m_EyePosition.y = eye.y;
        eye.z = offset.z + eye.z;
        m_EyePosition.z = eye.z;

        // The cockpit mesh follows.
        m_Mesh.SetPosition(&eye);
        m_Mesh.SetOrientation(&meshRot);
        m_Mesh.Update();

        // Velocity into ship space.
        const Vector velocity = object->GetVelocity();
        Vector localVelocity;
        FirstPersonMathEngine()->TransposeTransform(localVelocity, shipRot,
                                                    velocity);

        // Forward acceleration, 0 unless dt > 0.
        float accel = 0.0f;
        if (deltaSeconds > 0.0)
        {
            accel = (float)(((double)localVelocity.z - s_CockpitLastForwardSpeed) / deltaSeconds);
        }

        // The lag the head wants, (1 - 1/(|a| + 1)) * 0.3f with a's sign, less the current lag,
        // times HEAD_LAG_EASE.
        double step = (1.0 - 1.0 / (fabs((double)accel) + 1.0)) * s_CockpitLagScale;
        if (accel < 0.0f)
            step = -step;
        step = step - s_CockpitHeadLag;
        s_CockpitLastForwardSpeed = localVelocity.z;
        step = step * HEAD_LAG_EASE;

        // At most HEAD_LAG_MAX_RATE * dt either way.
        const float limit = (float)(deltaSeconds * HEAD_LAG_MAX_RATE);
        const float negLimit = -limit;
        if (step < negLimit)
            step = negLimit;
        else if (step > limit)
            step = limit;
        s_CockpitHeadLag = (float)(step + s_CockpitHeadLag);
        const float lag = s_CockpitHeadLag;

        // The mesh's orientation back from the engine.
        meshRot = *m_Mesh.GetOrientation();

        // The rigid eye: mesh position + mesh rotation x the camera part's position.
        Vector headOffset;
        FirstPersonMathEngine()->TransformMatrix(headOffset, meshRot, m_HeadPosition);
        {
            const Vector* const meshPos = m_Mesh.GetPosition();
            eye.x = meshPos->x + headOffset.x;
            eye.y = meshPos->y + headOffset.y;
            eye.z = meshPos->z + headOffset.z;
        }

        // A function-local static takes the angular velocity, then its ship-space version.
        static Vector s_LocalSpin = {0.0f, 0.0f, 0.0f};
        s_LocalSpin = object->GetAngularVelocity();
        Vector spin;
        FirstPersonMathEngine()->TransposeTransform(spin, shipRot, s_LocalSpin);
        s_LocalSpin = spin;

        // Roll from the ship-space spin about Y, clamped.
        double roll = (double)s_LocalSpin.y * s_CockpitRollPerSpin;
        const float negRollLimit = -s_CockpitRollLimit;
        if (roll < negRollLimit)
            roll = negRollLimit;
        else if (roll > s_CockpitRollLimit)
            roll = s_CockpitRollLimit;
        Vector rollAngles;
        rollAngles.z = (float)roll;
        rollAngles.x = 0.0f;
        rollAngles.y = 0.0f;
        const Matrix rollMatrix = RotateMatrix(rollAngles);

        // The head pivot (0, pivot, 0) through the camera part's orientation, taken off the
        // part's position.
        Vector pivot;
        pivot = {0.0f, s_CockpitHeadPivot, 0.0f};
        Vector pivotOffset;
        FirstPersonMathEngine()->TransformMatrix(pivotOffset, m_HeadOrientation,
                                                 pivot);
        Vector base;
        base.x = m_HeadPosition.x - pivotOffset.x;
        base.y = m_HeadPosition.y - pivotOffset.y;
        base.z = m_HeadPosition.z - pivotOffset.z;

        // The pivot pushed back by the lag, rolled, put back on the base.
        Vector swing;
        swing.x = pivot.x;
        swing.y = pivot.y;
        swing.z = (float)((double)pivot.z + -(double)lag);
        Vector swung;
        FirstPersonMathEngine()->TransformMatrix(swung, rollMatrix,
                                                 swing);
        Vector local;
        local.x = swung.x + base.x;
        local.y = swung.y + base.y;
        local.z = swung.z + base.z;

        // Into the mesh's frame, onto the mesh position -> m_EyePosition.
        Vector moved;
        FirstPersonMathEngine()->TransformMatrix(moved, meshRot, local);
        {
            const Vector* const meshPos = m_Mesh.GetPosition();
            m_EyePosition.x = moved.x + meshPos->x;
            m_EyePosition.y = moved.y + meshPos->y;
            m_EyePosition.z = moved.z + meshPos->z;
        }

        // The "cockpit" perf option under PERF_OPTION_ON keeps the head rigid; otherwise the lag
        // and roll stay.
        Matrix final;
        if (FindPerfOption("cockpit")->Applied < PERF_OPTION_ON)
        {
            // The eye back to the rigid point; mesh x m_HeadOrientation x m_EyeOrientation.
            m_EyePosition = eye;
            Matrix head;
            FirstPersonMathEngine()->MulMatrix(head, meshRot, m_HeadOrientation);
            const Matrix headCopy = head;
            FirstPersonMathEngine()->MulMatrix(final, headCopy, m_EyeOrientation);
        }
        else
        {
            // The same product, then x the roll.
            Matrix head;
            FirstPersonMathEngine()->MulMatrix(head, meshRot, m_HeadOrientation);
            const Matrix headCopy = head;
            Matrix offsetted;
            FirstPersonMathEngine()->MulMatrix(offsetted, headCopy, m_EyeOrientation);
            const Matrix offsettedCopy = offsetted;
            FirstPersonMathEngine()->MulMatrix(final, offsettedCopy, rollMatrix);
        }

        ApplyShake(&final);

        space->WorldXform.rotation = final;
        space->WorldXform.translation = m_EyePosition;
        space->MarkViewDirty();
    }

    // CHUDCamera's update, then the attach flag drops.
    CHUDCamera::Update(deltaSeconds);
    m_JustAttached = 0;
}

// Draw the world first and the HUD last. The cockpit mesh has its own depth range.
// Retail: 0x00518420
void CFirstPersonCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    CSpaceCamera* const space = SpaceCameraOf(this);

    if (!IsWatcherLive(m_Watched))
        return;

    CGameCamera::DrawScene(layerFlags, param2);

    // The "cockpit" perf option's applied value, read once for both compares.
    const float applied = FindPerfOption("cockpit")->Applied;

    // Strictly greater (ordered) clears depth outright; otherwise only with the HUD option on.
    if ((double)applied > PERF_OPTION_ON || GetGameOption(GAME_OPT_HUD) != 0)
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);

    space->EnvFXBeginCockpitPass();

    if ((double)applied > PERF_OPTION_ON)
    {
        // The cockpit mesh pass, under its own near and far planes.
        ICamera* const camera = AsCamera(space);
        const float savedNear = camera->GetZNear();
        const float savedFar = camera->GetZFar();
        space->SetNearFar(COCKPIT_Z_NEAR, COCKPIT_Z_FAR);
        Win3DApplyCamera(camera);

        // The player in a jump tunnel (read without a class test): registered lights cleared,
        // then the jump effect's ambient when both are set.
        CClientShipGameobj* const ship =
            static_cast<CClientShipGameobj*>(GetPlayerObjRW());
        if (ship != nullptr && (ship->GetJumpState() == JUMP_STATE_JUMP_OUT_TUNNEL ||
                                ship->GetJumpState() == JUMP_STATE_JUMP_IN_TUNNEL))
        {
            CEngineLight::ClearRegisteredList();
            JumpShipEffect* const jumpFX = ship->GetJumpEffect();
            if (jumpFX != nullptr && jumpFX->Ambient != nullptr)
                EngineLightSetAmbientRGBBytes(jumpFX->Ambient);
        }
        else
        {
            // Object lighting for the cockpit mesh's bounding sphere, with the ship's nebula and
            // fog factor. The player's ship is missing before it is spawned and after it is
            // removed; the mesh is then lit with no nebula.
            Vector center;
            const float radius = m_Mesh.GetBoundingSphere(&center);
            unsigned char includeDynamicLights = 1;
            if (SpaceEffectPerfOneMinus() < PERF_OPTION_ON)
                includeDynamicLights = 0;
            float fogFactor = 0.0f;
            CNebulaEffect* const nebula = (ship != nullptr) ? ship->GetNebula(&fogFactor) : nullptr;
            SpaceApplyObjectLighting(&center, radius, space, nebula, fogFactor, includeDynamicLights);
        }

        // The cockpit draws in front of the world, in its own part of the depth range.
        DALib::g_Pipeline->SetDepthRange(COCKPIT_DEPTH_SPLIT, 1.0f);
        if (m_Mesh.HasInstance())
            m_Mesh.Render(space, DRAW_NO_CULL);
        DALib::g_Pipeline->SetDepthRange(0.0f, COCKPIT_DEPTH_SPLIT);
        space->SetNearFar(savedNear, savedFar);
    }

    // CHUDCamera's DrawScene().
    CHUDCamera::DrawScene(layerFlags, param2);

    space->EnvFXEndCockpitPass();
}

// Use the last mesh part containing "cam" as the head transform.
// Retail: 0x005173c0
void CFirstPersonCamera::Load(const char* cockpitINIPath)
{

    // Two length-prefixed 0x104-byte strings, both {0, ""} before the reader opens.
    unsigned meshLength = 0;
    char meshName[INI_STRING_CAPACITY];
    meshName[0] = 0;
    unsigned materialLibraryLength = 0;
    char materialLibrary[INI_STRING_CAPACITY];
    materialLibrary[0] = 0;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
        // A warning only; the rest of the loader still runs.
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: cockpit file not found '%s'\n",
              __FILE__, __LINE__, cockpitINIPath);
    }

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Cockpit"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("mesh"))
                {
                    // A null value clears the string; otherwise at most 0x103 characters are
                    // copied and the length is stored.
                    const char* const value = reader.GetValueString();
                    if (value == nullptr)
                    {
                        meshLength = 0;
                        meshName[0] = 0;
                    }
                    else
                    {
                        meshLength = CopyBoundedString(meshName, INI_STRING_CAPACITY, value);
                    }
                }
                else if (reader.IsValue("material_library"))
                {
                    const char* const value = reader.GetValueString();
                    if (value == nullptr)
                    {
                        materialLibraryLength = 0;
                        materialLibrary[0] = 0;
                    }
                    else
                    {
                        materialLibraryLength =
                            CopyBoundedString(materialLibrary, INI_STRING_CAPACITY, value);
                    }
                }
                else if (reader.IsValue("head_turn"))
                {
                    g_CockpitHeadTurnX = reader.GetValueFloat(0);
                    g_CockpitHeadTurnY = reader.GetValueFloat(1);
                }
            }
            continue;
        }

        if (!reader.IsHeader("Camera"))
            continue;

        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: header [Camera] is no longer supported, found in file (%s)\n",
              __FILE__, __LINE__, cockpitINIPath);
    }
    (void)materialLibraryLength;

    // Loaded only when the stored LENGTH is non-zero; the material library is passed as an
    // empty string, never null, when not given.
    if (meshLength != 0)
        m_Mesh.Load(meshName, materialLibrary);

    // Placed at the origin and updated, unconditionally.
    const Vector origin = {0.0f, 0.0f, 0.0f};
    m_Mesh.SetPosition(&origin);
    m_Mesh.Update();

    // The head transform comes from the part whose name contains "cam", if any: its orientation
    // into m_HeadOrientation and its position into m_HeadPosition.
    long cameraPart = NO_COCKPIT_CAMERA_PART;
    CompoundInstanceAnalyze(reinterpret_cast<long>(m_Mesh.EngineInstance),
                            &FindCockpitCameraPart, &cameraPart);
    if (cameraPart != NO_COCKPIT_CAMERA_PART)
    {
        const InstanceIndex part = cameraPart;
        m_HeadOrientation = *DALib::g_Engine->GetInstanceOrientation(part);
        const Vector* position = DALib::g_Engine->GetInstancePosition(part);
        m_HeadPosition = *position;
    }

    // The closing 4:3 check, read through the virtual FOV getters as the third-person loader
    // does.
    ICamera* const space = AsCamera(SpaceCameraOf(this));

    const double tanX = tan((double)space->GetHalfFovXDeg() * (double)DEGREES_TO_RADIANS_FLOAT);
    const double tanY = tan((double)space->GetFovYDeg() * (double)DEGREES_TO_RADIANS_FLOAT);
    const double aspect = tanX / tanY;

    // Warns only for an ordered >= (a NaN ratio stays silent).
    if (fabs(aspect - EXPECTED_ASPECT) >= ASPECT_TOLERANCE)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: cockpit aspect (%f) is not PC-compatible?\n",
              __FILE__, __LINE__, aspect);
    }
}

char const* CFirstPersonCamera::GetName()
{
    return FirstPersonCameraGetName();
}

// Empty here, unlike the shared cockpit-camera version: DrawScene() runs the two list walks
// itself around the cockpit draw.
void CFirstPersonCamera::ScaleEnvironmentEffects()
{
}

void CFirstPersonCamera::Deactivate()
{
    DerivedDeactivate();
}
