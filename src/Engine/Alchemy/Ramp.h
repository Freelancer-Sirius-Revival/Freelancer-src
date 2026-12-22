// The keyed ramps: single-value and colour ramps with their key container, the nested ramps,
// the animated single, and the IAnimatedTransform composer.
//
// The five keyed-ramp classes and their interfaces are described under "Keyed ramps" in
// AlchemyInternal.h.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace AlchemyImpl
{
    // The ramp interpolation mode (SetMode / GetMode, and CFXAnimatedSingle::ComputeSlopes):
    // the weight between two keys is U (linear), U*U (ease-in), 1-(1-U)^2 (ease-out) or
    // U*U*(3-2U) (ease-in-out); modes 5 / 6 pick ease-in when the value falls / rises
    // across the segment and ease-out otherwise. The nested ramps blend any other mode
    // linearly. The flat ramps' interpolator tables swap 5 and 6 (entry 5 eases in on a
    // rise).
    enum RampMode : unsigned long
    {
        RAMP_MODE_STEP = 0,
        RAMP_MODE_LINEAR = 1,
        RAMP_MODE_EASE_IN = 2,
        RAMP_MODE_EASE_OUT = 3,
        RAMP_MODE_EASE_IN_OUT = 4,
        RAMP_MODE_EASE_IN_WHEN_FALLING = 5,
        RAMP_MODE_EASE_IN_WHEN_RISING = 6,
    };

    // The keys of a ramp, ordered by time.
    template <typename ValueType>
    class RampKeyVector
    {
    public:
        struct Key
        {
            float Time;
            ValueType Value;
        };

        int Count() const
        {
            return (int)m_Keys.size();
        }

        // -1 without keys.
        int LastIndex() const
        {
            return Count() - 1;
        }

        Key& At(int index)
        {
            return m_Keys[index];
        }

        // A new key lands after the keys of the same time. Returns its index.
        int Insert(float time, ValueType value)
        {
            int index = 0;
            while (index < Count() && !(time < m_Keys[index].Time))
                ++index;
            m_Keys.insert(m_Keys.begin() + index, {time, std::move(value)});
            return index;
        }

        void EraseAt(int index)
        {
            m_Keys.erase(m_Keys.begin() + index);
        }

        void Clear()
        {
            m_Keys.clear();
        }

        // Gives the key a new time and moves it to its place in the order; returns its new index. A key that
        // moves passes the keys that have the new time.
        int Reposition(int index, float newTime)
        {
            const auto key = m_Keys.begin() + index;
            int newIndex = index;
            if (newTime > key->Time)
            {
                if (index < LastIndex() && m_Keys[index + 1].Time < newTime)
                {
                    while (newIndex < LastIndex() && m_Keys[newIndex + 1].Time <= newTime)
                        ++newIndex;
                }
                std::rotate(key, key + 1, m_Keys.begin() + newIndex + 1);
            }
            else if (newTime < key->Time)
            {
                if (index > 0 && m_Keys[index - 1].Time > newTime)
                {
                    while (newIndex > 0 && m_Keys[newIndex - 1].Time >= newTime)
                        --newIndex;
                }
                std::rotate(m_Keys.begin() + newIndex, key, key + 1);
            }
            else
            {
                return index;
            }
            m_Keys[newIndex].Time = newTime;
            return newIndex;
        }

    private:
        std::vector<Key> m_Keys;
    };

    // What the single-value ramp and the colour ramp share: the keys, the mode with its
    // interpolator and the cached segment. It starts with mode RAMP_MODE_EASE_IN_OUT, no keys
    // and one reference; SetMode and AddKey must run before the first evaluation.
    template <typename TraitsType>
    class CKeyedRamp : public TraitsType::CInterface
    {
    public:
        typedef typename TraitsType::CInterface Interface;
        typedef typename TraitsType::CValue Value;
        typedef Value (*InterpolatorFn)(Value a, Value b, float t);

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API RemoveKey(int index) override;
        Genresult DACOM_API GetKeyTime(int index, float* out) override;
        Genresult DACOM_API SetKeyTime(int index, float time, int* outNewIndex) override;
        unsigned long DACOM_API GetMode() override;
        Genresult DACOM_API SetMode(unsigned long mode) override;
        int DACOM_API GetKeyCount() override;

    protected:
        CKeyedRamp();
        virtual ~CKeyedRamp() = default;

        // Inserts after keys of the same time; returns the index.
        int InsertKey(float time, Value value);
        // The ramp must have a key.
        Value EvalValue(float time);

        RampKeyVector<Value> m_Keys;

    private:
        // After a key edit: the first segment and the reciprocal of its duration, 0 for a
        // missing segment or one without duration.
        void ResetEvalCache();

        unsigned long m_Mode;
        float m_InvSpan;
        int m_CachedSegment;
        InterpolatorFn m_Interpolator;
        unsigned long m_RefCount;
    };

    struct RampSingleTraits
    {
        typedef IRampSingle CInterface;
        typedef float CValue;
        static const char* IID() { return IID_IRampSingle; }
    };

    // The values are packed colours.
    struct RampColorTraits
    {
        typedef IRampColor CInterface;
        typedef unsigned long CValue;
        static const char* IID() { return IID_IRampColor; }
    };

    // Retail: alchemy.dll, class FxRampSingle.
    class CRampSingle final : public CKeyedRamp<RampSingleTraits>
    {
    public:
        Genresult DACOM_API CopyFrom(IRampSingle* other) override;
        int DACOM_API AddKey(float time, const float* value) override;
        double DACOM_API Eval(float time) override;
        Genresult DACOM_API GetKeyValue(int index, float* out) override;
        Genresult DACOM_API SetKeyValue(int index, const float* value) override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;
        Genresult InitializeFromDescriptor(ComponentDesc* desc) { return Initialize(desc); }
    };

    // Retail: alchemy.dll, class FxRampColor.
    class CRampColor final : public CKeyedRamp<RampColorTraits>
    {
    public:
        Genresult DACOM_API CopyFrom(IRampColor* other) override;
        int DACOM_API AddKey(float time, const float* rgb) override;
        float* DACOM_API EvalRGB(float* out, float time) override;
        unsigned long DACOM_API EvalPacked(float time) override;
        Genresult DACOM_API GetKeyRGB(int index, float* out) override;
        Genresult DACOM_API SetKeyRGB(int index, const float* rgb) override;
        int DACOM_API AddKeyPacked(float time, const unsigned long* packed) override;
        Genresult DACOM_API GetKeyPacked(int index, unsigned long* out) override;
        Genresult DACOM_API SetKeyPacked(int index, const unsigned long* packed) override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;
        Genresult InitializeFromDescriptor(ComponentDesc* desc) { return Initialize(desc); }
    };

    // A Hermite-keyed curve with loop behaviour before and after its keys (interface in
    // AlchemyInternal.h, IFxAnimatedSingle). The key track's methods are Track's; the
    // segment evaluator is a private static.
    // Retail: alchemy.dll, class FxAnimatedSingle.
    class CFXAnimatedSingle final : public IFxAnimatedSingle
    {
    public:
        // The 16-byte key record. The value triple the key slots take and return is
        // {Value, InSlope, OutSlope}.
        struct Key
        {
            float Value;
            float Time;
            float InSlope;
            float OutSlope;  // all bits set marks a step
        };

        // The key track, allocated on the first AddKey: m_LoopType (low nibble: behaviour
        // before the first key, high nibble: after the last) and the keys.
        struct Track
        {
            // The track is the curve's own key store; the curve's slots edit it directly.
            friend class CFXAnimatedSingle;

        private:
            unsigned long m_LoopType;
            std::vector<Key> m_Keys;

        public:
            int InsertKey(const Key& key);
            int SetKeyTime(int index, float newTime);
            void ComputeSlopes(unsigned long mode);
            float Eval(float time);
        };

        // Weight 1.0f, no track, one reference.
        CFXAnimatedSingle();
        CFXAnimatedSingle(const CFXAnimatedSingle&) = delete;
        CFXAnimatedSingle& operator=(const CFXAnimatedSingle&) = delete;
        // When a track exists, its keys and the track itself are freed.
        ~CFXAnimatedSingle();

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API CopyFrom(IFxAnimatedSingle* other) override;
        int DACOM_API GetKeyCount() override;
        Genresult DACOM_API SetWeight(float weight) override;
        Genresult DACOM_API GetWeight(float* out) override;
        int DACOM_API AddKey(float time, const float* value) override;
        Genresult DACOM_API RemoveKey(int index) override;
        double DACOM_API Eval(float time) override;
        Genresult DACOM_API GetKeyTime(int index, float* out) override;
        Genresult DACOM_API GetKeyValue(int index, float* out) override;
        Genresult DACOM_API SetKeyTime(int index, float time, int* outNewIndex) override;
        Genresult DACOM_API SetKeyValue(int index, const float* value) override;
        Genresult DACOM_API SetLoopType(unsigned long loopType) override;
        Genresult DACOM_API GetLoopType(unsigned long* out) override;
        Genresult DACOM_API ComputeSlopes(unsigned long mode) override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;

    private:
        // Allocate the track on the first AddKey.
        void EnsureTrack();

        static float EvalSegment(const Key* a, const Key* b, float time);

        float m_Weight;
        Track* m_Track;
        unsigned long m_RefCount;
    };

    // What the three ramps of ramps share. The value of a key is another ramp, the child. It starts with mode RAMP_MODE_EASE_IN_OUT, no keys and one
    // reference.
    template <typename TraitsType>
    class CNestedRamp : public TraitsType::CInterface
    {
    public:
        typedef typename TraitsType::CInterface Interface;
        // The interface CopyFrom takes, the child as the key methods pass it, and the child.
        typedef typename TraitsType::CSource Source;
        typedef typename TraitsType::CKeyValue KeyValue;
        typedef typename TraitsType::CChild Child;

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API CopyFrom(Source* other) override;
        int DACOM_API AddKey(float time, KeyValue* child) override;
        Genresult DACOM_API RemoveKey(int index) override;
        Genresult DACOM_API GetKeyTime(int index, float* out) override;
        Genresult DACOM_API GetKeyValue(int index, KeyValue** out) override;
        Genresult DACOM_API SetKeyTime(int index, float time, int* outNewIndex) override;
        Genresult DACOM_API SetKeyValue(int index, KeyValue* child) override;
        unsigned long DACOM_API GetMode() override;
        Genresult DACOM_API SetMode(unsigned long mode) override;
        int DACOM_API GetKeyCount() override;
        Genresult DACOM_API GetKeyFactoryName(const char** out) override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;
        Genresult DACOM_API CreateKeyValue(IDAComponent** out) override;

    protected:
        CNestedRamp() = default;
        virtual ~CNestedRamp() = default;

        unsigned long m_Mode = RAMP_MODE_EASE_IN_OUT;
        RampKeyVector<ComReference<Child>> m_Keys;

    private:
        unsigned long m_RefCount = 1;
    };

    struct RampSingleRampTraits
    {
        typedef IRampSingleRamp CInterface;
        typedef INestedSingleRamp CSource;
        typedef IDAComponent CKeyValue;
        typedef IRampSingle CChild;
        static const char* IID() { return IID_IRampSingleRamp; }
        static const char* KeyFactoryName() { return "FxRampSingle"; }
    };

    struct AnimatedSingleRampTraits
    {
        typedef IAnimatedSingleRamp CInterface;
        typedef INestedSingleRamp CSource;
        typedef IDAComponent CKeyValue;
        typedef IFxAnimatedSingle CChild;
        static const char* IID() { return IID_IAnimatedSingleRamp; }
        static const char* KeyFactoryName() { return "FxAnimatedSingle"; }
    };

    struct RampColorRampTraits
    {
        typedef IRampColorRamp CInterface;
        typedef IRampColorRamp CSource;
        typedef IRampColor CKeyValue;
        typedef IRampColor CChild;
        static const char* IID() { return IID_IRampColorRamp; }
        static const char* KeyFactoryName() { return "FxRampColor"; }
    };

    // The two scalar nested ramps (see INestedSingleRamp in AlchemyInternal.h).
    template <typename TraitsType>
    class CNestedSingleRamp final : public CNestedRamp<TraitsType>
    {
    public:
        double DACOM_API Eval(float outerTime, float innerTime) override;
    };

    typedef CNestedSingleRamp<RampSingleRampTraits> CRampSingleRamp;
    typedef CNestedSingleRamp<AnimatedSingleRampTraits> CAnimatedSingleRamp;
    extern template class CNestedSingleRamp<RampSingleRampTraits>;
    extern template class CNestedSingleRamp<AnimatedSingleRampTraits>;

    // Retail: alchemy.dll, class FxRampColorRamp.
    class CRampColorRamp final : public CNestedRamp<RampColorRampTraits>
    {
    public:
        float* DACOM_API EvalRGB(float* out, float outerTime, float innerTime) override;
        unsigned long DACOM_API EvalPacked(float outerTime, float innerTime) override;
    };

    // The nested ramps' CreateKeyValue tail: DACOM_Acquire() then
    // ICOManager::CreateInstance({8, name}, out); its result is returned as is.
    Genresult CreateRampKeyValue(const char* name, IDAComponent** out);

    // The descriptor / property builders' one-key ramp helpers. Each hands its
    // construction reference to *out.
    void MakeRampSingle(float value, IRampSingle** out);
    void MakeRampColor(const float* rgb, IRampColor** out);
    void MakeAnimatedSingleRamp(float weight, INestedSingleRamp** out);
    // The one-key nested scalar ramp every descriptor builder repeats inline.
    void MakeRampSingleRamp(float value, INestedSingleRamp** out);
    // The colour twin.
    void MakeRampColorRamp(const float* rgb, IRampColorRamp** out);

    // Composes an animated Translate(3)+Rotate(3)+Scale(3) from 9 fixed per-channel
    // CAnimatedSingleRamp children (interface in AlchemyInternal.h).
    class CFXAnimatedTransform final : public IAnimatedTransform
    {
    public:
        // The channels, each the index of its child.
        static const unsigned long CHANNEL_TRANSLATE_X = 0;
        static const unsigned long CHANNEL_TRANSLATE_Y = 1;
        static const unsigned long CHANNEL_TRANSLATE_Z = 2;
        static const unsigned long CHANNEL_ROTATE_X = 3;
        static const unsigned long CHANNEL_ROTATE_Y = 4;
        static const unsigned long CHANNEL_ROTATE_Z = 5;
        static const unsigned long CHANNEL_SCALE_X = 6;
        static const unsigned long CHANNEL_SCALE_Y = 7;
        static const unsigned long CHANNEL_SCALE_Z = 8;
        static const unsigned long CHANNEL_COUNT = 9;

        CFXAnimatedTransform();
        CFXAnimatedTransform(const CFXAnimatedTransform&) = delete;
        CFXAnimatedTransform& operator=(const CFXAnimatedTransform&) = delete;

        // Children 8..0, Release then clear each slot; if a Release throws, the remaining
        // earlier children are still released.
        ~CFXAnimatedTransform() noexcept(false)
        {
            struct ChildCleanup
            {
                CAnimatedSingleRamp** Children;
                unsigned long Remaining;

                ~ChildCleanup() noexcept(false) { ReleaseRemaining(); }

                void ReleaseRemaining()
                {
                    while (Remaining != 0)
                    {
                        --Remaining;
                        CAnimatedSingleRamp*& child = Children[Remaining];
                        if (child != nullptr)
                        {
                            child->Release();
                            child = nullptr;
                        }
                    }
                }
            };

            ChildCleanup cleanup = {m_Children, CHANNEL_COUNT};
            cleanup.ReleaseRemaining();
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        // Rebuilds every channel to a single default key and sets
        // m_ChannelFlags = CHANNEL_ALL_IDENTITY.
        Genresult DACOM_API Reset() override;

        Genresult DACOM_API CopyFrom(IAnimatedTransform* other) override;

        Genresult DACOM_API GetChild(unsigned long index, IDAComponent** out) override;

        Genresult DACOM_API UpdateChannelFlags() override;

        Genresult DACOM_API GetChannelFlags(unsigned long* out) override
        {
            *out = m_ChannelFlags;
            return GR_OK;
        }

        unsigned char DACOM_API IsIdentity() override
        {
            return m_ChannelFlags == CHANNEL_ALL_IDENTITY ? 1 : 0;
        }

        // Packs 3 nibbles, no masking on write: a caller value above MODE_MASK bleeds into
        // the adjacent nibble.
        Genresult DACOM_API SetPackedModes(unsigned long highMode, unsigned long middleMode,
                                           unsigned long lowMode) override
        {
            m_PackedModes = (((highMode << MODE_BITS) | middleMode) << MODE_BITS) | lowMode;
            return GR_OK;
        }

        // Unpacks the same 3 nibbles (top/mid/low), masked with MODE_MASK on read.
        Genresult DACOM_API GetPackedModes(unsigned long* highMode, unsigned long* middleMode,
                                           unsigned long* lowMode) override
        {
            *highMode = (m_PackedModes >> (2 * MODE_BITS)) & MODE_MASK;
            *middleMode = (m_PackedModes >> MODE_BITS) & MODE_MASK;
            *lowMode = m_PackedModes & MODE_MASK;
            return GR_OK;
        }

        void DACOM_API Evaluate(float timeA, float timeB, Transform* out) override;

    private:
        // The width and mask of one packed mode.
        static const unsigned long MODE_BITS = 4;
        static const unsigned long MODE_MASK = 0xF;
        // The packed modes of a new transform: high 4, middle 3, low 5. What the modes
        // select is not known.
        static const unsigned long DEFAULT_PACKED_MODES = 0x435;

        // Translate X/Y/Z, Rotate X/Y/Z (degrees), Scale X/Y/Z.
        static const float s_ChannelDefaults[CHANNEL_COUNT];

        // The rotation by three angles in degrees: about y first, then x, then z.
        static void BuildEulerRotation3X3(Matrix& out, float angleX, float angleY, float angleZ);

        unsigned long m_RefCount;
        unsigned long m_PackedModes;
        unsigned long m_ChannelFlags;
        CAnimatedSingleRamp* m_Children[CHANNEL_COUNT];
    };

} // namespace AlchemyImpl
