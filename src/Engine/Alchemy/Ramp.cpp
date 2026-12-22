// The keyed ramps: key access, evaluation by interpolation mode for single and colour values,
// nested ramps, the animated single and the transform composer. Declared in Ramp.h.
//
// Retail: alchemy.dll.

#include "Ramp.h"

#include "Shared.h"
#include "Decomp/BitCast.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Constants local to this file.
    namespace
    {
        // The modes RAMP_MODE_STEP..RAMP_MODE_EASE_IN_WHEN_RISING.
        constexpr unsigned long RAMP_MODE_COUNT = RAMP_MODE_EASE_IN_WHEN_RISING + 1;

        // A packed colour is 0x00RRGGBB.
        constexpr int PACKED_RED_SHIFT = 16;
        constexpr int PACKED_GREEN_SHIFT = 8;
        constexpr int PACKED_CHANNEL_BITS = 8;
        constexpr unsigned long PACKED_CHANNEL_MASK = 0xFF;
        constexpr int PACKED_COLOR_CHANNELS = 3;

        // 1/255 rounded up, so that packing an unpacked channel gives the same byte.
        constexpr float PACKED_CHANNEL_SCALE = 0.003921568859368563f;

        // The smallest key span ComputeSlopes divides by.
        constexpr float MIN_KEY_SPAN = 0.0001f;

        // An animated single key's OutSlope with all bits set marks a step segment.
        constexpr unsigned long STEP_SLOPE_BITS = 0xFFFFFFFF;
    } // namespace

    // Helpers local to this file.
    namespace
    {

        // A nested ramp's segment search ends on the last key only when the outer time or a
        // key time is not a number. The first such evaluation is reported; the ramp then
        // answers the last key's value.
        void ReportOuterTimeOutsideKeys(float outerTime)
        {
            static bool s_Reported = false;
            if (s_Reported)
                return;
            s_Reported = true;
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: An Alchemy nested ramp is evaluated at outer time %f, "
                    "which lies in none of its key segments because it or a key time is not a "
                    "number; the last key's value is used\n",
                    __FILE__, __LINE__, (double)outerTime);
        }
    } // namespace

    // ---- Shared helpers ---------------------------------------------------------------

    // The weight of the ease-out modes.
    static float EaseOutWeight(float t)
    {
        return 1.0f - (1.0f - t) * (1.0f - t);
    }

    // The weight of the ease-in-out mode.
    static float SmoothWeight(float t)
    {
        return (3.0f - 2.0f * t) * t * t;
    }

    // The nested ramps' weight of the next key at the share t of the way from the floor key,
    // which has the value floor, to the next one. Unknown modes blend linearly.
    static float NestedWeight(unsigned long mode, float t, float floor, float next)
    {
        switch (mode)
        {
        case RAMP_MODE_EASE_IN:
            return t * t;
        case RAMP_MODE_EASE_OUT:
            return EaseOutWeight(t);
        case RAMP_MODE_EASE_IN_OUT:
            return SmoothWeight(t);
        case RAMP_MODE_EASE_IN_WHEN_FALLING:
            return next < floor ? t * t : EaseOutWeight(t);
        case RAMP_MODE_EASE_IN_WHEN_RISING:
            return floor < next ? t * t : EaseOutWeight(t);
        default:
            return t;
        }
    }

    // Finds the key that applies at time. True when the ramp blends from it to the next key,
    // false when its value alone applies.
    template <typename ValueType>
    static bool FindSegment(RampKeyVector<ValueType>& keys, float time, int& index)
    {
        const int last = keys.LastIndex();
        index = 0;
        if (time <= keys.At(0).Time || last == 0)
            return false;
        if (time >= keys.At(last).Time)
        {
            index = last;
            return false;
        }

        while (index < last && !(time < keys.At(index + 1).Time))
            ++index;
        if (index == last)
        {
            ReportOuterTimeOutsideKeys(time);
            return false;
        }
        return true;
    }

    // The share of the way from the key index to the next key at time.
    template <typename ValueType>
    static float SegmentShare(RampKeyVector<ValueType>& keys, float time, int index)
    {
        const float start = keys.At(index).Time;
        return (time - start) / (keys.At(index + 1).Time - start);
    }

    // 1 / the time between the key index and the next one; 0 when there is none.
    template <typename ValueType>
    static float InverseSpan(RampKeyVector<ValueType>& keys, int index)
    {
        if (index >= keys.LastIndex())
            return 0.0f;
        const float span = keys.At(index + 1).Time - keys.At(index).Time;
        return span == 0.0f ? 0.0f : 1.0f / span;
    }

    // As FindSegment, for the flat ramps: the search starts at the cached segment, whose
    // inverse span is cached too.
    template <typename ValueType>
    static bool FindCachedSegment(RampKeyVector<ValueType>& keys, float time, int& cachedSegment,
                                  float& invSpan, int& index)
    {
        index = 0;
        if (time <= keys.At(0).Time)
            return false;
        index = keys.LastIndex();
        if (time >= keys.At(index).Time)
            return false;

        index = cachedSegment;
        while (time < keys.At(index).Time)
            --index;
        while (keys.At(index + 1).Time < time)
            ++index;
        if (index != cachedSegment)
        {
            cachedSegment = index;
            invSpan = InverseSpan(keys, index);
        }
        return true;
    }

    // ---- CRampSingle interpolators ((a, b, t) -> value) --------------------------------

    // Entry 0: step.
    // Retail: 0x06242970
    static float RampSingleStep(float a, float /*B*/, float /*T*/)
    {
        return a;
    }

    // Retail: 0x06242980
    static float RampSingleLinear(float a, float b, float t)
    {
        return a + (b - a) * t;
    }

    // Retail: 0x062429a0
    static float RampSingleEaseIn(float a, float b, float t)
    {
        return a + (b - a) * (t * t);
    }

    // Retail: 0x062429c0
    static float RampSingleEaseOut(float a, float b, float t)
    {
        return a + (b - a) * EaseOutWeight(t);
    }

    // Retail: 0x06242ac0
    static float RampSingleSmooth(float a, float b, float t)
    {
        return a + (b - a) * SmoothWeight(t);
    }

    // Entry 5: ease-in when the value rises (a < b), so a flat ramp's mode 5 is the
    // opposite of the nested ramps' RAMP_MODE_EASE_IN_WHEN_FALLING.
    // Retail: 0x06242a20
    static float RampSingleEaseByRise(float a, float b, float t)
    {
        if (a < b)
            return RampSingleEaseIn(a, b, t);
        return RampSingleEaseOut(a, b, t);
    }

    // Entry 6: the same with the operands swapped.
    // Retail: 0x06242a70
    static float RampSingleEaseByFall(float a, float b, float t)
    {
        if (b < a)
            return RampSingleEaseIn(a, b, t);
        return RampSingleEaseOut(a, b, t);
    }

    // By mode. SetMode refuses a mode above 6.
    typedef float (*RampSingleInterpolatorFn)(float a, float b, float t);
    static const RampSingleInterpolatorFn RAMP_SINGLE_INTERPOLATORS[RAMP_MODE_COUNT] = {
        RampSingleStep,   RampSingleLinear,     RampSingleEaseIn,     RampSingleEaseOut,
        RampSingleSmooth, RampSingleEaseByRise, RampSingleEaseByFall,
    };

    // ---- CRampColor interpolators ((a, b, t) -> 0x00RRGGBB) ------------------------------

    // Blends each channel from a to b with weight, which becomes a whole number of 255ths.
    static unsigned long RampColorBlend(unsigned long a, unsigned long b, float weight)
    {
        const int w = (int)((double)weight * 255.0);
        unsigned long result = 0;
        for (int channel = 0; channel < PACKED_COLOR_CHANNELS; ++channel)
        {
            const int shift = channel * PACKED_CHANNEL_BITS;
            const int from = (int)((a >> shift) & PACKED_CHANNEL_MASK);
            const int to = (int)((b >> shift) & PACKED_CHANNEL_MASK);
            result |= (unsigned long)((((to - from) * w) >> PACKED_CHANNEL_BITS) + from) << shift;
        }
        return result;
    }

    // Entry 0: step, the whole dword including its top byte.
    // Retail: 0x06241cc0
    static unsigned long RampColorStep(unsigned long a, unsigned long /*B*/, float /*T*/)
    {
        return a;
    }

    // Entry 1: weight = t.
    // Retail: 0x06241cd0
    static unsigned long RampColorLinear(unsigned long a, unsigned long b, float t)
    {
        return RampColorBlend(a, b, t);
    }

    // Entry 2: weight = t * t.
    // Retail: 0x06241d50
    static unsigned long RampColorEaseIn(unsigned long a, unsigned long b, float t)
    {
        return RampColorBlend(a, b, t * t);
    }

    // Entry 3: weight = 1 - (1 - t)^2.
    // Retail: 0x06241de0
    static unsigned long RampColorEaseOut(unsigned long a, unsigned long b, float t)
    {
        return RampColorBlend(a, b, EaseOutWeight(t));
    }

    // Entry 5: unsigned compare of the packed dwords; ease-in when b is the larger, as in
    // the single ramp's entry 5.
    // Retail: 0x06241f10
    static unsigned long RampColorEaseByRise(unsigned long a, unsigned long b, float t)
    {
        if (a < b)
            return RampColorEaseIn(a, b, t);
        return RampColorEaseOut(a, b, t);
    }

    // Entry 6: the same with the operands swapped.
    // Retail: 0x06241fc0
    static unsigned long RampColorEaseByFall(unsigned long a, unsigned long b, float t)
    {
        if (b < a)
            return RampColorEaseIn(a, b, t);
        return RampColorEaseOut(a, b, t);
    }

    // Entry 4: the weight is rounded to the nearest 255th, not truncated, and the two shares
    // of a channel are truncated one by one.
    // Retail: 0x06242230
    static unsigned long RampColorSmooth(unsigned long a, unsigned long b, float t)
    {
        const unsigned long weightB = (unsigned long)std::lrint(SmoothWeight(t) * 255.0f);
        const unsigned long weightA = 255 - weightB;
        unsigned long result = 0;
        for (int channel = 0; channel < PACKED_COLOR_CHANNELS; ++channel)
        {
            const int shift = channel * PACKED_CHANNEL_BITS;
            const unsigned long shareA = ((a >> shift) & PACKED_CHANNEL_MASK) * weightA >> PACKED_CHANNEL_BITS;
            const unsigned long shareB = ((b >> shift) & PACKED_CHANNEL_MASK) * weightB >> PACKED_CHANNEL_BITS;
            result |= (shareA + shareB) << shift;
        }
        return result;
    }

    // By mode, as the single ramp's.
    typedef unsigned long (*RampColorInterpolatorFn)(unsigned long a, unsigned long b, float t);
    static const RampColorInterpolatorFn RAMP_COLOR_INTERPOLATORS[RAMP_MODE_COUNT] = {
        RampColorStep,   RampColorLinear,     RampColorEaseIn,     RampColorEaseOut,
        RampColorSmooth, RampColorEaseByRise, RampColorEaseByFall,
    };

    // A channel above 1 or below 0 is not clamped and changes its neighbours.
    static unsigned long RampPackRGB(const float* rgb)
    {
        const unsigned long red = (unsigned long)(int)((double)rgb[0] * 255.0);
        const unsigned long green = (unsigned long)(int)((double)rgb[1] * 255.0);
        const unsigned long blue = (unsigned long)(int)((double)rgb[2] * 255.0);
        return red << PACKED_RED_SHIFT | green << PACKED_GREEN_SHIFT | blue;
    }

    static void RampUnpackRGB(unsigned long packed, float* out)
    {
        out[0] = (float)((packed >> PACKED_RED_SHIFT) & PACKED_CHANNEL_MASK) * PACKED_CHANNEL_SCALE;
        out[1] = (float)((packed >> PACKED_GREEN_SHIFT) & PACKED_CHANNEL_MASK) * PACKED_CHANNEL_SCALE;
        out[2] = (float)(packed & PACKED_CHANNEL_MASK) * PACKED_CHANNEL_SCALE;
    }

    // ---- CRampSingle ---------------------------------------------------------------------

    // Mode RAMP_MODE_EASE_IN_OUT, empty keys, one reference. m_InvSpan, the cached segment
    // and the interpolator start at zero; every construction runs SetMode and AddKey before
    // any Eval.
    CRampSingle::CRampSingle()
        : m_Mode(RAMP_MODE_EASE_IN_OUT), m_InvSpan(0.0f), m_CachedSegment(0),
          m_Interpolator(nullptr), m_RefCount(1)
    {
    }

    // Answers to "1.11_IRampSingle" and "1.11_IDAComponent".
    // Retail: 0x0620a950
    Genresult DACOM_API CRampSingle::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, IID_IRampSingle) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<IRampSingle*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0620aa00
    unsigned long DACOM_API CRampSingle::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // Guarded decrement; at zero the count is set to 1, then the keys are destroyed and
    // the object freed.
    // Retail: 0x0620aa10
    unsigned long DACOM_API CRampSingle::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // Resize the keys to 0 and free the buffer when its capacity is non-zero. The mode,
    // m_InvSpan, the cache and the interpolator are untouched.
    // Retail: 0x06208c50
    Genresult DACOM_API CRampSingle::Reset()
    {
        m_Keys.Free();
        return GR_OK;
    }

    // Retail: 0x06242810
    Genresult DACOM_API CRampSingle::CopyFrom(IRampSingle* other)
    {
        Reset();
        SetMode(other->GetMode());
        const int count = other->GetKeyCount();
        for (int index = 0; index < count; ++index)
        {
            float time = 0.0f;
            float value = 0.0f;
            other->GetKeyTime(index, &time);
            other->GetKeyValue(index, &value);
            AddKey(time, &value);
        }
        return GR_OK;
    }

    void CRampSingle::ResetEvalCache()
    {
        m_CachedSegment = 0;
        m_InvSpan = InverseSpan(m_Keys, 0);
    }

    // Inserts after keys of equal time (see UpperBound); returns the index.
    // Retail: 0x06208c90
    int DACOM_API CRampSingle::AddKey(float time, const float* value)
    {
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, *value);
        ResetEvalCache();
        return index;
    }

    // No bounds check.
    // Retail: 0x06208d80
    Genresult DACOM_API CRampSingle::RemoveKey(int index)
    {
        m_Keys.EraseAt(index);
        ResetEvalCache();
        return GR_OK;
    }

    // No guard for an empty ramp.
    // Retail: 0x06242b10
    double DACOM_API CRampSingle::Eval(float time)
    {
        int index;
        if (!FindCachedSegment(m_Keys, time, m_CachedSegment, m_InvSpan, index))
            return m_Keys.At(index).Value;
        const float t = (time - m_Keys.At(index).Time) * m_InvSpan;
        return m_Interpolator(m_Keys.At(index).Value, m_Keys.At(index + 1).Value, t);
    }

    // Retail: 0x06208e00
    Genresult DACOM_API CRampSingle::GetKeyTime(int index, float* out)
    {
        *out = m_Keys.At(index).Time;
        return GR_OK;
    }

    // Retail: 0x06208e20
    Genresult DACOM_API CRampSingle::GetKeyValue(int index, float* out)
    {
        *out = m_Keys.At(index).Value;
        return GR_OK;
    }

    // Retail: 0x06208e40
    Genresult DACOM_API CRampSingle::SetKeyTime(int index, float time, int* outNewIndex)
    {
        const int newIndex = m_Keys.Reposition(index, time);
        ResetEvalCache();
        *outNewIndex = newIndex;
        return GR_OK;
    }

    // No eval-cache reset.
    // Retail: 0x062090f0
    Genresult DACOM_API CRampSingle::SetKeyValue(int index, const float* value)
    {
        m_Keys.At(index).Value = *value;
        return GR_OK;
    }

    // Retail: 0x06209110
    unsigned long DACOM_API CRampSingle::GetMode()
    {
        return m_Mode;
    }

    // See RAMP_SINGLE_INTERPOLATORS.
    // Retail: 0x06242880
    Genresult DACOM_API CRampSingle::SetMode(unsigned long mode)
    {
        // A mode byte above 6 from a modded or damaged .ale names no interpolator; the ramp
        // keeps its current mode.
        if (mode > RAMP_MODE_EASE_IN_WHEN_RISING)
            return GR_GENERIC;
        m_Mode = mode;
        m_Interpolator = RAMP_SINGLE_INTERPOLATORS[mode];
        return GR_OK;
    }

    // LastIndex + 1.
    // Retail: 0x06209120
    int DACOM_API CRampSingle::GetKeyCount()
    {
        return m_Keys.Count();
    }

    // Called only by the factory.
    // Retail: 0x06209210
    Genresult DACOM_API CRampSingle::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        SetMode(RAMP_MODE_EASE_IN_OUT);
        const float zero = 0.0f;
        AddKey(0.0f, &zero);
        return GR_OK;
    }

    // ---- CRampColor ----------------------------------------------------------------------

    // Mode RAMP_MODE_EASE_IN_OUT, empty keys, one reference.
    CRampColor::CRampColor()
        : m_Mode(RAMP_MODE_EASE_IN_OUT), m_InvSpan(0.0f), m_CachedSegment(0),
          m_Interpolator(nullptr), m_RefCount(1)
    {
    }

    // Answers to "1.11_IRampColor" and "1.11_IDAComponent".
    // Retail: 0x0620aa50
    Genresult DACOM_API CRampColor::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, IID_IRampColor) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<IRampColor*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0620ab00
    unsigned long DACOM_API CRampColor::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // The CRampSingle Release shape.
    // Retail: 0x0620ab10
    unsigned long DACOM_API CRampColor::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // Resize the keys to 0 and free the buffer when its capacity is non-zero.
    // Retail: 0x062092d0
    Genresult DACOM_API CRampColor::Reset()
    {
        m_Keys.Free();
        return GR_OK;
    }

    // The packed value round-trips through RGB floats.
    // Retail: 0x06241ae0
    Genresult DACOM_API CRampColor::CopyFrom(IRampColor* other)
    {
        Reset();
        SetMode(other->GetMode());
        const int count = other->GetKeyCount();
        for (int index = 0; index < count; ++index)
        {
            float time = 0.0f;
            float rgb[3] = {0.0f, 0.0f, 0.0f};
            other->GetKeyTime(index, &time);
            other->GetKeyRGB(index, rgb);
            AddKey(time, rgb);
        }
        return GR_OK;
    }

    void CRampColor::ResetEvalCache()
    {
        m_CachedSegment = 0;
        m_InvSpan = InverseSpan(m_Keys, 0);
    }

    // Pack the RGB floats (RampPackRGB), then the AddKeyPacked body.
    // Retail: 0x062098e0
    int DACOM_API CRampColor::AddKey(float time, const float* rgb)
    {
        const unsigned long packed = RampPackRGB(rgb);
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, packed);
        ResetEvalCache();
        return index;
    }

    // The CRampSingle RemoveKey body.
    // Retail: 0x06209400
    Genresult DACOM_API CRampColor::RemoveKey(int index)
    {
        m_Keys.EraseAt(index);
        ResetEvalCache();
        return GR_OK;
    }

    // Calls the virtual EvalPacked.
    // Retail: 0x06242410
    float* DACOM_API CRampColor::EvalRGB(float* out, float time)
    {
        const unsigned long packed = EvalPacked(time);
        RampUnpackRGB(packed, out);
        return out;
    }

    // As CRampSingle::Eval, over packed values.
    // Retail: 0x062424b0
    unsigned long DACOM_API CRampColor::EvalPacked(float time)
    {
        int index;
        if (!FindCachedSegment(m_Keys, time, m_CachedSegment, m_InvSpan, index))
            return m_Keys.At(index).Value;
        const float t = (time - m_Keys.At(index).Time) * m_InvSpan;
        return m_Interpolator(m_Keys.At(index).Value, m_Keys.At(index + 1).Value, t);
    }

    // Retail: 0x06209480
    Genresult DACOM_API CRampColor::GetKeyTime(int index, float* out)
    {
        *out = m_Keys.At(index).Time;
        return GR_OK;
    }

    // The stored packed value unpacked into three floats.
    // Retail: 0x062099f0
    Genresult DACOM_API CRampColor::GetKeyRGB(int index, float* out)
    {
        RampUnpackRGB(m_Keys.At(index).Value, out);
        return GR_OK;
    }

    // The CRampSingle SetKeyTime body.
    // Retail: 0x062094c0
    Genresult DACOM_API CRampColor::SetKeyTime(int index, float time, int* outNewIndex)
    {
        const int newIndex = m_Keys.Reposition(index, time);
        ResetEvalCache();
        *outNewIndex = newIndex;
        return GR_OK;
    }

    // Retail: 0x06209a70
    Genresult DACOM_API CRampColor::SetKeyRGB(int index, const float* rgb)
    {
        m_Keys.At(index).Value = RampPackRGB(rgb);
        return GR_OK;
    }

    // Retail: 0x06209790
    unsigned long DACOM_API CRampColor::GetMode()
    {
        return m_Mode;
    }

    // See RAMP_COLOR_INTERPOLATORS.
    // Retail: 0x06241b50
    Genresult DACOM_API CRampColor::SetMode(unsigned long mode)
    {
        // As CRampSingle::SetMode: a mode above 6 keeps the current mode.
        if (mode > RAMP_MODE_EASE_IN_WHEN_RISING)
            return GR_GENERIC;
        m_Mode = mode;
        m_Interpolator = RAMP_COLOR_INTERPOLATORS[mode];
        return GR_OK;
    }

    // Retail: 0x062097a0
    int DACOM_API CRampColor::GetKeyCount()
    {
        return m_Keys.Count();
    }

    // The AddKey body over a caller-packed value.
    // Retail: 0x06209310
    int DACOM_API CRampColor::AddKeyPacked(float time, const unsigned long* packed)
    {
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, *packed);
        ResetEvalCache();
        return index;
    }

    // Retail: 0x062094a0
    Genresult DACOM_API CRampColor::GetKeyPacked(int index, unsigned long* out)
    {
        *out = m_Keys.At(index).Value;
        return GR_OK;
    }

    // Retail: 0x06209770
    Genresult DACOM_API CRampColor::SetKeyPacked(int index, const unsigned long* packed)
    {
        m_Keys.At(index).Value = *packed;
        return GR_OK;
    }

    // Called only by the factory.
    // Retail: 0x06209890
    Genresult DACOM_API CRampColor::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        SetMode(RAMP_MODE_EASE_IN_OUT);
        const float grey[3] = {DEFAULT_COLOR_KEY_GREY, DEFAULT_COLOR_KEY_GREY, DEFAULT_COLOR_KEY_GREY};
        AddKey(0.0f, grey);
        return GR_OK;
    }

    // ---- Nested scalar ramps (FxRampSingleRamp, FxAnimatedSingleRamp) ---------------------
    // The Retail lines below give the FxRampSingleRamp body.

    // Mode RAMP_MODE_EASE_IN_OUT, empty keys, one reference.
    // Retail: 0x06207490
    template <typename TraitsType>
    CNestedSingleRamp<TraitsType>::CNestedSingleRamp() : m_Mode(RAMP_MODE_EASE_IN_OUT), m_RefCount(1)
    {
    }

    // Release's teardown: every stored child released, then the buffer freed by the key
    // container's destructor.
    // Retail: 0x0620cf20
    template <typename TraitsType>
    CNestedSingleRamp<TraitsType>::~CNestedSingleRamp()
    {
        ReleaseChildren();
    }

    template <typename TraitsType>
    void CNestedSingleRamp<TraitsType>::ReleaseChildren()
    {
        // Per key: release a non-null child. The callers free or discard the keys after.
        const int last = m_Keys.LastIndex();
        for (int index = 0; index <= last; ++index)
        {
            Child* child = m_Keys.At(index).Value;
            if (child != nullptr)
                child->Release();
        }
    }

    // "1.11_IRampSingleRamp" / "1.11_IAnimatedSingleRamp", then "1.11_IDAComponent".
    // Retail: 0x0620ad40
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, TraitsType::IID()) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<typename TraitsType::CInterface*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0620adf0
    template <typename TraitsType>
    unsigned long DACOM_API CNestedSingleRamp<TraitsType>::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // The CRampSingle Release shape.
    // Retail: 0x0620ae00
    template <typename TraitsType>
    unsigned long DACOM_API CNestedSingleRamp<TraitsType>::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // Releases every child and frees the buffer. The mode is untouched.
    // Retail: 0x062074f0
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::Reset()
    {
        ReleaseChildren();
        m_Keys.Free();
        return GR_OK;
    }

    // The mode is written directly (not through SetMode); each key is deep-copied through a
    // fresh child from CreateKeyValue.
    // Retail: 0x06207530
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::CopyFrom(INestedSingleRamp* other)
    {
        Reset();
        m_Mode = other->GetMode();
        const int count = other->GetKeyCount();
        for (int index = 0; index < count; ++index)
        {
            float time = 0.0f;
            IDAComponent* source = nullptr;
            IDAComponent* copy = nullptr;
            other->GetKeyTime(index, &time);
            other->GetKeyValue(index, &source);
            CreateKeyValue(&copy);
            TraitsType::CopyChild(static_cast<Child*>(copy), static_cast<Child*>(source));
            AddKey(time, copy);
            copy->Release();
            source->Release();
        }
        return GR_OK;
    }

    // Inserts after keys of equal time; the stored copy AddRefs a non-null child. No eval
    // cache in the nested ramps.
    // Retail: 0x06207650
    template <typename TraitsType>
    int DACOM_API CNestedSingleRamp<TraitsType>::AddKey(float time, IDAComponent* child)
    {
        Child* typed = static_cast<Child*>(child);
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, typed);
        if (typed != nullptr)
            typed->AddRef();
        return index;
    }

    // Retail: 0x062076f0
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::RemoveKey(int index)
    {
        Child* child = m_Keys.At(index).Value;
        if (child != nullptr)
            child->Release();
        m_Keys.EraseAt(index);
        return GR_OK;
    }

    // Each key's value is its child's Eval at innerTime. No guard for an empty ramp.
    // Retail: 0x06207740
    template <typename TraitsType>
    double DACOM_API CNestedSingleRamp<TraitsType>::Eval(float outerTime, float innerTime)
    {
        int index;
        const bool blend = FindSegment(m_Keys, outerTime, index);
        const float floor = (float)TraitsType::EvalChild(m_Keys.At(index).Value, innerTime);
        if (!blend || m_Mode == RAMP_MODE_STEP)
            return floor;

        const float next = (float)TraitsType::EvalChild(m_Keys.At(index + 1).Value, innerTime);
        const float weight = NestedWeight(m_Mode, SegmentShare(m_Keys, outerTime, index), floor, next);
        return floor * (1.0f - weight) + next * weight;
    }

    // Retail: 0x06207880
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::GetKeyTime(int index, float* out)
    {
        *out = m_Keys.At(index).Time;
        return GR_OK;
    }

    // Retail: 0x062078a0
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::GetKeyValue(int index, IDAComponent** out)
    {
        Child* child = m_Keys.At(index).Value;
        *out = child;
        child->AddRef();
        return GR_OK;
    }

    // The child pointer is moved across the erase and the insert; its reference count does
    // not change.
    // Retail: 0x062078c0
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::SetKeyTime(int index, float time,
                                                               int* outNewIndex)
    {
        *outNewIndex = m_Keys.Reposition(index, time);
        return GR_OK;
    }

    // Retail: 0x06207b70
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::SetKeyValue(int index, IDAComponent* child)
    {
        Child* typed = static_cast<Child*>(child);
        Child*& slot = m_Keys.At(index).Value;
        if (slot == typed)
            return GR_OK;

        if (slot != nullptr)
            slot->Release();
        slot = typed;
        if (typed != nullptr)
            typed->AddRef();
        return GR_OK;
    }

    // Retail: 0x06207bb0
    template <typename TraitsType>
    unsigned long DACOM_API CNestedSingleRamp<TraitsType>::GetMode()
    {
        return m_Mode;
    }

    // A plain store, no interpolator table.
    // Retail: 0x06207bc0
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::SetMode(unsigned long mode)
    {
        m_Mode = mode;
        return GR_OK;
    }

    // Retail: 0x06207bd0
    template <typename TraitsType>
    int DACOM_API CNestedSingleRamp<TraitsType>::GetKeyCount()
    {
        return m_Keys.Count();
    }

    // Retail: 0x06209b40
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::GetKeyFactoryName(const char** out)
    {
        *out = TraitsType::KeyFactoryName();
        return GR_OK;
    }

    // Called by the factories.
    // Retail: 0x062074e0
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        return GR_OK;
    }

    // GetKeyFactoryName(&name), then CreateRampKeyValue.
    // Retail: 0x06207be0
    template <typename TraitsType>
    Genresult DACOM_API CNestedSingleRamp<TraitsType>::CreateKeyValue(IDAComponent** out)
    {
        const char* name = nullptr;
        GetKeyFactoryName(&name);
        return CreateRampKeyValue(name, out);
    }

    template class CNestedSingleRamp<RampSingleRampTraits>;
    template class CNestedSingleRamp<AnimatedSingleRampTraits>;

    // ---- CRampColorRamp -------------------------------------------------------------------

    // Mode RAMP_MODE_EASE_IN_OUT, empty keys, one reference.
    // Retail: 0x062108b0
    CRampColorRamp::CRampColorRamp() : m_Mode(RAMP_MODE_EASE_IN_OUT), m_RefCount(1)
    {
    }

    // Children released, buffer freed.
    CRampColorRamp::~CRampColorRamp()
    {
        ReleaseChildren();
    }

    void CRampColorRamp::ReleaseChildren()
    {
        // Per key: release a non-null child. The callers free or discard the keys after.
        const int last = m_Keys.LastIndex();
        for (int index = 0; index <= last; ++index)
        {
            IRampColor* child = m_Keys.At(index).Value;
            if (child != nullptr)
                child->Release();
        }
    }

    // "1.11_IRampColorRamp", then "1.11_IDAComponent".
    // Retail: 0x0620ae40
    Genresult DACOM_API CRampColorRamp::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, IID_IRampColorRamp) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<IRampColorRamp*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0620aef0
    unsigned long DACOM_API CRampColorRamp::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // Retail: 0x0620af00
    unsigned long DACOM_API CRampColorRamp::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // Retail: 0x06207ca0
    Genresult DACOM_API CRampColorRamp::Reset()
    {
        ReleaseChildren();
        m_Keys.Free();
        return GR_OK;
    }

    // The nested CopyFrom body over colour children.
    // Retail: 0x06207ce0
    Genresult DACOM_API CRampColorRamp::CopyFrom(IRampColorRamp* other)
    {
        Reset();
        m_Mode = other->GetMode();
        const int count = other->GetKeyCount();
        for (int index = 0; index < count; ++index)
        {
            float time = 0.0f;
            IRampColor* source = nullptr;
            IDAComponent* copy = nullptr;
            other->GetKeyTime(index, &time);
            other->GetKeyValue(index, &source);
            CreateKeyValue(&copy);
            IRampColor* typedCopy = static_cast<IRampColor*>(copy);
            typedCopy->CopyFrom(source);
            AddKey(time, typedCopy);
            copy->Release();
            source->Release();
        }
        return GR_OK;
    }

    // The nested AddKey body over colour children.
    // Retail: 0x06207e00
    int DACOM_API CRampColorRamp::AddKey(float time, IRampColor* child)
    {
        const int index = m_Keys.UpperBound(time);
        m_Keys.InsertAt(index, time, child);
        if (child != nullptr)
            child->AddRef();
        return index;
    }

    // Retail: 0x06207ea0
    Genresult DACOM_API CRampColorRamp::RemoveKey(int index)
    {
        IRampColor* child = m_Keys.At(index).Value;
        if (child != nullptr)
            child->Release();
        m_Keys.EraseAt(index);
        return GR_OK;
    }

    // As CNestedSingleRamp::Eval over colours. The two modes that depend on the direction
    // compare the channel sums.
    // Retail: 0x06207ef0
    float* DACOM_API CRampColorRamp::EvalRGB(float* out, float outerTime, float innerTime)
    {
        int index;
        const bool blend = FindSegment(m_Keys, outerTime, index);
        m_Keys.At(index).Value->EvalRGB(out, innerTime);
        if (!blend || m_Mode == RAMP_MODE_STEP)
            return out;

        float next[3];
        m_Keys.At(index + 1).Value->EvalRGB(next, innerTime);
        const float weight = NestedWeight(m_Mode, SegmentShare(m_Keys, outerTime, index),
                                          out[0] + out[1] + out[2], next[0] + next[1] + next[2]);
        for (int channel = 0; channel < 3; ++channel)
            out[channel] = out[channel] * (1.0f - weight) + next[channel] * weight;
        return out;
    }

    // As EvalRGB over packed colours (EN-021).
    // Retail: 0x06241320
    unsigned long DACOM_API CRampColorRamp::EvalPacked(float outerTime, float innerTime)
    {
        int index;
        const bool blend = FindSegment(m_Keys, outerTime, index);
        const unsigned long floor = m_Keys.At(index).Value->EvalPacked(innerTime);
        if (!blend || m_Mode == RAMP_MODE_STEP)
            return floor;

        const unsigned long next = m_Keys.At(index + 1).Value->EvalPacked(innerTime);
        const auto channelSum = [](unsigned long color) {
            return (float)(((color >> PACKED_RED_SHIFT) & PACKED_CHANNEL_MASK) +
                           ((color >> PACKED_GREEN_SHIFT) & PACKED_CHANNEL_MASK) + (color & PACKED_CHANNEL_MASK));
        };
        const float weight = NestedWeight(m_Mode, SegmentShare(m_Keys, outerTime, index), channelSum(floor),
                                          channelSum(next));
        return RampColorBlend(floor, next, weight);
    }

    // Retail: 0x062080f0
    Genresult DACOM_API CRampColorRamp::GetKeyTime(int index, float* out)
    {
        *out = m_Keys.At(index).Time;
        return GR_OK;
    }

    // AddRef unchecked.
    // Retail: 0x06208110
    Genresult DACOM_API CRampColorRamp::GetKeyValue(int index, IRampColor** out)
    {
        IRampColor* child = m_Keys.At(index).Value;
        *out = child;
        child->AddRef();
        return GR_OK;
    }

    // Retail: 0x06208130
    Genresult DACOM_API CRampColorRamp::SetKeyTime(int index, float time, int* outNewIndex)
    {
        *outNewIndex = m_Keys.Reposition(index, time);
        return GR_OK;
    }

    // The nested SetKeyValue body over colour children.
    // Retail: 0x062083e0
    Genresult DACOM_API CRampColorRamp::SetKeyValue(int index, IRampColor* child)
    {
        IRampColor*& slot = m_Keys.At(index).Value;
        if (slot == child)
            return GR_OK;

        if (slot != nullptr)
            slot->Release();
        slot = child;
        if (child != nullptr)
            child->AddRef();
        return GR_OK;
    }

    // Retail: 0x06208420
    unsigned long DACOM_API CRampColorRamp::GetMode()
    {
        return m_Mode;
    }

    // Retail: 0x06208430
    Genresult DACOM_API CRampColorRamp::SetMode(unsigned long mode)
    {
        m_Mode = mode;
        return GR_OK;
    }

    // Retail: 0x06208440
    int DACOM_API CRampColorRamp::GetKeyCount()
    {
        return m_Keys.Count();
    }

    // Retail: 0x06209b50
    Genresult DACOM_API CRampColorRamp::GetKeyFactoryName(const char** out)
    {
        *out = "FxRampColor";
        return GR_OK;
    }

    // Retail: 0x06207c90
    Genresult DACOM_API CRampColorRamp::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        return GR_OK;
    }

    // Retail: 0x06208450
    Genresult DACOM_API CRampColorRamp::CreateKeyValue(IDAComponent** out)
    {
        const char* name = nullptr;
        GetKeyFactoryName(&name);
        return CreateRampKeyValue(name, out);
    }

    // ---- Free helpers ---------------------------------------------------------------------

    Genresult CreateRampKeyValue(const char* name, IDAComponent** out)
    {
        ComponentDesc desc;
        desc.Size = sizeof(desc);
        desc.InterfaceName = name;
        ICOManager* manager = DACOM_Acquire();
        return manager->CreateInstance(&desc, reinterpret_cast<void**>(out));
    }

    // The allocation is not null-checked.
    // Retail: 0x06208bc0
    void MakeRampSingle(float value, IRampSingle** out)
    {
        CRampSingle* ramp = new CRampSingle();
        ramp->SetMode(RAMP_MODE_EASE_IN_OUT);
        ramp->AddKey(0.0f, &value);
        *out = ramp;
    }

    // The same over CRampColor.
    // Retail: 0x06209240
    void MakeRampColor(const float* rgb, IRampColor** out)
    {
        CRampColor* ramp = new CRampColor();
        ramp->SetMode(RAMP_MODE_EASE_IN_OUT);
        ramp->AddKey(0.0f, rgb);
        *out = ramp;
    }

    // A fresh CAnimatedSingleRamp holding one fresh CFXAnimatedSingle at time 0.
    // Retail: 0x06210900
    void MakeAnimatedSingleRamp(float weight, INestedSingleRamp** out)
    {
        CAnimatedSingleRamp* const ramp = new CAnimatedSingleRamp();
        struct ChildReference
        {
            CFXAnimatedSingle* Child;
            ~ChildReference() noexcept(false)
            {
                if (Child != nullptr)
                    Child->Release();
            }
        };
        ChildReference childReference = {nullptr};
        CFXAnimatedSingle* const child = new CFXAnimatedSingle();
        child->SetWeight(weight);
        childReference.Child = child;
        ramp->AddKey(0.0f, child);
        *out = ramp;
    }

    void MakeRampSingleRamp(float value, INestedSingleRamp** out)
    {
        IRampSingle* child = nullptr;
        MakeRampSingle(value, &child);
        CRampSingleRamp* ramp = new CRampSingleRamp();
        ramp->AddKey(0.0f, child);
        *out = ramp;
        child->Release();
    }

    // The colour twin.
    void MakeRampColorRamp(const float* rgb, IRampColorRamp** out)
    {
        IRampColor* child = nullptr;
        MakeRampColor(rgb, &child);
        CRampColorRamp* ramp = new CRampColorRamp();
        ramp->AddKey(0.0f, child);
        *out = ramp;
        child->Release();
    }

    // ---- CFXAnimatedSingle ----------------------------------------------------------------

    CFXAnimatedSingle::CFXAnimatedSingle() : m_Weight(1.0f), m_Track(nullptr), m_RefCount(1)
    {
    }

    // Retail: 0x06242e70
    CFXAnimatedSingle::~CFXAnimatedSingle()
    {
        if (m_Track != nullptr)
        {
            delete m_Track;
            m_Track = nullptr;
        }
    }

    // {"1.11_IAnimatedSingle", "1.11_IDAComponent"}.
    // Retail: 0x0620ab50
    Genresult DACOM_API CFXAnimatedSingle::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, IID_IAnimatedSingle) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<IFxAnimatedSingle*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0620ac00
    unsigned long DACOM_API CFXAnimatedSingle::AddRef()
    {
        ++m_RefCount;
        return m_RefCount;
    }

    // The CRampSingle Release shape.
    // Retail: 0x0620ac10
    unsigned long DACOM_API CFXAnimatedSingle::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // With a track, erase every key; the buffer is kept.
    // The loop type and the weight are untouched.
    // Retail: 0x06242ec0
    Genresult DACOM_API CFXAnimatedSingle::Reset()
    {
        if (m_Track != nullptr)
            m_Track->m_Keys.clear();
        return GR_OK;
    }

    // The time scratch slot is not re-zeroed per key; SetLoopType's failure
    // is ignored.
    // Retail: 0x06242f30
    Genresult DACOM_API CFXAnimatedSingle::CopyFrom(IFxAnimatedSingle* other)
    {
        Reset();
        const int count = other->GetKeyCount();
        float time = 0.0f;
        int index = 0;
        while (index < count)
        {
            float value[3] = {0.0f, 0.0f, 0.0f};
            other->GetKeyTime(index, &time);
            other->GetKeyValue(index, value);
            AddKey(time, value);
            ++index;
        }
        unsigned long loopType = 0;
        other->GetLoopType(&loopType);
        SetLoopType(loopType);
        float weight = 0.0f;
        other->GetWeight(&weight);
        SetWeight(weight);
        return GR_OK;
    }

    // 0 without a track, else the key count.
    // Retail: 0x06243000
    int DACOM_API CFXAnimatedSingle::GetKeyCount()
    {
        if (m_Track == nullptr)
            return 0;
        return (int)m_Track->m_Keys.size();
    }

    // Retail: 0x06242fd0
    Genresult DACOM_API CFXAnimatedSingle::SetWeight(float weight)
    {
        m_Weight = weight;
        return GR_OK;
    }

    // Retail: 0x06242fe0
    Genresult DACOM_API CFXAnimatedSingle::GetWeight(float* out)
    {
        *out = m_Weight;
        return GR_OK;
    }

    // A new track with loop type 0 and no keys.
    // Retail: 0x06243280
    void CFXAnimatedSingle::EnsureTrack()
    {
        if (m_Track == nullptr)
        {
            m_Track = new Track();
            m_Track->m_LoopType = 0;
        }
    }

    // Retail: 0x06243030
    int DACOM_API CFXAnimatedSingle::AddKey(float time, const float* value)
    {
        EnsureTrack();
        Key key;
        key.Value = value[0];
        key.Time = time;
        key.InSlope = value[1];
        key.OutSlope = value[2];
        return m_Track->InsertKey(key);
    }

    // The insertion index is the first key with key.Time <= its time (unordered keeps
    // scanning), so a new key lands before keys of the same time.
    // Retail: 0x06246780
    int CFXAnimatedSingle::Track::InsertKey(const Key& key)
    {
        const int count = (int)m_Keys.size();
        int index = 0;
        while (index < count && !(key.Time <= m_Keys[index].Time))
            ++index;
        m_Keys.insert(m_Keys.begin() + index, key);
        return index;
    }

    // No track check and no bounds check.
    // Retail: 0x06243080
    Genresult DACOM_API CFXAnimatedSingle::RemoveKey(int index)
    {
        m_Track->m_Keys.erase(m_Track->m_Keys.begin() + index);
        return GR_OK;
    }

    // Retail: 0x062430e0
    double DACOM_API CFXAnimatedSingle::Eval(float time)
    {
        if (m_Track == nullptr)
            return m_Weight;
        // Reset, RemoveKey or a keyless .ale block can leave the track without keys; it then
        // evaluates as no track.
        if (m_Track->m_Keys.empty())
            return m_Weight;
        return m_Track->Eval(time);
    }

    // No bounds check.
    // Retail: 0x06243100
    Genresult DACOM_API CFXAnimatedSingle::GetKeyTime(int index, float* out)
    {
        if (m_Track == nullptr)
        {
            *out = 0.0f;
            return GR_OK;
        }
        *out = m_Track->m_Keys.data()[index].Time;
        return GR_OK;
    }

    // Retail: 0x06243130
    Genresult DACOM_API CFXAnimatedSingle::GetKeyValue(int index, float* out)
    {
        float triple[3] = {0.0f, 0.0f, 0.0f};
        if (m_Track != nullptr)
        {
            const Key& key = m_Track->m_Keys.data()[index];
            triple[0] = key.Value;
            triple[1] = key.InSlope;
            triple[2] = key.OutSlope;
        }
        out[0] = triple[0];
        out[1] = triple[1];
        out[2] = triple[2];
        return GR_OK;
    }

    // Retail: 0x062431a0
    Genresult DACOM_API CFXAnimatedSingle::SetKeyTime(int index, float time, int* outNewIndex)
    {
        if (m_Track == nullptr)
            return GR_GENERIC;
        *outNewIndex = m_Track->SetKeyTime(index, time);
        return GR_OK;
    }

    // Retail: 0x062431d0
    Genresult DACOM_API CFXAnimatedSingle::SetKeyValue(int index, const float* value)
    {
        if (m_Track == nullptr)
            return GR_GENERIC;
        Key& key = m_Track->m_Keys.data()[index];
        key.InSlope = value[1];
        key.OutSlope = value[2];
        key.Value = value[0];
        return GR_OK;
    }

    // Retail: 0x06243210
    Genresult DACOM_API CFXAnimatedSingle::SetLoopType(unsigned long loopType)
    {
        if (m_Track == nullptr)
            return GR_GENERIC;
        m_Track->m_LoopType = loopType;
        return GR_OK;
    }

    // Retail: 0x06243230
    Genresult DACOM_API CFXAnimatedSingle::GetLoopType(unsigned long* out)
    {
        if (m_Track == nullptr)
        {
            *out = 0;
            return GR_OK;
        }
        *out = m_Track->m_LoopType;
        return GR_OK;
    }

    // Retail: 0x06243260
    Genresult DACOM_API CFXAnimatedSingle::ComputeSlopes(unsigned long mode)
    {
        if (m_Track == nullptr)
            return GR_GENERIC;
        m_Track->ComputeSlopes(mode);
        return GR_OK;
    }

    // The factory runs it right after construction.
    // Retail: 0x06242f20
    Genresult DACOM_API CFXAnimatedSingle::Initialize(ComponentDesc* /*Desc*/)
    {
        Reset();
        return GR_OK;
    }

    // The scan continues while newTime < key time or unordered. A stop right after index
    // updates the time in place; otherwise the key is erased and re-inserted as InsertKey
    // does. No bounds check.
    // Retail: 0x06246660
    int CFXAnimatedSingle::Track::SetKeyTime(int index, float newTime)
    {
        const int count = (int)m_Keys.size();
        int scan = 0;
        while (scan < count)
        {
            if (newTime >= m_Keys[scan].Time && scan != index)
                break;
            ++scan;
        }
        if (scan == index + 1)
        {
            m_Keys.data()[index].Time = newTime;
            return index;
        }

        const Key old = m_Keys.data()[index];
        Key moved;
        moved.Value = old.Value;
        moved.Time = newTime;
        moved.InSlope = old.InSlope;
        moved.OutSlope = old.OutSlope;
        m_Keys.erase(m_Keys.begin() + index);

        const int remaining = (int)m_Keys.size();
        int insert = 0;
        while (insert < remaining && !(newTime <= m_Keys[insert].Time))
            ++insert;
        m_Keys.insert(m_Keys.begin() + insert, moved);
        return insert;
    }

    // Sets the slopes of every segment as mode says and m_LoopType to 0. A segment that eases
    // starts or ends with slope 0 and has twice its mean slope at the other end. Unknown modes
    // leave the slopes alone.
    // Retail: 0x06246550
    void CFXAnimatedSingle::Track::ComputeSlopes(unsigned long mode)
    {
        m_LoopType = 0;
        for (size_t index = 1; index < m_Keys.size(); ++index)
        {
            Key& prev = m_Keys[index - 1];
            Key& cur = m_Keys[index];
            const float slope = (cur.Value - prev.Value) / std::max<float>(cur.Time - prev.Time, MIN_KEY_SPAN);

            unsigned long segmentMode = mode;
            if (mode == RAMP_MODE_EASE_IN_WHEN_FALLING)
                segmentMode = prev.Value > cur.Value ? RAMP_MODE_EASE_IN : RAMP_MODE_EASE_OUT;
            else if (mode == RAMP_MODE_EASE_IN_WHEN_RISING)
                segmentMode = prev.Value < cur.Value ? RAMP_MODE_EASE_IN : RAMP_MODE_EASE_OUT;

            switch (segmentMode)
            {
            case RAMP_MODE_STEP:
                prev.OutSlope = BitCast<float>(STEP_SLOPE_BITS);
                break;
            case RAMP_MODE_LINEAR:
                prev.OutSlope = slope;
                cur.InSlope = slope;
                break;
            case RAMP_MODE_EASE_IN:
                prev.OutSlope = 0.0f;
                cur.InSlope = slope * 2.0f;
                break;
            case RAMP_MODE_EASE_OUT:
                prev.OutSlope = slope * 2.0f;
                cur.InSlope = 0.0f;
                break;
            case RAMP_MODE_EASE_IN_OUT:
                prev.OutSlope = 0.0f;
                cur.InSlope = 0.0f;
                break;
            default:
                break;
            }
        }
    }

    // A cubic Hermite segment, or a step (STEP_SLOPE_BITS).
    // Retail: 0x06246950
    float CFXAnimatedSingle::EvalSegment(const Key* a, const Key* b, float time)
    {
        if (a->Time == time)
            return a->Value;
        if (b->Time == time)
            return b->Value;
        if (BitCast<unsigned long>(a->OutSlope) == STEP_SLOPE_BITS)
            return a->Value;

        const float span = b->Time - a->Time;
        const float t = (time - a->Time) / span;
        const float weight = SmoothWeight(t);
        const float outTangent = t * (t - 1.0f) * (t - 1.0f) * a->OutSlope * span;
        const float inTangent = t * t * (t - 1.0f) * b->InSlope * span;
        return a->Value * (1.0f - weight) + b->Value * weight + outTangent + inTangent;
    }

    // Before the first and after the last key the loop type decides (AnimatedSingleLoop). The
    // track must have keys.
    // Retail: 0x062469f0
    float CFXAnimatedSingle::Track::Eval(float time)
    {
        const Key& first = m_Keys.front();
        const Key& last = m_Keys.back();
        const float span = last.Time - first.Time;
        float offset = 0.0f;

        const bool before = time < first.Time;
        if (before || time > last.Time)
        {
            const Key& end = before ? first : last;
            const unsigned long loop = (before ? m_LoopType : m_LoopType >> LOOP_AFTER_SHIFT) & LOOP_MODE_MASK;
            if (loop == LOOP_LINEAR)
                return end.Value + (time - end.Time) * (before ? end.InSlope : end.OutSlope);
            if (loop == LOOP_HOLD || span <= 0.0f)
                return end.Value;

            // The whole cycles away from the keys, negative before them, and the time left over.
            const double elapsed = (double)time - first.Time;
            const int cycle = (int)(before ? elapsed / span - 1.0 : elapsed / span);
            const float rest = (float)std::fmod(elapsed, (double)span);
            const bool mirrored = loop == LOOP_OSCILLATE && (cycle & 1) != 0;
            if (mirrored)
                time = end.Time - rest;
            else
                time = (before ? last.Time : first.Time) + rest;
            if (loop == LOOP_REPEAT_OFFSET)
                offset = (last.Value - first.Value) * (float)cycle;
        }
        // Also for a time that is not a number.
        if (!(time < last.Time))
            return last.Value + offset;

        const Key* segment = m_Keys.data();
        while (segment[1].Time <= time)
            ++segment;
        return EvalSegment(segment, segment + 1, time) + offset;
    }

    // ---- CFXAnimatedTransform -------------------------------------------------------------

    const float CFXAnimatedTransform::s_ChannelDefaults[CFXAnimatedTransform::CHANNEL_COUNT] = {
        0.0f, 0.0f, 0.0f, // Translate X/Y/Z
        0.0f, 0.0f, 0.0f, // Rotate X/Y/Z (degrees)
        1.0f, 1.0f, 1.0f, // Scale X/Y/Z
    };

    // Each channel gets an empty CAnimatedSingleRamp; Reset gives each its default key.
    // Retail: 0x062434c0
    CFXAnimatedTransform::CFXAnimatedTransform() : m_RefCount(1), m_PackedModes(DEFAULT_PACKED_MODES), m_ChannelFlags(0)
    {
        for (unsigned long index = 0; index < CHANNEL_COUNT; ++index)
            m_Children[index] = new CAnimatedSingleRamp();
        Reset();
    }

    // The QI table walk over {"1.11_IAnimatedTransform", "1.11_IDAComponent"}.
    // Retail: 0x0620b910
    Genresult DACOM_API CFXAnimatedTransform::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, IID_IAnimatedTransform) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<IAnimatedTransform*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CFXAnimatedTransform::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        this->~CFXAnimatedTransform();
        ::operator delete(this);
        return 0;
    }

    // Retail: 0x062436a0
    Genresult DACOM_API CFXAnimatedTransform::Reset()
    {
        for (unsigned long index = 0; index < CHANNEL_COUNT; ++index)
        {
            m_Children[index]->Reset();
            CFXAnimatedSingle* key = new CFXAnimatedSingle();
            key->SetWeight(s_ChannelDefaults[index]);
            m_Children[index]->AddKey(0.0f, key);
            key->Release();
        }
        m_ChannelFlags = CHANNEL_ALL_IDENTITY;
        return GR_OK;
    }

    // Retail: 0x06243770
    Genresult DACOM_API CFXAnimatedTransform::CopyFrom(IAnimatedTransform* other)
    {
        for (unsigned long index = 0; index < CHANNEL_COUNT; ++index)
        {
            IDAComponent* otherChild = nullptr;
            other->GetChild(index, &otherChild);
            m_Children[index]->CopyFrom(static_cast<INestedSingleRamp*>(otherChild));
            if (otherChild != nullptr)
                otherChild->Release();
        }
        unsigned long a = 0;
        unsigned long b = 0;
        unsigned long c = 0;
        other->GetPackedModes(&a, &b, &c);
        SetPackedModes(a, b, c);
        other->GetChannelFlags(&m_ChannelFlags);
        return GR_OK;
    }

    // No bounds test.
    // Retail: 0x06243830
    Genresult DACOM_API CFXAnimatedTransform::GetChild(unsigned long index, IDAComponent** out)
    {
        *out = m_Children[index];
        (*out)->AddRef();
        return GR_OK;
    }

    // A channel's bit is set when every key still equals its default (s_ChannelDefaults;
    // unordered counts as different). Examines every key of the channel (EN-022); the original
    // reads key 0 on every pass.
    // Retail: 0x06243850
    Genresult DACOM_API CFXAnimatedTransform::UpdateChannelFlags()
    {
        m_ChannelFlags = 0;
        unsigned long bit = 1;
        for (unsigned long index = 0; index < CHANNEL_COUNT; ++index)
        {
            CAnimatedSingleRamp* child = m_Children[index];
            const int keyCount = child->GetKeyCount();
            bool matchesDefault = true;
            int keyIndex = 0;
            while (keyIndex < keyCount)
            {
                IDAComponent* entryObject = nullptr;
                child->GetKeyValue(keyIndex, &entryObject);
                IFxAnimatedSingle* entry = static_cast<IFxAnimatedSingle*>(entryObject);
                const int entryKeyCount = entry->GetKeyCount();
                float value = 0.0f;
                if (entryKeyCount == 0)
                {
                    entry->GetWeight(&value);
                }
                else if (entryKeyCount == 1)
                {
                    float triple[3] = {0.0f, 0.0f, 0.0f};
                    entry->GetKeyValue(0, triple);
                    value = triple[0];
                }
                else
                {
                    entry->Release();
                    matchesDefault = false;
                    break;
                }
                if (!(value == s_ChannelDefaults[index]))
                {
                    entry->Release();
                    matchesDefault = false;
                    break;
                }
                entry->Release();
                ++keyIndex;
            }
            if (matchesDefault)
                m_ChannelFlags |= bit;
            bit = bit + bit;
        }
        return GR_OK;
    }

    // Turns the two rows into each other by angle degrees.
    static void RotateRows(Matrix& matrix, int rowA, int rowB, float angle)
    {
        const float cosine = std::cos(angle * DEGREES_TO_RADIANS_FLOAT);
        const float sine = std::sin(angle * DEGREES_TO_RADIANS_FLOAT);
        for (int column = 0; column < 3; ++column)
        {
            const float a = matrix.e[rowA][column];
            const float b = matrix.e[rowB][column];
            matrix.e[rowA][column] = cosine * a - sine * b;
            matrix.e[rowB][column] = cosine * b + sine * a;
        }
    }

    // Retail: 0x06243c50
    void CFXAnimatedTransform::BuildEulerRotation3X3(Matrix& out, float angleX, float angleY, float angleZ)
    {
        MatrixSetIdentity(out);
        RotateRows(out, 2, 0, angleY);
        RotateRows(out, 1, 2, angleX);
        RotateRows(out, 0, 1, angleZ);
    }

    // Scale first, then rotation, then translation. Channels at their default are skipped in
    // groups of three.
    // Retail: 0x06243a60
    void DACOM_API CFXAnimatedTransform::Evaluate(float timeA, float timeB, Transform* out)
    {
        TransformSetIdentity(*out);
        const auto channel = [&](int index) { return (float)m_Children[index]->Eval(timeA, timeB); };

        if ((m_ChannelFlags & CHANNEL_ROTATE_MASK) != CHANNEL_ROTATE_MASK)
            BuildEulerRotation3X3(out->rotation, channel(CHANNEL_ROTATE_X), channel(CHANNEL_ROTATE_Y),
                                  channel(CHANNEL_ROTATE_Z));

        if ((m_ChannelFlags & CHANNEL_SCALE_MASK) != CHANNEL_SCALE_MASK)
        {
            const float scales[] = {channel(CHANNEL_SCALE_X), channel(CHANNEL_SCALE_Y), channel(CHANNEL_SCALE_Z)};
            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 3; ++column)
                    out->rotation.e[row][column] *= scales[row];
            }
        }

        if ((m_ChannelFlags & CHANNEL_TRANSLATE_MASK) != CHANNEL_TRANSLATE_MASK)
            out->translation = {channel(CHANNEL_TRANSLATE_X), channel(CHANNEL_TRANSLATE_Y), channel(CHANNEL_TRANSLATE_Z)};
    }

} // namespace AlchemyImpl
