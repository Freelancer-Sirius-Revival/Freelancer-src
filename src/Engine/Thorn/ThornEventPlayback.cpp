// The playback side of the Thorn events: Start, Stop and Update of each event class and the
// progress of the property animations. ThornEvent.cpp has the descriptors.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ThornSceneInternal.h"
#include "ThornMath.h"
#include "X86Math/X86Math.h"

#include <algorithm>

// Constants local to this file.
namespace
{
    constexpr long long CLOCK_WRAP_MS = 0x100000000LL;
    constexpr int SCRIPT_CAMERA_FOVH = 0;
    constexpr int SCRIPT_CAMERA_ASPECT = 1;
    constexpr int SCRIPT_CAMERA_NEAR = 2;
    constexpr int SCRIPT_CAMERA_FAR = 3;
} // namespace

// Helpers local to this file.
namespace
{
    // Null when the entity is of another kind or the control is not bound.
    ICompoundControl* CompoundControlOf(CThornEntity* entity)
    {
        const CThornCompoundEntity* compound = dynamic_cast<CThornCompoundEntity*>(entity);
        return compound != nullptr ? compound->GetCompoundControl() : nullptr;
    }

    IIKControl* IkControlOf(CThornEntity* entity)
    {
        const CThornCompoundEntity* compound = dynamic_cast<CThornCompoundEntity*>(entity);
        return compound != nullptr ? compound->GetIkControl() : nullptr;
    }

    ISoundControl* SoundControlOf(CThornEntity* entity)
    {
        const CThornSoundEntity* sound = dynamic_cast<CThornSoundEntity*>(entity);
        return sound != nullptr ? sound->GetSoundControl() : nullptr;
    }

    IScriptControl* ScriptControlOf(CThornEntity* entity)
    {
        const CThornSceneEntity* sceneEntity = dynamic_cast<CThornSceneEntity*>(entity);
        return sceneEntity != nullptr ? sceneEntity->GetScriptControl() : nullptr;
    }

    IReverbControl* ReverbControlOf(CThornEntity* entity)
    {
        const CThornSceneEntity* sceneEntity = dynamic_cast<CThornSceneEntity*>(entity);
        return sceneEntity != nullptr ? sceneEntity->GetReverbControl() : nullptr;
    }

    IPSysControl* PsysControlOf(CThornEntity* entity)
    {
        const CThornPsysEntity* psys = dynamic_cast<CThornPsysEntity*>(entity);
        return psys != nullptr ? psys->GetPsysControl() : nullptr;
    }

    IMotionPath* MotionPathOf(CThornEntity* entity)
    {
        const CThornMotionPathEntity* path = dynamic_cast<CThornMotionPathEntity*>(entity);
        return path != nullptr ? path->GetMotionPath() : nullptr;
    }

    bool ControlStarted(Genresult hr)
    {
        return hr == GR_OK;
    }

    // The clock is an unsigned 32-bit number that wraps around.
    long long ElapsedSince(int startMs, int timeMs)
    {
        long long elapsed = (long long)timeMs - startMs;
        if (elapsed < 0)
        {
            elapsed += CLOCK_WRAP_MS;
        }
        return elapsed;
    }

    // The start values of a scene without a reverb control.
    const ThornReverb4 REVERB_CAPTURE_DEFAULTS = {0, 0.0f, 1.0f, 1.0f};

    // The names of the script keys and the fields do not match: near, far and aspect are exchanged.
    void InterpolateCameraProps(ThornCameraProps& result, const ThornCameraProps& target,
                                const ThornCameraProps& captured, float u, int mask)
    {
        if ((mask & THORN_CAM_BIT_FOVH) != 0)
            result.Fovh = (target.Fovh - captured.Fovh) * u + captured.Fovh;
        if ((mask & THORN_CAM_BIT_FAR) != 0)
            result.Aspect = (target.Aspect - captured.Aspect) * u + captured.Aspect;
        if ((mask & THORN_CAM_BIT_ASPECT) != 0)
            result.NearPlane = (target.NearPlane - captured.NearPlane) * u + captured.NearPlane;
        if ((mask & THORN_CAM_BIT_NEAR) != 0)
            result.FarPlane = (target.FarPlane - captured.FarPlane) * u + captured.FarPlane;
    }

    ISubtitleControl* SubtitleOf(CThornEntity* entity)
    {
        if (entity == nullptr)
            return nullptr;
        const int type = entity->GetType();
        if (type != THORN_ENTITY_DEFORMABLE &&
            type != THORN_ENTITY_CAMERA && type != THORN_ENTITY_MONITOR &&
            type != THORN_ENTITY_SOUND && type != THORN_ENTITY_SCENE)
            return nullptr;
        return entity->GetSubtitleControl();
    }
} // namespace

