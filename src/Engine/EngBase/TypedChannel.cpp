// The typed animation channels: scalar, vector, quaternion and position+quaternion channels with
// their play-header binding, interpolation, ticking, sampling and overlay handling.
//
// The mixer and the engine create channels through NewTypedChannelWithOwner and
// NewTypedChannelWithArchetype.
//
// Retail: EngBase.dll, the typed channel classes.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Decomp/BitCast.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <new>

bool IsTypedChannelType(unsigned long type)
{
    return type == TYPED_TYPE_SCALAR || type == TYPED_TYPE_VECTOR || type == TYPED_TYPE_QUAT ||
           type == TYPED_TYPE_POS_QUAT || type == TYPED_TYPE_BASE;
}


// Retail: 0x0661af30
void CTypedChannel::BindHeader(const ChannelPlayHeader* header)
{
    LoopFlags = header->LoopFlags;
    Rate = header->Rate;
    Scale = header->Scale;
    TranslationScale = header->TranslationScale;
    SetTime(header->StartTime);
    PlayFlags &= ~(CHANNEL_STATE_POSE_APPLIED | CHANNEL_STATE_AT_END);
}

// Helpers local to this file.
namespace
{
    void TypedCopyVec3(float* dest, const Vector& source)
    {
        dest[0] = source.x;
        dest[1] = source.y;
        dest[2] = source.z;
    }
} // namespace

// Sets the reference frame of an object channel. With a start time other than 0 and without
// LOOP_FLAG_BIND_AS_AT_START, the frame is moved so that the sample at that time gives the
// requested position.
void CPosQuatTypedChannel::BindHeader(const ChannelPlayHeader* header)
{
    CTypedChannel::BindHeader(header);
    if (BindOut.Kind != BIND_KIND_OBJECT)
    {
        MatrixSetIdentity(m_Orientation);
        m_Delta = {0.0f, 0.0f, 0.0f};
        return;
    }
    const Transform* block = header->PlayTransform;
    const InstanceIndex instance = BindOut.Instance;
    if (header->StartTime == 0.0f || (header->LoopFlags & LOOP_FLAG_BIND_AS_AT_START) != 0)
    {
        if (block != nullptr)
        {
            m_Orientation = block->rotation;
            m_Delta = block->translation;
            return;
        }
        const Matrix* orient = g_AnimEngine->GetInstanceOrientation(instance);
        m_Orientation = *orient;
        const Vector* position = g_AnimEngine->GetInstancePosition(instance);
        m_Delta = *position;
        return;
    }
    const unsigned char* keyA = nullptr;
    const unsigned char* keyB = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(Time, &keyA, &keyB, &alpha);
    float pose[MIX_KIND_POS_QUAT];
    Interpolate(pose, (const float*)keyA, (const float*)keyB, (double)alpha);
    const PosQuatSample sample = BitCast<PosQuatSample>(pose);
    const double factor = (double)TranslationScale * (double)Scale;
    Vector pos;
    pos.x = (float)((double)sample.Pos.x * factor);
    pos.y = (float)((double)sample.Pos.y * factor);
    pos.z = (float)((double)sample.Pos.z * factor);
    Vector xformed;
    if (block != nullptr)
    {
        m_Orientation = block->rotation;
        xformed = RotateVector(m_Orientation, pos);
        m_Delta.x = block->translation.x - xformed.x;
        m_Delta.y = block->translation.y - xformed.y;
        m_Delta.z = block->translation.z - xformed.z;
    }
    else
    {
        Matrix const quatMatrix = QuaternionToMatrix(sample.Quat);
        Matrix transposed;
        transposed.e[0][0] = quatMatrix.e[0][0];
        transposed.e[0][1] = quatMatrix.e[1][0];
        transposed.e[0][2] = quatMatrix.e[2][0];
        transposed.e[1][0] = quatMatrix.e[0][1];
        transposed.e[1][1] = quatMatrix.e[1][1];
        transposed.e[1][2] = quatMatrix.e[2][1];
        transposed.e[2][0] = quatMatrix.e[0][2];
        transposed.e[2][1] = quatMatrix.e[1][2];
        transposed.e[2][2] = quatMatrix.e[2][2];
        const Matrix* orient = g_AnimEngine->GetInstanceOrientation(instance);
        m_Orientation = MultiplyMatrices(*orient, transposed);
        xformed = RotateVector(m_Orientation, pos);
        const Vector* position = g_AnimEngine->GetInstancePosition(instance);
        m_Delta.x = position->x - xformed.x;
        m_Delta.y = position->y - xformed.y;
        m_Delta.z = position->z - xformed.z;
    }
}

// False when the size of the channel's values does not fit the target. The binding is stored in any
// case. A channel with an owner fits every target.
// Retail: 0x0661adc0
bool CTypedChannel::BindMap(const ChannelBinding* binding, long mixerKey)
{
    BindOut = *binding;
    MixerRoot = mixerKey;
    if (Owner != nullptr)
        return true;
    unsigned long flags = 0;
    Archetype->GetFlags(&flags);
    const unsigned long bytes = ChannelFrameBytes(flags);
    if (BindOut.Kind == BIND_KIND_JOINT && g_AnimEngine != nullptr)
    {
        EngineJointBlock* relative = g_AnimEngine->GetInstanceRelative(BindOut.Instance);
        unsigned long count = 0;
        if (relative != nullptr)
            count = JointStateOf(relative->Type).Count;
        return count * sizeof(float) == bytes;
    }
    if (BindOut.Kind == BIND_KIND_ROOT)
        return flags == CHANNEL_FLAG_SCALAR_ONLY;
    return bytes == sizeof(PosQuatSample);
}

