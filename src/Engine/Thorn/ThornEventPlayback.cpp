// The Thorn event class, playback: the progress evaluation, the Start handlers for
// event types 1 to 19, Stop, and the Tick handlers that play an event back.
//
// CThornEvent is declared in ThornScene.h; its descriptor side is in ThornEvent.cpp. The
// interpolation, axis, light and quaternion helpers are in ThornEventMath.cpp, and the
// animation, csys and light helpers the event code shares with the entity and scene code are
// declared in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

#include "ThornSceneInternal.h"
#include "Decomp/BitCast.h"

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
} // namespace

// Only a compound or deformable secondary has hardpoints. GetHardpointXform's result is not
// tested, so each caller fills xform first. The parent csys is read once, after the hardpoint.
bool CThornEvent::ReadTargetHardpoint(CThornEntity* secondary, Transform* xform)
{
    if (m_TargetPart == nullptr || m_TargetType == THORN_TARGET_ROOT)
        return false;
    const int secondaryType = secondary->GetType();
    if (secondaryType != THORN_ENTITY_COMPOUND && secondaryType != THORN_ENTITY_DEFORMABLE)
        return false;
    ICompoundControl* compound = CompoundControlOf(secondary);
    if (compound == nullptr)
        return false;

    compound->GetHardpointXform(m_TargetType, m_TargetPart, xform);
    const ThornCsys* parent = m_ParentCsys;
    if (parent != nullptr)
        MulXformByInverseCsys(parent, xform);
    return true;
}