// Xform stays unchanged when the hardpoint does not exist, so the caller sets it before the call.
bool CThornEvent::ReadTargetHardpoint(const char* targetPart, int targetType,
                                      CThornEntity* secondary, Transform* xform) const
{
    if (targetPart == nullptr || targetType == THORN_TARGET_ROOT)
        return false;
    const int secondaryType = secondary->GetType();
    if (secondaryType != THORN_ENTITY_COMPOUND && secondaryType != THORN_ENTITY_DEFORMABLE)
        return false;
    ICompoundControl* compound = CompoundControlOf(secondary);
    if (compound == nullptr)
        return false;

    compound->GetHardpointXform(targetType, targetPart, xform);
    const ThornCsys* parent = m_ParentCsys;
    if (parent != nullptr)
        MulXformByInverseCsys(parent, xform);
    return true;
}

void CThornEvent::ApplyEndTime()
{
    const ThornEventDesc& own = *GetDesc();
    if ((own.Flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
        m_EndTimeMs = THORN_UNBOUNDED_END_MS;
    else
        m_EndTimeMs = (int)((unsigned int)own.DurationMs + (unsigned int)own.StartMs);
}

// The clock is unsigned. A negative end time means that the event has no end.
bool CThornEvent::IsRunningAt(int timeMs) const
{
    return m_EndTimeMs < 0 || (unsigned int)timeMs < (unsigned int)m_EndTimeMs;
}

bool CThornPropertyAnimEvent::Start(ThornScene& scene, int timeMs)
{
    m_WrapLast = 0.0f;
    Capture(scene);
    ApplyEndTime();
    return true;
}

// The result is rounded to float. The original keeps it in an x87 register for camera, spatial, audio
// and floor height events. At the 24-bit precision of the game both are equal. At a higher precision
// a camera value below 2048 can differ by up to 1.2e-4, with directed rounding by 2.4e-4.
float CThornPropertyAnimEvent::EvaluateProgress(int timeMs, bool noPeriodWrap)
{
    const ThornEventDesc& own = *GetDesc();
    const int duration = own.DurationMs;
    if (duration == 0)
    {
        return 1.0f;
    }
    IParamCurve* curve = own.ParamCurve;
    const long long elapsed = ElapsedSince(own.StartMs, timeMs);
    const int period = own.ParamCurvePeriod;
    if (!noPeriodWrap && curve != nullptr && period > 0)
    {
        return curve->WrapEvaluate((int)elapsed, period);
    }
    const float ratio = (float)(elapsed / (double)duration);
    if (curve != nullptr)
    {
        return curve->Evaluate(ratio);
    }
    return ratio;
}

bool CThornUserEvent::Start(ThornScene& scene, int timeMs)
{
    ApplyEndTime();
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr || primary->GetUserEventControl() == nullptr)
        return false;
    IUserEventControl* control = primary->GetUserEventControl();
    return ControlStarted(control->StartUserEvent(&m_Desc));
}

void CThornUserEvent::Stop(ThornScene& scene)
{
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr || primary->GetUserEventControl() == nullptr)
        return;
    primary->GetUserEventControl()->StopUserEvent(&m_Desc);
}

// The link stays after the event; the camera's pose and properties are also copied once.
// Retail: 0x06f44ec0
bool CThornSetCameraEvent::Start(ThornScene& scene, int timeMs)
{
    CThornCameraEntity* destEnt = dynamic_cast<CThornCameraEntity*>(scene.EntityAt(m_PrimaryIndex));
    CThornCameraEntity* sourceEnt = nullptr;
    if (m_SecondaryIndex >= 0)
        sourceEnt = dynamic_cast<CThornCameraEntity*>(scene.EntityAt(m_SecondaryIndex));
    if (destEnt == nullptr || sourceEnt == nullptr)
        return false;
    // A link from an entity to itself would never end the walks over the links.
    if (destEnt == sourceEnt)
        return false;

    if (sourceEnt->AddMonitorLink(destEnt))
    {
        destEnt->UnbindMonitorChildren();
        destEnt->AddMonitorLink(sourceEnt);
    }

    ThornCameraProps props;
    sourceEnt->CaptureCameraProps(props);
    destEnt->ApplyCameraProps(props);

    Vector position;
    Matrix orient;
    sourceEnt->GetLivePose(&position, &orient);
    destEnt->InnerSetPos(&position);
    destEnt->InnerSetOrient(&orient);
    return false;
}

bool CThornSoundEvent::Start(ThornScene& scene, int timeMs)
{
    ISoundControl* control = SoundControlOf(scene.EntityAt(m_PrimaryIndex));
    ApplyEndTime();
    if (control == nullptr)
        return false;
    return ControlStarted(control->StartSound(&m_Desc, timeMs));
}

void CThornSoundEvent::Stop(ThornScene& scene)
{
    ISoundControl* control = SoundControlOf(scene.EntityAt(m_PrimaryIndex));
    if (control != nullptr)
        control->StopSound(&m_Desc);
}

void CThornLightPropEvent::Capture(ThornScene& scene)
{
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_LIGHT)
    {
        CThornLightEntity* light = dynamic_cast<CThornLightEntity*>(primary);
        if (light != nullptr)
            light->CaptureLightProps(&m_Capture);
    }
    else if (primary != nullptr && primary->GetType() == THORN_ENTITY_SCENE)
    {
        CThornSceneEntity* sceneEntity = dynamic_cast<CThornSceneEntity*>(primary);
        if (sceneEntity != nullptr)
            sceneEntity->CaptureAmbientLight(&m_Capture);
    }
}