// The joint type is needed for the interpolation of revolute angles.
// Retail: 0x0661b830
bool CScalarTypedChannel::BindMap(const ChannelBinding* binding, long mixerKey)
{
    const bool bound = CTypedChannel::BindMap(binding, mixerKey);
    if (bound)
    {
        EngineJointBlock* relative = g_AnimEngine->GetInstanceRelative(binding->Instance);
        if (relative != nullptr)
            m_JointType = relative->Type;
    }
    return bound;
}

unsigned long CTypedChannel::GetType() const
{
    return TYPED_TYPE_BASE;
}

// Retail: 0x0661b870
unsigned long CScalarTypedChannel::GetType() const
{
    return TYPED_TYPE_SCALAR;
}

// Retail: 0x0661d040
unsigned long CVectorTypedChannel::GetType() const
{
    return TYPED_TYPE_VECTOR;
}

// Retail: 0x0661b940
unsigned long CQuatTypedChannel::GetType() const
{
    return TYPED_TYPE_QUAT;
}

// A revolute joint turns the shorter way when the angles differ by more than pi.
// Retail: 0x0661b8a0
void CScalarTypedChannel::InterpolatePose(float* out, const float* a, const float* b, double alpha)
{

    const double left = a[0];
    const double right = b[0];
    double sum = 0.0;

    if (m_JointType == JOINT_TYPE_REV)
    {
        const double delta = right - left;
        const double negPi = (double)-PI_FLOAT;
        const double pi = (double)PI_FLOAT;
        const double twoPi = (double)TWO_PI_FLOAT;
        double target = right;
        if (delta < negPi)
            target = right + twoPi;
        else if (delta > pi)
            target = right - twoPi;
        sum = (target - left) * alpha + left;
    }
    else
        sum = (right - left) * alpha + left;
    out[0] = (float)sum;
    out[0] = Scale * out[0];

}

// Scale is applied as a blend from the identity.
// Retail: 0x0661b950
void CQuatTypedChannel::InterpolatePose(float* out, const float* left, const float* right, double alpha)
{
    Quaternion rightCopy = {right[0], right[1], right[2], right[3]};
    Quaternion leftCopy = {left[0], left[1], left[2], left[3]};
    Quaternion const result = BlendQuaternions(leftCopy, rightCopy, (float)alpha);
    out[0] = result.w;
    out[1] = result.x;
    out[2] = result.y;
    out[3] = result.z;
    if (BitCast<unsigned long>(Scale) == BitCast<unsigned long>(1.0f))
        return;
    const Quaternion identity = {1.0f, 0.0f, 0.0f, 0.0f};
    leftCopy = BlendQuaternions(identity, result, Scale);
    out[0] = leftCopy.w;
    out[1] = leftCopy.x;
    out[2] = leftCopy.y;
    out[3] = leftCopy.z;
}

// Retail: 0x0661cfa0
void CVectorTypedChannel::InterpolatePose(float* out, const float* a, const float* b, double alpha)
{
    const double d0 = (double)(b[0]) - (double)(a[0]);
    const double d1 = (double)(b[1]) - (double)(a[1]);
    const float d2 = (float)((double)(b[2]) - (double)(a[2]));
    const float blend = (float)alpha;
    const float t0 = (float)(d0 * (double)blend);
    const double t1 = d1 * (double)blend;
    const double t2 = (double)d2 * (double)blend;
    const float out0 = (float)((double)t0 + (double)(a[0]));
    const float out1 = (float)(t1 + (double)(a[1]));
    const float out2 = (float)(t2 + (double)(a[2]));
    out[0] = out0;
    out[1] = out1;
    out[2] = out2;
    const double factor = (double)TranslationScale * (double)Scale;
    out[0] = (float)(factor * (double)(out[0]));
    out[1] = (float)(factor * (double)(out[1]));
    out[2] = (float)(factor * (double)(out[2]));
}

// Retail: 0x0661b810
void CTypedChannel::Apply(const float* left, const float* right, double alpha)
{
    (void)left;
    (void)right;
    (void)alpha;
}

// Retail: 0x0661b820
void CTypedChannel::Interpolate(float* out, const float* left, const float* right, double alpha)
{
    (void)out;
    (void)left;
    (void)right;
    (void)alpha;
}

// Retail: 0x0661b820
void CTypedChannel::InterpolatePose(float* out, const float* left, const float* right, double alpha)
{
    (void)out;
    (void)left;
    (void)right;
    (void)alpha;
}

void CTypedChannel::CopySampled(float* out)
{
    (void)out;
}

void CTypedChannel::TouchMapped(Vector* outPos, Vector* outSampledPos)
{
    (void)outPos;
    (void)outSampledPos;
}

