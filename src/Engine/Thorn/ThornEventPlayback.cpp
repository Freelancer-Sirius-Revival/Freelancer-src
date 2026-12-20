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

// The effector xform is event-owned and kept after the first hardpoint write.
void CThornEvent::BuildIkPose(CThornEntity* primary, CThornEntity** secondaryEntry,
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

    if (m_TargetPart != nullptr && m_TargetType != THORN_TARGET_ROOT)
    {
        const int secondaryType = (*secondaryEntry)->GetType();
        if (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE)
        {
            ICompoundControl* compound = (*secondaryEntry)->GetCompoundControl();
            if (compound != nullptr)
            {
                Transform hardpoint;
                PackCsysWords(&hardpoint, orient, pos);
                compound->GetHardpointXform(m_TargetType, m_TargetPart, &hardpoint);
                const ThornCsys* parent = m_ParentCsys;
                // With no parent the hardpoint result is ignored: the
                // secondary position and identity frame stay.
                if (parent != nullptr)
                {
                    MulXformByInverseCsys(parent, &hardpoint);
                    *orient = hardpoint.rotation;
                    *pos = hardpoint.translation;
                }
            }
        }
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

    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Vector worldPosition;
    SceneMathTransform(math, &worldPosition, parent, &stablePosition);
    *pos = worldPosition;
    // The parent and the math engine are reread after the point transform.
    parent = m_ParentCsys;
    math = AcquireSceneEventMathEngine();
    Matrix worldOrientation;
    SceneMathMulMatrix(math, &worldOrientation, &parent->rotation, orient);
    *orient = worldOrientation;
}

namespace
{

    unsigned char ControlStarted(Genresult hr)
    {
        return (hr == GR_OK) ? 1 : 0;
    }

    unsigned char IsStillRunning(int timeMs, int endTimeMs)
    {
        // Unsigned compare, then a negative end time means unbounded. A signed
        // compare differs for a negative clock or a high-bit end value.
        const unsigned int timeBits = (unsigned int)timeMs;
        const unsigned int endBits = (unsigned int)endTimeMs;
        if (timeBits < endBits)
            return 1;
        if (endTimeMs < 0)
            return 1;
        return 0;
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
unsigned char CThornEvent::StartSetCamera(ThornScene* scene)
{
    if (scene == nullptr)
        return 0;
    CThornEntity* destEnt = scene->EntityAt(m_PrimaryIndex);
    CThornEntity* sourceEnt = nullptr;
    if (m_SecondaryIndex >= 0)
        sourceEnt = scene->EntityAt(m_SecondaryIndex);
    // A failed entity lookup returns nullptr.
    if (destEnt == nullptr || sourceEnt == nullptr)
        return 0;
    // An event that names one entity as both camera and monitor (modded or damaged .thn)
    // does nothing: a link from an entity to itself breaks the link walks.
    if (destEnt == sourceEnt)
        return 0;

    if (sourceEnt->AddMonitorLink(destEnt) != 0)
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
    return 0;
}

// Retail: 0x06f460f0
unsigned char CThornEvent::StartCameraPropAnim(ThornScene* scene)
{
    // Only a THORN_ENTITY_CAMERA primary is captured; otherwise the previous capture stays.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_CAMERA)
        primary->CaptureCameraProps(m_CamCapture);
    ApplyEndTime();
    return 1;
}

// Retail: 0x06f46910
unsigned char CThornEvent::StartSpatialPropAnim(ThornScene* scene)
{
    // The entity is reread from its entry before each getter.
    m_AxisRotApplied = 0.0f;
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr)
    {
        CThornEntity* primary = *primaryEntry;
        CopyPoseWordsForward(&m_CapturePos, primary->InnerGetPos());
        primary = *primaryEntry;
        CopyPoseWordsForward(&m_CaptureOrient, primary->InnerGetOrient());
        primary = *primaryEntry;
        // The third getter's result pointer is kept across the engine acquire.
        const Matrix* quaternionMatrix = primary->InnerGetOrient();
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        SpatialMatrixToQuaternion(math, m_CaptureQuat, quaternionMatrix);
    }
    // The secondary ID is read after the primary callbacks.
    if (m_SecondaryIndex != -1)
    {
        CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
        if (secondaryEntry != nullptr)
        {
            CThornEntity* secondary = *secondaryEntry;
            CopyPoseWordsForward(&m_TargetPos, secondary->InnerGetPos());
        }
    }
    m_SpatialWrapLast = 0.0f;
    ApplyEndTime();
    return 1;
}

// Save the primary pose relative to the secondary entity or its target part.
// Retail: 0x06f478f0
unsigned char CThornEvent::StartAttachEntity(ThornScene* scene)
{
    // The flags gate nothing here.
    ApplyEndTime();
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return 1;
    CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return 1;

    Transform child;
    TransformSetIdentity(child);
    CThornEntity* secondary = *secondaryEntry;
    CopyPoseWordsForward(&child.translation, secondary->InnerGetPos());
    secondary = *secondaryEntry;
    CopyPoseWordsForward(&child.rotation, secondary->InnerGetOrient());
    if (m_TargetPart != nullptr && m_TargetType != THORN_TARGET_ROOT)
    {
        const int secondaryType = (*secondaryEntry)->GetType();
        if (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE)
        {
            ICompoundControl* compound = (*secondaryEntry)->GetCompoundControl();
            if (compound != nullptr)
            {
                compound->GetHardpointXform(m_TargetType, m_TargetPart, &child);
                const ThornCsys* parent = m_ParentCsys;
                if (parent != nullptr)
                    MulXformByInverseCsys(parent, &child);
            }
        }
    }

    Transform primaryXform;
    TransformSetIdentity(primaryXform);
    CThornEntity* primary = *primaryEntry;
    CopyPoseWordsForward(&primaryXform.translation, primary->InnerGetPos());
    primary = *primaryEntry;
    CopyPoseWordsForward(&primaryXform.rotation, primary->InnerGetOrient());

    // The child is read only after the math engine is acquired.
    Vector transformedPosition;
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Matrix childOrientation;
    Vector childPosition;
    Vector childInversePosition;
    childOrientation = child.rotation;
    childPosition = child.translation;
    math->TransposeTransform(childInversePosition, childOrientation, childPosition);
    transformedPosition = childInversePosition;
    Vector negativePosition;
    // Each Z/Y/X word is stored right after its negation.
    negativePosition.z = -transformedPosition.z;
    negativePosition.y = -transformedPosition.y;
    negativePosition.x = -transformedPosition.x;
    // Raw transpose with integer moves; unlike Transpose9 there is no x87 load/store of the
    // matrix words.
    Transform inverseChild;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            BitCopy(inverseChild.rotation.e[row][column], child.rotation.e[column][row]);
    }
    PackCsysWords(&inverseChild, &inverseChild, &negativePosition);
    Transform result;
    math = AcquireSceneEventMathEngine();
    SceneMathMulTransform(math, &result, &inverseChild, &primaryXform);
    m_AttachXform = result;
    return 1;
}

// Signed key lookup, raw GET capture.
// Retail: 0x06f48d40
unsigned char CThornEvent::StartFogPropAnim(ThornScene* scene)
{
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
    {
        // The SCENE type getter is a plain field read.
        CThornEntity* primary = *primaryEntry;
        primary->CaptureSceneFog();
        // The entity pointer captured before the GET is used.
        std::memcpy(&m_FogCapturePacked, &primary->GetLiveSceneBlob()[THORN_SCENE_WORD_FOG],
                    sizeof(m_FogCapturePacked));
    }
    ApplyEndTime();
    return 1;
}

// Interpolate colour and range. Switch the discrete fog settings only at completion.
// Retail: 0x06f48de0
unsigned char CThornEvent::TickFogPropAnim(int timeMs, ThornScene* scene)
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
            if ((*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
            {
                // Less and unordered skip the discrete fields.
                const bool snapDiscrete = u >= 1.0f;
                CThornEntity* primary = *primaryEntry;
                ThornSceneFogSnapshot out;
                std::memcpy(&out, primary->GetLiveSceneBlob(), sizeof(out));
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
                primary->ApplySceneBlob(&out, 0);
                primary->ApplySceneFog((unsigned char)m_FogMask);
            }
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Retail: 0x06f489a0
unsigned char CThornEvent::StartPsysPropAnim(ThornScene* scene)
{
    // Primary lookup only.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_PSYS)
    {
        primary->CapturePsysSparam();
        m_SparamCapture = primary->GetPsysRuntimeSparam();
    }
    // Flags/duration/start are read after the capture callbacks.
    ApplyEndTime();
    return 1;
}

// Retail: 0x06f491e0
unsigned char CThornEvent::StartReverbPropAnim(ThornScene* scene)
{
    // Primary lookup only.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
    {
        IReverbControl* control = (*primaryEntry)->GetReverbControl();
        if (control != nullptr)
            control->GetReverb(&m_ReverbCapture.Environment, &m_ReverbCapture.Volume,
                               &m_ReverbCapture.Decay, &m_ReverbCapture.Damping);
        else
            m_ReverbCapture = REVERB_CAPTURE_DEFAULTS;
    }
    // Flags/start/duration are read after the GET.
    ApplyEndTime();
    return 1;
}

// Reverb ignores the curve period and preserves the captured values for unmasked fields.
unsigned char CThornEvent::TickReverbPropAnim(int timeMs, ThornScene* scene)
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
                IReverbControl* control = (*primaryEntry)->GetReverbControl();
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
unsigned char CThornEvent::StartAudioPropAnim(ThornScene* scene)
{
    // Primary lookup, THORN_ENTITY_SOUND entities only.
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_SOUND)
    {
        float capturedWords[THORN_AUDIO_SLOT_COUNT];
        primary->CaptureAudioProps(capturedWords);
        std::memcpy(&m_AudioCapture, capturedWords, sizeof(m_AudioCapture));
    }
    ApplyEndTime();
    return 1;
}

// A secondary sound supplies its cached target values. Unmasked fields keep the
// primary sound's current values.
// Retail: 0x06f473a0
unsigned char CThornEvent::TickAudioPropAnim(int timeMs, ThornScene* scene)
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
                std::memcpy(&to, secondary->GetAudio(), sizeof(to)); // no foreign GET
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
            // The entity is read after the curve callback.
            CThornEntity* primary = *primaryEntry;
            const int mask = m_AudioMask;
            ThornAudio8 out;
            std::memcpy(&out, primary->GetAudio(), sizeof(out));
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
            float outWords[THORN_AUDIO_SLOT_COUNT];
            std::memcpy(outWords, &out, sizeof(out));
            primary->ApplyAudioProps(outWords);
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Retail: 0x06f497b0
unsigned char CThornEvent::StartFloorHeightAnim(ThornScene* scene)
{
    // Primary capture, then the secondary lookup.
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry != nullptr && (*primaryEntry)->GetType() == THORN_ENTITY_DEFORMABLE)
    {
        CThornEntity* primary = *primaryEntry;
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
    return 1;
}

// Return nonzero to join the scene's active list. One-shot events can do their
// work here and return zero.
unsigned char CThornEvent::Start(ThornScene* scene, int timeMs)
{
    if (m_NativeEventType == THORN_TYPE_START_IK)
    {
        ApplyEndTime();
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr)
            return 0;
        CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
        if (secondaryEntry == nullptr || primary->GetIkControl() == nullptr)
            return 0;
        Vector pos;
        Matrix orient;
        BuildIkPose(primary, secondaryEntry, &pos, &orient);
        PackIkDesc();
        return ControlStarted(primary->GetIkControl()->StartIk(&m_IkDesc, &pos, &orient));
    }
    if (m_NativeEventType == THORN_TYPE_START_SUB_SCENE)
    {
        ApplyEndTime();
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->GetScriptControl() == nullptr)
            return 0;
        IScriptControl* control = primary->GetScriptControl();
        const __int64 converted = (__int64)m_SubSceneStartTime;
        const unsigned int lowWord = (unsigned int)converted;
        int startValue;
        startValue = (int)lowWord;
        return ControlStarted(control->Start(startValue));
    }
    if (m_NativeEventType == THORN_TYPE_START_PSYS)
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->GetPsysControl() == nullptr)
            return 0;
        return ControlStarted(primary->GetPsysControl()->Start());
    }
    if (&m_Desc == &m_FloorDesc)
        return StartFloorHeightAnim(scene);
    if (&m_Desc == &m_ReverbDesc)
        return StartReverbPropAnim(scene);
    if (&m_Desc == &m_FogDesc)
        return StartFogPropAnim(scene);
    if (&m_Desc == &m_PsysPropDesc)
        return StartPsysPropAnim(scene);
    if (&m_Desc == &m_AudioPropDesc)
        return StartAudioPropAnim(scene);
    // The scene loop rejects event types outside THORN_EVENT_TYPE_MIN..THORN_EVENT_TYPE_MAX
    // before it calls Start, so it never reaches this branch.
    if (m_Type < THORN_EVENT_TYPE_MIN || m_Type > THORN_EVENT_TYPE_MAX)
    {
        ThornFdump("Start attempted on event with unknown type\n");
        return 0;
    }
    if (m_Type == THORN_TYPE_USER_EVENT)
    {
        ApplyEndTime();
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr || primary->GetUserEventControl() == nullptr)
            return 0;
        IUserEventControl* control = primary->GetUserEventControl();
        // m_UserEventDesc is passed directly, not through GetDesc.
        return ControlStarted(control->StartUserEvent(&m_UserEventDesc));
    }
    if (m_Type == THORN_TYPE_CAMERA_PROP_ANIM)
        return StartCameraPropAnim(scene);
    if (m_Type == THORN_TYPE_SPATIAL_PROP_ANIM)
        return StartSpatialPropAnim(scene);
    if (m_Type == THORN_TYPE_ATTACH_ENTITY)
        return StartAttachEntity(scene);
    if (scene == nullptr)
        return 0;

    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    CThornEntity* secondary = nullptr;
    if (m_SecondaryIndex >= 0)
        secondary = scene->EntityAt(m_SecondaryIndex);

    if (m_Type == THORN_TYPE_SET_CAMERA)
        return StartSetCamera(scene);

    if (m_Type == THORN_TYPE_PATH_ANIM)
    {
        // Only the percent delta and end time; the parent Csys is not touched.
        m_PercentDelta = m_StopPercent - m_StartPercent;
        ApplyEndTime();
        return 1;
    }

    if (m_Type == THORN_TYPE_START_MOTION)
    {
        ApplyEndTime();
        if (primary == nullptr || primary->GetCompoundControl() == nullptr)
            return 0;
        // StartMotion gets the whole motion descriptor.
        return ControlStarted(primary->GetCompoundControl()->StartMotion(GetDesc()));
    }

    if (m_Type == THORN_TYPE_START_SOUND)
    {
        ApplyEndTime();
        if (primary == nullptr || primary->GetSoundControl() == nullptr)
            return 0;
        return ControlStarted(primary->GetSoundControl()->StartSound(GetDesc(), timeMs));
    }

    if (m_Type == THORN_TYPE_LIGHT_PROP_ANIM)
    {
        // GET into the entity's light descriptor, copied into m_LightCapture.
        if (primary != nullptr && (primary->GetType() == THORN_ENTITY_LIGHT ||
                                   primary->GetType() == THORN_ENTITY_SCENE))
        {
            primary->CaptureLightProps(&m_LightCapture);
            primary->UnpackLightProps(&m_LightCapture);
        }
        ApplyEndTime();
        return 1;
    }

    if (m_Type == THORN_TYPE_SUBTITLE)
    {
        ISubtitleControl* sub = SubtitleOf(primary);
        if (sub != nullptr)
            sub->ShowSubtitle(m_Strid);
        ApplyEndTime();
        return 1;
    }

    if (m_Type == THORN_TYPE_CONNECT_HARDPOINTS)
    {
        ApplyEndTime();
        if (primary == nullptr || primary->GetCompoundControl() == nullptr)
            return 0;
        return ControlStarted(primary->GetCompoundControl()->ConnectHardpoints(GetDesc()));
    }

    if (m_Type == THORN_TYPE_START_IK)
    {
        // Both lookups and the IIKControl; inverse after the hardpoint;
        // BuildAxisFrame; forward Csys; StartIk. Returns 0 on a miss.
        ApplyEndTime();
        if (primary == nullptr || secondary == nullptr || primary->GetIkControl() == nullptr)
            return 0;
        Vector pos;
        Matrix orient;
        BuildIkPose(primary, &secondary, &pos, &orient);
        // The descriptor, IK fields included.
        return ControlStarted(primary->GetIkControl()->StartIk(GetDesc(), &pos, &orient));
    }

    if (m_Type == THORN_TYPE_START_PSYS)
    {
        // The one Start without the end-time prologue: m_EndTimeMs stays as the descriptor
        // apply left it, StartMs + DurationMs, so a START_PSYS with
        // THORN_FLAG_USE_SCRIPT_DURATION ends at its own start time rather than running
        // unbounded.
        if (primary == nullptr || primary->GetPsysControl() == nullptr)
            return 0;
        return ControlStarted(primary->GetPsysControl()->Start());
    }

    if (m_Type != THORN_TYPE_REVERB_PROP_ANIM)
        return 0;

    // SCENE primaries only: GetReverb; a null control gives REVERB_CAPTURE_DEFAULTS.
    if (primary != nullptr && primary->GetType() == THORN_ENTITY_SCENE)
    {
        if (primary->GetReverbControl() != nullptr)
        {
            primary->GetReverbControl()->GetReverb(&m_ReverbCapture.Environment,
                                                   &m_ReverbCapture.Volume,
                                                   &m_ReverbCapture.Decay,
                                                   &m_ReverbCapture.Damping);
        }
        else
            m_ReverbCapture = REVERB_CAPTURE_DEFAULTS;
    }
    ApplyEndTime();
    return 1;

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