// A secondary light replaces the whole target, a secondary scene only the colour.
// Retail: 0x06f45890
void CThornLightPropEvent::Update(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return;

    ThornLightProps target = m_Desc.Target;
    if (m_SecondaryIndex != THORN_NO_ENTITY)
    {
        CThornEntity* const secondary = scene.EntityAt(m_SecondaryIndex);
        if (secondary != nullptr)
        {
            if (secondary->GetType() == THORN_ENTITY_LIGHT)
            {
                CThornLightEntity* light = dynamic_cast<CThornLightEntity*>(secondary);
                if (light != nullptr)
                    target = light->RefreshLightProps();
            }
            else if (secondary->GetType() == THORN_ENTITY_SCENE)
            {
                CThornSceneEntity* sceneEntity = dynamic_cast<CThornSceneEntity*>(secondary);
                if (sceneEntity != nullptr)
                {
                    sceneEntity->RefreshSceneAmbient();
                    std::copy_n(sceneEntity->GetLiveScene().Ambient, 3, target.Color);
                }
            }
        }
    }

    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr)
        return;

    const float u = EvaluateProgress(timeMs, false);

    CThornLightEntity* light = primary->GetType() == THORN_ENTITY_LIGHT
                                   ? dynamic_cast<CThornLightEntity*>(primary)
                                   : nullptr;
    CThornSceneEntity* sceneEntity = primary->GetType() == THORN_ENTITY_SCENE
                                         ? dynamic_cast<CThornSceneEntity*>(primary)
                                         : nullptr;
    ThornLightProps output = {};
    if (light != nullptr)
        output = light->GetLightEntityDescriptor();
    else if (sceneEntity != nullptr)
        std::copy_n(sceneEntity->GetLiveScene().Ambient, 3, output.Color);
    EvalLightProps(&output, &m_Capture, &target, m_Desc.Mask, u);
    if (light != nullptr)
        light->ApplyLightProps(&output);
    else if (sceneEntity != nullptr)
    {
        ThornSceneProps sceneProps = sceneEntity->GetLiveScene();
        std::copy_n(output.Color, 3, sceneProps.Ambient);
        sceneEntity->ApplySceneProps(&sceneProps, THORN_SCENE_ALL_PROPS);
    }
}

// Retail: 0x06f460f0
void CThornCameraPropEvent::Capture(ThornScene& scene)
{
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr || primary->GetType() != THORN_ENTITY_CAMERA)
        return;
    CThornCameraEntity* camera = dynamic_cast<CThornCameraEntity*>(primary);
    if (camera != nullptr)
        camera->CaptureCameraProps(m_Capture);
}

// A secondary camera is the target instead of the script's values.
// Retail: 0x06f461c0
void CThornCameraPropEvent::Update(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return;

    // The order of the script's values: fovh, aspect, near, far.
    ThornCameraProps target = {
        m_Desc.Target[SCRIPT_CAMERA_FOVH], m_Desc.Target[SCRIPT_CAMERA_ASPECT],
        m_Desc.Target[SCRIPT_CAMERA_NEAR], m_Desc.Target[SCRIPT_CAMERA_FAR]};
    if (m_SecondaryIndex != THORN_NO_ENTITY)
    {
        CThornEntity* secondary = scene.EntityAt(m_SecondaryIndex);
        if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_CAMERA)
        {
            CThornCameraEntity* camera = dynamic_cast<CThornCameraEntity*>(secondary);
            if (camera != nullptr)
                camera->CaptureCameraProps(target);
        }
    }
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr)
        return;

    const float progress = EvaluateProgress(timeMs, false);
    // The current properties are those of the last tick, not read from the control again.
    CThornCameraEntity* camera = dynamic_cast<CThornCameraEntity*>(primary);
    if (camera == nullptr)
        return;
    ThornCameraProps result = camera->GetCameraRuntimeProps();
    InterpolateCameraProps(result, target, m_Capture, progress, m_Desc.Mask);
    camera->ApplyCameraProps(result);
}

// Retail: 0x06f454f0
float CThornPathEvent::EvaluateControlBackedCurve(float scale, int timeMs)
{
    if (scale <= 0.0f && scale >= 0.0f)
        return 1.0f;
    const long long elapsed = ElapsedSince(m_Desc.StartMs, timeMs);
    const int duration = m_Desc.DurationMs;
    IParamCurve* curve = m_Desc.ParamCurve;
    if (curve == nullptr)
    {
        return (float)(elapsed / (double)duration * scale + m_Desc.StartPercent);
    }
    const int period = m_Desc.ParamCurvePeriod;
    if (period > 0)
    {
        return curve->WrapEvaluate((int)elapsed, period) * scale + m_Desc.StartPercent;
    }
    return curve->Evaluate((float)(elapsed / (double)duration)) * scale + m_Desc.StartPercent;
}

bool CThornPathEvent::Start(ThornScene& scene, int timeMs)
{
    m_Desc.PercentDelta = m_Desc.StopPercent - m_Desc.StartPercent;
    ApplyEndTime();
    return true;
}