// Retail: 0x06612170
void CTypedChannel::Step(Vector* out, float dt)
{
    (void)dt;
    if (out == nullptr)
        return;
    *out = {0.0f, 0.0f, 0.0f};
}

// Start, end and resume are valid for every channel, also without an archetype.
// Retail: 0x0661af70
unsigned long DACOM_API CTypedChannel::TimePlayable(const float* time)
{
    const unsigned long bits = BitCast<unsigned long>(*time);
    if (bits == BitCast<unsigned long>(CHANNEL_TIME_END))
        return 1;
    if (*time == 0.0f)
        return 1;
    if (bits == BitCast<unsigned long>(CHANNEL_TIME_RESUME))
        return 1;
    float duration = 0.0f;
    Archetype->GetDuration(&duration);
    if (!(*time <= duration))
        return 0;
    if (!(*time >= 0.0f))
        return 0;
    return 1;
}

// Retail: 0x0661ad90
unsigned long DACOM_API CTypedChannel::TryBindIfTimeValid(const ChannelPlayHeader* header)
{
    const unsigned long ok = TimePlayable(&header->StartTime);
    if (ok != 0)
        BindHeader(header);
    return ok;
}

// Applies the value at the current time, or, for a channel at its end, the last value in the
// direction of play. The time does not advance.
// Retail: 0x0661b070
void CTypedChannel::ApplyFromArchetype()
{
    PlayFlags |= CHANNEL_STATE_POSE_APPLIED;
    if (Archetype == nullptr)
        return;
    unsigned long flags = 0;
    Archetype->GetFlags(&flags);
    if (flags == CHANNEL_FLAG_SCALAR_ONLY)
        return;
    float time = this->Time;
    if ((PlayFlags & CHANNEL_STATE_AT_END) != 0)
    {
        if (Rate < 0.0f)
            time = 0.0f;
        else
        {
            float duration = 0.0f;
            Archetype->GetDuration(&duration);
            time = duration;
        }
    }
    const unsigned char* left = nullptr;
    const unsigned char* right = nullptr;
    float alpha = 0.0f;
    // Without a frame for this time the channel keeps its value.
    if (Archetype->Sample(time, &left, &right, &alpha) != GR_OK)
        return;
    Apply((const float*)left,
                                     (const float*)right, alpha);
}

// Helpers local to this file.
namespace
{
    // The archetype also counts keys that did not fit; only the stored ones count here.
    void AppendEventKeys(IChannelArchetype* archetype, ChannelKeyBatch& batch, float start, float end)
    {
        const unsigned long capacity = (unsigned long)std::size(batch.Keys);
        if (batch.Count == capacity)
            return;
        const unsigned long room = capacity - batch.Count;
        unsigned long found = 0;
        if (start == end)
            archetype->CollectAt(start, &batch.Keys[batch.Count], room, &found);
        else
            archetype->CollectRange(start, end, &batch.Keys[batch.Count], room, &found);
        batch.Count += found < room ? found : room;
    }
} // namespace

// Collects keys in playback order. The time advances also when the batch is full.
// Retail: 0x0661b120
unsigned long CTypedChannel::Collect(float t0, float t1, ChannelKeyBatch& batch)
{
    float duration = 0.0f;
    Archetype->GetDuration(&duration);
    bool includeStart = true;
    for (;;)
    {
        const bool forward = !(Rate < 0.0f);
        const bool wrap = forward ? !(t1 < duration || t1 != t1) : t1 <= 0.0f;
        const float span = forward ? (float)((double)duration - t0) : -t0;
        const float end = wrap ? (float)((double)span + t0) : t1;
        if (includeStart)
            AppendEventKeys(Archetype, batch, t0, t0);
        if (t0 != end)
        {
            AppendEventKeys(Archetype, batch, t0, end);
            AppendEventKeys(Archetype, batch, end, end);
        }
        if (!wrap)
        {
            Time = t1;
            return 0;
        }

        // A duration of 0, or one too small to change the time, would never end the loop.
        if (!(duration > 0.0f))
            break;
        if ((LoopFlags & LOOP_FLAG_LOOP) != 0)
        {
            const float next = forward ? (float)((double)t1 - duration) : (float)((double)duration + t1);
            if (next == t1)
                break;
            t0 = forward ? 0.0f : duration;
            t1 = next;
        }
        else if ((LoopFlags & LOOP_FLAG_PING_PONG) != 0)
        {
            const float turn = forward ? duration : 0.0f;
            const float next = (float)((double)turn - t1);
            if (forward && next == -t1)
                break;
            Rate = -Rate;
            t0 = turn;
            t1 = next;
            includeStart = false;
        }
        else
            break;
    }
    Time = Rate < 0.0f ? 0.0f : duration;
    PlayFlags |= CHANNEL_STATE_AT_END;
    return 1;
}

// The owner applies the time and returns the result of the tick.
unsigned long CTypedChannel::TickOwner(float newTime)
{
    float* sampled = GetSampled();
    IChannelOwner* owner = this->Owner;
    return (unsigned long)(owner->Apply(
        sampled, (unsigned long)((size_t)this),
        BindDesc(), newTime));
}

