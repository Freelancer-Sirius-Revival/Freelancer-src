// The Thorn events, playback: Start, Stop and StillRunning of each event class, the progress of
// the property animations, and the end-time tests.
//
// The event classes are declared in ThornEvent.h; their descriptor side is in ThornEvent.cpp. The
// interpolation, axis, light and quaternion helpers are in ThornEventMath.cpp, and the
// animation, csys and light helpers the event code shares with the entity and scene code are
// declared in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ThornSceneInternal.h"
#include "Decomp/BitCast.h"

#include <algorithm>
#include <cstring>

// Helpers local to this file.
namespace
{
    // The control of an entity of the kind that has it; null for an entity of another kind,
    // a null entity, or no bound control.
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

    bool IsStillRunning(int timeMs, int endTimeMs)
    {
        // Unsigned compare, then a negative end time means unbounded. A signed
        // compare differs for a negative clock or a high-bit end value.
        const unsigned int timeBits = (unsigned int)timeMs;
        const unsigned int endBits = (unsigned int)endTimeMs;
        if (timeBits < endBits)
            return true;
        if (endTimeMs < 0)
            return true;
        return false;
    }

    // Stores T as float but subtracts from the extended value;
    // later compares reload the stored float.
    void SpatialWrapScale(float* last, const ThornExtendedProgress* progress, float* roundedProgress, float* resultScale)
    {
        static const float zero = 0.0f;
        static const float one = 1.0f;
        static const double oneDouble = 1.0;
        float t;
        float delta;
        float scale;
        __asm
        {
            mov ecx, last
            mov edx, progress
            fld tbyte ptr [edx]
            fst t
            fsub dword ptr [ecx]
            fst delta
            fcomp zero
            fnstsw ax
            test ah, 44h
            // Equal: AH&44h=40h, odd parity -> JNP. Unordered=44h
            // has even parity and continues to the T comparison.
            jnp SpatialScaleZero
            fld t
            fcomp oneDouble
            fnstsw ax
            test ah, 05h
            // Greater/equal=00h and unordered=05h have even parity.
            // Less=01h has odd parity and enters the remainder branch.
            jp SpatialScaleOne
            fld one
            fsub dword ptr [ecx]
            fcom zero
            fnstsw ax
            test ah, 44h
            // Equal=40h (odd) falls through; nonzero/unordered (even)
            // keeps the unrounded remainder on ST1 for FDIV.
            jp SpatialScaleDivide
            mov edx, t
            fstp st(0)
            mov scale, 3f800000h
            mov dword ptr [ecx], edx
            jmp SpatialScaleDone
        SpatialScaleDivide:
            fld delta
            mov edx, t
            fdiv st(0), st(1)
            mov dword ptr [ecx], edx
            fstp scale
            fstp st(0)
            jmp SpatialScaleDone
        SpatialScaleOne:
            mov scale, 3f800000h
            jmp SpatialScaleDone
        SpatialScaleZero:
            mov scale, 0
        SpatialScaleDone:
        }
        // The T first stored to float feeds the later axis pass.
        *roundedProgress = t;
        *resultScale = scale;
    }

    void InterpolateFloorHeight(const float* capture, const float* target, const float* scaleSource, float* heightOutput)
    {
        const float height = (*target - *capture) * *scaleSource + *capture;
        *heightOutput = height;
    }

    // Write the final float directly; returning it would add a reload/store.
    void StoreAnimTValue(const ThornExtendedProgress* progress, float* output)
    {
        __asm
        {
            mov ecx, progress
            fld tbyte ptr [ecx]
            mov ecx, output
            fstp dword ptr [ecx]
        }
    }

    float StoreAnimT(const ThornExtendedProgress* progress)
    {
        float value;
        StoreAnimTValue(progress, &value);
        return value;
    }

    // The reverb capture of a SCENE without a reverb control: environment 0, volume 0,
    // decay 1, damping 1.
    const ThornReverb4 REVERB_CAPTURE_DEFAULTS = {0, 0.0f, 1.0f, 1.0f};

    // The progress is rounded to float first (docs/deviations.md, "Thorn camera property
    // animation: fields interpolated with the progress rounded to float"). The mask indexes
    // script slots (fovh, aspect, near, far).
    // Use those same indices for the runtime arrays (fovh, near, far, aspect).
    void InterpolateCameraProps(float* resultValues, const float* targetValues,
                                const float* capturedValues,
                                const ThornExtendedProgress* progress, int mask)
    {
        const float u = StoreAnimT(progress);
        if ((mask & THORN_CAM_BIT_FOVH) != 0)
            resultValues[0] = (targetValues[0] - capturedValues[0]) * u + capturedValues[0];
        if ((mask & THORN_CAM_BIT_FAR) != 0)
            resultValues[3] = (targetValues[3] - capturedValues[3]) * u + capturedValues[3];
        if ((mask & THORN_CAM_BIT_ASPECT) != 0)
            resultValues[1] = (targetValues[1] - capturedValues[1]) * u + capturedValues[1];
        if ((mask & THORN_CAM_BIT_NEAR) != 0)
            resultValues[2] = (targetValues[2] - capturedValues[2]) * u + capturedValues[2];
    }

    ISubtitleControl* SubtitleOf(CThornEntity* entity)
    {
        if (entity == nullptr)
            return nullptr;
        // The subtitle facet is picked by entity type; other types get none even if a stale
        // pointer exists.
        const int type = entity->GetType();
        if (type != THORN_ENTITY_DEFORMABLE &&
            type != THORN_ENTITY_CAMERA && type != THORN_ENTITY_MONITOR &&
            type != THORN_ENTITY_SOUND && type != THORN_ENTITY_SCENE)
            return nullptr;
        return entity->GetSubtitleControl();
    }
} // namespace