// Retail: 0x06f451a0
void CThornPathEvent::Update(int timeMs, ThornScene& scene)
{
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    CThornEntity* const secondary = scene.EntityAt(m_SecondaryIndex);
    if (primary == nullptr || secondary == nullptr)
        return;
    IMotionPath* const path = MotionPathOf(secondary);
    if (path == nullptr)
        return;

    const float percent = EvaluateControlBackedCurve(m_Desc.PercentDelta, timeMs);
    Vector position = *primary->InnerGetPos();
    Matrix orientation = *primary->InnerGetOrient();

    Vector pathVector;
    if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0 &&
        path->GetPositionAt(percent, &pathVector) == GR_OK)
    {
        Transform pathXform;
        pathXform.rotation = *secondary->InnerGetOrient();
        pathXform.translation = *secondary->InnerGetPos();
        position = TransformPoint(pathXform, pathVector + m_Desc.Offset);
    }
    if ((m_Desc.Flags & THORN_FLAG_ORIENTATION) != 0)
    {
        if ((m_Desc.Flags & THORN_FLAG_LOOK_AT) != 0)
        {
            if (path->GetTangentAt(percent, &pathVector) == GR_OK)
            {
                Transform pathXform;
                TransformSetIdentity(pathXform);
                pathXform.rotation = *secondary->InnerGetOrient();
                pathVector = RotateVector(pathXform.rotation, pathVector);
                BuildAxisFrame(&orientation, &pathVector,
                               (unsigned)m_Desc.LookAtFrontAxis,
                               (unsigned)m_Desc.LookAtUpAxis, m_SceneFrontAxis, m_SceneUpAxis);
            }
        }
        else
        {
            Quaternion pathOrientation;
            if (path->GetOrientationAt(percent, &pathOrientation) == GR_OK)
            {
                Matrix const pathMatrix = QuaternionToMatrix(pathOrientation);
                const Matrix* secondaryMatrix = secondary->InnerGetOrient();
                orientation = MultiplyMatrices(*secondaryMatrix, pathMatrix);
            }
        }
    }
    primary->InnerSetOrient(&orientation);
    primary->InnerSetPos(&position);
}

// Retail: 0x06f46910
void CThornSpatialPropEvent::Capture(ThornScene& scene)
{
    m_AxisRotApplied = 0.0f;
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary != nullptr)
    {
        m_CapturePos = *primary->InnerGetPos();
        m_CaptureQuat = MatrixToQuaternion(*primary->InnerGetOrient());
    }
    if (m_SecondaryIndex == THORN_NO_ENTITY)
        return;
    CThornEntity* const secondary = scene.EntityAt(m_SecondaryIndex);
    if (secondary != nullptr)
        m_Desc.Position = *secondary->InnerGetPos();
}

// Each tick moves the primary by its share of the remaining way, so that other movements of the
// primary are kept. The axis rotation adds the change since the last tick.
// Retail: 0x06f46a40
void CThornSpatialPropEvent::Update(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return;
    const float u = EvaluateProgress(timeMs, false);
    const float scale = ThornMath::WrapShare(u, m_WrapLast);
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr)
        return;

    m_CapturePos = *primary->InnerGetPos();
    m_CaptureQuat = MatrixToQuaternion(*primary->InnerGetOrient());

    CThornEntity* const secondary =
        m_SecondaryIndex != THORN_NO_ENTITY ? scene.EntityAt(m_SecondaryIndex) : nullptr;
    if (secondary != nullptr)
    {
        m_Desc.Position = *secondary->InnerGetPos();
        m_Desc.Rotation = MatrixToQuaternion(*secondary->InnerGetOrient());
        Transform hardpoint;
        TransformSetIdentity(hardpoint);
        if (ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, secondary, &hardpoint))
        {
            m_Desc.Orient = hardpoint.rotation;
            m_Desc.Position = hardpoint.translation;
            m_Desc.Rotation = MatrixToQuaternion(m_Desc.Orient);
        }
    }

    if ((m_Desc.Mask & THORN_SPATIAL_BIT_POS) != 0)
    {
        const Vector pos = LerpSpatialPosition(m_CapturePos, m_Desc.Position, scale);
        primary->InnerSetPos(&pos);
    }

    // With both bits the axis rotation replaces the orientation.
    if ((m_Desc.Mask & THORN_SPATIAL_BIT_ORIENT) != 0)
    {
        const Matrix orient = QuaternionToMatrix(BlendQuaternions(m_CaptureQuat, m_Desc.Rotation, scale));
        primary->InnerSetOrient(&orient);
    }
    if ((m_Desc.Mask & THORN_SPATIAL_BIT_AXIS_ROT) != 0)
    {
        const float deltaDeg = AccumulateAxisDelta(u, m_Desc.AxisRotAngle, m_AxisRotApplied);
        const Matrix orient = ApplyAxisRotation(m_CaptureQuat, m_Desc.AxisRotAxis, deltaDeg);
        primary->InnerSetOrient(&orient);
    }
}

