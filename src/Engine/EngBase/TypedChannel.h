// The typed channels: CTypedChannel and its scalar, vector, quaternion and
// position-quaternion forms.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there and from AnimationObject.h.
//
// Retail: EngBase.dll, class TypedChannel.

#pragma once

#include "AnimationObject.h"

// Constructors leave unspecified members uninitialized; release the archetype before freeing.
struct CTypedChannel
{
    explicit CTypedChannel(IChannelOwner* newOwner);
    explicit CTypedChannel(struct CChannelArchetypeObject* newArchetype);

    virtual unsigned long Interpolate(float* out, const float* left, const float* right, double alpha);
    virtual unsigned long BindHeader(const ChannelPlayHeader* header);
    virtual unsigned long Apply(const float* left, const float* right, double alpha);
    virtual unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha);
    virtual unsigned long SetTime(float time);
    virtual unsigned long GetType();
    virtual unsigned long CopySampled(float* out);
    virtual unsigned long BindMap(const ChannelBinding* binding, long mixerKey);
    virtual unsigned long SetOverlayPos(const Vector* pos);
    virtual unsigned long SetOverlayExtra(const Matrix* extra);
    virtual unsigned long AddOverlayPos(const Vector* delta);
    virtual float* GetSampled();
    virtual unsigned long TouchMapped(Vector* outPos, Vector* outSampledPos);
    virtual unsigned long UpdateDeltaRate(float dt);
    virtual unsigned long Step(Vector* out, float dt);

    IChannelOwner* Owner;                      // +0x04 borrowed, drives channels without an archetype
    ChannelBinding BindOut;                    // +0x08
    long MixerRoot;                            // +0x18 groups channels under one mixer key
    float Time;                                // +0x1C
    unsigned long LoopFlags;                   // +0x20 loop and mixer options from ChannelPlayHeader
    struct CChannelArchetypeObject* Archetype; // +0x24 held until ReleaseArchetype
    float Rate;                                // +0x28 negative for reverse playback
    float Scale;                               // +0x2C
    float TranslationScale;                    // +0x30 additional scale for translations
    unsigned long PlayFlags;                   // +0x34 CHANNEL_STATE_* bits
    unsigned char PlayState;                   // +0x38 PLAY_STATE_PLAYING controls standalone playback

    // Scale holds any dword a caller stores, bit for bit.
    unsigned long GetScaleBits() const { return BitCast<unsigned long>(Scale); }
    void SetScaleBits(unsigned long bits) { BitCopy(Scale, bits); }
    // A failed bind clears the playing bit without disturbing the rest of the state.
    void StorePlayingBit(unsigned long bound)
    {
        PlayState = (unsigned char)((PlayState & ~PLAY_STATE_PLAYING) | (bound & PLAY_STATE_PLAYING));
    }
    void StopPlaying() { PlayState &= ~PLAY_STATE_PLAYING; }
    void ReleaseArchetype()
    {
        if (Archetype != nullptr)
        {
            Archetype->Release();
            Archetype = nullptr;
        }
    }

    // Typed-channel members the mixer drives (TypedChannel.cpp).
    void ApplyFromArchetype();
    unsigned long Tick(float dt);

    // Defined in TypedChannel.cpp.
    unsigned long DACOM_API TimePlayable(const float* time);

    // Defined in TypedChannel.cpp.
    unsigned long DACOM_API TryBindIfTimeValid(const ChannelPlayHeader* header);

    // Append event keys in playback order and advance Time across loop boundaries.
    unsigned long Collect(float t0, float t1, unsigned long mode, float* buf, unsigned long cap,
                          unsigned long* count);

    // The 16-byte bind descriptor.
    ChannelBinding* BindDesc()
    {
        return &BindOut;
    }

    long MixerKey() const { return MixerRoot; }

private:
    // Called by both constructors. Defined in TypedChannel.cpp.
    void ResetPlayState();
};

// The invalid channel handle as a channel pointer.
CTypedChannel* const INVALID_TYPED_CHANNEL = reinterpret_cast<CTypedChannel*>((ptrdiff_t)-1);

// TYPED_TYPE_SCALAR: one sampled float.
struct CScalarTypedChannel : CTypedChannel
{
    explicit CScalarTypedChannel(IChannelOwner* newOwner);
    explicit CScalarTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* out) override;
    unsigned long BindMap(const ChannelBinding* binding, long mixerKey) override;
    float* GetSampled() override;

private:
    float m_Sampled[1];
    // 0xFFFFFFFF at construction, the bound instance's joint type (GetInstanceRelative) after
    // BindMap; InterpolatePose wraps the lerp for JOINT_TYPE_REV.
    unsigned long m_JointType;
};

// TYPED_TYPE_VECTOR: a sampled three-float vector.
struct CVectorTypedChannel : CTypedChannel
{
    explicit CVectorTypedChannel(IChannelOwner* newOwner);
    explicit CVectorTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* out) override;
    float* GetSampled() override;

private:
    Vector m_Sampled;
};

// TYPED_TYPE_QUAT: a sampled quaternion.
struct CQuatTypedChannel : CTypedChannel
{
    explicit CQuatTypedChannel(IChannelOwner* newOwner);
    explicit CQuatTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* out) override;
    float* GetSampled() override;

private:
    Quaternion m_Sampled;
};

// TYPED_TYPE_POS_QUAT: position + orientation.
struct CPosQuatTypedChannel : CTypedChannel
{
    explicit CPosQuatTypedChannel(IChannelOwner* newOwner);
    explicit CPosQuatTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Interpolate(float* out, const float* left, const float* right, double alpha) override;
    unsigned long BindHeader(const ChannelPlayHeader* header) override;
    unsigned long Apply(const float* left, const float* right, double alpha) override;
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* out) override;
    unsigned long SetOverlayPos(const Vector* pos) override;
    unsigned long SetOverlayExtra(const Matrix* extra) override;
    unsigned long AddOverlayPos(const Vector* delta) override;
    float* GetSampled() override;
    unsigned long TouchMapped(Vector* outPos, Vector* outSampledPos) override;
    unsigned long UpdateDeltaRate(float dt) override;
    unsigned long Step(Vector* out, float dt) override;

    const Vector& GetAppliedPos() const { return m_AppliedPos; }
    const Quaternion& GetAppliedQuat() const { return m_AppliedQuat; }

private:
    Matrix m_Orientation;
    Vector m_Delta;
    Vector m_StepDelta;
    Vector m_AppliedPos;
    Quaternion m_AppliedQuat;

private:
    // Steps UpdateDeltaRate and Step each take twice (TypedChannel.cpp): one sampling pass of
    // UpdateDeltaRate, and the scaled end frame of Step.
    void SampleXform(float time, const float** keyA, const float** keyB, float* alpha, Vector* xformed);
    void ScaledFrame(unsigned char last, Vector* out);
};

// The original's size, on the 32-bit target.
static_assert(sizeof(void*) != 4 || sizeof(CTypedChannel) == 0x3C, "type-8 channel 0x3C");

// Live typed channels keyed by pointer, also shared by playback records.
using TypedChannelSet = std::set<CTypedChannel*>;