// Sends the keys between oldTime and Time to the sink.
unsigned long CTypedChannel::DeliverEventKeys(float oldTime)
{
    ChannelKeyBatch batch;
    batch.Count = 0;
    const unsigned long result = Collect(oldTime, Time, batch);
    if (batch.Count != 0 && BindOut.Sink != nullptr)
        BindOut.Sink->OnKeys((unsigned long)((size_t)this), BindOut.SinkContext, &batch);
    return result;
}

// Past the end of a looping channel: an object channel first shows its last frame, which the sink
// receives. Then the channel starts again, frac into the next pass.
void CTypedChannel::WrapLoop(float dt, float duration, float frac, unsigned long loop)
{
    Transform frame;
    Matrix rebuilt;
    if (BindOut.Kind == BIND_KIND_OBJECT)
    {
        const bool last = !(Rate < 0.0f);
        const unsigned char* frameData = nullptr;
        Archetype->GetFrame(last, &frameData);
        Apply(
            (const float*)frameData,
            (const float*)frameData,
            (double)dt);
        // Only position and orientation channels can be bound to an object.
        CPosQuatTypedChannel* pose = static_cast<CPosQuatTypedChannel*>(this);
        frame.translation = pose->GetAppliedPos();
        rebuilt = QuaternionToMatrix(pose->GetAppliedQuat());
        frame.rotation = rebuilt;
        IChannelSink* sink = BindOut.Sink;
        if (sink != nullptr)
        {
            sink->OnLoop((unsigned long)((size_t)this),
                             &frame,
                             BindOut.SinkContext);
        }
    }
    float startTime = 0.0f;
    if (Rate < 0.0f)
        startTime = duration;
    ChannelPlayHeader header;
    header.StartTime = startTime;
    header.LoopFlags = loop;
    header.Rate = Rate;
    header.BlendDuration = 0.0f;
    header.Scale = Scale;
    header.TranslationScale = TranslationScale;
    header.PlayTransform = BindOut.Kind == BIND_KIND_OBJECT ? &frame : nullptr;
    BindHeader(&header);
    if (duration != 0.0f)
    {
        if (Rate < 0.0f)
            Time = (float)((double)duration - frac);
        else
            Time = frac;
    }
}

// Past the end of a ping-pong channel: it continues frac into the next pass, in the other direction
// when the number of whole passes is even.
void CTypedChannel::WrapPingPong(float duration, float frac, unsigned long wraps,
                                 unsigned long loop)
{
    // A channel with one frame stays on it.
    if (duration == 0.0f)
        frac = 0.0f;
    float newRate = Rate;
    if ((wraps & 1) == 0)
        newRate = -newRate;
    float startTime = frac;
    if (newRate < 0.0f)
        startTime = (float)((double)duration - frac);
    ChannelPlayHeader header;
    header.StartTime = startTime;
    header.LoopFlags = loop;
    header.Rate = newRate;
    header.BlendDuration = 0.0f;
    header.Scale = Scale;
    header.TranslationScale = TranslationScale;
    header.PlayTransform = nullptr;
    BindHeader(&header);
}

// Stops the channel at its end. Returns 1 unless something has applied a pose since.
unsigned long CTypedChannel::StopAtEnd(float duration)
{
    Time = Rate < 0.0f ? 0.0f : duration;
    PlayFlags |= CHANNEL_STATE_AT_END;
    if ((PlayFlags & CHANNEL_STATE_POSE_APPLIED) == 0)
        return 1;
    return 0;
}

// Advances the channel by dt * Rate and applies the value. Returns 1 when the channel reaches its
// end without a repeat and nothing has applied a pose since. For a channel with an owner the
// result is the owner's.
// Retail: 0x0661b420
unsigned long CTypedChannel::Tick(float dt)
{
    PlayFlags |= CHANNEL_STATE_TICKED;
    if ((PlayFlags & (CHANNEL_STATE_POSE_APPLIED | CHANNEL_STATE_AT_END)) != 0)
        return 0;

    const float oldTime = Time;
    const float newTime = (float)((double)dt * Rate + Time);
    Time = newTime;

    if (this->Owner != nullptr)
        return TickOwner(newTime);

    unsigned long flags = 0;
    Archetype->GetFlags(&flags);
    if (flags == CHANNEL_FLAG_SCALAR_ONLY)
        return DeliverEventKeys(oldTime);

    unsigned long result = 0;
    float duration = 0.0f;
    Archetype->GetDuration(&duration);
    const double remaining = Rate < 0.0f
                                 ? (double)Time
                                 : (double)duration - Time;
    if (remaining <= 0.0)
    {
        // Whole passes beyond the first end. A step that ends exactly there has none, and still
        // turns a ping-pong channel around.
        unsigned long wraps = 0;
        if (duration != 0.0f)
        {
            const long low = (long)((long long)(remaining / duration));
            wraps = (unsigned long)((low ^ (low >> 31)) - (low >> 31));
        }
        const float frac = (float)(std::fabs(remaining) -
                                              (double)wraps * duration);
        const unsigned long loop = LoopFlags;
        if ((loop & LOOP_FLAG_LOOP) != 0)
            WrapLoop(dt, duration, frac, loop);
        else if ((loop & LOOP_FLAG_PING_PONG) != 0)
            WrapPingPong(duration, frac, wraps, loop);
        else
            result = StopAtEnd(duration);
    }

    const unsigned char* left = nullptr;
    const unsigned char* right = nullptr;
    float alpha = 0.0f;
    // Without a frame for this time the channel keeps its value.
    if (Archetype->Sample(Time, &left, &right, &alpha) != GR_OK)
        return result;
    Apply((const float*)left,
                                     (const float*)right,
                                     (double)alpha);
    return result;
}