// Retail: 0x06f478f0
bool CThornAttachEvent::Start(ThornScene& scene, int timeMs)
{
    ApplyEndTime();
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    CThornEntity* const secondary = scene.EntityAt(m_SecondaryIndex);
    if (primary == nullptr || secondary == nullptr)
        return true;

    Transform child;
    child.translation = *secondary->InnerGetPos();
    child.rotation = *secondary->InnerGetOrient();
    ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, secondary, &child);

    Transform primaryXform;
    primaryXform.translation = *primary->InnerGetPos();
    primaryXform.rotation = *primary->InnerGetOrient();

    const Transform inverseChild = InvertTransform(child);
    m_AttachXform = MultiplyTransforms(inverseChild, primaryXform);
    return true;
}

// PARENT_CHILD keeps the pose relative to the secondary at Start. Otherwise the flags select the
// parts of the secondary's pose that the primary follows.
// Retail: 0x06f47c30
void CThornAttachEvent::Update(int timeMs, ThornScene& scene)
{
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    CThornEntity* const secondary = scene.EntityAt(m_SecondaryIndex);
    if (primary == nullptr || secondary == nullptr)
        return;

    Transform child;
    child.translation = *secondary->InnerGetPos();
    child.rotation = *secondary->InnerGetOrient();
    ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, secondary, &child);
    if ((m_Desc.Flags & THORN_FLAG_PARENT_CHILD) != 0)
    {
        const Transform result = MultiplyTransforms(child, m_AttachXform);
        if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0)
            primary->InnerSetPos(&result.translation);
        if ((m_Desc.Flags & THORN_FLAG_ORIENTATION) != 0)
            primary->InnerSetOrient(&result.rotation);
        return;
    }

    if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0)
    {
        Vector offset = m_Desc.Offset;
        if ((m_Desc.Flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
            offset = RotateVector(child.rotation, offset);
        const Vector position = child.translation + offset;
        primary->InnerSetPos(&position);
    }
    if ((m_Desc.Flags & THORN_FLAG_ORIENTATION) != 0)
    {
        if ((m_Desc.Flags & THORN_FLAG_ORIENT_RELATIVE) != 0)
        {
            const Transform result = MultiplyTransforms(child, m_AttachXform);
            primary->InnerSetOrient(&result.rotation);
        }
        else
            primary->InnerSetOrient(&child.rotation);
    }
    else if ((m_Desc.Flags & THORN_FLAG_LOOK_AT) != 0)
    {
        Vector offset = m_Desc.Offset;
        if ((m_Desc.Flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
            offset = RotateVector(child.rotation, offset);
        const Vector target = child.translation + offset;
        Vector direction;
        if (BuildAttachLookDirection(&direction, target, *primary->InnerGetPos()))
        {
            Matrix orientation;
            BuildAxisFrame(&orientation, &direction, (unsigned)m_Desc.FrontAxis,
                           (unsigned)m_Desc.UpAxis, m_SceneFrontAxis, m_SceneUpAxis);
            primary->InnerSetOrient(&orientation);
        }
    }
}

bool CThornConnectEvent::Start(ThornScene& scene, int timeMs)
{
    ICompoundControl* control = CompoundControlOf(scene.EntityAt(m_PrimaryIndex));
    ApplyEndTime();
    if (control == nullptr)
        return false;
    return ControlStarted(control->ConnectHardpoints(&m_Desc));
}

void CThornConnectEvent::Stop(ThornScene& scene)
{
    ICompoundControl* control = CompoundControlOf(scene.EntityAt(m_PrimaryIndex));
    if (control != nullptr)
        control->DisconnectHardpoints(&m_Desc);
}

bool CThornMotionEvent::Start(ThornScene& scene, int timeMs)
{
    ICompoundControl* control = CompoundControlOf(scene.EntityAt(m_PrimaryIndex));
    ApplyEndTime();
    if (control == nullptr)
        return false;
    return ControlStarted(control->StartMotion(&m_Desc));
}

void CThornMotionEvent::Stop(ThornScene& scene)
{
    ICompoundControl* control = CompoundControlOf(scene.EntityAt(m_PrimaryIndex));
    if (control != nullptr)
        control->StopMotion(&m_Desc);
}

void CThornIKEvent::BuildIkPose(CThornCompoundEntity* primary, CThornEntity* secondary,
                                Vector* pos, Matrix* orient)
{
    if (primary->GetCompoundControl() != nullptr)
    {
        primary->GetCompoundControl()->GetHardpointXform(THORN_TARGET_PART, m_Desc.EndEffector,
                                                         &m_EffectorXform);
        const ThornCsys* parent = m_ParentCsys;
        if (parent != nullptr)
            MulXformByInverseCsys(parent, &m_EffectorXform);
    }

    MatrixSetIdentity(*orient);
    *pos = *secondary->InnerGetPos();

    Transform hardpoint;
    hardpoint.rotation = *orient;
    hardpoint.translation = *pos;
    if (ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, secondary, &hardpoint) &&
        m_ParentCsys != nullptr)
    {
        *orient = hardpoint.rotation;
        *pos = hardpoint.translation;
    }

    Vector stablePosition = *pos;
    Vector direction;
    direction.x = pos->x - m_EffectorXform.translation.x;
    direction.y = pos->y - m_EffectorXform.translation.y;
    direction.z = pos->z - m_EffectorXform.translation.z;
    BuildAxisFrame(orient, &direction, (unsigned)m_Desc.LookAtFrontAxis,
                   (unsigned)m_Desc.LookAtUpAxis, m_SceneFrontAxis, m_SceneUpAxis);
    const ThornCsys* parent = m_ParentCsys;
    if (parent == nullptr)
        return;

    *pos = TransformPoint(*parent, stablePosition);
    *orient = MultiplyMatrices(parent->rotation, *orient);
}

bool CThornIKEvent::Start(ThornScene& scene, int timeMs)
{
    ApplyEndTime();
    CThornCompoundEntity* primary = dynamic_cast<CThornCompoundEntity*>(scene.EntityAt(m_PrimaryIndex));
    if (primary == nullptr)
        return false;
    CThornEntity* const secondary = scene.EntityAt(m_SecondaryIndex);
    if (secondary == nullptr || primary->GetIkControl() == nullptr ||
        m_Desc.EndEffector == nullptr)
        return false;
    Vector pos;
    Matrix orient;
    BuildIkPose(primary, secondary, &pos, &orient);
    return ControlStarted(primary->GetIkControl()->StartIk(&m_Desc, &pos, &orient));
}

void CThornIKEvent::Stop(ThornScene& scene)
{
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr || scene.EntityAt(m_SecondaryIndex) == nullptr)
        return;
    IIKControl* control = IkControlOf(primary);
    if (control != nullptr)
        control->StopIk(&m_Desc);
}

void CThornIKEvent::Update(int timeMs, ThornScene& scene)
{
    CThornCompoundEntity* primary = dynamic_cast<CThornCompoundEntity*>(scene.EntityAt(m_PrimaryIndex));
    if (primary == nullptr)
        return;
    CThornEntity* const secondary = scene.EntityAt(m_SecondaryIndex);
    if (secondary != nullptr && primary->GetIkControl() != nullptr)
    {
        Vector pos;
        Matrix orient;
        BuildIkPose(primary, secondary, &pos, &orient);
        primary->GetIkControl()->UpdateIk(&m_Desc, &pos, &orient);
    }
}

bool CThornSubSceneEvent::Start(ThornScene& scene, int timeMs)
{
    ApplyEndTime();
    IScriptControl* control = ScriptControlOf(scene.EntityAt(m_PrimaryIndex));
    if (control == nullptr)
        return false;
    const int startValue = (int)(unsigned int)(__int64)m_Desc.StartTime;
    return ControlStarted(control->Start(startValue));
}

void CThornSubSceneEvent::Stop(ThornScene& scene)
{
    IScriptControl* control = ScriptControlOf(scene.EntityAt(m_PrimaryIndex));
    if (control != nullptr)
        control->Stop();
}

// Does not call ApplyEndTime: with THORN_FLAG_USE_SCRIPT_DURATION the event ends at its own start
// time instead of running without an end.
bool CThornPsysEvent::Start(ThornScene& scene, int timeMs)
{
    IPSysControl* control = PsysControlOf(scene.EntityAt(m_PrimaryIndex));
    if (control == nullptr)
        return false;
    return ControlStarted(control->Start());
}

void CThornPsysEvent::Stop(ThornScene& scene)
{
    IPSysControl* control = PsysControlOf(scene.EntityAt(m_PrimaryIndex));
    if (control != nullptr)
        control->StopEffect();
}

// Retail: 0x06f489a0
void CThornPsysPropEvent::Capture(ThornScene& scene)
{
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr || primary->GetType() != THORN_ENTITY_PSYS)
        return;
    CThornPsysEntity* psys = dynamic_cast<CThornPsysEntity*>(primary);
    if (psys == nullptr)
        return;
    psys->CapturePsysSparam();
    m_SparamCapture = psys->GetPsysRuntimeSparam();
}