// Only a compound or deformable secondary has hardpoints. GetHardpointXform's result is not
// tested, so each caller fills xform first. The parent csys is read once, after the hardpoint.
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
        m_EndTimeMs = -1;
    else
        m_EndTimeMs = (int)((unsigned int)own.DurationMs + (unsigned int)own.StartMs);
}

bool CThornEvent::StillRunning(int timeMs, ThornScene& scene)
{
    // No lookup and no curve call.
    return IsStillRunning(timeMs, m_EndTimeMs);
}

bool CThornPropertyAnimEvent::Start(ThornScene& scene, int timeMs)
{
    m_WrapLast = 0.0f;
    Capture(scene);
    // Flags, duration and start are read after the capture callbacks.
    ApplyEndTime();
    return true;
}

void CThornPropertyAnimEvent::EvaluateProgressExtended(int timeMs, ThornExtendedProgress* result,
                                                       bool noPeriodWrap)
{
    const ThornEventDesc& own = *GetDesc();
    const int duration = own.DurationMs;
    if (duration == 0)
    {
        const float one = 1.0f;
        __asm
        {
            fld one
            mov edx, result
            fstp tbyte ptr [edx]
        }
        return;
    }
    IParamCurve* curve = own.ParamCurve;
    const unsigned int elapsedBits = (unsigned int)timeMs - (unsigned int)own.StartMs;
    const long long extendedElapsed = elapsedBits;
    if (!noPeriodWrap && curve != nullptr)
    {
        const int period = own.ParamCurvePeriod;
        if (period > 0)
        {
            // Keeps the wrap-evaluate result in 80 bits.
            curve->WrapEvaluateToExtended((int)elapsedBits, period, result);
            return;
        }
    }
    if (!noPeriodWrap && curve == nullptr)
    {
        __asm
        {
            fild qword ptr extendedElapsed
            fidiv duration
            mov edx, result
            fstp tbyte ptr [edx]
        }
        return;
    }
    // The Evaluate branches take a float argument; noPeriodWrap also rounds
    // to float on the unbound path.
    float ratio;
    __asm
    {
        fild qword ptr extendedElapsed
        fidiv duration
        fstp ratio
    }
    if (curve != nullptr)
    {
        // Store the curve evaluation at full 80-bit precision.
        curve->EvaluateToExtended(&ratio, result);
    }
    else
    {
        __asm
        {
            fld ratio
            mov edx, result
            fstp tbyte ptr [edx]
        }
    }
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

// Link the monitor and copy the camera state once. The links stay active after Start.
// Retail: 0x06f44ec0
bool CThornSetCameraEvent::Start(ThornScene& scene, int timeMs)
{
    CThornCameraEntity* destEnt = dynamic_cast<CThornCameraEntity*>(scene.EntityAt(m_PrimaryIndex));
    CThornCameraEntity* sourceEnt = nullptr;
    if (m_SecondaryIndex >= 0)
        sourceEnt = dynamic_cast<CThornCameraEntity*>(scene.EntityAt(m_SecondaryIndex));
    // A failed entity lookup, or an entity that is no camera or monitor, does nothing.
    if (destEnt == nullptr || sourceEnt == nullptr)
        return false;
    // An event that names one entity as both camera and monitor (modded or damaged .thn)
    // does nothing: a link from an entity to itself breaks the link walks.
    if (destEnt == sourceEnt)
        return false;

    if (sourceEnt->AddMonitorLink(destEnt))
    {
        destEnt->UnbindMonitorChildren();
        destEnt->AddMonitorLink(sourceEnt);
    }

    float props[4];
    sourceEnt->CaptureCameraProps(props);
    destEnt->ApplyCameraProps(props);

    // Calls the source's live pose getters, not a cached descriptor copy.
    Vector position;
    Matrix orient;
    sourceEnt->GetLivePose(&position, &orient);
    destEnt->InnerSetPos(&position);
    destEnt->InnerSetOrient(&orient);
    return false;
}

bool CThornSetCameraEvent::StillRunning(int timeMs, ThornScene& scene)
{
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

// A light GETs into its light descriptor, copied into m_Capture; a scene supplies only its
// ambient colour.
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

// A secondary light supplies a full target. A scene supplies just its ambient colour.
// Retail: 0x06f45890
bool CThornLightPropEvent::StillRunning(int timeMs, ThornScene& scene)
{
    // A zero mask skips all lookups and the curve.
    if (m_Desc.Mask == 0)
        return IsStillRunning(timeMs, m_EndTimeMs);

    ThornLightProps target;
    target = m_Desc.Target;
    if (m_SecondaryIndex != -1)
    {
        CThornEntity** secondaryEntry = scene.FindEntityEntry(m_SecondaryIndex);
        if (secondaryEntry != nullptr)
        {
            if ((*secondaryEntry)->GetType() == THORN_ENTITY_LIGHT)
            {
                CThornLightEntity* light = dynamic_cast<CThornLightEntity*>(*secondaryEntry);
                if (light != nullptr)
                    target = light->RefreshLightProps();
            }
            else if ((*secondaryEntry)->GetType() == THORN_ENTITY_SCENE)
            {
                CThornSceneEntity* secondary = dynamic_cast<CThornSceneEntity*>(*secondaryEntry);
                if (secondary != nullptr)
                {
                    secondary->RefreshSceneAmbient();
                    std::copy_n(secondary->GetLiveScene().Ambient, 3, target.Color);
                }
            }
        }
    }

    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr)
    {
        ThornExtendedProgress progress;
        EvaluateProgressExtended(timeMs, &progress, false);
        float u;
        StoreAnimTValue(&progress, &u);

        CThornLightEntity* light = (*primaryEntry)->GetType() == THORN_ENTITY_LIGHT
                                       ? dynamic_cast<CThornLightEntity*>(*primaryEntry)
                                       : nullptr;
        CThornSceneEntity* sceneEntity = (*primaryEntry)->GetType() == THORN_ENTITY_SCENE
                                             ? dynamic_cast<CThornSceneEntity*>(*primaryEntry)
                                             : nullptr;
        ThornLightProps output = {};
        if (light != nullptr)
            output = light->GetLightEntityDescriptor();
        else if (sceneEntity != nullptr)
        {
            // Only the three colour words reach the scene sink; the rest is zeroed.
            std::copy_n(sceneEntity->GetLiveScene().Ambient, 3, output.Color);
        }
        EvalLightProps(&output, &m_Capture, &target, &m_Desc.Mask, &u);
        if (light != nullptr)
            light->ApplyLightProps(&output);
        else if (sceneEntity != nullptr)
        {
            ThornSceneProps sceneProps = sceneEntity->GetLiveScene();
            std::copy_n(output.Color, 3, sceneProps.Ambient);
            sceneEntity->ApplySceneProps(&sceneProps, 0xff);
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Only a THORN_ENTITY_CAMERA primary is captured; otherwise the previous capture stays.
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

// A secondary camera replaces the script targets with a fresh capture each tick.
// Retail: 0x06f461c0
bool CThornCameraPropEvent::StillRunning(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return IsStillRunning(timeMs, m_EndTimeMs);

    float targetValues[4];
    for (int index = 0; index < 4; ++index)
        targetValues[index] = m_Desc.Target[index];
    // Only -1 skips; any other signed ID goes through the lookup.
    if (m_SecondaryIndex != -1)
    {
        CThornEntity* secondary = scene.EntityAt(m_SecondaryIndex);
        if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_CAMERA)
        {
            CThornCameraEntity* camera = dynamic_cast<CThornCameraEntity*>(secondary);
            if (camera != nullptr)
                camera->CaptureCameraProps(targetValues);
        }
    }
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    // The entry found before the curve callback is reread after it (no fresh lookup); the
    // primary's runtime cache is used, no GET. A primary that is no camera or monitor is left
    // alone.
    CThornCameraEntity* primary = dynamic_cast<CThornCameraEntity*>(*primaryEntry);
    if (primary == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    float resultValues[4];
    for (int index = 0; index < 4; ++index)
        resultValues[index] = primary->GetCameraRuntimeProps()[index];
    InterpolateCameraProps(resultValues, targetValues, m_Capture, &progress, m_Desc.Mask);
    primary->ApplyCameraProps(resultValues);
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Retail: 0x06f454f0
float CThornPathEvent::EvaluateControlBackedCurve(float scale, int timeMs)
{
    // Only an ordered zero scale gives 1; the relational compares signal on NaN.
    if (scale <= 0.0f && scale >= 0.0f)
        return 1.0f;
    const unsigned int elapsedBits = (unsigned int)timeMs - (unsigned int)m_Desc.StartMs;
    // Volatile keeps the 64-bit integer load: converting a known 32-bit unsigned value adds 2^32
    // with an FADD, which rounds under a 24-bit precision control.
    const volatile long long extendedElapsed = elapsedBits;
    const int duration = m_Desc.DurationMs;
    IParamCurve* curve = m_Desc.ParamCurve;
    const float ratio = (float)(extendedElapsed / (double)duration);
    if (curve == nullptr)
        return extendedElapsed / (double)duration * scale + m_Desc.StartPercent;

    const int period = m_Desc.ParamCurvePeriod;
    // StartPercent is read only after the callback.
    if (period > 0)
        return curve->WrapEvaluate((int)elapsedBits, period) * scale + m_Desc.StartPercent;
    return curve->Evaluate(ratio) * scale + m_Desc.StartPercent;
}

bool CThornPathEvent::Start(ThornScene& scene, int timeMs)
{
    // Only the percent delta and end time; the parent Csys is not touched.
    m_Desc.PercentDelta = m_Desc.StopPercent - m_Desc.StartPercent;
    ApplyEndTime();
    return true;
}

// The secondary is captured before the progress call; the
// primary is reread from its entry after each callback.
// Retail: 0x06f451a0
bool CThornPathEvent::StillRunning(int timeMs, ThornScene& scene)
{
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    CThornEntity** secondaryEntry = scene.FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    CThornEntity* secondary = *secondaryEntry;
    if (MotionPathOf(secondary) == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    // PATH's progress is EvaluateControlBackedCurve; its extended result is stored once.
    const float percent = EvaluateControlBackedCurve(m_Desc.PercentDelta, timeMs);
    Vector position;
    Matrix orientation;
    CThornEntity* primary = *primaryEntry;
    position = *primary->InnerGetPos();
    primary = *primaryEntry;
    orientation = *primary->InnerGetOrient();

    Vector pathVector;
    if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0 &&
        MotionPathOf(secondary)->GetPositionAt(percent, &pathVector) == GR_OK)
    {
        Transform pathXform;
        TransformSetIdentity(pathXform);
        pathXform.rotation = *secondary->InnerGetOrient();
        pathXform.translation = *secondary->InnerGetPos();
        Vector offsetPosition;
        // Offsets are read after both getters; Z/Y/X stores.
        AddAttachOffset(&offsetPosition, &pathVector, &m_Desc.Offset, true);
        Vector worldPosition;
        CI3DMathEngine* math = AcquireThornMathEngine();
        SceneMathTransform(math, &worldPosition, &pathXform, &offsetPosition);
        position = worldPosition;
    }
    if ((m_Desc.Flags & THORN_FLAG_ORIENTATION) != 0)
    {
        if ((m_Desc.Flags & THORN_FLAG_LOOK_AT) != 0)
        {
            if (MotionPathOf(secondary)->GetTangentAt(percent, &pathVector) == GR_OK)
            {
                Transform pathXform;
                TransformSetIdentity(pathXform);
                pathXform.rotation = *secondary->InnerGetOrient();
                Vector rotated;
                CI3DMathEngine* math = AcquireThornMathEngine();
                SceneMathRotate(math, &rotated, &pathXform, &pathVector);
                pathVector = rotated;
                BuildAxisFrame(&orientation, &pathVector,
                               (unsigned)m_Desc.LookAtFrontAxis,
                               (unsigned)m_Desc.LookAtUpAxis, m_SceneFrontAxis, m_SceneUpAxis);
            }
        }
        else
        {
            Quaternion quaternionWords;
            if (MotionPathOf(secondary)->GetOrientationAt(percent, &quaternionWords) == GR_OK)
            {
                Quaternion quat = quaternionWords;
                Matrix pathMatrix;
                CI3DMathEngine* math = AcquireThornMathEngine();
                math->QuaternionToMatrix(pathMatrix, quat);
                // The getter's result pointer is kept across the next acquire.
                const Matrix* secondaryMatrix = secondary->InnerGetOrient();
                math = AcquireThornMathEngine();
                Matrix combined;
                SceneMathMulMatrix(math, &combined, secondaryMatrix, &pathMatrix);
                orientation = combined;
            }
        }
    }
    (*primaryEntry)->InnerSetOrient(&orientation);
    (*primaryEntry)->InnerSetPos(&position);
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// The entity is reread from its entry before each getter. The orientation is read twice; the
// quaternion comes from the second read.
// Retail: 0x06f46910
void CThornSpatialPropEvent::Capture(ThornScene& scene)
{
    m_AxisRotApplied = 0.0f;
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr)
    {
        m_CapturePos = *(*primaryEntry)->InnerGetPos();
        (*primaryEntry)->InnerGetOrient();
        // The third getter's result pointer is kept across the engine acquire.
        const Matrix* quaternionMatrix = (*primaryEntry)->InnerGetOrient();
        CI3DMathEngine* math = AcquireThornMathEngine();
        SpatialMatrixToQuaternion(math, m_CaptureQuat, quaternionMatrix);
    }
    // The secondary ID is read after the primary callbacks.
    if (m_SecondaryIndex == -1)
        return;
    CThornEntity** secondaryEntry = scene.FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry != nullptr)
        m_Desc.Position = *(*secondaryEntry)->InnerGetPos();
}

// Apply this tick's share of the remaining motion to the primary's live pose.
// Axis rotation uses the change in angle since the last tick.
// Retail: 0x06f46a40
bool CThornSpatialPropEvent::StillRunning(int timeMs, ThornScene& scene)
{
    // A zero mask skips the progress call and lookups.
    if (m_Desc.Mask == 0)
        return IsStillRunning(timeMs, m_EndTimeMs);
    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    float u;
    float scale;
    SpatialWrapScale(&m_WrapLast, &progress, &u, &scale);
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    // The position is copied to m_CapturePos before the orientation getter.
    CThornEntity* primary = *primaryEntry;
    m_CapturePos = *primary->InnerGetPos();
    primary = *primaryEntry;
    const Matrix* primaryOrientation = primary->InnerGetOrient();
    CI3DMathEngine* math = AcquireThornMathEngine();
    SpatialMatrixToQuaternion(math, m_CaptureQuat, primaryOrientation);

    // The index is reread after the primary math callback.
    CThornEntity** secondaryEntry = m_SecondaryIndex != -1 ? scene.FindEntityEntry(m_SecondaryIndex) : nullptr;
    if (secondaryEntry != nullptr)
    {
        CThornEntity* secondary = *secondaryEntry;
        m_Desc.Position = *secondary->InnerGetPos();
        secondary = *secondaryEntry;
        const Matrix* secondaryOrientation = secondary->InnerGetOrient();
        math = AcquireThornMathEngine();
        SpatialMatrixToQuaternion(math, m_Desc.Rotation, secondaryOrientation);
        Transform hardpoint;
        InitializeEventFrameWords(&hardpoint.rotation);
        std::memset(&hardpoint.translation, 0, sizeof(float) * 3);
        if (ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, *secondaryEntry, &hardpoint))
        {
            // All 12 words are copied and the quaternion rebuilt even without a parent;
            // the Genresult is ignored.
            m_Desc.Orient = hardpoint.rotation;
            m_Desc.Position = hardpoint.translation;
            math = AcquireThornMathEngine();
            SpatialMatrixToQuaternion(math, m_Desc.Rotation, &m_Desc.Orient);
        }
    }

    if ((m_Desc.Mask & THORN_SPATIAL_BIT_POS) != 0)
    {
        Vector pos;
        LerpSpatialPosition(&pos, &m_CapturePos, &m_Desc.Position, &scale);
        (*primaryEntry)->InnerSetPos(&pos);
    }

    // Independent tests: with both bits set the orientation is written,
    // then overwritten by the axis rotation.
    if ((m_Desc.Mask & THORN_SPATIAL_BIT_ORIENT) != 0)
    {
        Quaternion quat;
        Matrix orient;
        SlerpQuat4(&quat, m_CaptureQuat, m_Desc.Rotation, &scale);
        Quat4ToMat9(&orient, &quat);
        (*primaryEntry)->InnerSetOrient(&orient);
    }
    if ((m_Desc.Mask & THORN_SPATIAL_BIT_AXIS_ROT) != 0)
    {
        Matrix orient;
        const int axisID = m_Desc.AxisRotAxis;
        float deltaDeg;
        AccumulateAxisDelta(&u, &m_Desc.AxisRotAngle, &m_AxisRotApplied, &deltaDeg);
        ApplyAxisRotFpu(&orient, m_CaptureQuat, axisID, &deltaDeg);
        (*primaryEntry)->InnerSetOrient(&orient);
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Save the primary pose relative to the secondary entity or its target part.
// Retail: 0x06f478f0
bool CThornAttachEvent::Start(ThornScene& scene, int timeMs)
{
    // The flags gate nothing here.
    ApplyEndTime();
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return true;
    CThornEntity** secondaryEntry = scene.FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return true;

    Transform child;
    TransformSetIdentity(child);
    CThornEntity* secondary = *secondaryEntry;
    child.translation = *secondary->InnerGetPos();
    secondary = *secondaryEntry;
    child.rotation = *secondary->InnerGetOrient();
    ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, *secondaryEntry, &child);

    Transform primaryXform;
    TransformSetIdentity(primaryXform);
    CThornEntity* primary = *primaryEntry;
    primaryXform.translation = *primary->InnerGetPos();
    primary = *primaryEntry;
    primaryXform.rotation = *primary->InnerGetOrient();

    const Transform inverseChild = InvertTransform(child);
    Transform result;
    SceneMathMulTransform(AcquireThornMathEngine(), &result, &inverseChild, &primaryXform);
    m_AttachXform = result;
    return true;
}

// PARENT_CHILD preserves the initial relative pose. Otherwise the offset and
// orientation flags select which parts of the secondary pose to follow.
// Retail: 0x06f47c30
bool CThornAttachEvent::StillRunning(int timeMs, ThornScene& scene)
{
    // No progress or curve call on this tick.
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    CThornEntity** secondaryEntry = scene.FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    Transform child;
    TransformSetIdentity(child);
    CThornEntity* secondary = *secondaryEntry;
    child.translation = *secondary->InnerGetPos();
    secondary = *secondaryEntry;
    child.rotation = *secondary->InnerGetOrient();
    ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, *secondaryEntry, &child);
    if ((m_Desc.Flags & THORN_FLAG_PARENT_CHILD) != 0)
    {
        Transform result;
        SceneMathMulTransform(AcquireThornMathEngine(), &result, &child, &m_AttachXform);
        if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0)
            (*primaryEntry)->InnerSetPos(&result.translation);
        if ((m_Desc.Flags & THORN_FLAG_ORIENTATION) != 0)
            (*primaryEntry)->InnerSetOrient(&result.rotation);
        return IsStillRunning(timeMs, m_EndTimeMs);
    }

    if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0)
    {
        Vector offset = m_Desc.Offset;
        if ((m_Desc.Flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
        {
            Vector rotated;
            SceneMathRotate(AcquireThornMathEngine(), &rotated, &child, &offset);
            offset = rotated;
        }
        Vector position;
        AddAttachOffset(&position, &child.translation, &offset, true);
        (*primaryEntry)->InnerSetPos(&position);
    }
    if ((m_Desc.Flags & THORN_FLAG_ORIENTATION) != 0)
    {
        if ((m_Desc.Flags & THORN_FLAG_ORIENT_RELATIVE) != 0)
        {
            Transform result;
            SceneMathMulTransform(AcquireThornMathEngine(), &result, &child, &m_AttachXform);
            (*primaryEntry)->InnerSetOrient(&result.rotation);
        }
        else
            (*primaryEntry)->InnerSetOrient(&child.rotation);
    }
    else if ((m_Desc.Flags & THORN_FLAG_LOOK_AT) != 0)
    {
        Vector offset = m_Desc.Offset;
        if ((m_Desc.Flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
        {
            Vector rotated;
            SceneMathRotate(AcquireThornMathEngine(), &rotated, &child, &offset);
            offset = rotated;
        }
        Vector target;
        AddAttachOffset(&target, &child.translation, &offset, false);
        // The entity's relative position getter, parent inverse included.
        CThornEntity* primary = *primaryEntry;
        const Vector* primaryPosition = primary->InnerGetPos();
        Vector direction;
        if (BuildAttachLookDirection(&direction, &target, primaryPosition))
        {
            Matrix orientation;
            BuildAxisFrame(&orientation, &direction, (unsigned)m_Desc.FrontAxis,
                           (unsigned)m_Desc.UpAxis, m_SceneFrontAxis, m_SceneUpAxis);
            (*primaryEntry)->InnerSetOrient(&orientation);
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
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

// The effector xform is event-owned and kept after the first hardpoint write.
void CThornIKEvent::BuildIkPose(CThornCompoundEntity* primary, CThornEntity** secondaryEntry,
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

    // Only the local frame is initialized: InnerGetPos supplies the position and
    // neither IK path reads the secondary's orientation.
    InitializeEventFrameWords(orient);
    std::memset(pos, 0, sizeof(float) * 3);
    const Vector* secondaryPosition = (*secondaryEntry)->InnerGetPos();
    *pos = *secondaryPosition;

    // With no parent the hardpoint result is ignored: the secondary position and identity
    // frame stay.
    Transform hardpoint;
    hardpoint.rotation = *orient;
    hardpoint.translation = *pos;
    if (ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, *secondaryEntry, &hardpoint) &&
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

    CI3DMathEngine* math = AcquireThornMathEngine();
    Vector worldPosition;
    SceneMathTransform(math, &worldPosition, parent, &stablePosition);
    *pos = worldPosition;
    // The parent and the math engine are reread after the point transform.
    parent = m_ParentCsys;
    math = AcquireThornMathEngine();
    Matrix worldOrientation;
    SceneMathMulMatrix(math, &worldOrientation, &parent->rotation, orient);
    *orient = worldOrientation;
}

bool CThornIKEvent::Start(ThornScene& scene, int timeMs)
{
    ApplyEndTime();
    CThornCompoundEntity* primary = dynamic_cast<CThornCompoundEntity*>(scene.EntityAt(m_PrimaryIndex));
    if (primary == nullptr)
        return false;
    CThornEntity** secondaryEntry = scene.FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr || primary->GetIkControl() == nullptr)
        return false;
    Vector pos;
    Matrix orient;
    BuildIkPose(primary, secondaryEntry, &pos, &orient);
    return ControlStarted(primary->GetIkControl()->StartIk(&m_Desc, &pos, &orient));
}

void CThornIKEvent::Stop(ThornScene& scene)
{
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    // The secondary lookup comes before the control test, even for negative keys.
    if (primary == nullptr || scene.EntityAt(m_SecondaryIndex) == nullptr)
        return;
    IIKControl* control = IkControlOf(primary);
    if (control != nullptr)
        control->StopIk(&m_Desc);
}

bool CThornIKEvent::StillRunning(int timeMs, ThornScene& scene)
{
    CThornCompoundEntity* primary = dynamic_cast<CThornCompoundEntity*>(scene.EntityAt(m_PrimaryIndex));
    if (primary == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    CThornEntity** secondaryEntry = scene.FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry != nullptr && primary->GetIkControl() != nullptr)
    {
        Vector pos;
        Matrix orient;
        BuildIkPose(primary, secondaryEntry, &pos, &orient);
        primary->GetIkControl()->UpdateIk(&m_Desc, &pos, &orient);
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

bool CThornSubSceneEvent::Start(ThornScene& scene, int timeMs)
{
    ApplyEndTime();
    IScriptControl* control = ScriptControlOf(scene.EntityAt(m_PrimaryIndex));
    if (control == nullptr)
        return false;
    // The start time is truncated to a 64-bit integer; its low 32 bits are passed on.
    const int startValue = (int)(unsigned int)(__int64)m_Desc.StartTime;
    return ControlStarted(control->Start(startValue));
}

void CThornSubSceneEvent::Stop(ThornScene& scene)
{
    IScriptControl* control = ScriptControlOf(scene.EntityAt(m_PrimaryIndex));
    if (control != nullptr)
        control->Stop();
}

// The one Start without ApplyEndTime: the end time stays as the descriptor apply left it,
// StartMs + DurationMs, so a START_PSYS with THORN_FLAG_USE_SCRIPT_DURATION ends at its own start
// time rather than running unbounded.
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

// Primary lookup only.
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

// The secondary's runtime sparam is read (no GetSparam) before the primary lookup and the curve
// callback.
// Retail: 0x06f48a40
bool CThornPsysPropEvent::StillRunning(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return IsStillRunning(timeMs, m_EndTimeMs);

    float target = m_Desc.Sparam;
    if (m_SecondaryIndex != -1)
    {
        CThornEntity* secondary = scene.EntityAt(m_SecondaryIndex);
        if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_PSYS)
        {
            const CThornPsysEntity* psys = dynamic_cast<CThornPsysEntity*>(secondary);
            if (psys != nullptr)
                target = psys->GetPsysRuntimeSparam();
        }
    }
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    float scale;
    StoreAnimTValue(&progress, &scale);
    // The primary's type and cache are read after the curve call.
    CThornPsysEntity* primary = (*primaryEntry)->GetType() == THORN_ENTITY_PSYS
                                    ? dynamic_cast<CThornPsysEntity*>(*primaryEntry)
                                    : nullptr;
    if (primary != nullptr)
    {
        float result = primary->GetPsysRuntimeSparam();
        if ((m_Desc.Mask & THORN_PSYS_BIT_SPARAM) != 0)
            result = (target - m_SparamCapture) * scale + m_SparamCapture;
        primary->ApplyPsysSparam(&result);
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Primary lookup, THORN_ENTITY_SOUND entities only.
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

// A secondary sound supplies its cached target values. Unmasked fields keep the
// primary sound's current values.
// Retail: 0x06f473a0
bool CThornAudioPropEvent::StillRunning(int timeMs, ThornScene& scene)
{
    // The target is copied before either lookup or the curve.
    if (m_Desc.Mask == 0)
        return IsStillRunning(timeMs, m_EndTimeMs);

    ThornAudio8 to = m_Desc.Target;
    if (m_SecondaryIndex != -1)
    {
        CThornEntity* secondary = scene.EntityAt(m_SecondaryIndex);
        if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_SOUND)
        {
            const CThornSoundEntity* sound = dynamic_cast<CThornSoundEntity*>(secondary);
            if (sound != nullptr)
                to = sound->GetAudio(); // no foreign GET
        }
    }
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    // The 80-bit progress stays on the x87 stack for every term below.
    const ThornExtendedProgress* progressValue = &progress;
    __asm
    {
        mov eax, progressValue
        fld tbyte ptr [eax]
    }
    // The entity is read after the curve callback. A primary that is no sound entity
    // gets the same arithmetic on a zeroed record, and nothing is applied.
    CThornSoundEntity* primary = dynamic_cast<CThornSoundEntity*>(*primaryEntry);
    const int mask = m_Desc.Mask;
    ThornAudio8 out = primary != nullptr ? primary->GetAudio() : ThornAudio8{};
    if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
        AudioLerpFloat(&m_Capture.Attenuation, &to.Attenuation, &out.Attenuation);
    if ((mask & THORN_AUDIO_BIT_PAN) != 0)
        AudioLerpFloat(&m_Capture.Pan, &to.Pan, &out.Pan);
    // These two run twice, FP exception effects included.
    if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
        AudioLerpFloat(&m_Capture.Attenuation, &to.Attenuation, &out.Attenuation);
    if ((mask & THORN_AUDIO_BIT_PAN) != 0)
        AudioLerpFloat(&m_Capture.Pan, &to.Pan, &out.Pan);
    if ((mask & THORN_AUDIO_BIT_DMIN) != 0)
        AudioLerpFloat(&m_Capture.Dmin, &to.Dmin, &out.Dmin);
    if ((mask & THORN_AUDIO_BIT_DMAX) != 0)
        AudioLerpFloat(&m_Capture.Dmax, &to.Dmax, &out.Dmax);
    if ((mask & THORN_AUDIO_BIT_AIN) != 0)
        out.Ain = (int)(unsigned int)(__int64)(ComputeAudioLerpInteger(m_Capture.Ain, to.Ain));
    if ((mask & THORN_AUDIO_BIT_AOUT) != 0)
        out.Aout = (int)(unsigned int)(__int64)(ComputeAudioLerpInteger(m_Capture.Aout, to.Aout));
    if ((mask & THORN_AUDIO_BIT_ATOUT) != 0)
        AudioLerpFloat(&m_Capture.Atout, &to.Atout, &out.Atout);
    if ((mask & THORN_AUDIO_BIT_RMIX) != 0)
        AudioLerpFloat(&m_Capture.Rmix, &to.Rmix, &out.Rmix);
    // Pop the progress before the output callback.
    __asm { fstp st(0) }
    if (primary != nullptr)
        primary->ApplyAudioProps(&out);
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Signed key lookup, raw GET capture.
// Retail: 0x06f48d40
void CThornFogPropEvent::Capture(ThornScene& scene)
{
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr || (*primaryEntry)->GetType() != THORN_ENTITY_SCENE)
        return;
    // The entity pointer captured before the GET is used.
    CThornSceneEntity* primary = dynamic_cast<CThornSceneEntity*>(*primaryEntry);
    if (primary == nullptr)
        return;
    primary->CaptureSceneFog();
    m_Capture = primary->GetLiveScene().Fog;
}

// Interpolate colour and range. Switch the discrete fog settings only at completion.
// Retail: 0x06f48de0
bool CThornFogPropEvent::StillRunning(int timeMs, ThornScene& scene)
{
    if (m_Desc.Mask == 0)
        return IsStillRunning(timeMs, m_EndTimeMs);

    const ThornFog8 target = m_Desc.Target;
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    float u;
    StoreAnimTValue(&progress, &u);
    CThornSceneEntity* primary = (*primaryEntry)->GetType() == THORN_ENTITY_SCENE
                                     ? dynamic_cast<CThornSceneEntity*>(*primaryEntry)
                                     : nullptr;
    if (primary == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    // Less and unordered skip the discrete fields.
    const bool snapDiscrete = u >= 1.0f;
    ThornSceneProps out = primary->GetLiveScene();
    ThornFog8* resultFog = &out.Fog;
    const ThornFog8* capture = &m_Capture;
    const unsigned int mask = m_Desc.Mask;
    if (snapDiscrete)
    {
        if ((mask & THORN_FOG_BIT_ON) != 0) resultFog->On = target.On;
        if ((mask & THORN_FOG_BIT_TABLE) != 0) resultFog->Table = target.Table;
        if ((mask & THORN_FOG_BIT_MODE) != 0) resultFog->Mode = target.Mode;
    }
    if ((mask & THORN_FOG_BIT_START) != 0)
        FogLerpFloat(&capture->Start, &target.Start, &u, &resultFog->Start);
    if ((mask & THORN_FOG_BIT_END) != 0)
        FogLerpFloat(&capture->End, &target.End, &u, &resultFog->End);
    if ((mask & THORN_FOG_BIT_DENSITY) != 0)
        FogLerpFloat(&capture->Density, &target.Density, &u, &resultFog->Density);
    if ((mask & THORN_FOG_BIT_COLOR) != 0)
    {
        resultFog->Color[0] = FogLerpInteger(capture->Color[0], target.Color[0], &u);
        resultFog->Color[1] = FogLerpInteger(capture->Color[1], target.Color[1], &u);
        resultFog->Color[2] = FogLerpInteger(capture->Color[2], target.Color[2], &u);
    }
    // Mask 0.
    primary->ApplySceneProps(&out, 0);
    primary->ApplySceneFog((unsigned char)m_Desc.Mask);
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Primary lookup only.
// Retail: 0x06f491e0
void CThornReverbPropEvent::Capture(ThornScene& scene)
{
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr || (*primaryEntry)->GetType() != THORN_ENTITY_SCENE)
        return;
    IReverbControl* control = ReverbControlOf(*primaryEntry);
    if (control != nullptr)
        control->GetReverb(&m_Capture.Environment, &m_Capture.Volume, &m_Capture.Decay,
                           &m_Capture.Damping);
    else
        m_Capture = REVERB_CAPTURE_DEFAULTS;
}

// Reverb ignores the curve period and preserves the captured values for unmasked fields.
bool CThornReverbPropEvent::StillRunning(int timeMs, ThornScene& scene)
{
    // A zero mask skips the target read, lookup and progress callback.
    if (m_Desc.Mask == 0)
        return IsStillRunning(timeMs, m_EndTimeMs);

    const ThornReverb4 target = m_Desc.Target;
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, true);
    float u;
    StoreAnimTValue(&progress, &u);
    // The entry is reread after the progress callback.
    CThornEntity* primary = *primaryEntry;
    ThornReverb4 output = m_Capture;
    if (primary->GetType() != THORN_ENTITY_SCENE)
        return IsStillRunning(timeMs, m_EndTimeMs);
    IReverbControl* control = ReverbControlOf(*primaryEntry);
    if (control == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    // Only U >= 1 (ordered) replaces the environment.
    if (u >= 1.0f && (m_Desc.Mask & THORN_REVERB_BIT_ENVIRONMENT) != 0)
        output.Environment = target.Environment;
    const int mask = m_Desc.Mask;
    // Same x87 kernel as the FOG floats.
    if ((mask & THORN_REVERB_BIT_VOLUME) != 0)
        FogLerpFloat(&m_Capture.Volume, &target.Volume, &u, &output.Volume);
    if ((mask & THORN_REVERB_BIT_DECAY) != 0)
        FogLerpFloat(&m_Capture.Decay, &target.Decay, &u, &output.Decay);
    if ((mask & THORN_REVERB_BIT_DAMPING) != 0)
        FogLerpFloat(&m_Capture.Damping, &target.Damping, &u, &output.Damping);
    control->SetReverb(output.Environment, output.Volume, output.Decay, output.Damping);
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Primary capture, then the secondary lookup.
// Retail: 0x06f497b0
void CThornFloorHeightEvent::Capture(ThornScene& scene)
{
    CThornEntity** primaryEntry = scene.FindEntityEntry(m_PrimaryIndex);
    CThornCompoundEntity* primary = primaryEntry != nullptr &&
                                    (*primaryEntry)->GetType() == THORN_ENTITY_DEFORMABLE
                                        ? dynamic_cast<CThornCompoundEntity*>(*primaryEntry)
                                        : nullptr;
    if (primary != nullptr)
    {
        ICompoundControl* control = primary->GetCompoundControl();
        if (control != nullptr)
            control->GetFloorHeight(&m_FloorCapture);
        else
        {
            // One widened load feeds both stores; reloading would add a
            // denormal exception between them.
            const double height = (double)primary->GetSnap().FloorHeight;
            primary->SetFloorHeight((float)height);
            m_FloorCapture = (float)height;
        }
    }
    if (m_SecondaryIndex == -1)
        return;
    CThornEntity* secondary = scene.EntityAt(m_SecondaryIndex);
    if (secondary != nullptr)
        m_Desc.FloorHeight = secondary->InnerGetPos()->y;
}

// The extended T stays below Delta/Remain and is stored as float only by the conditional final
// Last update.
void CThornFloorHeightEvent::WrapScale(const ThornExtendedProgress* progress, float* scaleOutput)
{
    float* last = &m_WrapLast;
    const float zero = 0.0f;
    const float one = 1.0f;
    const double oneDouble = 1.0;
    float delta;
    float scale;
    __asm
    {
        mov ecx, last
        mov edx, progress
        fld tbyte ptr [edx]
        fld st(0)
        fsub dword ptr [ecx]
        fst delta
        fcomp zero
        fnstsw ax
        test ah, 44h
        // Equality=40h, odd parity -> JNP; unordered=44h continues.
        jnp FloorScaleZero
        fcom oneDouble
        fnstsw ax
        test ah, 05h
        // Greater/equal=00h and unordered=05h -> even parity JP.
        jp FloorScaleOne
        fld one
        fsub dword ptr [ecx]
        fcom zero
        fnstsw ax
        test ah, 44h
        // Nonzero/unordered has even parity -> divide; zero falls through.
        jp FloorScaleDivide
        fstp st(0)
        mov scale, 3f800000h
        fstp dword ptr [ecx]
        jmp FloorScaleDone
    FloorScaleDivide:
        fld delta
        fdiv st(0), st(1)
        fstp scale
        fstp st(0)
        fstp dword ptr [ecx]
        jmp FloorScaleDone
    FloorScaleOne:
        mov scale, 3f800000h
        jmp FloorScalePopT
    FloorScaleZero:
        mov scale, 0
    FloorScalePopT:
        fstp st(0)
    FloorScaleDone:
    }
    // Copied raw (no x87 load of a possibly denormal value).
    BitCopy(*scaleOutput, scale);
}

// A secondary entity supplies the target height from its Y coordinate. Update the
// cached result only after sending it to the compound control.
bool CThornFloorHeightEvent::StillRunning(int timeMs, ThornScene& scene)
{
    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    float scale;
    WrapScale(&progress, &scale);
    CThornEntity* primary = scene.EntityAt(m_PrimaryIndex);
    if (primary == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    // A primary that is no compound entity has no floor height; only the target is read.
    CThornCompoundEntity* compound = dynamic_cast<CThornCompoundEntity*>(primary);
    ICompoundControl* captureControl = CompoundControlOf(primary);
    if (captureControl != nullptr)
        captureControl->GetFloorHeight(&m_FloorCapture);
    else if (compound != nullptr)
        m_FloorCapture = compound->GetFloorHeight();
    // The secondary ID is read after the primary GET callback.
    if (m_SecondaryIndex != -1)
    {
        CThornEntity** secondaryEntry = scene.FindEntityEntry(m_SecondaryIndex);
        if (secondaryEntry != nullptr)
        {
            CThornEntity* secondary = *secondaryEntry;
            m_Desc.FloorHeight = secondary->InnerGetPos()->y;
            Transform hardpoint;
            MatrixSetIdentity(hardpoint.rotation);
            std::memset(&hardpoint.translation, 0, 3 * sizeof(float));
            if (ReadTargetHardpoint(m_Desc.TargetPart, m_Desc.TargetType, *secondaryEntry, &hardpoint))
                m_Desc.FloorHeight = hardpoint.translation.y;
        }
    }
    // The primary pointer from before the callbacks is used.
    ICompoundControl* outputControl = CompoundControlOf(primary);
    if (outputControl != nullptr)
    {
        float height;
        InterpolateFloorHeight(&m_FloorCapture, &m_Desc.FloorHeight, &scale, &height);
        outputControl->SetFloorHeight(height);
        compound->SetFloorHeight(height);
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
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