// Moves the reference frame so that the current sample is at the requested position.
// Retail: 0x0661caf0
void CPosQuatTypedChannel::SetOverlayPos(const Vector* target)
{
    if (BindOut.Kind != BIND_KIND_OBJECT)
        return;
    const float* keyA = nullptr;
    const float* keyB = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(Time, (const unsigned char**)(&keyA),
                            (const unsigned char**)(&keyB), &alpha);
    const double d0 = (double)(keyB[0]) - (double)(keyA[0]);
    const double d1 = (double)(keyB[1]) - (double)(keyA[1]);
    const float d2 = keyB[2] - keyA[2];
    const float v0 = (float)(d0 * (double)alpha);
    const float p0 = v0 + keyA[0];
    const float p1 = (float)(d1 * (double)alpha + (double)(keyA[1]));
    const double p2 = (double)d2 * (double)alpha + (double)(keyA[2]);
    const float p0Scaled = p0 * Scale;
    const float p1Scaled = p1 * Scale;
    const double p2Scaled = p2 * (double)Scale;
    Vector pos = {p0Scaled * TranslationScale, p1Scaled * TranslationScale, (float)(p2Scaled * (double)TranslationScale)};
    Vector const xformed = RotateVector(m_Orientation, pos);
    m_Delta.x = target->x - xformed.x;
    m_Delta.y = target->y - xformed.y;
    m_Delta.z = target->z - xformed.z;
    m_AppliedPos = *target;
}

// Out can be the same array as an input, so both inputs are copied first.
// Retail: 0x0661d460, 0x0661bc80
void MixerBlendPosQuat(float* out, const float* left, const float* right, double alpha)
{
    PosQuatSample a;
    PosQuatSample b;
    std::memcpy(&a, left, sizeof(a));
    std::memcpy(&b, right, sizeof(b));
    PosQuatSample pose;
    pose.Pos.x = (float)(((double)b.Pos.x - a.Pos.x) * alpha + a.Pos.x);
    pose.Pos.y = (float)(((double)b.Pos.y - a.Pos.y) * alpha + a.Pos.y);
    pose.Pos.z = (float)(((double)b.Pos.z - a.Pos.z) * alpha + a.Pos.z);
    pose.Quat = BlendQuaternions(a.Quat, b.Quat, (float)alpha);
    std::memcpy(out, &pose, sizeof(pose));
}

void CPosQuatTypedChannel::InterpolatePose(float* out, const float* left, const float* right, double alpha)
{
    MixerBlendPosQuat(out, left, right, alpha);
}

// The translation is scaled later, in Apply.
// Retail: 0x0661ba60
void CPosQuatTypedChannel::Interpolate(float* out, const float* left, const float* right, double alpha)
{
    InterpolatePose(out, left, right, alpha);
    if (BitCast<unsigned long>(Scale) == BitCast<unsigned long>(1.0f))
        return;
    Quaternion rotation;
    std::memcpy(&rotation, out + MIX_KIND_VEC3, sizeof(rotation));
    const Quaternion identity = {1.0f, 0.0f, 0.0f, 0.0f};
    Quaternion slerped = BlendQuaternions(identity, rotation, Scale);
    std::memcpy(out + MIX_KIND_VEC3, &slerped, sizeof(slerped));
}

// An object's sample is transformed to world space. A joint's sample stays local.
// Retail: 0x0661bb10
void CPosQuatTypedChannel::Apply(const float* left, const float* right, double alpha)
{
    float local[MIX_KIND_POS_QUAT];
    Interpolate(local, left, right, alpha);
    const PosQuatSample sample = BitCast<PosQuatSample>(local);
    const unsigned long kind = this->BindOut.Kind;
    if (kind == BIND_KIND_OBJECT)
    {
        const double factor = (double)TranslationScale * (double)Scale;
        Vector pos;
        pos.x = (float)((double)sample.Pos.x * factor);
        pos.y = (float)((double)sample.Pos.y * factor);
        pos.z = (float)((double)sample.Pos.z * factor);
        Vector const xformed = RotateVector(m_Orientation, pos);
        m_AppliedPos.x = xformed.x + m_Delta.x;
        m_AppliedPos.y = xformed.y + m_Delta.y;
        m_AppliedPos.z = xformed.z + m_Delta.z;
        Quaternion const matrixQuat = MatrixToQuaternion(m_Orientation);
        m_AppliedQuat = MultiplyQuaternions(matrixQuat, sample.Quat);
        return;
    }
    if (kind != BIND_KIND_JOINT)
        return;

    m_AppliedPos = sample.Pos;
    m_AppliedQuat = sample.Quat;
}

