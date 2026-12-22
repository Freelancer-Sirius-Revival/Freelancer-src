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

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string.h>

// Helpers local to this file.
namespace
{
    const float EXPECTED_ASPECT = 1.333f;
    const float ASPECT_TOLERANCE = 0.05f;

    // The capacity of both strings the loader collects.
    const unsigned INI_STRING_CAPACITY = 0x104;

    // A perf option value above this counts as on: the "cockpit" option draws the cockpit mesh
    // and keeps the head lag and roll, the effect option admits dynamic lights.
    constexpr float PERF_OPTION_ON = 0.999f;

    // The head lag moves this fraction of the way to its target per update, by at most
    // HEAD_LAG_MAX_RATE per second.
    constexpr float HEAD_LAG_EASE = 0.01f;
    constexpr float HEAD_LAG_MAX_RATE = 3.0f;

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

    // Move the head lag towards the lag this update's forward acceleration calls for and return
    // it. The forward speed is remembered for the next update.
    float EaseHeadLag(float forwardSpeed, float deltaSeconds)
    {
        // Forward acceleration, 0 unless dt > 0.
        float accel = 0.0f;
        if (deltaSeconds > 0.0f)
            accel = (forwardSpeed - s_CockpitLastForwardSpeed) / deltaSeconds;
        s_CockpitLastForwardSpeed = forwardSpeed;

        // The lag the head wants: 0 without acceleration, towards s_CockpitLagScale with a's sign.
        float const wantedLag =
            std::copysign((1.0f - 1.0f / (std::abs(accel) + 1.0f)) * s_CockpitLagScale, accel);

        float const maxStep = deltaSeconds * HEAD_LAG_MAX_RATE;
        s_CockpitHeadLag +=
            std::clamp((wantedLag - s_CockpitHeadLag) * HEAD_LAG_EASE, -maxStep, maxStep);
        return s_CockpitHeadLag;
    }
} // namespace

// Retail: 0x00517180
CFirstPersonCamera::CFirstPersonCamera()
{
    m_Mesh.Construct();

    // Three transforms, each a zero position and an identity matrix.
    m_CockpitHPPosition = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_CockpitHPOrientation);

    m_HeadPosition = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_HeadOrientation);

    m_EyePosition = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_EyeOrientation);

    m_JustAttached = true;
}

// Retail: 0x00517330
const char* FirstPersonCameraGetName()
{
    return "FirstPerson";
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

        // The object's rotation goes into the world rotation.
        space->WorldXform.rotation = inspect->GetTransform().rotation;

        long handle = 0;
        HardpointInfo info;
        if (FindHardpointPS(inspect->GetIndex(), "HpCockpit", handle, info))
        {
            m_CockpitHPPosition = info.Position;
            m_CockpitHPOrientation = info.Orient;
        }
        else
        {
            // No cockpit hardpoint: NO_COCKPIT_HARDPOINT_Z along z, identity.
            m_CockpitHPPosition = {0.0f, 0.0f, NO_COCKPIT_HARDPOINT_Z};
            MatrixSetIdentity(m_CockpitHPOrientation);
        }

        // The head's base orientation in world space.
        Matrix const head = MultiplyMatrices(space->WorldXform.rotation, m_CockpitHPOrientation);

        // The hardpoint position in the ship's frame, then the position of the mesh's camera part
        // in the head's.
        Vector const eyeOffset = RotateVector(space->WorldXform.rotation, m_CockpitHPPosition) +
                                 RotateVector(head, m_HeadPosition);

        // m_EyePosition keeps the eye point; world = {head orientation, eye point}.
        m_EyePosition = inspect->GetPosition() + eyeOffset;
        space->MarkViewDirty();
        space->WorldXform.rotation = head;
        space->WorldXform.translation = m_EyePosition;
    }

    m_JustAttached = true;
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
        Matrix meshRot = MultiplyMatrices(shipRot, m_CockpitHPOrientation);

        // On the first update after an attach, back to the normal camera mode.
        IBehaviorManager* const manager = GetBehaviorManager(object);
        if (m_JustAttached && manager != nullptr)
            manager->SetCameraMode(IBehaviorManager::CAMERA_MODE_NORMAL);

        // The cockpit mesh follows.
        Vector const cockpitPosition =
            object->GetPosition() + RotateVector(shipRot, m_CockpitHPPosition);
        m_Mesh.SetPosition(&cockpitPosition);
        m_Mesh.SetOrientation(&meshRot);
        m_Mesh.Update();

        // The lag follows the ship's forward speed.
        float const lag =
            EaseHeadLag(InverseRotateVector(shipRot, object->GetVelocity()).z, deltaSeconds);

        // The mesh's placement back from the engine.
        meshRot = *m_Mesh.GetOrientation();
        Vector const meshPosition = *m_Mesh.GetPosition();

        Matrix eyeOrientation =
            MultiplyMatrices(MultiplyMatrices(meshRot, m_HeadOrientation), m_EyeOrientation);

        // The "cockpit" perf option under PERF_OPTION_ON keeps the head rigid; otherwise it lags
        // and rolls.
        if (FindPerfOption("cockpit")->Applied < PERF_OPTION_ON)
        {
            m_EyePosition = meshPosition + RotateVector(meshRot, m_HeadPosition);
        }
        else
        {
            // Roll from the ship-space spin about Y, in degrees.
            float const spin = InverseRotateVector(shipRot, object->GetAngularVelocity()).y;
            float const roll =
                std::clamp(spin * s_CockpitRollPerSpin, -s_CockpitRollLimit, s_CockpitRollLimit);
            Matrix const rollMatrix = RotateMatrix({0.0f, 0.0f, roll});

            // The head turns about a pivot above the camera part, pushed back by the lag.
            Vector const pivot = {0.0f, s_CockpitHeadPivot, 0.0f};
            Vector const pivotBase = m_HeadPosition - RotateVector(m_HeadOrientation, pivot);
            Vector const swungPivot = RotateVector(rollMatrix, {0.0f, s_CockpitHeadPivot, -lag});

            m_EyePosition = meshPosition + RotateVector(meshRot, pivotBase + swungPivot);
            eyeOrientation = MultiplyMatrices(eyeOrientation, rollMatrix);
        }

        ApplyShake(&eyeOrientation);

        space->WorldXform.rotation = eyeOrientation;
        space->WorldXform.translation = m_EyePosition;
        space->MarkViewDirty();
    }

    // CHUDCamera's update, then the attach flag drops.
    CHUDCamera::Update(deltaSeconds);
    m_JustAttached = false;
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
    if (applied > PERF_OPTION_ON || GetGameOption(GAME_OPT_HUD) != 0)
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);

    space->EnvFXBeginCockpitPass();

    if (applied > PERF_OPTION_ON)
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
            bool includeDynamicLights = true;
            if (SpaceEffectPerfOneMinus() < PERF_OPTION_ON)
                includeDynamicLights = false;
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

    // Two 0x104-byte strings, both empty before the reader opens; the mesh name keeps its length.
    unsigned meshLength = 0;
    char meshName[INI_STRING_CAPACITY];
    meshName[0] = 0;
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
                        materialLibrary[0] = 0;
                    else
                        CopyBoundedString(materialLibrary, INI_STRING_CAPACITY, value);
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

    float const aspect = std::tan(space->GetHalfFovXDeg() * DEGREES_TO_RADIANS_FLOAT) /
                         std::tan(space->GetFovYDeg() * DEGREES_TO_RADIANS_FLOAT);

    if (std::abs(aspect - EXPECTED_ASPECT) >= ASPECT_TOLERANCE)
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