// Retail: 0x06f48a40
void CThornPsysPropEvent::Update(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return;

    float target = m_Desc.Sparam;
    if (m_SecondaryIndex != THORN_NO_ENTITY)
    {
        CThornEntity* secondary = scene.EntityAt(m_SecondaryIndex);
        if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_PSYS)
        {
            const CThornPsysEntity* psys = dynamic_cast<CThornPsysEntity*>(secondary);
            if (psys != nullptr)
                target = psys->GetPsysRuntimeSparam();
        }
    }
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr)
        return;

    const float scale = EvaluateProgress(timeMs, false);
    CThornPsysEntity* effect = primary->GetType() == THORN_ENTITY_PSYS
                                   ? dynamic_cast<CThornPsysEntity*>(primary)
                                   : nullptr;
    if (effect != nullptr)
    {
        float result = effect->GetPsysRuntimeSparam();
        if ((m_Desc.Mask & THORN_PSYS_BIT_SPARAM) != 0)
            result = (target - m_SparamCapture) * scale + m_SparamCapture;
        effect->ApplyPsysSparam(&result);
    }
}

// Retail: 0x06f47320
void CThornAudioPropEvent::Capture(ThornScene& scene)
{
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr || primary->GetType() != THORN_ENTITY_SOUND)
        return;
    CThornSoundEntity* sound = dynamic_cast<CThornSoundEntity*>(primary);
    if (sound != nullptr)
        sound->CaptureAudioProps(&m_Capture);
}