// Retail: 0x0661afe0
bool CTypedChannel::SetTime(float time)
{
    if (time == CHANNEL_TIME_END)
    {
        float duration = time;
        Archetype->GetDuration(&duration);
        this->Time = duration;
        return true;
    }
    if (time == 0.0f)
    {
        this->Time = 0.0f;
        return true;
    }
    if (time == CHANNEL_TIME_RESUME)
        return true;
    if (time < 0.0f)
        return false;
    this->Time = time;
    return true;
}

// Retail: 0x0661cf90
unsigned long CPosQuatTypedChannel::GetType() const
{
    return TYPED_TYPE_POS_QUAT;
}

// Retail: 0x06612190
void CScalarTypedChannel::CopySampled(float* out)
{
    out[0] = m_Sampled[0];
}

// Retail: 0x066121b0
void CQuatTypedChannel::CopySampled(float* out)
{
    out[0] = m_Sampled.w;
    out[1] = m_Sampled.x;
    out[2] = m_Sampled.y;
    out[3] = m_Sampled.z;
}

// Retail: 0x066121d0
void CVectorTypedChannel::CopySampled(float* out)
{
    TypedCopyVec3(out, m_Sampled);
}

// Retail: 0x066121f0
void CPosQuatTypedChannel::CopySampled(float* out)
{
    TypedCopyVec3(out, m_AppliedPos);
    out[3] = m_AppliedQuat.w;
    out[4] = m_AppliedQuat.x;
    out[5] = m_AppliedQuat.y;
    out[6] = m_AppliedQuat.z;
}

// Retail: 0x0661c6d0
void CPosQuatTypedChannel::AddOverlayPos(const Vector* add)
{
    m_Delta.x += add->x;
    m_Delta.y += add->y;
    m_Delta.z += add->z;
    if ((PlayFlags & CHANNEL_STATE_POSE_APPLIED) != 0)
        ApplyFromArchetype();
}

// Retail: 0x06612240
float* CPosQuatTypedChannel::GetSampled()
{
    return &m_AppliedPos.x;
}

// Returns the unscaled local position and the same point in the object's reference frame.
// Retail: 0x0661c5c0
void CPosQuatTypedChannel::TouchMapped(Vector* outPos, Vector* outSampledPos)
{
    const unsigned char* keyA = nullptr;
    const unsigned char* keyB = nullptr;
    float alpha = 0.0f;
    if ((PlayFlags & CHANNEL_STATE_AT_END) != 0)
    {
        const bool last = !((double)Rate < 0.0);
        Archetype->GetFrame(last, &keyA);
        keyB = keyA;
    }
    else
        Archetype->Sample(Time, &keyA, &keyB, &alpha);
    float pose[MIX_KIND_POS_QUAT];
    Interpolate(pose, (const float*)keyA, (const float*)keyB, (double)alpha);
    *outSampledPos = {pose[0], pose[1], pose[2]};
    Vector const xformed = RotateVector(m_Orientation, *outSampledPos);
    outPos->x = xformed.x + m_Delta.x;
    outPos->y = xformed.y + m_Delta.y;
    outPos->z = xformed.z + m_Delta.z;
}

void CPosQuatTypedChannel::ScaledFrame(bool last, Vector* out)
{
    const float* frame = nullptr;
    Archetype->GetFrame(last, (const unsigned char**)(&frame));
    Vector scaled = {Scale * frame[0], Scale * frame[1], Scale * frame[2]};
    out->x = scaled.x * TranslationScale;
    out->y = scaled.y * TranslationScale;
    out->z = scaled.z * TranslationScale;
}

