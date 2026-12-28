// The ramps and curves of the effect properties, and the animated transform. Their interfaces are
// in AlchemyInternal.h.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"
#include "DACOM/CountedComponent.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace AlchemyImpl
{
    // How a ramp goes from one key to the next. EASE_IN is u*u, EASE_OUT is 1 - (1 - u)^2 and
    // EASE_IN_OUT is u*u*(3 - 2u), with u the share of the segment. The last two modes use EASE_IN
    // when the value changes in the direction they name, and EASE_OUT otherwise; CRampSingle and
    // CRampColor confuse the two directions.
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
            while (index < Count() && time >= m_Keys[index].Time)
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

        // Gives the key a new time and moves it to its place in the order. Returns its new index. A
        // key that moves passes the keys that have the new time.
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

    // What the single-value ramp and the colour ramp share. SetMode and AddKey must be called
    // before the first evaluation.
    template <typename TraitsType>
    class CKeyedRamp : public CCountedComponent<CKeyedRamp<TraitsType>, typename TraitsType::CInterface>
    {
    public:
        typedef typename TraitsType::CInterface Interface;
        typedef typename TraitsType::CValue Value;
        typedef Value (*InterpolatorFn)(Value a, Value b, float t);

        virtual ~CKeyedRamp() = default;

        IDAComponent* FindInterface(const char* iid);

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API RemoveKey(int index) override;
        Genresult DACOM_API GetKeyTime(int index, float* out) override;
        Genresult DACOM_API SetKeyTime(int index, float time, int* outNewIndex) override;
        unsigned long DACOM_API GetMode() override;
        Genresult DACOM_API SetMode(unsigned long mode) override;
        int DACOM_API GetKeyCount() override;

    protected:
        CKeyedRamp();

        int InsertKey(float time, Value value);
        // The ramp must have a key.
        Value EvalValue(float time);

        RampKeyVector<Value> m_Keys;

    private:
        // Call it after every change of a key.
        void ResetEvalCache();

        unsigned long m_Mode;
        float m_InvSpan;
        int m_CachedSegment;
        InterpolatorFn m_Interpolator;
    };

    struct RampSingleTraits
    {
        typedef IRampSingle CInterface;
        typedef float CValue;
        static const char* IID() { return IID_IRampSingle; }
    };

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

    // A Hermite curve with its own behaviour before the first and after the last key.
    // Retail: alchemy.dll, class FxAnimatedSingle.
    class CFXAnimatedSingle final : public CCountedComponent<CFXAnimatedSingle, IFxAnimatedSingle>
    {
    public:
        struct Key
        {
            float Value;
            float Time;
            float InSlope;
            float OutSlope;  // all bits set marks a step
        };

        // The keys and the loop type. A curve gets a track with its first key.
        struct Track
        {
            friend class CFXAnimatedSingle;

        private:
            unsigned long m_LoopType = 0;
            std::vector<Key> m_Keys;

        public:
            int InsertKey(const Key& key);
            int SetKeyTime(int index, float newTime);
            void ComputeSlopes(unsigned long mode);
            float Eval(float time);
        };

        CFXAnimatedSingle();
        CFXAnimatedSingle(const CFXAnimatedSingle&) = delete;
        CFXAnimatedSingle& operator=(const CFXAnimatedSingle&) = delete;

        IDAComponent* FindInterface(const char* iid);

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API CopyFrom(IFxAnimatedSingle* other) override;
        int DACOM_API GetKeyCount() const override;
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
        Genresult DACOM_API ComputeSlopes(unsigned long mode) const override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;

    private:
        void EnsureTrack();

        static float EvalSegment(const Key* a, const Key* b, float time);

        float m_Weight;
        std::unique_ptr<Track> m_Track;
    };

    // What the three ramps of ramps share. The value of a key is another ramp, the child, of which
    // the ramp holds a reference.
    template <typename TraitsType>
    class CNestedRamp : public CCountedComponent<CNestedRamp<TraitsType>, typename TraitsType::CInterface>
    {
    public:
        typedef typename TraitsType::CInterface Interface;
        typedef typename TraitsType::CSource Source;
        typedef typename TraitsType::CKeyValue KeyValue;
        typedef typename TraitsType::CChild Child;

        virtual ~CNestedRamp() = default;

        IDAComponent* FindInterface(const char* iid);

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

        unsigned long m_Mode = RAMP_MODE_EASE_IN_OUT;
        RampKeyVector<ComReference<Child>> m_Keys;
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

    // Creates a component of the class name through DACOM.
    Genresult CreateRampKeyValue(const char* name, IDAComponent** out);

    // Ramps with one key at time 0. *out receives the only reference.
    void MakeRampSingle(float value, IRampSingle** out);
    void MakeRampColor(const float* rgb, IRampColor** out);
    void MakeAnimatedSingleRamp(float weight, INestedSingleRamp** out);
    void MakeRampSingleRamp(float value, INestedSingleRamp** out);
    void MakeRampColorRamp(const float* rgb, IRampColorRamp** out);

    class CFXAnimatedTransform final : public CCountedComponent<CFXAnimatedTransform, IAnimatedTransform>
    {
    public:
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

        IDAComponent* FindInterface(const char* iid);

        // Every channel gets one key with its identity value.
        Genresult DACOM_API Reset() override;

        Genresult DACOM_API CopyFrom(IAnimatedTransform* other) override;

        Genresult DACOM_API GetChild(unsigned long index, IDAComponent** out) const override;

        Genresult DACOM_API UpdateChannelFlags() override;

        Genresult DACOM_API GetChannelFlags(unsigned long* out) override
        {
            *out = m_ChannelFlags;
            return GR_OK;
        }

        unsigned char DACOM_API IsIdentity() const override
        {
            return m_ChannelFlags == CHANNEL_ALL_IDENTITY ? 1 : 0;
        }

        // A mode above MODE_MASK also changes the next mode.
        Genresult DACOM_API SetPackedModes(unsigned long highMode, unsigned long middleMode,
                                           unsigned long lowMode) override
        {
            m_PackedModes = (((highMode << MODE_BITS) | middleMode) << MODE_BITS) | lowMode;
            return GR_OK;
        }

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
        static const unsigned long MODE_BITS = 4;
        static const unsigned long MODE_MASK = 0xF;
        // The modes are saved in the file. Their meaning is not known.
        static const unsigned long DEFAULT_PACKED_MODES = 0x435;

        // In the order of the channels.
        static const float s_ChannelDefaults[CHANNEL_COUNT];

        // The rotation by three angles in degrees: about y first, then x, then z.
        static void BuildEulerRotation3X3(Matrix& out, float angleX, float angleY, float angleZ);

        unsigned long m_PackedModes;
        unsigned long m_ChannelFlags;
        ComReference<CAnimatedSingleRamp> m_Children[CHANNEL_COUNT];
    };

} // namespace AlchemyImpl