// The target is the last known state of a secondary sound. Fields outside the mask keep the current
// values of the primary.
// Retail: 0x06f473a0
void CThornAudioPropEvent::Update(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return;

    ThornAudio8 to = m_Desc.Target;
    if (m_SecondaryIndex != THORN_NO_ENTITY)
    {
        CThornEntity* secondary = scene.EntityAt(m_SecondaryIndex);
        if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_SOUND)
        {
            const CThornSoundEntity* sound = dynamic_cast<CThornSoundEntity*>(secondary);
            if (sound != nullptr)
                to = sound->GetAudio();
        }
    }
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr)
        return;

    const float u = EvaluateProgress(timeMs, false);
    CThornSoundEntity* primarySound = dynamic_cast<CThornSoundEntity*>(primary);
    const int mask = m_Desc.Mask;
    ThornAudio8 out = primarySound != nullptr ? primarySound->GetAudio() : ThornAudio8{};
    if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
        out.Attenuation = ThornMath::LerpFloat(m_Capture.Attenuation, to.Attenuation, u);
    if ((mask & THORN_AUDIO_BIT_PAN) != 0)
        out.Pan = ThornMath::LerpFloat(m_Capture.Pan, to.Pan, u);
    if ((mask & THORN_AUDIO_BIT_DMIN) != 0)
        out.Dmin = ThornMath::LerpFloat(m_Capture.Dmin, to.Dmin, u);
    if ((mask & THORN_AUDIO_BIT_DMAX) != 0)
        out.Dmax = ThornMath::LerpFloat(m_Capture.Dmax, to.Dmax, u);
    if ((mask & THORN_AUDIO_BIT_AIN) != 0)
        out.Ain = ThornMath::LerpInteger(m_Capture.Ain, to.Ain, u);
    if ((mask & THORN_AUDIO_BIT_AOUT) != 0)
        out.Aout = ThornMath::LerpInteger(m_Capture.Aout, to.Aout, u);
    if ((mask & THORN_AUDIO_BIT_ATOUT) != 0)
        out.Atout = ThornMath::LerpFloat(m_Capture.Atout, to.Atout, u);
    if ((mask & THORN_AUDIO_BIT_RMIX) != 0)
        out.Rmix = ThornMath::LerpFloat(m_Capture.Rmix, to.Rmix, u);
    if (primarySound != nullptr)
        primarySound->ApplyAudioProps(&out);
}

// Retail: 0x06f48d40
void CThornFogPropEvent::Capture(ThornScene& scene)
{
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr || primary->GetType() != THORN_ENTITY_SCENE)
        return;
    CThornSceneEntity* sceneEntity = dynamic_cast<CThornSceneEntity*>(primary);
    if (sceneEntity == nullptr)
        return;
    sceneEntity->CaptureSceneFog();
    m_Capture = sceneEntity->GetLiveScene().Fog;
}

// Colour and range change gradually; the other fields change at the end.
// Retail: 0x06f48de0
void CThornFogPropEvent::Update(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return;

    const ThornFog8 target = m_Desc.Target;
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr)
        return;

    const float u = EvaluateProgress(timeMs, false);
    CThornSceneEntity* sceneEntity = primary->GetType() == THORN_ENTITY_SCENE
                                         ? dynamic_cast<CThornSceneEntity*>(primary)
                                         : nullptr;
    if (sceneEntity == nullptr)
        return;

    ThornSceneProps out = sceneEntity->GetLiveScene();
    ThornFog8& fog = out.Fog;
    const unsigned int mask = m_Desc.Mask;
    if (u >= 1.0f)
    {
        if ((mask & THORN_FOG_BIT_ON) != 0) fog.On = target.On;
        if ((mask & THORN_FOG_BIT_TABLE) != 0) fog.Table = target.Table;
        if ((mask & THORN_FOG_BIT_MODE) != 0) fog.Mode = target.Mode;
    }
    if ((mask & THORN_FOG_BIT_START) != 0)
        fog.Start = ThornMath::LerpFloat(m_Capture.Start, target.Start, u);
    if ((mask & THORN_FOG_BIT_END) != 0)
        fog.End = ThornMath::LerpFloat(m_Capture.End, target.End, u);
    if ((mask & THORN_FOG_BIT_DENSITY) != 0)
        fog.Density = ThornMath::LerpFloat(m_Capture.Density, target.Density, u);
    if ((mask & THORN_FOG_BIT_COLOR) != 0)
    {
        fog.Color[0] = ThornMath::LerpInteger(m_Capture.Color[0], target.Color[0], u);
        fog.Color[1] = ThornMath::LerpInteger(m_Capture.Color[1], target.Color[1], u);
        fog.Color[2] = ThornMath::LerpInteger(m_Capture.Color[2], target.Color[2], u);
    }
    sceneEntity->ApplySceneProps(&out, 0);
    sceneEntity->ApplySceneFog((unsigned char)m_Desc.Mask);
}

