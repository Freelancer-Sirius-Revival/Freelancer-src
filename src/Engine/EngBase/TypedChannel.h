// The typed channels: CTypedChannel and its scalar, vector, quaternion and
// position-quaternion forms.
//
// Not standalone: it relies on the types and constants of EngBaseInternal.h having
// been seen, and is included from there and from AnimationObject.h.
//
// Retail: EngBase.dll, class TypedChannel.

#pragma once

#include "AnimationObject.h"

// EngineJointBlock::Type without a joint, and the type for an unknown joint name.
const unsigned long JOINT_TYPE_NONE = 0xFFFFFFFF;

// An animation channel bound to a joint, an object or the root of an instance tree.
struct CTypedChannel
{
    explicit CTypedChannel(IChannelOwner* newOwner);
    explicit CTypedChannel(struct CChannelArchetypeObject* newArchetype);

    virtual void Interpolate(float* out, const float* left, const float* right, double alpha);
    virtual void BindHeader(const ChannelPlayHeader* header);
    virtual void Apply(const float* left, const float* right, double alpha);
    virtual void InterpolatePose(float* out, const float* left, const float* right, double alpha);
    virtual bool SetTime(float time);
    virtual unsigned long GetType() const;
    virtual void CopySampled(float* out);
    virtual bool BindMap(const ChannelBinding* binding, long mixerKey);
    virtual void SetPosition(const Vector* pos);
    virtual void SetOrientation(const Matrix* extra);
    virtual void AddPosition(const Vector* delta);
    virtual float* GetSampled();
    virtual void GetSampledPosition(Vector* outPos, Vector* outSampledPos);
    virtual void Step(Vector* out, float dt);
    virtual ~CTypedChannel();

    IChannelOwner* Owner;                      // borrowed; drives a channel without an archetype
    ChannelBinding BindOut;
    long MixerRoot;                            // key of the mixer the channel joins
    float Time;
    unsigned long LoopFlags;                   // LOOP_FLAG_* bits of ChannelPlayHeader
    struct CChannelArchetypeObject* Archetype; // with a reference
    float Rate;                                // negative for reverse playback
    float Scale;
    float TranslationScale;                    // additional scale for translations
    unsigned long PlayFlags = 0;               // CHANNEL_STATE_* bits
    unsigned char PlayState = 0;               // PLAY_STATE_PLAYING

    // Only the lowest bit of bound counts.
    void StorePlayingBit(unsigned long bound)
    {
        PlayState = (unsigned char)((PlayState & ~PLAY_STATE_PLAYING) | (bound & PLAY_STATE_PLAYING));
    }
    void StopPlaying() { PlayState &= ~PLAY_STATE_PLAYING; }

    void ApplyFromArchetype();
    unsigned long Tick(float dt);

private:
    unsigned long TickOwner(float newTime);
    unsigned long DeliverEventKeys(float oldTime);
    void WrapLoop(float dt, float duration, float frac, unsigned long loop);
    void WrapPingPong(float duration, float frac, unsigned long wraps, unsigned long loop);
    unsigned long StopAtEnd(float duration);

public:

    unsigned long DACOM_API TimePlayable(const float* time);

    unsigned long DACOM_API TryBindIfTimeValid(const ChannelPlayHeader* header);

    // Collects the event keys from t0 to t1 in playback order and advances Time past loop ends.
    unsigned long Collect(float t0, float t1, ChannelKeyBatch& batch);

    ChannelBinding* BindDesc()
    {
        return &BindOut;
    }

    long MixerKey() const { return MixerRoot; }

private:
    void ResetPlayState();
};

CTypedChannel* const INVALID_TYPED_CHANNEL = reinterpret_cast<CTypedChannel*>((ptrdiff_t)-1);

struct CScalarTypedChannel : CTypedChannel
{
    explicit CScalarTypedChannel(IChannelOwner* newOwner);
    explicit CScalarTypedChannel(struct CChannelArchetypeObject* newArchetype);

    void Apply(const float* left, const float* right, double alpha) override;
    void InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() const override;
    void CopySampled(float* out) override;
    bool BindMap(const ChannelBinding* binding, long mixerKey) override;
    float* GetSampled() override;

private:
    float m_Sampled[1] = {};
    // Set by BindMap. The interpolation of a JOINT_TYPE_REV angle takes the shorter way.
    unsigned long m_JointType = JOINT_TYPE_NONE;
};

struct CVectorTypedChannel : CTypedChannel
{
    explicit CVectorTypedChannel(IChannelOwner* newOwner);
    explicit CVectorTypedChannel(struct CChannelArchetypeObject* newArchetype);

    void Apply(const float* left, const float* right, double alpha) override;
    void InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() const override;
    void CopySampled(float* out) override;
    float* GetSampled() override;

private:
    Vector m_Sampled = {};
};

struct CQuatTypedChannel : CTypedChannel
{
    explicit CQuatTypedChannel(IChannelOwner* newOwner);
    explicit CQuatTypedChannel(struct CChannelArchetypeObject* newArchetype);

    void Apply(const float* left, const float* right, double alpha) override;
    void InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() const override;
    void CopySampled(float* out) override;
    float* GetSampled() override;

private:
    Quaternion m_Sampled = {};
};

struct CPosQuatTypedChannel : CTypedChannel
{
    explicit CPosQuatTypedChannel(IChannelOwner* newOwner);
    explicit CPosQuatTypedChannel(struct CChannelArchetypeObject* newArchetype);

    void Interpolate(float* out, const float* left, const float* right, double alpha) override;
    void BindHeader(const ChannelPlayHeader* header) override;
    void Apply(const float* left, const float* right, double alpha) override;
    void InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() const override;
    void CopySampled(float* out) override;
    void SetPosition(const Vector* pos) override;
    void SetOrientation(const Matrix* extra) override;
    void AddPosition(const Vector* delta) override;
    float* GetSampled() override;
    void GetSampledPosition(Vector* outPos, Vector* outSampledPos) override;
    void Step(Vector* out, float dt) override;

    const Vector& GetAppliedPos() const { return m_AppliedPos; }
    const Quaternion& GetAppliedQuat() const { return m_AppliedQuat; }

private:
    Matrix m_Orientation = {};
    Vector m_Delta = {};
    Vector m_AppliedPos = {};
    Quaternion m_AppliedQuat = {};

private:
    void ScaledFrame(bool last, Vector* out);
};

using TypedChannelSet = std::set<CTypedChannel*>;