// The effector xform is event-owned and kept after the first hardpoint write.
void CThornEvent::BuildIkPose(CThornCompoundEntity* primary, CThornEntity** secondaryEntry,
                              Vector* pos, Matrix* orient)
{
    if (primary->GetCompoundControl() != nullptr)
    {
        primary->GetCompoundControl()->GetHardpointXform(THORN_TARGET_PART, m_EndEffector,
                                                  &m_IkEffectorXform);
        const ThornCsys* parent = m_ParentCsys;
        if (parent != nullptr)
            MulXformByInverseCsys(parent, &m_IkEffectorXform);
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
    if (ReadTargetHardpoint(*secondaryEntry, &hardpoint) && m_ParentCsys != nullptr)
    {
        *orient = hardpoint.rotation;
        *pos = hardpoint.translation;
    }

    Vector stablePosition = *pos;
    Vector direction;
    direction.x = pos->x - m_IkEffectorXform.translation.x;
    direction.y = pos->y - m_IkEffectorXform.translation.y;
    direction.z = pos->z - m_IkEffectorXform.translation.z;
    BuildAxisFrame(orient, &direction, (unsigned)m_LookAtFrontAxis,
                   (unsigned)m_LookAtUpAxis, m_SceneFrontAxis,
                   m_SceneUpAxis);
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

namespace
{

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

} // namespace

void CThornEvent::ApplyEndTime()
{
    if ((m_Desc.Flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
        m_EndTimeMs = -1;
    else
    {
        const unsigned int endBits = (unsigned int)m_Desc.DurationMs +
                                     (unsigned int)m_Desc.StartMs;
        m_EndTimeMs = (int)endBits;
    }
}

namespace
{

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

} // namespace

// FLOOR tick: extended T stays below Delta/Remain and is stored as float
// only by the conditional final Last update.
void CThornEvent::FloorWrapScale(const ThornExtendedProgress* progress, float* scaleOutput)
{
    float* last = &m_FloorWrapLast;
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

namespace
{

    void InterpolateFloorHeight(const float* capture, const float* target, const float* scaleSource, float* heightOutput)
    {
        const float height = (*target - *capture) * *scaleSource + *capture;
        *heightOutput = height;
    }

} // namespace

void CThornEvent::EvaluateAnimT(int timeMs, ThornExtendedProgress* result)
{
    // Progress is kept in 80 bits.
    EvaluateProgressExtended(timeMs, result, m_Type == THORN_TYPE_REVERB_PROP_ANIM);
}

namespace
{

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

// Retail: 0x06f454f0
float CThornEvent::EvaluateControlBackedCurve(float scale, int timeMs)
{
    // Only an ordered zero scale gives 1; the relational compares signal on NaN.
    if (scale <= 0.0f && scale >= 0.0f)
        return 1.0f;
    const unsigned int elapsedBits = (unsigned int)timeMs -
                                     (unsigned int)m_Desc.StartMs;
    // Volatile keeps the 64-bit integer load: converting a known 32-bit unsigned value adds 2^32
    // with an FADD, which rounds under a 24-bit precision control.
    const volatile long long extendedElapsed = elapsedBits;
    const int duration = m_Desc.DurationMs;
    IParamCurve* curve = m_ParamCurve;
    const float ratio = (float)(extendedElapsed / (double)duration);
    if (curve == nullptr)
        return extendedElapsed / (double)duration * scale + m_StartPercent;

    const int period = m_PcurvePeriod;
    // StartPercent is read only after the callback.
    if (period > 0)
        return curve->WrapEvaluate((int)elapsedBits, period) * scale + m_StartPercent;
    return curve->Evaluate(ratio) * scale + m_StartPercent;
}

void CThornEvent::EvaluateProgressExtended(int timeMs, ThornExtendedProgress* result,
                                           bool noPeriodWrap) const
{
    const int duration = m_Desc.DurationMs;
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
    IParamCurve* curve = m_ParamCurve;
    const unsigned int elapsedBits = (unsigned int)timeMs -
                                      (unsigned int)m_Desc.StartMs;
    const long long extendedElapsed = elapsedBits;
    if (!noPeriodWrap && curve != nullptr)
    {
        const int period = m_PcurvePeriod;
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

// Link the monitor and copy the camera state once. The links stay active after Start.
// Retail: 0x06f44ec0
bool CThornEvent::StartSetCamera(ThornScene* scene)
{
    if (scene == nullptr)
        return false;
    CThornCameraEntity* destEnt = dynamic_cast<CThornCameraEntity*>(scene->EntityAt(m_PrimaryIndex));
    CThornCameraEntity* sourceEnt = nullptr;
    if (m_SecondaryIndex >= 0)
        sourceEnt = dynamic_cast<CThornCameraEntity*>(scene->EntityAt(m_SecondaryIndex));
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

// Retail: 0x06f460f0
bool CThornEvent::StartCameraPropAnim(ThornScene* scene)
{
    // Only a THORN_ENTITY_CAMERA primary is captured; otherwise the previous capture stays.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_CAMERA)
    {
        CThornCameraEntity* camera = dynamic_cast<CThornCameraEntity*>(primary);
        if (camera != nullptr)
            camera->CaptureCameraProps(m_CamCapture);
    }
    ApplyEndTime();
    return true;
}

// Retail: 0x06f46910
bool CThornEvent::StartSpatialPropAnim(ThornScene* scene)
{
    // The entity is reread from its entry before each getter.
    m_AxisRotApplied = 0.0f;
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr)
    {
        CThornEntity* primary = *primaryEntry;
        m_CapturePos = *primary->InnerGetPos();
        primary = *primaryEntry;
        m_CaptureOrient = *primary->InnerGetOrient();
        primary = *primaryEntry;
        // The third getter's result pointer is kept across the engine acquire.
        const Matrix* quaternionMatrix = primary->InnerGetOrient();
        CI3DMathEngine* math = AcquireThornMathEngine();
        SpatialMatrixToQuaternion(math, m_CaptureQuat, quaternionMatrix);
    }
    // The secondary ID is read after the primary callbacks.
    if (m_SecondaryIndex != -1)
    {
        CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
        if (secondaryEntry != nullptr)
        {
            CThornEntity* secondary = *secondaryEntry;
            m_TargetPos = *secondary->InnerGetPos();
        }
    }
    m_SpatialWrapLast = 0.0f;
    ApplyEndTime();
    return true;
}

// Save the primary pose relative to the secondary entity or its target part.
// Retail: 0x06f478f0
bool CThornEvent::StartAttachEntity(ThornScene* scene)
{
    // The flags gate nothing here.
    ApplyEndTime();
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return true;
    CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return true;

    Transform child;
    TransformSetIdentity(child);
    CThornEntity* secondary = *secondaryEntry;
    child.translation = *secondary->InnerGetPos();
    secondary = *secondaryEntry;
    child.rotation = *secondary->InnerGetOrient();
    ReadTargetHardpoint(*secondaryEntry, &child);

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

// Signed key lookup, raw GET capture.
// Retail: 0x06f48d40
bool CThornEvent::StartFogPropAnim(ThornScene* scene)
{
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
    {
        // The entity pointer captured before the GET is used.
        CThornSceneEntity* primary = dynamic_cast<CThornSceneEntity*>(*primaryEntry);
        if (primary != nullptr)
        {
            primary->CaptureSceneFog();
            m_FogCapturePacked = primary->GetLiveScene().Fog;
        }
    }
    ApplyEndTime();
    return true;
}

// Interpolate colour and range. Switch the discrete fog settings only at completion.
// Retail: 0x06f48de0
bool CThornEvent::TickFogPropAnim(int timeMs, ThornScene* scene)
{
    if (m_FogMask != 0)
    {
        ThornFog8 target;
        target = m_FogTarget;
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            EvaluateProgressExtended(timeMs, &progress, false);
            float u;
            StoreAnimTValue(&progress, &u);
            CThornSceneEntity* primary = (*primaryEntry)->GetType() == THORN_ENTITY_SCENE
                                             ? dynamic_cast<CThornSceneEntity*>(*primaryEntry)
                                             : nullptr;
            if (primary != nullptr)
            {
                // Less and unordered skip the discrete fields.
                const bool snapDiscrete = u >= 1.0f;
                ThornSceneProps out = primary->GetLiveScene();
                ThornFog8* resultFog = &out.Fog;
                const ThornFog8* capture = &m_FogCapturePacked;
                if (snapDiscrete)
                {
                    const unsigned int snapMask = m_FogMask;
                    if ((snapMask & THORN_FOG_BIT_ON) != 0) resultFog->On = target.On;
                    if ((snapMask & THORN_FOG_BIT_TABLE) != 0) resultFog->Table = target.Table;
                    if ((snapMask & THORN_FOG_BIT_MODE) != 0) resultFog->Mode = target.Mode;
                }
                const unsigned int interpolationMask = m_FogMask;
                if ((interpolationMask & THORN_FOG_BIT_START) != 0)
                    FogLerpFloat(&capture->Start, &target.Start, &u, &resultFog->Start);
                if ((interpolationMask & THORN_FOG_BIT_END) != 0)
                    FogLerpFloat(&capture->End, &target.End, &u, &resultFog->End);
                if ((interpolationMask & THORN_FOG_BIT_DENSITY) != 0)
                    FogLerpFloat(&capture->Density, &target.Density, &u, &resultFog->Density);
                if ((interpolationMask & THORN_FOG_BIT_COLOR) != 0)
                {
                    resultFog->Color[0] = FogLerpInteger(capture->Color[0], target.Color[0], &u);
                    resultFog->Color[1] = FogLerpInteger(capture->Color[1], target.Color[1], &u);
                    resultFog->Color[2] = FogLerpInteger(capture->Color[2], target.Color[2], &u);
                }
                // Mask 0.
                primary->ApplySceneProps(&out, 0);
                primary->ApplySceneFog((unsigned char)m_FogMask);
            }
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Retail: 0x06f489a0
bool CThornEvent::StartPsysPropAnim(ThornScene* scene)
{
    // Primary lookup only.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_PSYS)
    {
        CThornPsysEntity* psys = dynamic_cast<CThornPsysEntity*>(primary);
        if (psys != nullptr)
        {
            psys->CapturePsysSparam();
            m_SparamCapture = psys->GetPsysRuntimeSparam();
        }
    }
    // Flags/duration/start are read after the capture callbacks.
    ApplyEndTime();
    return true;
}

// Retail: 0x06f491e0
bool CThornEvent::StartReverbPropAnim(ThornScene* scene)
{
    // Primary lookup only.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
    {
        IReverbControl* control = ReverbControlOf(*primaryEntry);
        if (control != nullptr)
            control->GetReverb(&m_ReverbCapture.Environment, &m_ReverbCapture.Volume,
                               &m_ReverbCapture.Decay, &m_ReverbCapture.Damping);
        else
            m_ReverbCapture = REVERB_CAPTURE_DEFAULTS;
    }
    // Flags/start/duration are read after the GET.
    ApplyEndTime();
    return true;
}

// Reverb ignores the curve period and preserves the captured values for unmasked fields.
bool CThornEvent::TickReverbPropAnim(int timeMs, ThornScene* scene)
{
    // A zero mask skips the target read, lookup and progress callback.
    if (m_ReverbMask != 0)
    {
        ThornReverb4 target;
        target = m_ReverbTarget;
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            EvaluateProgressExtended(timeMs, &progress, true);
            float u;
            StoreAnimTValue(&progress, &u);
            // The entry is reread after the progress callback.
            CThornEntity* primary = *primaryEntry;
            ThornReverb4 output = m_ReverbCapture;
            if (primary->GetType() == THORN_ENTITY_SCENE)
            {
                IReverbControl* control = ReverbControlOf(*primaryEntry);
                if (control != nullptr)
                {
                    // Only U >= 1 (ordered) replaces the environment.
                    if (u >= 1.0f && (m_ReverbMask & THORN_REVERB_BIT_ENVIRONMENT) != 0)
                        output.Environment = target.Environment;
                    const int mask = m_ReverbMask;
                    // Same x87 kernel as the FOG floats.
                    if ((mask & THORN_REVERB_BIT_VOLUME) != 0)
                        FogLerpFloat(&m_ReverbCapture.Volume, &target.Volume, &u, &output.Volume);
                    if ((mask & THORN_REVERB_BIT_DECAY) != 0)
                        FogLerpFloat(&m_ReverbCapture.Decay, &target.Decay, &u, &output.Decay);
                    if ((mask & THORN_REVERB_BIT_DAMPING) != 0)
                        FogLerpFloat(&m_ReverbCapture.Damping, &target.Damping, &u,
                                     &output.Damping);
                    control->SetReverb(output.Environment, output.Volume, output.Decay, output.Damping);
                }
            }
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Retail: 0x06f47320
bool CThornEvent::StartAudioPropAnim(ThornScene* scene)
{
    // Primary lookup, THORN_ENTITY_SOUND entities only.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_SOUND)
    {
        CThornSoundEntity* sound = dynamic_cast<CThornSoundEntity*>(primary);
        if (sound != nullptr)
            sound->CaptureAudioProps(&m_AudioCapture);
    }
    ApplyEndTime();
    return true;
}

// A secondary sound supplies its cached target values. Unmasked fields keep the
// primary sound's current values.
// Retail: 0x06f473a0
bool CThornEvent::TickAudioPropAnim(int timeMs, ThornScene* scene)
{
    // The target is copied before either lookup or the curve.
    if (m_AudioMask != 0)
    {
        ThornAudio8 to;
        to = m_AudioTarget;
        if (m_SecondaryIndex != -1)
        {
            CThornEntity* secondary = scene->EntityAt(m_SecondaryIndex);
            if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_SOUND)
            {
                const CThornSoundEntity* sound = dynamic_cast<CThornSoundEntity*>(secondary);
                if (sound != nullptr)
                    to = sound->GetAudio(); // no foreign GET
            }
        }
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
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
            const int mask = m_AudioMask;
            ThornAudio8 out = primary != nullptr ? primary->GetAudio() : ThornAudio8{};
            if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
                AudioLerpFloat(&m_AudioCapture.Attenuation, &to.Attenuation, &out.Attenuation);
            if ((mask & THORN_AUDIO_BIT_PAN) != 0)
                AudioLerpFloat(&m_AudioCapture.Pan, &to.Pan, &out.Pan);
            // These two run twice, FP exception effects included.
            if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
                AudioLerpFloat(&m_AudioCapture.Attenuation, &to.Attenuation, &out.Attenuation);
            if ((mask & THORN_AUDIO_BIT_PAN) != 0)
                AudioLerpFloat(&m_AudioCapture.Pan, &to.Pan, &out.Pan);
            if ((mask & THORN_AUDIO_BIT_DMIN) != 0)
                AudioLerpFloat(&m_AudioCapture.Dmin, &to.Dmin, &out.Dmin);
            if ((mask & THORN_AUDIO_BIT_DMAX) != 0)
                AudioLerpFloat(&m_AudioCapture.Dmax, &to.Dmax, &out.Dmax);
            if ((mask & THORN_AUDIO_BIT_AIN) != 0)
                out.Ain = (int)(unsigned int)(__int64)(
                    ComputeAudioLerpInteger(m_AudioCapture.Ain, to.Ain));
            if ((mask & THORN_AUDIO_BIT_AOUT) != 0)
                out.Aout = (int)(unsigned int)(__int64)(
                    ComputeAudioLerpInteger(m_AudioCapture.Aout, to.Aout));
            if ((mask & THORN_AUDIO_BIT_ATOUT) != 0)
                AudioLerpFloat(&m_AudioCapture.Atout, &to.Atout, &out.Atout);
            if ((mask & THORN_AUDIO_BIT_RMIX) != 0)
                AudioLerpFloat(&m_AudioCapture.Rmix, &to.Rmix, &out.Rmix);
            // Pop the progress before the output callback.
            __asm { fstp st(0) }
            if (primary != nullptr)
                primary->ApplyAudioProps(&out);
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Retail: 0x06f497b0
bool CThornEvent::StartFloorHeightAnim(ThornScene* scene)
{
    // Primary capture, then the secondary lookup.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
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
    if (m_SecondaryIndex != -1)
    {
        CThornEntity* secondary = scene->EntityAt(m_SecondaryIndex);
        if (secondary != nullptr)
        {
            m_FloorTarget = secondary->InnerGetPos()->y;
        }
    }
    m_FloorWrapLast = 0.0f;
    ApplyEndTime();
    return true;
}

// Returns true to join the scene's active list. One-shot events can do their
// work here and return false.
bool CThornEvent::Start(ThornScene* scene, int timeMs)
{
    switch (m_Type)
    {
    case THORN_TYPE_USER_EVENT:
    {
        ApplyEndTime();
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->GetUserEventControl() == nullptr)
            return false;
        IUserEventControl* control = primary->GetUserEventControl();
        // m_UserEventDesc is passed directly, not through GetDesc.
        return ControlStarted(control->StartUserEvent(&m_UserEventDesc));
    }
    case THORN_TYPE_SET_CAMERA:
        if (scene == nullptr)
            return false;
        return StartSetCamera(scene);
    case THORN_TYPE_START_SOUND:
    {
        if (scene == nullptr)
            return false;
        ISoundControl* control = SoundControlOf(scene->EntityAt(m_PrimaryIndex));
        ApplyEndTime();
        if (control == nullptr)
            return false;
        return ControlStarted(control->StartSound(GetDesc(), timeMs));
    }
    case THORN_TYPE_LIGHT_PROP_ANIM:
    {
        if (scene == nullptr)
            return false;
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        // A light GETs into its light descriptor, copied into m_LightCapture; a scene supplies
        // only its ambient colour.
        if (primary != nullptr && primary->GetType() == THORN_ENTITY_LIGHT)
        {
            CThornLightEntity* light = dynamic_cast<CThornLightEntity*>(primary);
            if (light != nullptr)
                light->CaptureLightProps(&m_LightCapture);
        }
        else if (primary != nullptr && primary->GetType() == THORN_ENTITY_SCENE)
        {
            CThornSceneEntity* sceneEntity = dynamic_cast<CThornSceneEntity*>(primary);
            if (sceneEntity != nullptr)
                sceneEntity->CaptureAmbientLight(&m_LightCapture);
        }
        ApplyEndTime();
        return true;
    }
    case THORN_TYPE_CAMERA_PROP_ANIM:
        return StartCameraPropAnim(scene);
    case THORN_TYPE_PATH_ANIM:
        if (scene == nullptr)
            return false;
        // Only the percent delta and end time; the parent Csys is not touched.
        m_PercentDelta = m_StopPercent - m_StartPercent;
        ApplyEndTime();
        return true;
    case THORN_TYPE_SPATIAL_PROP_ANIM:
        return StartSpatialPropAnim(scene);
    case THORN_TYPE_ATTACH_ENTITY:
        return StartAttachEntity(scene);
    case THORN_TYPE_CONNECT_HARDPOINTS:
    {
        if (scene == nullptr)
            return false;
        ICompoundControl* control = CompoundControlOf(scene->EntityAt(m_PrimaryIndex));
        ApplyEndTime();
        if (control == nullptr)
            return false;
        return ControlStarted(control->ConnectHardpoints(GetDesc()));
    }
    case THORN_TYPE_START_MOTION:
    {
        if (scene == nullptr)
            return false;
        ICompoundControl* control = CompoundControlOf(scene->EntityAt(m_PrimaryIndex));
        ApplyEndTime();
        if (control == nullptr)
            return false;
        // StartMotion gets the whole motion descriptor.
        return ControlStarted(control->StartMotion(GetDesc()));
    }
    case THORN_TYPE_START_IK:
    {
        ApplyEndTime();
        CThornCompoundEntity* primary =
            dynamic_cast<CThornCompoundEntity*>(scene->EntityAt(m_PrimaryIndex));
        if (primary == nullptr)
            return false;
        CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
        if (secondaryEntry == nullptr || primary->GetIkControl() == nullptr)
            return false;
        Vector pos;
        Matrix orient;
        BuildIkPose(primary, secondaryEntry, &pos, &orient);
        PackIkDesc();
        return ControlStarted(primary->GetIkControl()->StartIk(&m_IkDesc, &pos, &orient));
    }
    case THORN_TYPE_START_SUB_SCENE:
    {
        ApplyEndTime();
        IScriptControl* control = ScriptControlOf(scene->EntityAt(m_PrimaryIndex));
        if (control == nullptr)
            return false;
        const __int64 converted = (__int64)m_SubSceneStartTime;
        const unsigned int lowWord = (unsigned int)converted;
        int startValue;
        startValue = (int)lowWord;
        return ControlStarted(control->Start(startValue));
    }
    case THORN_TYPE_START_PSYS:
    {
        // The one Start without ApplyEndTime: m_EndTimeMs stays as the descriptor apply
        // left it, StartMs + DurationMs, so a START_PSYS with THORN_FLAG_USE_SCRIPT_DURATION
        // ends at its own start time rather than running unbounded.
        IPSysControl* control = PsysControlOf(scene->EntityAt(m_PrimaryIndex));
        if (control == nullptr)
            return false;
        return ControlStarted(control->Start());
    }
    case THORN_TYPE_PSYS_PROP_ANIM:
        return StartPsysPropAnim(scene);
    case THORN_TYPE_AUDIO_PROP_ANIM:
        return StartAudioPropAnim(scene);
    case THORN_TYPE_FOG_PROP_ANIM:
        return StartFogPropAnim(scene);
    case THORN_TYPE_REVERB_PROP_ANIM:
        return StartReverbPropAnim(scene);
    case THORN_TYPE_FLOOR_HEIGHT_ANIM:
        return StartFloorHeightAnim(scene);
    case THORN_TYPE_SUBTITLE:
        if (scene == nullptr)
            return false;
        DispatchSubtitleControl(scene, true);
        ApplyEndTime();
        return true;
    }
    // m_Type is always one of the event types above.
    return false;
}

void CThornEvent::DispatchSubtitleControl(ThornScene* scene, bool show)
{
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    ISubtitleControl* control = SubtitleOf(primary);
    if (control == nullptr)
        return;

    if (show)
        control->ShowSubtitle(m_Strid);
    else
        control->HideSubtitle(m_Strid);
}

bool CThornEvent::Stop(ThornScene* scene)
{
    switch (m_Type)
    {
    case THORN_TYPE_USER_EVENT:
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary != nullptr && primary->GetUserEventControl() != nullptr)
        {
            IUserEventControl* control = primary->GetUserEventControl();
            control->StopUserEvent(&m_UserEventDesc);
        }
        break;
    }
    case THORN_TYPE_START_SOUND:
    {
        ISoundControl* control = SoundControlOf(scene->EntityAt(m_PrimaryIndex));
        if (control != nullptr)
            control->StopSound(&m_Desc);
        break;
    }
    case THORN_TYPE_CONNECT_HARDPOINTS:
    {
        ICompoundControl* control = CompoundControlOf(scene->EntityAt(m_PrimaryIndex));
        if (control != nullptr)
        {
            PackConnectDesc();
            control->DisconnectHardpoints(&m_ConnectDesc);
        }
        break;
    }
    case THORN_TYPE_START_MOTION:
    {
        ICompoundControl* control = CompoundControlOf(scene->EntityAt(m_PrimaryIndex));
        if (control != nullptr)
        {
            PackMotionDesc();
            control->StopMotion(&m_MotionDesc);
        }
        break;
    }
    case THORN_TYPE_START_IK:
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        // The secondary lookup comes before the control test, even for negative keys.
        if (primary != nullptr && scene->EntityAt(m_SecondaryIndex) != nullptr &&
            IkControlOf(primary) != nullptr)
        {
            IIKControl* control = IkControlOf(primary);
            PackIkDesc();
            control->StopIk(&m_IkDesc);
        }
        break;
    }
    case THORN_TYPE_START_SUB_SCENE:
    {
        IScriptControl* control = ScriptControlOf(scene->EntityAt(m_PrimaryIndex));
        if (control != nullptr)
            control->Stop();
        break;
    }
    case THORN_TYPE_START_PSYS:
    {
        IPSysControl* control = PsysControlOf(scene->EntityAt(m_PrimaryIndex));
        if (control != nullptr)
            control->StopEffect();
        break;
    }
    case THORN_TYPE_SUBTITLE:
        DispatchSubtitleControl(scene, false);
        break;
    case THORN_TYPE_SET_CAMERA:
    case THORN_TYPE_LIGHT_PROP_ANIM:
    case THORN_TYPE_CAMERA_PROP_ANIM:
    case THORN_TYPE_PATH_ANIM:
    case THORN_TYPE_SPATIAL_PROP_ANIM:
    case THORN_TYPE_ATTACH_ENTITY:
    case THORN_TYPE_PSYS_PROP_ANIM:
    case THORN_TYPE_AUDIO_PROP_ANIM:
    case THORN_TYPE_FOG_PROP_ANIM:
    case THORN_TYPE_REVERB_PROP_ANIM:
    case THORN_TYPE_FLOOR_HEIGHT_ANIM:
        // Nothing to stop.
        break;
    }
    return false;
}

// A secondary camera replaces the script targets with a fresh capture each tick.
// Retail: 0x06f461c0
bool CThornEvent::TickCameraPropAnim(int timeMs, ThornScene* scene)
{
    if (m_CamMask != 0)
    {
        float targetValues[4];
        for (int index = 0; index < 4; ++index)
            targetValues[index] = m_CamTarget[index];
        // Only -1 skips; any other signed ID goes through the lookup.
        if (m_SecondaryIndex != -1)
        {
            CThornEntity* secondary = scene->EntityAt(m_SecondaryIndex);
            if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_CAMERA)
            {
                CThornCameraEntity* camera = dynamic_cast<CThornCameraEntity*>(secondary);
                if (camera != nullptr)
                    camera->CaptureCameraProps(targetValues);
            }
        }
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            // Period-aware progress, whatever Type says by now.
            EvaluateProgressExtended(timeMs, &progress, false);
            // The entry found before the curve callback is reread after it
            // (no fresh lookup); the primary's runtime cache is used, no GET. A primary that is
            // no camera or monitor is left alone.
            CThornCameraEntity* primary = dynamic_cast<CThornCameraEntity*>(*primaryEntry);
            if (primary == nullptr)
                return IsStillRunning(timeMs, m_EndTimeMs);
            float resultValues[4];
            for (int index = 0; index < 4; ++index)
                resultValues[index] = primary->GetCameraRuntimeProps()[index];
            InterpolateCameraProps(resultValues, targetValues, m_CamCapture, &progress, m_CamMask);
            primary->ApplyCameraProps(resultValues);
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Retail: 0x06f48a40
bool CThornEvent::TickPsysPropAnim(int timeMs, ThornScene* scene)
{
    // The secondary's runtime sparam is read (no GetSparam)
    // before the primary lookup and the curve callback.
    if (m_PsysMask != 0)
    {
        float target;
        target = m_SparamTarget;
        if (m_SecondaryIndex != -1)
        {
            CThornEntity* secondary = scene->EntityAt(m_SecondaryIndex);
            if (secondary != nullptr && secondary->GetType() == THORN_ENTITY_PSYS)
            {
                const CThornPsysEntity* psys = dynamic_cast<CThornPsysEntity*>(secondary);
                if (psys != nullptr)
                    target = psys->GetPsysRuntimeSparam();
            }
        }
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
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
                float result;
                result = primary->GetPsysRuntimeSparam();
                if ((m_PsysMask & THORN_PSYS_BIT_SPARAM) != 0)
                {
                    result = (target - m_SparamCapture) * scale + m_SparamCapture;
                }
                primary->ApplyPsysSparam(&result);
            }
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// A secondary light supplies a full target. A scene supplies just its ambient colour.
// Retail: 0x06f45890
bool CThornEvent::TickLightPropAnim(int timeMs, ThornScene* scene)
{
    // A zero mask skips all lookups and the curve.
    if (m_LightMask == 0)
        return IsStillRunning(timeMs, m_EndTimeMs);

    ThornLightProps target;
    target = m_LightTarget;
    if (m_SecondaryIndex != -1)
    {
        CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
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

    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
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
        EvalLightProps(&output, &m_LightCapture, &target, &m_LightMask, &u);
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

// Apply this tick's share of the remaining motion to the primary's live pose.
// Axis rotation uses the change in angle since the last tick.
// Retail: 0x06f46a40
bool CThornEvent::TickSpatialPropAnim(int timeMs, ThornScene* scene)
{
    // A zero mask skips the progress call and lookups. SPATIAL's progress does
    // not follow Type.
    if (m_SpatialMask == 0)
        return IsStillRunning(timeMs, m_EndTimeMs);
    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    float u;
    float scale;
    SpatialWrapScale(&m_SpatialWrapLast, &progress, &u, &scale);
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr)
    {
        // The position is copied to m_CapturePos before the orientation getter.
        CThornEntity* primary = *primaryEntry;
        m_CapturePos = *primary->InnerGetPos();
        primary = *primaryEntry;
        const Matrix* primaryOrientation = primary->InnerGetOrient();
        CI3DMathEngine* math = AcquireThornMathEngine();
        SpatialMatrixToQuaternion(math, m_CaptureQuat, primaryOrientation);

        // The index is reread after the primary math callback.
        CThornEntity** secondaryEntry = m_SecondaryIndex != -1 ? scene->FindEntityEntry(m_SecondaryIndex) : nullptr;
        if (secondaryEntry != nullptr)
        {
            CThornEntity* secondary = *secondaryEntry;
            m_TargetPos = *secondary->InnerGetPos();
            secondary = *secondaryEntry;
            const Matrix* secondaryOrientation = secondary->InnerGetOrient();
            math = AcquireThornMathEngine();
            SpatialMatrixToQuaternion(math, m_TargetQuat, secondaryOrientation);
            Transform hardpoint;
            InitializeEventFrameWords(&hardpoint.rotation);
            std::memset(&hardpoint.translation, 0, sizeof(float) * 3);
            if (ReadTargetHardpoint(*secondaryEntry, &hardpoint))
            {
                // All 12 words are copied and the quaternion rebuilt even without a parent;
                // the Genresult is ignored.
                m_TargetOrient = hardpoint.rotation;
                m_TargetPos = hardpoint.translation;
                math = AcquireThornMathEngine();
                SpatialMatrixToQuaternion(math, m_TargetQuat, &m_TargetOrient);
            }
        }

        if ((m_SpatialMask & THORN_SPATIAL_BIT_POS) != 0)
        {
            Vector pos;
            LerpSpatialPosition(&pos, &m_CapturePos, &m_TargetPos, &scale);
            (*primaryEntry)->InnerSetPos(&pos);
        }

        // Independent tests: with both bits set the orientation is written,
        // then overwritten by the axis rotation.
        if ((m_SpatialMask & THORN_SPATIAL_BIT_ORIENT) != 0)
        {
            Quaternion quat;
            Matrix orient;
            SlerpQuat4(&quat, m_CaptureQuat, m_TargetQuat, &scale);
            Quat4ToMat9(&orient, &quat);
            (*primaryEntry)->InnerSetOrient(&orient);
        }
        if ((m_SpatialMask & THORN_SPATIAL_BIT_AXIS_ROT) != 0)
        {
            Matrix orient;
            const int axisID = m_AxisRotAxis;
            float deltaDeg;
            AccumulateAxisDelta(&u, &m_AxisRotAngle, &m_AxisRotApplied, &deltaDeg);
            ApplyAxisRotFpu(&orient, m_CaptureQuat, axisID, &deltaDeg);
            (*primaryEntry)->InnerSetOrient(&orient);
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// PARENT_CHILD preserves the initial relative pose. Otherwise the offset and
// orientation flags select which parts of the secondary pose to follow.
// Retail: 0x06f47c30
bool CThornEvent::TickAttachEntity(int timeMs, ThornScene* scene)
{
    // No progress or curve call on this tick.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    Transform child;
    TransformSetIdentity(child);
    CThornEntity* secondary = *secondaryEntry;
    child.translation = *secondary->InnerGetPos();
    secondary = *secondaryEntry;
    child.rotation = *secondary->InnerGetOrient();
    ReadTargetHardpoint(*secondaryEntry, &child);
    if ((m_Desc.Flags & THORN_FLAG_PARENT_CHILD) != 0)
    {
        Transform result;
        SceneMathMulTransform(AcquireThornMathEngine(), &result, &child, &m_AttachXform);
        if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0)
            (*primaryEntry)->InnerSetPos(&result.translation);
        if ((m_Desc.Flags & THORN_FLAG_ORIENTATION) != 0)
            (*primaryEntry)->InnerSetOrient(&result.rotation);
    }
    else
    {
        if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0)
        {
            Vector offset = m_PathOffset;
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
            Vector offset = m_PathOffset;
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
                BuildAxisFrame(&orientation, &direction, (unsigned)m_LookAtFrontAxis,
                               (unsigned)m_LookAtUpAxis, m_SceneFrontAxis, m_SceneUpAxis);
                (*primaryEntry)->InnerSetOrient(&orientation);
            }
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// The secondary is captured before the progress call; the
// primary is reread from its entry after each callback.
// Retail: 0x06f451a0
bool CThornEvent::TickPathAnim(int timeMs, ThornScene* scene)
{
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    CThornEntity* secondary = *secondaryEntry;
    if (MotionPathOf(secondary) == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    // PATH's progress is EvaluateControlBackedCurve; its extended result is stored once.
    const float percent = EvaluateControlBackedCurve(m_PercentDelta, timeMs);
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
        AddAttachOffset(&offsetPosition, &pathVector, &m_PathOffset, true);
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
                               (unsigned)m_LookAtFrontAxis,
                               (unsigned)m_LookAtUpAxis, m_SceneFrontAxis, m_SceneUpAxis);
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

// A secondary entity supplies the target height from its Y coordinate. Update the
// cached result only after sending it to the compound control.
bool CThornEvent::TickFloorHeightAnim(int timeMs, ThornScene* scene)
{
    // FLOOR's progress slot does not follow Type.
    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    float scale;
    FloorWrapScale(&progress, &scale);
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr)
    {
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
            CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
            if (secondaryEntry != nullptr)
            {
                CThornEntity* secondary = *secondaryEntry;
                m_FloorTarget = secondary->InnerGetPos()->y;
                Transform hardpoint;
                MatrixSetIdentity(hardpoint.rotation);
                std::memset(&hardpoint.translation, 0, 3 * sizeof(float));
                if (ReadTargetHardpoint(*secondaryEntry, &hardpoint))
                    m_FloorTarget = hardpoint.translation.y;
            }
        }
        // The primary pointer from before the callbacks is used.
        ICompoundControl* outputControl = CompoundControlOf(primary);
        if (outputControl != nullptr)
        {
            float height;
            InterpolateFloorHeight(&m_FloorCapture, &m_FloorTarget, &scale, &height);
            outputControl->SetFloorHeight(height);
            compound->SetFloorHeight(height);
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Apply the event's update before testing its end time, including on the last tick.
bool CThornEvent::StillRunning(int timeMs, ThornScene* scene)
{
    switch (m_Type)
    {
    case THORN_TYPE_USER_EVENT:
    case THORN_TYPE_START_SOUND:
    case THORN_TYPE_CONNECT_HARDPOINTS:
    case THORN_TYPE_START_MOTION:
    case THORN_TYPE_START_SUB_SCENE:
    case THORN_TYPE_START_PSYS:
    case THORN_TYPE_SUBTITLE:
        // These ticks only test the end time: no lookup, no curve call.
        return IsStillRunning(timeMs, m_EndTimeMs);
    case THORN_TYPE_SET_CAMERA:
        // SET_CAMERA is one-shot; its tick returns false.
        return false;
    case THORN_TYPE_LIGHT_PROP_ANIM:
        return TickLightPropAnim(timeMs, scene);
    case THORN_TYPE_CAMERA_PROP_ANIM:
        return TickCameraPropAnim(timeMs, scene);
    case THORN_TYPE_PATH_ANIM:
        return TickPathAnim(timeMs, scene);
    case THORN_TYPE_SPATIAL_PROP_ANIM:
        return TickSpatialPropAnim(timeMs, scene);
    case THORN_TYPE_ATTACH_ENTITY:
        return TickAttachEntity(timeMs, scene);
    case THORN_TYPE_START_IK:
    {
        CThornCompoundEntity* primary =
            dynamic_cast<CThornCompoundEntity*>(scene->EntityAt(m_PrimaryIndex));
        if (primary != nullptr)
        {
            CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
            if (secondaryEntry != nullptr && primary->GetIkControl() != nullptr)
            {
                Vector pos;
                Matrix orient;
                BuildIkPose(primary, secondaryEntry, &pos, &orient);
                PackIkDesc();
                primary->GetIkControl()->UpdateIk(&m_IkDesc, &pos, &orient);
            }
        }
        return IsStillRunning(timeMs, m_EndTimeMs);
    }
    case THORN_TYPE_PSYS_PROP_ANIM:
        return TickPsysPropAnim(timeMs, scene);
    case THORN_TYPE_AUDIO_PROP_ANIM:
        return TickAudioPropAnim(timeMs, scene);
    case THORN_TYPE_FOG_PROP_ANIM:
        return TickFogPropAnim(timeMs, scene);
    case THORN_TYPE_REVERB_PROP_ANIM:
        return TickReverbPropAnim(timeMs, scene);
    case THORN_TYPE_FLOOR_HEIGHT_ANIM:
        return TickFloorHeightAnim(timeMs, scene);
    }
    // m_Type is always one of the event types above.
    return false;
}