// Retail: 0x06f491e0
void CThornReverbPropEvent::Capture(ThornScene& scene)
{
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr || primary->GetType() != THORN_ENTITY_SCENE)
        return;
    IReverbControl* control = ReverbControlOf(primary);
    if (control != nullptr)
        control->GetReverb(&m_Capture.Environment, &m_Capture.Volume, &m_Capture.Decay,
                           &m_Capture.Damping);
    else
        m_Capture = REVERB_CAPTURE_DEFAULTS;
}

// Fields outside the mask keep the values from the start. The period of the curve is ignored.
void CThornReverbPropEvent::Update(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return;

    const ThornReverb4 target = m_Desc.Target;
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr)
        return;

    const float u = EvaluateProgress(timeMs, true);
    ThornReverb4 output = m_Capture;
    if (primary->GetType() != THORN_ENTITY_SCENE)
        return;
    IReverbControl* control = ReverbControlOf(primary);
    if (control == nullptr)
        return;

    // The environment changes at the end.
    if (u >= 1.0f && (m_Desc.Mask & THORN_REVERB_BIT_ENVIRONMENT) != 0)
        output.Environment = target.Environment;
    const int mask = m_Desc.Mask;
    if ((mask & THORN_REVERB_BIT_VOLUME) != 0)
        output.Volume = ThornMath::LerpFloat(m_Capture.Volume, target.Volume, u);
    if ((mask & THORN_REVERB_BIT_DECAY) != 0)
        output.Decay = ThornMath::LerpFloat(m_Capture.Decay, target.Decay, u);
    if ((mask & THORN_REVERB_BIT_DAMPING) != 0)
        output.Damping = ThornMath::LerpFloat(m_Capture.Damping, target.Damping, u);
    control->SetReverb(output.Environment, output.Volume, output.Decay, output.Damping);
}

// Retail: 0x06f497b0
void CThornFloorHeightEvent::Capture(ThornScene& scene)
{
    CThornEntity* const primary = scene.EntityAt(m_PrimaryIndex);
    CThornCompoundEntity* compound = primary != nullptr && primary->GetType() == THORN_ENTITY_DEFORMABLE
                                         ? dynamic_cast<CThornCompoundEntity*>(primary)
                                         : nullptr;
    if (compound != nullptr)
    {
        ICompoundControl* control = compound->GetCompoundControl();
        if (control != nullptr)
            control->GetFloorHeight(&m_FloorCapture);
        else
        {
            m_FloorCapture = compound->GetSnap().FloorHeight;
            compound->SetFloorHeight(m_FloorCapture);
        }
    }
    if (m_SecondaryIndex == THORN_NO_ENTITY)
        return;
    CThornEntity* secondary = scene.EntityAt(m_SecondaryIndex);
    if (secondary != nullptr)
        m_Desc.FloorHeight = secondary->InnerGetPos()->y;
}

// The target height is the y of a secondary entity, if there is one.
void CThornFloorHeightEvent::Update(int timeMs, ThornScene& scene)
{
    const float scale = ThornMath::WrapShare(EvaluateProgress(timeMs, false), m_WrapLast);
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr)
        return;

    // Only a compound entity has a floor height.
    CThornCompoundEntity* compound = dynamic_cast<CThornCompoundEntity*>(primary);
    ICompoundControl* captureControl = CompoundControlOf(primary);
    if (captureControl != nullptr)
        captureControl->GetFloorHeight(&m_FloorCapture);
    else if (compound != nullptr)
        m_FloorCapture = compound->GetFloorHeight();
    if (m_SecondaryIndex != THORN_NO_ENTITY)
    {
        CThornEntity* const secondary = scene.EntityAt(m_SecondaryIndex);
        if (secondary != nullptr)
        {
            m_Desc.FloorHeight = secondary->InnerGetPos()->y;
            Transform hardpoint;
            TransformSetIdentity(hardpoint);
            if (ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, secondary, &hardpoint))
                m_Desc.FloorHeight = hardpoint.translation.y;
        }
    }
    ICompoundControl* outputControl = CompoundControlOf(primary);
    if (outputControl != nullptr)
    {
        const float height = (m_Desc.FloorHeight - m_FloorCapture) * scale + m_FloorCapture;
        outputControl->SetFloorHeight(height);
        compound->SetFloorHeight(height);
    }
}

void CThornSubtitleEvent::DispatchSubtitleControl(ThornScene& scene, bool show)
{
    ISubtitleControl* control = SubtitleOf(scene.EntityAt(m_PrimaryIndex));
    if (control == nullptr)
        return;

    if (show)
        control->ShowSubtitle((int)m_Desc.Strid);
    else
        control->HideSubtitle((int)m_Desc.Strid);
}

bool CThornSubtitleEvent::Start(ThornScene& scene, int timeMs)
{
    DispatchSubtitleControl(scene, true);
    ApplyEndTime();
    return true;
}

void CThornSubtitleEvent::Stop(ThornScene& scene)
{
    DispatchSubtitleControl(scene, false);
}