unsigned char CThornEvent::Stop(ThornScene* scene)
{
    // Dispatch on the constructed type, not Type.
    switch (m_NativeEventType)
    {
    case THORN_TYPE_START_MOTION:
    case THORN_TYPE_START_SOUND:
    case THORN_TYPE_START_IK:
    case THORN_TYPE_CONNECT_HARDPOINTS:
    case THORN_TYPE_START_SUB_SCENE:
    case THORN_TYPE_START_PSYS:
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary == nullptr)
            return 0;
        switch (m_NativeEventType)
        {
        case THORN_TYPE_START_MOTION:
            if (primary->GetCompoundControl() != nullptr)
            {
                ICompoundControl* control = primary->GetCompoundControl();
                PackMotionDesc();
                control->StopMotion(&m_MotionDesc);
            }
            break;
        case THORN_TYPE_START_SOUND:
            if (primary->GetSoundControl() != nullptr)
                primary->GetSoundControl()->StopSound(&m_Desc);
            break;
        case THORN_TYPE_START_IK:
            // The secondary lookup comes first, even for negative keys.
            if (scene->EntityAt(m_SecondaryIndex) != nullptr && primary->GetIkControl() != nullptr)
            {
                IIKControl* control = primary->GetIkControl();
                PackIkDesc();
                control->StopIk(&m_IkDesc);
            }
            break;
        case THORN_TYPE_CONNECT_HARDPOINTS:
            if (primary->GetCompoundControl() != nullptr)
            {
                ICompoundControl* control = primary->GetCompoundControl();
                PackConnectDesc();
                control->DisconnectHardpoints(&m_ConnectDesc);
            }
            break;
        case THORN_TYPE_START_SUB_SCENE:
            if (primary->GetScriptControl() != nullptr)
                primary->GetScriptControl()->Stop();
            break;
        case THORN_TYPE_START_PSYS:
            if (primary->GetPsysControl() != nullptr)
                primary->GetPsysControl()->StopEffect();
            break;
        }
        return 0;
    }
    case THORN_TYPE_SUBTITLE:
        DispatchSubtitleControl(scene, false);
        return 0;
    }

    // These Stop handlers return 0 without touching the scene: FOG, REVERB,
    // CAMERA, LIGHT and SET MONITOR.
    if (&m_Desc == &m_FogDesc)
        return 0;
    if (&m_Desc == &m_ReverbDesc)
        return 0;
    if (&m_Desc == &m_CameraDesc)
        return 0;
    if (&m_Desc == &m_LightDesc)
        return 0;
    if (&m_Desc == &m_MonitorCameraDesc)
        return 0;
    if (&m_Desc == &m_AudioPropDesc)
        return 0;
    if (m_Type == THORN_TYPE_USER_EVENT)
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        if (primary != nullptr && primary->GetUserEventControl() != nullptr)
        {
            IUserEventControl* control = primary->GetUserEventControl();
                control->StopUserEvent(&m_UserEventDesc);
        }
        return 0;
    }
    if (scene == nullptr)
        return 0;
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);

    if (m_Type == THORN_TYPE_START_MOTION && primary != nullptr && primary->GetCompoundControl() != nullptr)
        primary->GetCompoundControl()->StopMotion(GetDesc());
    else if (m_Type == THORN_TYPE_START_SOUND && primary != nullptr && primary->GetSoundControl() != nullptr)
        primary->GetSoundControl()->StopSound(&m_Desc);
    else if (m_Type == THORN_TYPE_START_SUB_SCENE && primary != nullptr &&
             primary->GetScriptControl() != nullptr)
        primary->GetScriptControl()->Stop();
    else if (m_Type == THORN_TYPE_START_PSYS && primary != nullptr && primary->GetPsysControl() != nullptr)
        primary->GetPsysControl()->StopEffect();
    else if (m_Type == THORN_TYPE_CONNECT_HARDPOINTS && primary != nullptr &&
             primary->GetCompoundControl() != nullptr)
    {
        primary->GetCompoundControl()->DisconnectHardpoints(GetDesc());
    }
    else if (m_Type == THORN_TYPE_START_IK && primary != nullptr && primary->GetIkControl() != nullptr)
    {
        // Both indices must resolve before IIKControl::StopIk; a missing
        // secondary silently skips the stop.
        if (m_SecondaryIndex >= 0 && scene->EntityAt(m_SecondaryIndex) != nullptr)
            primary->GetIkControl()->StopIk(GetDesc());
    }
    else if (m_Type == THORN_TYPE_SUBTITLE)
    {
        ISubtitleControl* sub = SubtitleOf(primary);
        if (sub != nullptr)
            sub->HideSubtitle(m_Strid);
    }
    return 0;
}

