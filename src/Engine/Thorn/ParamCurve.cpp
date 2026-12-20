// The parametric curves of Thorn: IParamCurve objects that map a time in [0,1] to a value, in
// three evaluator kinds (Catmull-Rom, linear and Hermite).
//
// One implementation serves every registered curve name (CatmullRomPCurve, LinearPCurve,
// SmoothPCurve, StepPCurve, ...); ThornCreateParamCurve, called by the factories in Thorn.cpp,
// picks the evaluator. The architecture is described in docs/re/thorn.md.
//
// Retail: Thorn.dll, Src\THORN\ParamCurve.cpp, IParamCurve.

#include "ThornInternal.h"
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

    void StoreParamFloat(ThornExtendedProgress* output, const float* value)
    {
        __asm
        {
            mov ecx, value
            fld dword ptr [ecx]
            mov ecx, output
            fstp tbyte ptr [ecx]
        }
    }

    // Orders keys by time. AddKey and ReplaceKey refuse a NaN time, so the times are ordered.
    bool KeyTimeLess(const ParamKey& left, const ParamKey& right)
    {
        return left.t < right.t;
    }

    struct HermiteKnot
    {
        float Value;
        float t;
        float MIn;
        float MOut;
    };

    // How a Hermite curve sets the tangents of its keys (the names of the curve classes in
    // SpecFor); a free-form curve keeps the tangents of its keys.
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

    // Tangent bits of a step key (all ones), tested by Hermite1D.
    const unsigned int STEP_TANGENT_BITS = 0xFFFFFFFF;

    const float SCALAR_ONE = 1.0f;
    const float SCALAR_HALF_FLOAT = 0.5f;
    const float SCALAR_THREE = 3.0f;
    const float SCALAR_FOUR = 4.0f;
    const float SCALAR_FIVE = 5.0f;
    const double SCALAR_HALF = 0.5;

    // Keeps the complete extended x87 value in the output, including the caller's nullable
    // outside values. A C++ float polynomial would round U², U³ and the intermediate sums
    // before the stores.
    // Retail: 0x06f2f2f0
    __declspec(naked) void __cdecl CatmullRom1D(const float* p0, const float* p1,
                                               const float* p2, const float* p3, float u, ThornExtendedProgress* output)
    {
        __asm
        {
            fld dword ptr [esp + 14h]
            mov eax, dword ptr [esp + 4]
            test eax, eax
            fmul dword ptr [esp + 14h]
            fld dword ptr [esp + 14h]
            push esi
            mov esi, dword ptr [esp + 0ch]
            fmul st(0), st(1)
            jnz ScalarLeftPresent
            mov eax, esi
        ScalarLeftPresent:
            mov edx, dword ptr [esp + 14h]
            test edx, edx
            mov ecx, dword ptr [esp + 10h]
            jnz ScalarRightPresent
            mov edx, ecx
        ScalarRightPresent:
            fld dword ptr [eax]
            fadd st(0), st(0)
            fld dword ptr [esi]
            fmul SCALAR_FIVE
            fsubp st(1), st(0)
            fld dword ptr [ecx]
            fmul SCALAR_FOUR
            faddp st(1), st(0)
            fsub dword ptr [edx]
            fmulp st(2), st(0)
            fld dword ptr [esi]
            fmul SCALAR_THREE
            fsub dword ptr [eax]
            fld dword ptr [ecx]
            fmul SCALAR_THREE
            fsubp st(1), st(0)
            fadd dword ptr [edx]
            fmul st(0), st(1)
            faddp st(2), st(0)
            fld dword ptr [ecx]
            fsub dword ptr [eax]
            fmul dword ptr [esp + 18h]
            faddp st(2), st(0)
            fld dword ptr [esi]
            pop esi
            fadd st(0), st(0)
            faddp st(2), st(0)
            fxch st(1)
            fmul SCALAR_HALF
            fstp st(1)
            mov eax, dword ptr [esp + 18h]
            fstp tbyte ptr [eax]
            ret
        }
    }

    __declspec(naked) void __cdecl ParamLerp(const ParamKey* left, const ParamKey* right, const float* t, ThornExtendedProgress* output)
    {
        // Extended subtraction, division, product and sum into the 80-bit output.
        __asm
        {
            // Copy input bits into private argument scratch, without an FP load.
            mov eax, dword ptr [esp + 0ch]
            mov eax, dword ptr [eax]
            mov dword ptr [esp + 0ch], eax
            mov eax, dword ptr [esp + 4]
            mov ecx, dword ptr [esp + 8]
            fld dword ptr [eax]ParamKey.Value
            fld dword ptr [esp + 0ch]
            fsub dword ptr [eax]ParamKey.t
            fld dword ptr [ecx]ParamKey.t
            fsub dword ptr [eax]ParamKey.t
            fdivp st(1), st(0)
            fld dword ptr [ecx]ParamKey.Value
            fsub st(0), st(2)
            fmulp st(1), st(0)
            faddp st(1), st(0)
            mov eax, dword ptr [esp + 10h]
            fstp tbyte ptr [eax]
            ret
        }
    }

    // Only the normalized S is stored as float.
    // Retail: 0x06f30480
    __declspec(naked) void __cdecl Hermite1D(const HermiteKnot& a, const HermiteKnot& b, const float* t, ThornExtendedProgress* output)
    {
        __asm
        {
            // Copy input bits into private argument scratch, without an FP load.
            mov eax, dword ptr [esp + 0ch]
            mov eax, dword ptr [eax]
            mov dword ptr [esp + 0ch], eax
            mov ecx, dword ptr [esp + 4]
            fld dword ptr [ecx]HermiteKnot.t
            fcomp dword ptr [esp + 0ch]
            fnstsw ax
            test ah, 44h
            jp CompareRight
            fld dword ptr [ecx]HermiteKnot.Value
            jmp HermiteStoreOutput
        CompareRight:
            mov edx, dword ptr [esp + 8]
            fld dword ptr [edx]HermiteKnot.t
            fcomp dword ptr [esp + 0ch]
            fnstsw ax
            test ah, 44h
            jp NormalizeTime
            fld dword ptr [edx]HermiteKnot.Value
            jmp HermiteStoreOutput
        NormalizeTime:
            fld dword ptr [edx]HermiteKnot.t
            mov eax, dword ptr [ecx]HermiteKnot.MOut
            cmp eax, -1
            fsub dword ptr [ecx]HermiteKnot.t
            fld dword ptr [esp + 0ch]
            fsub dword ptr [ecx]HermiteKnot.t
            fdiv st(0), st(1)
            fstp dword ptr [esp + 0ch]
            jnz EvaluatePolynomial
            fstp st(0)
            fld dword ptr [ecx]HermiteKnot.Value
            jmp HermiteStoreOutput
        EvaluatePolynomial:
            fld dword ptr [esp + 0ch]
            fmul dword ptr [esp + 0ch]
            fld dword ptr [esp + 0ch]
            fmul st(0), st(1)
            fld st(0)
            fadd st(0), st(1)
            fld st(2)
            fmul SCALAR_THREE
            fld st(3)
            fadd st(0), st(0)
            fsubr st(0), st(3)
            fadd dword ptr [esp + 0ch]
            fmul dword ptr [ecx]HermiteKnot.MOut
            fmul st(0), st(5)
            fxch st(3)
            fsub st(0), st(4)
            fmul dword ptr [edx]HermiteKnot.MIn
            fmul st(0), st(5)
            faddp st(3), st(0)
            fld st(1)
            fsub st(0), st(1)
            fadd SCALAR_ONE
            fmul dword ptr [ecx]HermiteKnot.Value
            faddp st(3), st(0)
            fsub st(0), st(1)
            fmul dword ptr [edx]HermiteKnot.Value
            faddp st(2), st(0)
            fxch st(1)
            fstp st(3)
            fstp st(0)
            fstp st(0)
        HermiteStoreOutput:
            mov eax, dword ptr [esp + 10h]
            fstp tbyte ptr [eax]
            ret
        }
    }

    // Endpoints, a seed index from the time's share of the whole range, then a walk
    // to the pair that brackets T.
    // Retail: 0x06f30520
    void HermiteEvaluate(const HermiteKnot* begin, int count, const float* t, ThornExtendedProgress* output)
    {
        const int knotCount = begin != nullptr ? count : 0;
        if (knotCount == 1)
        {
            StoreParamFloat(output, &begin->Value);
            return;
        }
        const int lastIndex = knotCount - 1;
        const HermiteKnot* last = begin + lastIndex;
        if (*t < begin->t)
        {
            StoreParamFloat(output, &begin->Value);
            return;
        }
        if (*t > last->t)
        {
            StoreParamFloat(output, &last->Value);
            return;
        }
        // Truncated to a 64-bit integer from the unrounded quotient; the low half is the index.
        const long long seed = (long long)((*t - begin->t) / (last->t - begin->t) *
                                                      (double)lastIndex);
        const HermiteKnot* knot = begin + (int)seed;
        const HermiteKnot* left;
        const HermiteKnot* right;
        if (knot->t > *t)
        {
            while (knot > begin && !(knot->t < *t))
                --knot;
            left = knot;
            right = knot + 1;
        }
        else
        {
            while (knot <= last && !(knot->t > *t))
                ++knot;
            left = knot - 1;
            // A NaN time passes every knot; the pair then stays on the last knot.
            right = knot <= last ? knot : last;
        }
        Hermite1D(*left, *right, t, output);
    }

    // Set the outgoing and incoming tangents of each interval. Free-form keys
    // retain the two tangents supplied by the script.
    void ApplyHermiteTangents(std::vector<HermiteKnot>& knots, HermiteType tangentMode)
    {
        const int count = (int)knots.size();
        for (int index = 0; index < count - 1; ++index)
        {
            HermiteKnot* current = &knots[index];
            HermiteKnot* next = &knots[index + 1];
            // Both differences are calculated before the clamp, even for a mode that does not
            // use them.
            float deltaT = next->t - current->t;
            const float deltaV = next->Value - current->Value;
            if (deltaT < MIN_DELTA_T)
                deltaT = MIN_DELTA_T;
            switch (tangentMode)
            {
            case HERMITE_STEP:
                BitCopy(current->MOut, STEP_TANGENT_BITS); // a marker, tested as an integer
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
                // Bump out: the outgoing tangent unless the value strictly falls.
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
                // Bump in uses the incoming tangent only where the value strictly rises.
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

    // The duplicate LinearPCurve factory uses Hermite knots with linear slopes.
    const CurveSpec* SpecFor(const char* factoryName, bool deadSecondLinear)
    {
        static const CurveSpec specs[] = {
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

        if (factoryName == nullptr)
            return nullptr;

        if (ThornNameEqual(factoryName, "LinearPCurve"))
            return deadSecondLinear ? &specs[6] : &specs[2];

        const int count = (int)(sizeof(specs) / sizeof(specs[0]));
        for (int index = 0; index < count; ++index)
        {
            if (ThornNameEqual(factoryName, specs[index].FactoryName))
                return &specs[index];
        }
        return nullptr;
    }

    class CParamCurve final : public IParamCurve
    {
    public:
        // A new curve has the two endpoint keys: ID 0 at time 0 with value 0, and ID 1 at time 1
        // with value 1.
        CParamCurve(const CurveSpec* spec)
            : m_RefCount(1), m_Spec(spec), m_NextID(2)
        {
            m_Keys[0] = {0.0f, 0.0f, 0.0f, 0.0f, 0};
            m_Keys[1] = {1.0f, 1.0f, 0.0f, 0.0f, 1};
            Rebuild();
        }

        // One QueryInterface for every curve type, walking a one-entry IID table.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            // The table compares bytes exactly, including case.
            if (std::strcmp(iid, IID_IParamCurve) != 0)
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AddRef();
            *out = static_cast<IParamCurve*>(this);
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

        // Release is the same in every curve class: at zero the curve is deleted.
        unsigned long DACOM_API Release() override
        {
            // Only a positive count is decremented; zero still tears down.
            if (m_RefCount != 0)
                --m_RefCount;
            if (m_RefCount == 0)
            {
                m_RefCount = 1;
                delete this;
                return 0;
            }
            return m_RefCount;
        }

#pragma warning(push)
#pragma warning(disable: 4716) // The return value is left on the x87 stack.
        float DACOM_API Evaluate(float t) override
        {
            ThornExtendedProgress result;
            // The typed worker preserves its result in 80-bit output storage.
            // Pass the original argument address: no FP load before worker comparisons.
            EvaluateExtended(&t, &result);
            __asm { fld tbyte ptr result }
        }
#pragma warning(pop)

        // Typed path for callers that want the extended result.
        // The only concrete IParamCurve producer is this final class.
        void DACOM_API EvaluateToExtended(const float* t, ThornExtendedProgress* output) override
        {
            EvaluateExtended(t, output);
        }

        // The signed remainder of elapsed / period, divided by period and stored once as float.
        // Period 0 gives time 0, and period -1 gives -0 also for INT_MIN, where the division
        // would fault.
        static float WrapTime(int elapsed, int period)
        {
            if (period == 0)
                return 0.0f;
            const int remainder = period == -1 ? 0 : elapsed % period;
            return (float)(remainder / (double)period);
        }

        void DACOM_API WrapEvaluateToExtended(int elapsed, int period,
                                              ThornExtendedProgress* output) override
        {
            const float normalized = WrapTime(elapsed, period);
            EvaluateToExtended(&normalized, output);
        }

        // The two endpoint IDs keep their fixed times, regardless of the input time.
        bool DACOM_API ReplaceKey(int id, float time, float value, float tangentIn,
                                  float tangentOut) override
        {
            // The tree is keyed by signed ID, not by time.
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
                // A time at or beyond either end, and a NaN time, are refused.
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
            // Sequential raw reads, one field at a time (an output may alias a later field).
            BitCopy(*outTime, key->t);
            BitCopy(*outValue, key->Value);
            BitCopy(*outTangentIn, key->TangentIn);
            BitCopy(*outTangentOut, key->TangentOut);
            return true;
        }

        // Adding an endpoint replaces its reserved key.
        // Retail: 0x06f2f560
        int DACOM_API AddKey(float time, float value, float tangentIn, float tangentOut) override
        {
            const float zero = 0.0f;
            const float one = 1.0f;
            // Rejects a time outside [0,1] and a NaN time; selects only ordered endpoint
            // equality.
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
                // Returns the reserved endpoint ID 0, whatever ReplaceKey does.
                ReplaceKey(0, time, value, tangentIn, tangentOut);
                return 0;
            }
            if (timeClass == 1)
            {
                // Returns the reserved endpoint ID 1, not m_NextID.
                ReplaceKey(1, time, value, tangentIn, tangentOut);
                return 1;
            }

            const int returnedID = m_NextID;
            ParamKey key;
            // Raw word copies.
            BitCopy(key.t, time);
            BitCopy(key.Value, value);
            BitCopy(key.TangentIn, tangentIn);
            BitCopy(key.TangentOut, tangentOut);
            key.ID = returnedID;
            // After the ID counter wraps, a new key replaces the key that has its ID.
            m_Keys[returnedID] = key;
            // The next ID skips -1 and the endpoint IDs 0 and 1.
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

        // Returns the number of keys.
        // Retail: 0x06f2f7b0
        unsigned int DACOM_API GetKeyCount() override
        {
            return (unsigned int)m_Keys.size();
        }

        // The index counts keys in time order; the edits take the ID.
        int DACOM_API GetKeyID(int index) override
        {
            if ((unsigned int)index >= (unsigned int)m_SortedKeys.size())
                return -1;
            return m_SortedKeys[(unsigned int)index].ID;
        }

        const char* DACOM_API GetClassID() override
        {
            return m_Spec != nullptr ? m_Spec->FactoryName : "";
        }

        const char* DACOM_API GetDisplayName() override
        {
            return m_Spec != nullptr ? m_Spec->DisplayName : "";
        }

#pragma warning(push)
#pragma warning(disable: 4716) // Virtual evaluator returns the extended value on the x87 stack.
        // Retail: 0x06f2f810
        float DACOM_API WrapEvaluate(int elapsed, int period) override
        {
            return Evaluate(WrapTime(elapsed, period));
        }
#pragma warning(pop)

        // Copies the keys into the time-ordered list; keys of equal time keep their ID order.
        // A Hermite curve then builds its knots from the keys and sets their tangents.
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
                HermiteKnot knot;
                BitCopy(knot.Value, key->second.Value);
                BitCopy(knot.t, key->second.t);
                BitCopy(knot.MIn, key->second.TangentIn);
                BitCopy(knot.MOut, key->second.TangentOut);
                InsertKnot(knot);
            }
            ApplyHermiteTangents(m_Knots, m_Spec->HermiteMode);
        }

        int DACOM_API Slot15PersistStub(void* /*param1*/) override { return 0; }
        int DACOM_API Slot16PersistStub(void* /*param1*/) override { return 0; }

    private:
        // Inserts one Hermite knot into the time-ordered knots, before the first knot whose time
        // is equal or greater.
        // Retail: 0x06f302b0
        void InsertKnot(const HermiteKnot& knot)
        {
            std::vector<HermiteKnot>::iterator position = m_Knots.begin();
            while (position != m_Knots.end() && !(knot.t <= position->t))
                ++position;
            m_Knots.insert(position, knot);
        }

        ParamKey* FindKeyByID(int id)
        {
            std::map<int, ParamKey>::iterator key = m_Keys.find(id);
            return key == m_Keys.end() ? nullptr : &key->second;
        }

        // Clamp each value to at least the previous value, starting at zero.
        void ClampNonNegative()
        {
            // In time order; a clamped value is written to the list and to the key.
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

        void __thiscall EvaluateExtended(const float* t, ThornExtendedProgress* output) const
        {
            if (m_Spec != nullptr && m_Spec->Eval == EVAL_HERMITE)
            {
                HermiteEvaluate(m_Knots.data(), (int)m_Knots.size(), t, output);
                return;
            }
            if (m_Spec != nullptr && m_Spec->Eval == EVAL_LERP)
            {
                EvaluateLerp(t, output);
                return;
            }

            // Breaks only for key t > T; otherwise ordered equality returns this key's value.
            // Unordered continues the walk.
            const std::size_t count = m_SortedKeys.size();
            for (std::size_t index = 0; index < count; ++index)
            {
                const ParamKey& key = m_SortedKeys[index];
                if (key.t > *t)
                {
                    if (index == 0)
                        break;
                    EvaluateCatmull(index - 1, t, output);
                    return;
                }
                if (key.t == *t)
                {
                    StoreParamFloat(output, &key.Value);
                    return;
                }
            }
            const float zero = 0.0f;
            StoreParamFloat(output, &zero);
        }

        void EvaluateLerp(const float* t, ThornExtendedProgress* output) const
        {
            // Finds the FIRST key strictly greater than T. Equal and unordered continue, so even
            // T == last returns zero.
            const std::size_t count = m_SortedKeys.size();
            for (std::size_t index = 0; index < count; ++index)
            {
                if (m_SortedKeys[index].t > *t)
                {
                    if (index == 0)
                        break;
                    ParamLerp(&m_SortedKeys[index - 1], &m_SortedKeys[index], t, output);
                    return;
                }
            }
            const float zero = 0.0f;
            StoreParamFloat(output, &zero);
        }

        // Evaluates the interval from key `left` to the next key. A missing outside key passes
        // null.
        void EvaluateCatmull(std::size_t left, const float* t, ThornExtendedProgress* output) const
        {
            const std::size_t right = left + 1;
            const float* t0 = &m_SortedKeys[left].t;
            const float* t1 = &m_SortedKeys[right].t;
            // Unrounded differences and quotient, one float store.
            const float u = (*t - *t0) / (*t1 - *t0);
            const float* p0 = left > 0 ? &m_SortedKeys[left - 1].Value : nullptr;
            const float* p3 = right + 1 < m_SortedKeys.size() ? &m_SortedKeys[right + 1].Value
                                                               : nullptr;
            CatmullRom1D(p0, &m_SortedKeys[left].Value, &m_SortedKeys[right].Value, p3, u, output);
        }

        unsigned long m_RefCount;
        const CurveSpec* m_Spec;
        std::map<int, ParamKey> m_Keys;        // By ID.
        std::vector<ParamKey> m_SortedKeys;    // Copies of the keys in time order.
        std::vector<HermiteKnot> m_Knots;      // Hermite curves only, in time order.
        int m_NextID;
    };

    IDAComponent* CreateParamCurveObject(const char* factoryName, bool deadSecondLinear)
    {
        const CurveSpec* spec = SpecFor(factoryName, deadSecondLinear);
        if (spec == nullptr)
            return nullptr;
        CParamCurve* object = new (std::nothrow) CParamCurve(spec);
        if (object == nullptr)
            return nullptr;
        return static_cast<IParamCurve*>(object);
    }
} // namespace

IDAComponent* ThornCreateParamCurve(const char* factoryName, bool deadSecondLinear)
{
    return CreateParamCurveObject(factoryName, deadSecondLinear);
}
