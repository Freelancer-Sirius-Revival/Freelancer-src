// The view from the cockpit, with the cockpit mesh and the motion of the pilot's head.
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

namespace
{
    const float EXPECTED_ASPECT = 1.333f;
    const float ASPECT_TOLERANCE = 0.05f;

    const unsigned INI_STRING_CAPACITY = 0x104;

    // A performance option above this counts as on.
    constexpr float PERF_OPTION_ON = 0.999f;

    // The head moves this share of the way to its target per update, by at most HEAD_LAG_MAX_RATE
    // per second.
    constexpr float HEAD_LAG_EASE = 0.01f;
    constexpr float HEAD_LAG_MAX_RATE = 3.0f;

    // The cockpit has its own near and far plane and the depth range from COCKPIT_DEPTH_SPLIT to 1;
    // the world has the range below.
    constexpr float COCKPIT_Z_NEAR = 0.05f;
    constexpr float COCKPIT_Z_FAR = 500.0f;
    constexpr float COCKPIT_DEPTH_SPLIT = 0.75f;

    // The cockpit mesh has no camera part.
    constexpr long NO_COCKPIT_CAMERA_PART = -1;

    // The motion of the head.
    float s_CockpitLastForwardSpeed = 0.0f;
    float s_CockpitHeadLag = 0.0f;
    float s_CockpitLagScale = 0.3f;
    float s_CockpitHeadPivot = 1.5f;
    float s_CockpitRollPerSpin = -4.0f;
    float s_CockpitRollLimit = 4.0f;

    // A CompoundInstanceAnalyze callback: stores the last part whose name contains "cam" in
    // context, a long.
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

    // Moves the head lag towards the one that fits the acceleration of the ship and returns it.
    // forwardSpeed is kept for the next update.
    float EaseHeadLag(float forwardSpeed, float deltaSeconds)
    {
        float accel = 0.0f;
        if (deltaSeconds > 0.0f)
            accel = (forwardSpeed - s_CockpitLastForwardSpeed) / deltaSeconds;
        s_CockpitLastForwardSpeed = forwardSpeed;

        // Grows with the acceleration, at most s_CockpitLagScale.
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
            m_CockpitHPPosition = {0.0f, 0.0f, NO_COCKPIT_HARDPOINT_Z};
            MatrixSetIdentity(m_CockpitHPOrientation);
        }

        Matrix const head = MultiplyMatrices(space->WorldXform.rotation, m_CockpitHPOrientation);

        // The hardpoint in the frame of the ship, then the camera part in the frame of the head.
        Vector const eyeOffset = RotateVector(space->WorldXform.rotation, m_CockpitHPPosition) +
                                 RotateVector(head, m_HeadPosition);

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

    if (GameCameraWatchedShip(this) != nullptr)
    {
        IObjRW* const object = GameCameraGetTarget(this);

        Transform const& shipXform = object->GetTransform();
        Matrix const& shipRot = shipXform.rotation;

        Matrix meshRot = MultiplyMatrices(shipRot, m_CockpitHPOrientation);

        // The first update after Attach.
        IBehaviorManager* const manager = GetBehaviorManager(object);
        if (m_JustAttached && manager != nullptr)
            manager->SetCameraMode(IBehaviorManager::CAMERA_MODE_NORMAL);

        Vector const cockpitPosition =
            object->GetPosition() + RotateVector(shipRot, m_CockpitHPPosition);
        m_Mesh.SetPosition(&cockpitPosition);
        m_Mesh.SetOrientation(&meshRot);
        m_Mesh.Update();

        float const lag =
            EaseHeadLag(InverseRotateVector(shipRot, object->GetVelocity()).z, deltaSeconds);

        meshRot = *m_Mesh.GetOrientation();
        Vector const meshPosition = *m_Mesh.GetPosition();

        Matrix eyeOrientation =
            MultiplyMatrices(MultiplyMatrices(meshRot, m_HeadOrientation), m_EyeOrientation);

        // With the option below PERF_OPTION_ON the head stays rigid.
        if (FindPerfOption("cockpit")->Applied < PERF_OPTION_ON)
        {
            m_EyePosition = meshPosition + RotateVector(meshRot, m_HeadPosition);
        }
        else
        {
            // The ship's spin rolls the head, in degrees.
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

    CHUDCamera::Update(deltaSeconds);
    m_JustAttached = false;
}

// Draw the world first and the HUD last. The cockpit mesh has its own depth range.
// Retail: 0x00518420
void CFirstPersonCamera::DrawScene(unsigned layerFlags, unsigned unused)
{
    CSpaceCamera* const space = SpaceCameraOf(this);

    if (!IsWatcherLive(m_Watched))
        return;

    CGameCamera::DrawScene(layerFlags, unused);

    const float applied = FindPerfOption("cockpit")->Applied;

    if (applied > PERF_OPTION_ON || GetGameOption(GAME_OPT_HUD) != 0)
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);

    space->EnvFXBeginCockpitPass();

    if (applied > PERF_OPTION_ON)
    {
        ICamera* const camera = AsCamera(space);
        const float savedNear = camera->GetZNear();
        const float savedFar = camera->GetZFar();
        space->SetNearFar(COCKPIT_Z_NEAR, COCKPIT_Z_FAR);
        Win3DApplyCamera(camera);

        // In a jump tunnel only the light of the jump effect is left.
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
            // Without a player ship, before its spawn and after its removal, the mesh is lit
            // without a nebula.
            Vector center;
            const float radius = m_Mesh.GetBoundingSphere(&center);
            bool includeDynamicLights = true;
            if (SpaceEffectPerfOneMinus() < PERF_OPTION_ON)
                includeDynamicLights = false;
            float fogFactor = 0.0f;
            CNebulaEffect* const nebula = (ship != nullptr) ? ship->GetNebula(&fogFactor) : nullptr;
            SpaceApplyObjectLighting(&center, radius, space, nebula, fogFactor, includeDynamicLights);
        }

        // The cockpit is in front of the world.
        DALib::g_Pipeline->SetDepthRange(COCKPIT_DEPTH_SPLIT, 1.0f);
        if (m_Mesh.HasInstance())
            m_Mesh.Render(space, DRAW_NO_CULL);
        DALib::g_Pipeline->SetDepthRange(0.0f, COCKPIT_DEPTH_SPLIT);
        space->SetNearFar(savedNear, savedFar);
    }

    CHUDCamera::DrawScene(layerFlags, unused);

    space->EnvFXEndCockpitPass();
}

// Use the last mesh part containing "cam" as the head transform.
// Retail: 0x005173c0
void CFirstPersonCamera::Load(const char* cockpitINIPath)
{

    unsigned meshLength = 0;
    char meshName[INI_STRING_CAPACITY];
    meshName[0] = 0;
    char materialLibrary[INI_STRING_CAPACITY];
    materialLibrary[0] = 0;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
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

    // The material library is an empty string when the file names none.
    if (meshLength != 0)
        m_Mesh.Load(meshName, materialLibrary);

    const Vector origin = {0.0f, 0.0f, 0.0f};
    m_Mesh.SetPosition(&origin);
    m_Mesh.Update();

    // The head is at the part whose name contains "cam".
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

    // A warning for a view that is not 4:3.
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

// Empty: DrawScene scales the effects itself, around the cockpit.
void CFirstPersonCamera::ScaleEnvironmentEffects()
{
}

void CFirstPersonCamera::Deactivate()
{
    DerivedDeactivate();
}