// When the step passes the end of a loop, the motion before and after the end is added up, without
// the jump from the last to the first position.
// Retail: 0x0661bd30
void CPosQuatTypedChannel::Step(Vector* out, float dt)
{
    const float ratedDt = dt * Rate;
    float duration = 0.0f;
    Archetype->GetDuration(&duration);
    Vector step = {0.0f, 0.0f, 0.0f};
    const unsigned char reverse = (double)Rate < 0.0 ? 1 : 0;
    const double sampleTimeWide = reverse != 0
                                      ? (double)Time - (double)ratedDt
                                      : (double)Time + (double)ratedDt;
    const float sampleTime = (float)sampleTimeWide;
    unsigned char crossed = 0;
    if (reverse != 0)
        crossed = sampleTimeWide < 0.0 ? 1 : 0;
    else
        crossed = sampleTimeWide > (double)duration ? 1 : 0;

    const float* keyA = nullptr;
    const float* keyB = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(Time, (const unsigned char**)(&keyA),
                            (const unsigned char**)(&keyB), &alpha);
    Vector lerp = {keyB[0] - keyA[0], keyB[1] - keyA[1], keyB[2] - keyA[2]};
    lerp.x = lerp.x * alpha;
    lerp.y = lerp.y * alpha;
    lerp.z = lerp.z * alpha;
    lerp.x = keyA[0] + lerp.x;
    lerp.y = keyA[1] + lerp.y;
    lerp.z = keyA[2] + lerp.z;
    const double factor = (double)Scale * (double)TranslationScale;
    Vector now;
    now.x = (float)((double)lerp.x * factor);
    now.y = (float)((double)lerp.y * factor);
    now.z = (float)((double)lerp.z * factor);

    if (crossed != 0 && (LoopFlags & LOOP_FLAG_LOOP) != 0)
    {
        Vector endA;
        ScaledFrame(!reverse, &endA);
        step.x = endA.x - now.x;
        step.y = endA.y - now.y;
        step.z = endA.z - now.z;
        Vector endB;
        ScaledFrame(reverse, &endB);
        const float leftover = reverse != 0 ? duration - sampleTime : sampleTime - duration;
        Archetype->Sample(leftover, (const unsigned char**)(&keyA),
                                (const unsigned char**)(&keyB), &alpha);
        lerp = {keyB[0] - keyA[0], keyB[1] - keyA[1], keyB[2] - keyA[2]};
        lerp.x = lerp.x * alpha;
        lerp.y = lerp.y * alpha;
        lerp.z = lerp.z * alpha;
        lerp.x = lerp.x + keyA[0];
        lerp.y = lerp.y + keyA[1];
        lerp.z = lerp.z + keyA[2];
        Vector wrapped;
        wrapped.x = (float)((double)lerp.x * factor - (double)endB.x);
        wrapped.y = (float)((double)lerp.y * factor - (double)endB.y);
        wrapped.z = (float)((double)lerp.z * factor - (double)endB.z);
        step.x = wrapped.x + step.x;
        step.y = step.y + wrapped.y;
        step.z = step.z + wrapped.z;
    }
    else if (Archetype->Sample(sampleTime, (const unsigned char**)(&keyA),
                                     (const unsigned char**)(&keyB), &alpha) == 0)
    {
        Vector diff = {keyB[0] - keyA[0], keyB[1] - keyA[1], keyB[2] - keyA[2]};
        const float shifted0 = (float)((double)diff.x * (double)alpha + (double)(keyA[0]));
        const float shifted1 = (float)((double)diff.y * (double)alpha + (double)(keyA[1]));
        const float diff2Alpha = diff.z * alpha;
        const float shifted2 = diff2Alpha + keyA[2];
        const float scaled1 = (float)((double)shifted1 * factor);
        const float scaled2 = (float)((double)shifted2 * factor);
        step.x = (float)((double)shifted0 * factor - (double)now.x);
        step.y = scaled1 - now.y;
        step.z = scaled2 - now.z;
    }

    *out = RotateVector(m_Orientation, step);
}

// Turns the reference frame around the current position.
// Retail: 0x0661cc40
void CPosQuatTypedChannel::SetOverlayExtra(const Matrix* orient)
{
    if (BindOut.Kind != BIND_KIND_OBJECT)
        return;
    const unsigned char* keyA = nullptr;
    const unsigned char* keyB = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(Time, &keyA, &keyB, &alpha);
    float pose[MIX_KIND_POS_QUAT];
    Interpolate(pose, (const float*)keyA, (const float*)keyB, (double)alpha);
    const PosQuatSample sample = BitCast<PosQuatSample>(pose);
    const Vector& pos = sample.Pos;
    const InstanceIndex instance = BindOut.Instance;
    const Matrix* instanceOrient = g_AnimEngine->GetInstanceOrientation(instance);
    Matrix transposed;
    transposed.e[0][0] = instanceOrient->e[0][0];
    transposed.e[0][1] = instanceOrient->e[1][0];
    transposed.e[0][2] = instanceOrient->e[2][0];
    transposed.e[1][0] = instanceOrient->e[0][1];
    transposed.e[1][1] = instanceOrient->e[1][1];
    transposed.e[1][2] = instanceOrient->e[2][1];
    transposed.e[2][0] = instanceOrient->e[0][2];
    transposed.e[2][1] = instanceOrient->e[1][2];
    transposed.e[2][2] = instanceOrient->e[2][2];
    Matrix const r1 = MultiplyMatrices(*orient, transposed);
    Matrix const r2 = MultiplyMatrices(r1, m_Orientation);
    Vector xformed = RotateVector(m_Orientation, pos);
    Vector world;
    world.x = xformed.x + m_Delta.x;
    world.y = xformed.y + m_Delta.y;
    world.z = xformed.z + m_Delta.z;
    xformed = RotateVector(r2, pos);
    m_Delta.x = world.x - xformed.x;
    m_Delta.y = world.y - xformed.y;
    m_Delta.z = world.z - xformed.z;
    m_Orientation = r2;
    xformed = RotateVector(m_Orientation, pos);
    m_AppliedPos.x = xformed.x + m_Delta.x;
    m_AppliedPos.y = xformed.y + m_Delta.y;
    m_AppliedPos.z = xformed.z + m_Delta.z;
    Matrix const quatMatrix = QuaternionToMatrix(sample.Quat);
    Matrix const r3 = MultiplyMatrices(r2, quatMatrix);
    m_AppliedQuat = MatrixToQuaternion(r3);
}

void CTypedChannel::SetOverlayPos(const Vector* pos) { (void)pos; }
void CTypedChannel::SetOverlayExtra(const Matrix* extra) { (void)extra; }
void CTypedChannel::AddOverlayPos(const Vector* delta) { (void)delta; }
float* CTypedChannel::GetSampled() { return nullptr; }

