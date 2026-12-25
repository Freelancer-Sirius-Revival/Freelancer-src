// The parametric curves of Thorn: IParamCurve objects that map a time in [0,1] to a value, in
// three evaluator kinds (Catmull-Rom, linear and Hermite).
//
// One implementation serves every registered curve name (CatmullRomPCurve, LinearPCurve,
// SmoothPCurve, StepPCurve, ...); CURVE_SPECS gives each its evaluator.
// docs/re/thorn.md describes the curves.
//
// Retail: Thorn.dll, Src\THORN\ParamCurve.cpp, IParamCurve.

#include "ThornInternal.h"
#include "DACOM/CountedComponent.h"
#include "DACOM/DacomComponentFactory.h"
#include "ThornMath.h"
#include "Decomp/BitCast.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
    enum CurveEval
    {
        EVAL_CATMULL_ROM,
        EVAL_LERP,
        EVAL_HERMITE,
    };

    struct ParamKey
    {
        float t;
        float Value;
        float TangentIn;
        float TangentOut;
        int ID;
    };

    bool KeyTimeLess(const ParamKey& left, const ParamKey& right)
    {
        return left.t < right.t;
    }

    // How a Hermite curve sets the tangents of its keys (the names of the curve classes in
    // CURVE_SPECS); a free-form curve keeps the tangents of its keys.
    enum HermiteType
    {
        HERMITE_NONE = -1, // not a Hermite curve
        HERMITE_STEP = 0,
        HERMITE_LINEAR = 1,
        HERMITE_RAMP_UP = 2,
        HERMITE_RAMP_DOWN = 3,
        HERMITE_SMOOTH = 4,
        HERMITE_BUMP_OUT = 5,
        HERMITE_BUMP_IN = 6,
        HERMITE_FREE_FORM = 7,
    };

    struct CurveSpec
    {
        const char* FactoryName;
        const char* DisplayName;
        CurveEval Eval;
        HermiteType HermiteMode;
        bool ClampNonNegative;
    };

    const float MIN_DELTA_T = 1.0e-4f;

    const float SCALAR_HALF_FLOAT = 0.5f;

    // The search for the interval begins at the time's share of the whole range.
    // Retail: 0x06f30520
    float HermiteEvaluate(const ThornMath::HermiteKnot* begin, int count, float t)
    {
        const int knotCount = begin != nullptr ? count : 0;
        if (knotCount == 1)
        {
            return begin->Value;
        }
        const int lastIndex = knotCount - 1;
        const ThornMath::HermiteKnot* last = begin + lastIndex;
        if (t < begin->t)
        {
            return begin->Value;
        }
        if (t > last->t)
        {
            return last->Value;
        }
        const long long seed = (long long)((t - begin->t) / (last->t - begin->t) *
                                                      (double)lastIndex);
        const ThornMath::HermiteKnot* knot = begin + (int)seed;
        const ThornMath::HermiteKnot* left;
        const ThornMath::HermiteKnot* right;
        if (knot->t > t)
        {
            while (knot > begin && knot->t >= t)
                --knot;
            left = knot;
            right = knot + 1;
        }
        else
        {
            // Runs to the end for NaN, so that left is not before the first knot.
            while (knot <= last && !(knot->t > t))
                ++knot;
            left = knot - 1;
            right = knot <= last ? knot : last;
        }
        return ThornMath::HermiteValue(*left, *right, t);
    }

    // Sets the outgoing and the incoming tangent of each interval. A free-form curve keeps its own.
    void ApplyHermiteTangents(std::vector<ThornMath::HermiteKnot>& knots, HermiteType tangentMode)
    {
        const int count = (int)knots.size();
        for (int index = 0; index < count - 1; ++index)
        {
            ThornMath::HermiteKnot* current = &knots[index];
            ThornMath::HermiteKnot* next = &knots[index + 1];
            float deltaT = next->t - current->t;
            const float deltaV = next->Value - current->Value;
            if (deltaT < MIN_DELTA_T)
                deltaT = MIN_DELTA_T;
            switch (tangentMode)
            {
            case HERMITE_STEP:
                BitCopy(current->MOut, ThornMath::STEP_TANGENT_BITS); // HermiteValue tests the bits
                break;
            case HERMITE_LINEAR:
            {
                const float slope = deltaV / deltaT;
                next->MIn = slope;
                current->MOut = slope;
                break;
            }
            case HERMITE_SMOOTH:
                current->MOut = 0.0f;
                next->MIn = 0.0f;
                break;
            case HERMITE_BUMP_OUT:
            {
                // The outgoing tangent is used unless the value falls.
                const float tangent = deltaV / (deltaT * SCALAR_HALF_FLOAT);
                if (current->Value > next->Value)
                {
                    current->MOut = 0.0f;
                    next->MIn = tangent;
                }
                else
                {
                    current->MOut = tangent;
                    next->MIn = 0.0f;
                }
                break;
            }
            case HERMITE_RAMP_UP:
            case HERMITE_RAMP_DOWN:
            case HERMITE_BUMP_IN:
            {
                // Bump in uses the incoming tangent only where the value rises.
                const float tangent = deltaV / (deltaT * SCALAR_HALF_FLOAT);
                const bool incoming = tangentMode == HERMITE_RAMP_UP || (tangentMode == HERMITE_BUMP_IN && current->Value < next->Value);
                if (incoming)
                {
                    current->MOut = 0.0f;
                    next->MIn = tangent;
                }
                else
                {
                    current->MOut = tangent;
                    next->MIn = 0.0f;
                }
                break;
            }
            default:
                break;
            }
        }
    }

    // The curves in registration order. The second LinearPCurve uses Hermite knots with linear slopes; DACOM asks
    // the factory that registered last, so a script gets this one.
    const CurveSpec CURVE_SPECS[] = {
        {"CatmullRomPCurve", "CatmullRom", EVAL_CATMULL_ROM, HERMITE_NONE, false},
        {"ThornParamCurve", "CatmullRom(non-negative)", EVAL_CATMULL_ROM, HERMITE_NONE, true},
        {"LinearPCurve", "Linear", EVAL_LERP, HERMITE_NONE, false},
        {"ThornLPCurve", "Linear(non-negative)", EVAL_LERP, HERMITE_NONE, true},
        {"SmoothPCurve", "Smooth", EVAL_HERMITE, HERMITE_SMOOTH, false},
        {"StepPCurve", "Step", EVAL_HERMITE, HERMITE_STEP, false},
        {"LinearPCurve", "Linear", EVAL_HERMITE, HERMITE_LINEAR, false},
        {"RampUpPCurve", "Ramp Up", EVAL_HERMITE, HERMITE_RAMP_UP, false},
        {"RampDownPCurve", "Ramp Down", EVAL_HERMITE, HERMITE_RAMP_DOWN, false},
        {"BumpOutPCurve", "Bump Out", EVAL_HERMITE, HERMITE_BUMP_OUT, false},
        {"BumpInPCurve", "Bump In", EVAL_HERMITE, HERMITE_BUMP_IN, false},
        {"FreeFormPCurve", "Free Form", EVAL_HERMITE, HERMITE_FREE_FORM, false},
    };

    class CParamCurve final : public CCountedComponent<CParamCurve, IParamCurve>
    {
    public:
        // A new curve goes from value 0 at time 0 (key 0) to value 1 at time 1 (key 1).
        CParamCurve(const CurveSpec* spec)
            : m_Spec(spec), m_NextID(2)
        {
            m_Keys[0] = {0.0f, 0.0f, 0.0f, 0.0f, 0};
            m_Keys[1] = {1.0f, 1.0f, 0.0f, 0.0f, 1};
            Rebuild();
        }

        IDAComponent* FindInterface(const char* iid)
        {
            return std::strcmp(iid, IID_IParamCurve) == 0 ? this : nullptr;
        }

        float DACOM_API Evaluate(float t) override
        {
            if (m_Spec != nullptr && m_Spec->Eval == EVAL_HERMITE)
            {
                return HermiteEvaluate(m_Knots.data(), (int)m_Knots.size(), t);
            }
            if (m_Spec != nullptr && m_Spec->Eval == EVAL_LERP)
            {
                return EvaluateLerp(t);
            }

            const std::size_t count = m_SortedKeys.size();
            for (std::size_t index = 0; index < count; ++index)
            {
                const ParamKey& key = m_SortedKeys[index];
                if (key.t > t)
                {
                    if (index == 0)
                    {
                        break;
                    }
                    return EvaluateCatmull(index - 1, t);
                }
                if (key.t == t)
                {
                    return key.Value;
                }
            }
            return 0.0f;
        }

        // The two end keys keep their times, whatever time is given.
        bool DACOM_API ReplaceKey(int id, float time, float value, float tangentIn,
                                  float tangentOut) override
        {
            ParamKey* key = FindKeyByID(id);
            if (key == nullptr)
                return false;
            const float zero = 0.0f;
            const float one = 1.0f;
            float targetT;
            if (id == 0)
                targetT = zero;
            else if (id == 1)
                targetT = one;
            else
            {
                // Only a time strictly between the ends is accepted.
                if (!(time > zero && time < one))
                    return false;
                targetT = time;
            }
            key->t = targetT;
            key->Value = value;
            key->TangentOut = tangentOut;
            key->TangentIn = tangentIn;
            Rebuild();
            return true;
        }

        bool DACOM_API ReadKey(int id, float* outTime, float* outValue, float* outTangentIn,
                               float* outTangentOut) override
        {
            ParamKey* key = FindKeyByID(id);
            if (key == nullptr)
                return false;
            BitCopy(*outTime, key->t);
            BitCopy(*outValue, key->Value);
            BitCopy(*outTangentIn, key->TangentIn);
            BitCopy(*outTangentOut, key->TangentOut);
            return true;
        }

        // A time of 0 or 1 replaces the end key and returns its ID.
        // Retail: 0x06f2f560
        int DACOM_API AddKey(float time, float value, float tangentIn, float tangentOut) override
        {
            const float zero = 0.0f;
            const float one = 1.0f;
            int timeClass = 3;
            if (!(time >= zero && time <= one))
                timeClass = -1;
            else if (time == zero)
                timeClass = 0;
            else if (time == one)
                timeClass = 1;
            if (timeClass < 0)
                return -1;

            if (timeClass == 0)
            {
                ReplaceKey(0, time, value, tangentIn, tangentOut);
                return 0;
            }
            if (timeClass == 1)
            {
                ReplaceKey(1, time, value, tangentIn, tangentOut);
                return 1;
            }

            const int returnedID = m_NextID;
            ParamKey key;
            BitCopy(key.t, time);
            BitCopy(key.Value, value);
            BitCopy(key.TangentIn, tangentIn);
            BitCopy(key.TangentOut, tangentOut);
            key.ID = returnedID;
            // After an overflow of the counter, a new key replaces the key that has its ID.
            m_Keys[returnedID] = key;
            // -1 is the error result, 0 and 1 are the end keys.
            do
            {
                const unsigned int nextBits = (unsigned int)m_NextID + 1;
                m_NextID = (int)nextBits;
            }
            while (m_NextID == -1 || m_NextID == 0 || m_NextID == 1);
            Rebuild();
            return returnedID;
        }

        bool DACOM_API DeleteKey(int id) override
        {
            if (id == 0 || id == 1)
                return false;
            if (m_Keys.erase(id) == 0)
                return false;
            Rebuild();
            return true;
        }

        // Retail: 0x06f2f7b0
        unsigned int DACOM_API GetKeyCount() const override
        {
            return (unsigned int)m_Keys.size();
        }

        // Index counts the keys in time order.
        int DACOM_API GetKeyID(int index) const override
        {
            if ((unsigned int)index >= (unsigned int)m_SortedKeys.size())
                return -1;
            return m_SortedKeys[(unsigned int)index].ID;
        }

        const char* DACOM_API GetClassID() const override
        {
            return m_Spec != nullptr ? m_Spec->FactoryName : "";
        }

        const char* DACOM_API GetDisplayName() const override
        {
            return m_Spec != nullptr ? m_Spec->DisplayName : "";
        }

        // Period 0 gives time 0. Period -1 is handled apart because INT_MIN / -1 faults.
        // Retail: 0x06f2f810
        float DACOM_API WrapEvaluate(int elapsed, int period) override
        {
            float t = 0.0f;
            if (period != 0)
            {
                const int remainder = period == -1 ? 0 : elapsed % period;
                t = (float)(remainder / (double)period);
            }
            return Evaluate(t);
        }

        // Copies the keys in time order; keys at the same time stay in ID order. A Hermite curve
        // then builds its knots from them.
        void DACOM_API Rebuild() override
        {
            m_SortedKeys.clear();
            for (std::map<int, ParamKey>::const_iterator key = m_Keys.begin(); key != m_Keys.end();
                 ++key)
            {
                m_SortedKeys.push_back(key->second);
            }
            std::stable_sort(m_SortedKeys.begin(), m_SortedKeys.end(), KeyTimeLess);
            if (m_Spec != nullptr && m_Spec->ClampNonNegative)
                ClampNonNegative();
            if (m_Spec == nullptr || m_Spec->Eval != EVAL_HERMITE)
                return;

            m_Knots.clear();
            for (std::map<int, ParamKey>::const_iterator key = m_Keys.begin(); key != m_Keys.end();
                 ++key)
            {
                ThornMath::HermiteKnot knot;
                BitCopy(knot.Value, key->second.Value);
                BitCopy(knot.t, key->second.t);
                BitCopy(knot.MIn, key->second.TangentIn);
                BitCopy(knot.MOut, key->second.TangentOut);
                InsertKnot(knot);
            }
            ApplyHermiteTangents(m_Knots, m_Spec->HermiteMode);
        }

    private:
        // A knot goes before the first knot whose time is not smaller.
        // Retail: 0x06f302b0
        void InsertKnot(const ThornMath::HermiteKnot& knot)
        {
            std::vector<ThornMath::HermiteKnot>::iterator position = m_Knots.begin();
            while (position != m_Knots.end() && knot.t > position->t)
                ++position;
            m_Knots.insert(position, knot);
        }

        ParamKey* FindKeyByID(int id)
        {
            std::map<int, ParamKey>::iterator key = m_Keys.find(id);
            return key == m_Keys.end() ? nullptr : &key->second;
        }

        // No value may be below 0 or below the value before it.
        void ClampNonNegative()
        {
            // The new value is written to the list and to the key.
            float tracker = 0.0f;
            for (std::vector<ParamKey>::iterator key = m_SortedKeys.begin();
                 key != m_SortedKeys.end(); ++key)
            {
                if (key->Value < tracker)
                {
                    key->Value = tracker;
                    ParamKey* stored = FindKeyByID(key->ID);
                    if (stored != nullptr)
                        stored->Value = tracker;
                }
                tracker = key->Value;
            }
        }

        float EvaluateLerp(float t) const
        {
            const std::size_t count = m_SortedKeys.size();
            for (std::size_t index = 0; index < count; ++index)
            {
                if (m_SortedKeys[index].t > t)
                {
                    if (index == 0)
                    {
                        break;
                    }
                    const ParamKey& before = m_SortedKeys[index - 1];
                    const ParamKey& after = m_SortedKeys[index];
                    return ThornMath::LerpKeys(before.t, before.Value, after.t, after.Value, t);
                }
            }
            return 0.0f;
        }

        float EvaluateCatmull(std::size_t left, float t) const
        {
            const std::size_t right = left + 1;
            const float t0 = m_SortedKeys[left].t;
            const float t1 = m_SortedKeys[right].t;
            const float u = (float)(((double)t - t0) / ((double)t1 - t0));
            // At the ends the inner value is used twice.
            const float p1 = m_SortedKeys[left].Value;
            const float p2 = m_SortedKeys[right].Value;
            const float p0 = left > 0 ? m_SortedKeys[left - 1].Value : p1;
            const float p3 = right + 1 < m_SortedKeys.size() ? m_SortedKeys[right + 1].Value : p2;
            return ThornMath::CatmullRomValue(p0, p1, p2, p3, u);
        }

        const CurveSpec* m_Spec;
        std::map<int, ParamKey> m_Keys;        // by ID
        std::vector<ParamKey> m_SortedKeys;    // copies of the keys in time order
        std::vector<ThornMath::HermiteKnot> m_Knots; // only for Hermite curves; in time order
        int m_NextID;
    };

    // Creates curves of one spec. Curves do not aggregate: Outer and InnerOut of the descriptor are not read.
    class CParamCurveFactory final : public CDacomComponentFactory
    {
    public:
        explicit CParamCurveFactory(const CurveSpec* spec) : CDacomComponentFactory(spec->FactoryName), m_Spec(spec) {}

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            *instance = nullptr;
            if (!Accepts<AggregatedComponentDesc>(desc))
                return GR_INTERFACE_UNSUPPORTED;
            CParamCurve* const curve = new (std::nothrow) CParamCurve(m_Spec);
            if (curve == nullptr)
                return GR_OUT_OF_MEMORY;
            *instance = static_cast<IParamCurve*>(curve);
            return GR_OK;
        }

    private:
        const CurveSpec* m_Spec;
    };
} // namespace

void RegisterParamCurves()
{
    for (const CurveSpec& spec : CURVE_SPECS)
    {
        CParamCurveFactory* const factory = new (std::nothrow) CParamCurveFactory(&spec);
        if (factory == nullptr)
            continue;
        DACOM_Acquire()->RegisterComponent(factory, spec.FactoryName, DACOM_REGISTER_PRIORITY_LOWER);
        factory->Release();
    }
}