// A secondary camera replaces the script targets with a fresh capture each tick.
// Retail: 0x06f461c0
unsigned char CThornEvent::TickCameraPropAnim(int timeMs, ThornScene* scene)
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
                secondary->CaptureCameraProps(targetValues);
        }
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            // Period-aware progress, whatever Type says by now.
            EvaluateProgressExtended(timeMs, &progress, false);
            // The entry found before the curve callback is reread after it
            // (no fresh lookup); the primary's runtime cache is used, no GET.
            CThornEntity* primary = *primaryEntry;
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
unsigned char CThornEvent::TickPsysPropAnim(int timeMs, ThornScene* scene)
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
                target = secondary->GetPsysRuntimeSparam();
        }
        CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
        if (primaryEntry != nullptr)
        {
            ThornExtendedProgress progress;
            EvaluateProgressExtended(timeMs, &progress, false);
            float scale;
            StoreAnimTValue(&progress, &scale);
            // The primary's type and cache are read after the curve call.
            if ((*primaryEntry)->GetType() == THORN_ENTITY_PSYS)
            {
                CThornEntity* primary = *primaryEntry;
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
unsigned char CThornEvent::TickLightPropAnim(int timeMs, ThornScene* scene)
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
                target = (*secondaryEntry)->RefreshLightProps();
            }
            else if ((*secondaryEntry)->GetType() == THORN_ENTITY_SCENE)
            {
                CThornEntity* secondary = *secondaryEntry;
                secondary->RefreshSceneAmbient();
                std::memcpy(target.Color, secondary->GetLiveSceneBlob(), sizeof(target.Color));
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

        ThornLightProps output = {};
        if ((*primaryEntry)->GetType() == THORN_ENTITY_LIGHT)
            output = (*primaryEntry)->GetLightEntityDescriptor();
        else if ((*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
        {
            // Only the three colour words reach the scene sink; the rest is zeroed.
            std::memcpy(output.Color, (*primaryEntry)->GetLiveSceneBlob(), sizeof(output.Color));
        }
        EvalLightProps(&output, &m_LightCapture, &target, &m_LightMask, &u);
        if ((*primaryEntry)->GetType() == THORN_ENTITY_LIGHT)
            (*primaryEntry)->ApplyLightProps(&output);
        else if ((*primaryEntry)->GetType() == THORN_ENTITY_SCENE)
        {
            unsigned int sceneSnapshot[THORN_SCENE_WORD_COUNT];
            std::memcpy(sceneSnapshot, (*primaryEntry)->GetLiveSceneBlob(), sizeof(sceneSnapshot));
            std::memcpy(sceneSnapshot, output.Color, sizeof(output.Color));
            (*primaryEntry)->ApplySceneBlob(sceneSnapshot, 0xff);
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Apply this tick's share of the remaining motion to the primary's live pose.
// Axis rotation uses the change in angle since the last tick.
// Retail: 0x06f46a40
unsigned char CThornEvent::TickSpatialPropAnim(int timeMs, ThornScene* scene)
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
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        SpatialMatrixToQuaternion(math, m_CaptureQuat, primaryOrientation);

        // The index is reread after the primary math callback.
        CThornEntity** secondaryEntry = m_SecondaryIndex != -1 ? scene->FindEntityEntry(m_SecondaryIndex) : nullptr;
        if (secondaryEntry != nullptr)
        {
            CThornEntity* secondary = *secondaryEntry;
            m_TargetPos = *secondary->InnerGetPos();
            secondary = *secondaryEntry;
            const Matrix* secondaryOrientation = secondary->InnerGetOrient();
            math = AcquireSceneEventMathEngine();
            SpatialMatrixToQuaternion(math, m_TargetQuat, secondaryOrientation);
            if (m_TargetPart != nullptr && m_TargetType != THORN_TARGET_ROOT)
            {
                const int secondaryType = (*secondaryEntry)->GetType();
                // The name is reread after the type getter.
                const char* partName = m_TargetPart;
                if (partName != nullptr &&
                    (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE))
                {
                    ICompoundControl* compound = (*secondaryEntry)->GetCompoundControl();
                    if (compound != nullptr)
                    {
                        Transform hpXform;
                        InitializeEventFrameWords(&hpXform.rotation);
                        std::memset(&hpXform.translation, 0, sizeof(float) * 3);
                        compound->GetHardpointXform(m_TargetType, partName, &hpXform);
                        const ThornCsys* parent = m_ParentCsys;
                        if (parent != nullptr)
                            MulXformByInverseCsys(parent, &hpXform);
                        // All 12 words are copied and the quaternion rebuilt
                        // even without a parent; the Genresult is ignored.
                        m_TargetOrient = hpXform.rotation;
                        m_TargetPos = hpXform.translation;
                        math = AcquireSceneEventMathEngine();
                        SpatialMatrixToQuaternion(math, m_TargetQuat, &m_TargetOrient);
                    }
                }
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
unsigned char CThornEvent::TickAttachEntity(int timeMs, ThornScene* scene)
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
    Copy3(&child.translation, secondary->InnerGetPos());
    secondary = *secondaryEntry;
    Copy9(&child.rotation, secondary->InnerGetOrient());
    if (m_TargetPart != nullptr && m_TargetType != THORN_TARGET_ROOT)
    {
        const int secondaryType = (*secondaryEntry)->GetType();
        if (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE)
        {
            ICompoundControl* compound = (*secondaryEntry)->GetCompoundControl();
            if (compound != nullptr)
            {
                compound->GetHardpointXform(m_TargetType, m_TargetPart, &child);
                const ThornCsys* parent = m_ParentCsys;
                if (parent != nullptr)
                    MulXformByInverseCsys(parent, &child);
            }
        }
    }
    if ((m_Desc.Flags & THORN_FLAG_PARENT_CHILD) != 0)
    {
        Transform result;
        SceneMathMulTransform(AcquireSceneEventMathEngine(), &result, &child, &m_AttachXform);
        if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0)
            (*primaryEntry)->InnerSetPos(&result.translation);
        if ((m_Desc.Flags & THORN_FLAG_ORIENTATION) != 0)
            (*primaryEntry)->InnerSetOrient(&result.rotation);
    }
    else
    {
        if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0)
        {
            Vector offset;
            Copy3(&offset, &m_PathOffset);
            if ((m_Desc.Flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
            {
                Vector rotated;
                SceneMathRotate(AcquireSceneEventMathEngine(), &rotated, &child, &offset);
                Copy3(&offset, &rotated);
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
                SceneMathMulTransform(AcquireSceneEventMathEngine(), &result, &child, &m_AttachXform);
                (*primaryEntry)->InnerSetOrient(&result.rotation);
            }
            else
                (*primaryEntry)->InnerSetOrient(&child.rotation);
        }
        else if ((m_Desc.Flags & THORN_FLAG_LOOK_AT) != 0)
        {
            Vector offset;
            Copy3(&offset, &m_PathOffset);
            if ((m_Desc.Flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
            {
                Vector rotated;
                SceneMathRotate(AcquireSceneEventMathEngine(), &rotated, &child, &offset);
                Copy3(&offset, &rotated);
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
unsigned char CThornEvent::TickPathAnim(int timeMs, ThornScene* scene)
{
    CThornEntity** primaryEntry = scene->FindEntityEntry(m_PrimaryIndex);
    if (primaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
    if (secondaryEntry == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);
    CThornEntity* secondary = *secondaryEntry;
    if (secondary->GetMotionPath() == nullptr)
        return IsStillRunning(timeMs, m_EndTimeMs);

    // PATH's progress is EvaluateControlBackedCurve; its extended result is stored once.
    const float percent = EvaluateControlBackedCurve(m_PercentDelta, timeMs);
    Vector position;
    Matrix orientation;
    CThornEntity* primary = *primaryEntry;
    Copy3(&position, primary->InnerGetPos());
    primary = *primaryEntry;
    Copy9(&orientation, primary->InnerGetOrient());

    Vector pathVector;
    if ((m_Desc.Flags & THORN_FLAG_POSITION) != 0 &&
        secondary->GetMotionPath()->GetPositionAt(percent, &pathVector) == GR_OK)
    {
        Transform pathXform;
        TransformSetIdentity(pathXform);
        Copy9(&pathXform.rotation, secondary->InnerGetOrient());
        Copy3(&pathXform.translation, secondary->InnerGetPos());
        Vector offsetPosition;
        // Offsets are read after both getters; Z/Y/X stores.
        AddAttachOffset(&offsetPosition, &pathVector, &m_PathOffset, true);
        Vector worldPosition;
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        SceneMathTransform(math, &worldPosition, &pathXform, &offsetPosition);
        Copy3(&position, &worldPosition);
    }
    if ((m_Desc.Flags & THORN_FLAG_ORIENTATION) != 0)
    {
        if ((m_Desc.Flags & THORN_FLAG_LOOK_AT) != 0)
        {
            if (secondary->GetMotionPath()->GetTangentAt(percent, &pathVector) == GR_OK)
            {
                Transform pathXform;
                TransformSetIdentity(pathXform);
                Copy9(&pathXform.rotation, secondary->InnerGetOrient());
                Vector rotated;
                CI3DMathEngine* math = AcquireSceneEventMathEngine();
                SceneMathRotate(math, &rotated, &pathXform, &pathVector);
                Copy3(&pathVector, &rotated);
                BuildAxisFrame(&orientation, &pathVector,
                               (unsigned)m_LookAtFrontAxis,
                               (unsigned)m_LookAtUpAxis, m_SceneFrontAxis, m_SceneUpAxis);
            }
        }
        else
        {
            Quaternion quaternionWords;
            if (secondary->GetMotionPath()->GetOrientationAt(percent, &quaternionWords) == GR_OK)
            {
                Quaternion quat = quaternionWords;
                Matrix pathMatrix;
                CI3DMathEngine* math = AcquireSceneEventMathEngine();
                math->QuaternionToMatrix(pathMatrix, quat);
                // The getter's result pointer is kept across the next acquire.
                const Matrix* secondaryMatrix = secondary->InnerGetOrient();
                math = AcquireSceneEventMathEngine();
                Matrix combined;
                SceneMathMulMatrix(math, &combined, secondaryMatrix, &pathMatrix);
                Copy9(&orientation, &combined);
            }
        }
    }
    (*primaryEntry)->InnerSetOrient(&orientation);
    (*primaryEntry)->InnerSetPos(&position);
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// A secondary entity supplies the target height from its Y coordinate. Update the
// cached result only after sending it to the compound control.
unsigned char CThornEvent::TickFloorHeightAnim(int timeMs, ThornScene* scene)
{
    // FLOOR's progress slot does not follow Type.
    ThornExtendedProgress progress;
    EvaluateProgressExtended(timeMs, &progress, false);
    float scale;
    FloorWrapScale(&progress, &scale);
    CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
    if (primary != nullptr)
    {
        ICompoundControl* captureControl = primary->GetCompoundControl();
        if (captureControl != nullptr)
            captureControl->GetFloorHeight(&m_FloorCapture);
        else
            m_FloorCapture = primary->GetFloorHeight();
        // The secondary ID is read after the primary GET callback.
        if (m_SecondaryIndex != -1)
        {
            CThornEntity** secondaryEntry = scene->FindEntityEntry(m_SecondaryIndex);
            if (secondaryEntry != nullptr)
            {
                CThornEntity* secondary = *secondaryEntry;
                m_FloorTarget = secondary->InnerGetPos()->y;
                if (m_TargetPart != nullptr && m_TargetType != THORN_TARGET_ROOT)
                {
                    const int secondaryType = (*secondaryEntry)->GetType();
                    if (m_TargetPart != nullptr &&
                        (secondaryType == THORN_ENTITY_COMPOUND || secondaryType == THORN_ENTITY_DEFORMABLE))
                    {
                        ICompoundControl* hardpointControl = (*secondaryEntry)->GetCompoundControl();
                        if (hardpointControl != nullptr)
                        {
                            Transform hardpoint;
                            MatrixSetIdentity(hardpoint.rotation);
                            std::memset(&hardpoint.translation, 0, 3 * sizeof(float));
                            hardpointControl->GetHardpointXform(m_TargetType, m_TargetPart, &hardpoint);
                            // One parent read serves both math calls.
                            const ThornCsys* parent = m_ParentCsys;
                            if (parent != nullptr)
                                TransformFloorHardpoint(parent, &hardpoint);
                            m_FloorTarget = hardpoint.translation.y;
                        }
                    }
                }
            }
        }
        // The primary pointer from before the callbacks is used.
        ICompoundControl* outputControl = primary->GetCompoundControl();
        if (outputControl != nullptr)
        {
            float height;
            InterpolateFloorHeight(&m_FloorCapture, &m_FloorTarget, &scale, &height);
            outputControl->SetFloorHeight(height);
            primary->SetFloorHeight(height);
        }
    }
    return IsStillRunning(timeMs, m_EndTimeMs);
}

// Apply the event's update before testing its end time, including on the last tick.
unsigned char CThornEvent::StillRunning(int timeMs, ThornScene* scene)
{
    const int eventType = m_NativeEventType != 0 ? m_NativeEventType : m_Type;
    if (eventType == THORN_TYPE_LIGHT_PROP_ANIM)
        return TickLightPropAnim(timeMs, scene);
    if (eventType == THORN_TYPE_START_IK)
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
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
    // These ticks only test the end time: no lookup, no curve call.
    if (eventType == THORN_TYPE_START_MOTION || eventType == THORN_TYPE_START_SOUND ||
        eventType == THORN_TYPE_CONNECT_HARDPOINTS || eventType == THORN_TYPE_START_SUB_SCENE ||
        eventType == THORN_TYPE_START_PSYS || eventType == THORN_TYPE_SUBTITLE)
        return IsStillRunning(timeMs, m_EndTimeMs);
    // USER_EVENT's tick only tests the end time.
    if (m_UserDescriptorOwner)
        return IsStillRunning(timeMs, m_EndTimeMs);
    // SET MONITOR is one-shot; its tick returns 0.
    if (&m_Desc == &m_MonitorCameraDesc)
        return 0;
    if (m_FloorEventOwner)
        return TickFloorHeightAnim(timeMs, scene);
    if (&m_Desc == &m_ReverbDesc)
        return TickReverbPropAnim(timeMs, scene);
    if (&m_Desc == &m_FogDesc)
        return TickFogPropAnim(timeMs, scene);
    if (&m_Desc == &m_PsysPropDesc)
        return TickPsysPropAnim(timeMs, scene);
    if (&m_Desc == &m_AudioPropDesc)
        return TickAudioPropAnim(timeMs, scene);
    if (m_Type == THORN_TYPE_CAMERA_PROP_ANIM)
        return TickCameraPropAnim(timeMs, scene);
    if (m_Type == THORN_TYPE_PSYS_PROP_ANIM)
        return TickPsysPropAnim(timeMs, scene);
    if (m_Type == THORN_TYPE_SPATIAL_PROP_ANIM)
        return TickSpatialPropAnim(timeMs, scene);
    if (m_Type == THORN_TYPE_ATTACH_ENTITY)
        return TickAttachEntity(timeMs, scene);
    if (m_Type == THORN_TYPE_PATH_ANIM)
        return TickPathAnim(timeMs, scene);
    if (scene != nullptr)
    {
        CThornEntity* primary = scene->EntityAt(m_PrimaryIndex);
        CThornEntity* secondary = m_SecondaryIndex >= 0 ? scene->EntityAt(m_SecondaryIndex) : nullptr;
        // FOG skips the curve callback when its mask is zero.
        const bool skipCurve = m_Type == THORN_TYPE_FOG_PROP_ANIM &&
            (m_FogMask == 0 || primary == nullptr);
        ThornExtendedProgress progress;
        float u = 0.0f;
        if (!skipCurve)
        {
            EvaluateAnimT(timeMs, &progress);
            u = StoreAnimT(&progress);
        }

        if (m_Type == THORN_TYPE_START_IK && primary != nullptr && secondary != nullptr &&
                 primary->GetIkControl() != nullptr)
        {
            // Same pose build as Start, then IIKControl::UpdateIk.
            Vector pos;
            Matrix orient;
            BuildIkPose(primary, &secondary, &pos, &orient);
            primary->GetIkControl()->UpdateIk(GetDesc(), &pos, &orient);
        }
        else if (m_Type == THORN_TYPE_REVERB_PROP_ANIM && m_ReverbMask != 0 && primary != nullptr &&
                 primary->GetReverbControl() != nullptr && primary->GetType() == THORN_ENTITY_SCENE)
        {
            // No secondary; the environment snaps at U >= 1; volume, decay and damping lerp.
            ThornReverb4 const to = m_ReverbTarget;
            ThornReverb4 out = m_ReverbCapture;
            if (u >= 1.0f && (m_ReverbMask & THORN_REVERB_BIT_ENVIRONMENT) != 0)
                out.Environment = to.Environment;
            if ((m_ReverbMask & THORN_REVERB_BIT_VOLUME) != 0)
                out.Volume = m_ReverbCapture.Volume + (to.Volume - m_ReverbCapture.Volume) * u;
            if ((m_ReverbMask & THORN_REVERB_BIT_DECAY) != 0)
                out.Decay = m_ReverbCapture.Decay + (to.Decay - m_ReverbCapture.Decay) * u;
            if ((m_ReverbMask & THORN_REVERB_BIT_DAMPING) != 0)
                out.Damping = m_ReverbCapture.Damping + (to.Damping - m_ReverbCapture.Damping) * u;
            primary->GetReverbControl()->SetReverb(out.Environment, out.Volume, out.Decay,
                                                   out.Damping);
        }

    }

    return IsStillRunning(timeMs, m_EndTimeMs);
}