// Retail: 0x0661b880
void CScalarTypedChannel::Apply(const float* left, const float* right, double alpha) { InterpolatePose(m_Sampled, left, right, alpha); }
// Retail: 0x066121a0
float* CScalarTypedChannel::GetSampled() { return m_Sampled; }

// Retail: 0x0661b880
void CVectorTypedChannel::Apply(const float* left, const float* right, double alpha)
{
    float values[MIX_KIND_VEC3];
    InterpolatePose(values, left, right, alpha);
    BitCopy(m_Sampled, values);
}
// Retail: 0x066121a0
float* CVectorTypedChannel::GetSampled() { return &m_Sampled.x; }

// Retail: 0x0661b880
void CQuatTypedChannel::Apply(const float* left, const float* right, double alpha)
{
    float values[MIX_KIND_QUAT];
    InterpolatePose(values, left, right, alpha);
    BitCopy(m_Sampled, values);
}
// Retail: 0x066121a0
float* CQuatTypedChannel::GetSampled() { return &m_Sampled.w; }

// Retail: 0x0661acd0
void CTypedChannel::ResetPlayState()
{
    Time = 0.0f;
    LoopFlags = 0;
    Rate = 1.0f;
    Scale = 1.0f;
    PlayFlags &= ~(CHANNEL_STATE_POSE_APPLIED | CHANNEL_STATE_AT_END | CHANNEL_STATE_TICKED);
    TranslationScale = 1.0f;
}

// Unbound. Members of the derived class stay unset.
// Retail: 0x0661ad50
CTypedChannel::CTypedChannel(IChannelOwner* newOwner)
{
    Owner = newOwner;
    BindOut.Kind = BIND_KIND_ROOT;
    BindOut.Instance = INVALID_INSTANCE_INDEX;
    BindOut.Sink = nullptr;
    BindOut.SinkContext = nullptr;
    Archetype = nullptr;
    ResetPlayState();
}

// Holds a reference to the archetype.
// Retail: 0x0661acf0
CTypedChannel::CTypedChannel(CChannelArchetypeObject* newArchetype)
{
    Owner = nullptr;
    BindOut.Kind = BIND_KIND_ROOT;
    BindOut.Instance = INVALID_INSTANCE_INDEX;
    BindOut.Sink = nullptr;
    BindOut.SinkContext = nullptr;
    Archetype = newArchetype;
    if (newArchetype != nullptr)
        newArchetype->AddRef();
    ResetPlayState();
}

CTypedChannel::~CTypedChannel()
{
    if (Archetype != nullptr)
        Archetype->Release();
}

CScalarTypedChannel::CScalarTypedChannel(IChannelOwner* newOwner) : CTypedChannel(newOwner) { m_JointType = JOINT_TYPE_NONE; }
CScalarTypedChannel::CScalarTypedChannel(CChannelArchetypeObject* newArchetype) : CTypedChannel(newArchetype) { m_JointType = JOINT_TYPE_NONE; }
CVectorTypedChannel::CVectorTypedChannel(IChannelOwner* newOwner) : CTypedChannel(newOwner) {}
CVectorTypedChannel::CVectorTypedChannel(CChannelArchetypeObject* newArchetype) : CTypedChannel(newArchetype) {}
CQuatTypedChannel::CQuatTypedChannel(IChannelOwner* newOwner) : CTypedChannel(newOwner) {}
CQuatTypedChannel::CQuatTypedChannel(CChannelArchetypeObject* newArchetype) : CTypedChannel(newArchetype) {}
CPosQuatTypedChannel::CPosQuatTypedChannel(IChannelOwner* newOwner) : CTypedChannel(newOwner) {}
CPosQuatTypedChannel::CPosQuatTypedChannel(CChannelArchetypeObject* newArchetype) : CTypedChannel(newArchetype) {}

CTypedChannel* NewTypedChannelWithOwner(unsigned long type, IChannelOwner* owner)
{
    if (type == TYPED_TYPE_SCALAR)
        return new CScalarTypedChannel(owner);
    if (type == TYPED_TYPE_VECTOR)
        return new CVectorTypedChannel(owner);
    if (type == TYPED_TYPE_QUAT)
        return new CQuatTypedChannel(owner);
    if (type == TYPED_TYPE_POS_QUAT)
        return new CPosQuatTypedChannel(owner);
    if (type == TYPED_TYPE_BASE)
        return new CTypedChannel(owner);
    return nullptr;
}

CTypedChannel* NewTypedChannelWithArchetype(unsigned long type, CChannelArchetypeObject* archetype)
{
    if (type == TYPED_TYPE_SCALAR)
        return new CScalarTypedChannel(archetype);
    if (type == TYPED_TYPE_VECTOR)
        return new CVectorTypedChannel(archetype);
    if (type == TYPED_TYPE_QUAT)
        return new CQuatTypedChannel(archetype);
    if (type == TYPED_TYPE_POS_QUAT)
        return new CPosQuatTypedChannel(archetype);
    if (type == TYPED_TYPE_BASE)
        return new CTypedChannel(archetype);
    return nullptr;
}
