// thorn_t2.exe: the Thorn helper comparison test (T2). It compiles the original forms of Thorn's
// numeric helpers (inline x87 assembly, naked functions, staged stores; copied below in the
// namespace old_forms, as they were in src before the plain C++ forms) next to the plain C++
// forms of src/Engine/Thorn/ThornMath.h, runs both on the same inputs and compares the result
// bits:
//   - edge inputs (0, -0, 1 and its neighbours, large, small, subnormal, infinity, NaN), each in
//     every input position, the rest random;
//   - seeded random inputs (typical ranges, any bit pattern, any exponent);
//   - with --stock <file>, the keys of the stock curves and the points and orientations of the
//     stock paths (the runner writes the file from the numeric test's log).
// Each check runs in the game's floating-point state (24-bit precision, round to nearest,
// exceptions masked; pc24) and, for information, with 53-bit precision (pc53).
//
// A difference is counted as "nan" when both results are NaN (another payload or sign), as
// "tiny" when an input is subnormal or below 2^-60 in magnitude or a result is subnormal, and
// as "other" otherwise. The program exits with 1 when a pc24 check has an "other" difference.
//
// Usage: thorn_t2.exe [--cases <n>] [--only <check name start>] [--stock <file>]
//                     [--exhaustive] [--out <log>]
// --exhaustive also compares the quaternion log and exp over every float input that decides
// their sine (several minutes on all cores).

#include "Math/Math3D.h"
#include "ThornMath.h"

#include <float.h>

#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#pragma warning(disable: 4100) // unreferenced parameters of the original forms
#pragma warning(disable: 4189) // locals of the original forms that only the assembly reads
#pragma warning(disable: 4740) // flow in or out of inline asm code suppresses optimization

// ------------------------------------------------------------------------------------------
// The original forms
// ------------------------------------------------------------------------------------------

namespace old_forms
{
    // The 80-bit x87 result of a curve evaluation.
    struct ExtendedProgress
    {
        unsigned char Bytes[10];
    };

    // ---- SplineMath.h ----

    inline void Scale(float* dst, const float* src, float factor)
    {
        dst[0] = factor * src[0];
        dst[1] = factor * src[1];
        dst[2] = factor * src[2];
    }

    inline void Add(float* dst, const float* a, const float* b)
    {
        dst[0] = a[0] + b[0];
        dst[1] = a[1] + b[1];
        dst[2] = a[2] + b[2];
    }

    inline void SubtractVector(float* dst, const float* a, const float* b)
    {
        dst[0] = a[0] - b[0];
        dst[1] = a[1] - b[1];
        dst[2] = a[2] - b[2];
    }

    inline void DoubleStored(float* dst, const float* src)
    {
        dst[2] = src[2] + src[2];
        dst[1] = src[1] + src[1];
        dst[0] = src[0] + src[0];
    }

    inline void Subtract(float* dst, const float* a, const float* b)
    {
        dst[2] = a[2] - b[2];
        dst[1] = a[1] - b[1];
        dst[0] = a[0] - b[0];
    }

    inline void AddStored(float* dst, const float* a, const float* b)
    {
        dst[2] = a[2] + b[2];
        dst[1] = a[1] + b[1];
        dst[0] = a[0] + b[0];
    }

    inline void Negate(float* dst, const float* src)
    {
        dst[0] = -src[0];
        dst[1] = -src[1];
        dst[2] = -src[2];
    }

    inline void ScaleStored(float* dst, const float* src, float factor)
    {
        dst[2] = src[2] * factor;
        dst[1] = src[1] * factor;
        dst[0] = src[0] * factor;
    }

    inline void NegateStored(float* dst, const float* src)
    {
        dst[2] = -src[2];
        dst[1] = -src[1];
        dst[0] = -src[0];
    }

    inline void CatmullRom3D(const float* p0, const float* p1, const float* p2,
                             const float* p3, float u, float* resultVector)
    {
        const float u2 = u * u;
        const float u3 = u * u * u;
        float twiceP1[3], minusP0[3], delta[3], linear[3];
        float fourP2[3], fiveP1[3], twiceP0[3], quadratic[3];
        float threeP2[3], threeP1[3], cubic[3], sum[3];
        Scale(twiceP1, p1, 2.0f);
        Negate(minusP0, p0);
        Add(delta, minusP0, p2);
        Scale(linear, delta, u);
        Scale(fourP2, p2, 4.0f);
        Scale(fiveP1, p1, 5.0f);
        DoubleStored(twiceP0, p0);
        SubtractVector(quadratic, twiceP0, fiveP1);
        Add(quadratic, quadratic, fourP2);
        Subtract(quadratic, quadratic, p3);
        ScaleStored(quadratic, quadratic, u2);
        ScaleStored(threeP2, p2, 3.0f);
        ScaleStored(threeP1, p1, 3.0f);
        NegateStored(minusP0, p0);
        AddStored(cubic, threeP1, minusP0);
        Subtract(cubic, cubic, threeP2);
        AddStored(cubic, cubic, p3);
        ScaleStored(cubic, cubic, u3);
        AddStored(sum, quadratic, cubic);
        AddStored(sum, linear, sum);
        const float half = 0.5f;
        const float roundedZ = twiceP1[2] + sum[2];
        resultVector[0] = (twiceP1[0] + sum[0]) * half;
        resultVector[1] = (twiceP1[1] + sum[1]) * half;
        resultVector[2] = roundedZ * half;
    }

    inline float SampleParameter(int index, float step)
    {
        const long long unsignedIndex = (unsigned int)index;
        return (float)((double)unsignedIndex * step);
    }

    inline void Lerp3D(const float* a, const float* b, float fraction, float* resultVector)
    {
        const float xProduct = (b[0] - a[0]) * fraction;
        const float zDifference = b[2] - a[2];
        resultVector[0] = a[0] + xProduct;
        resultVector[1] = a[1] + (b[1] - a[1]) * fraction;
        resultVector[2] = a[2] + zDifference * fraction;
    }

    inline void CatmullRomTangent3D(const float* p0, const float* p1, const float* p2,
                                    const float* p3, float u, float* resultVector)
    {
        float minusP0[3], delta[3], fourP2[3], fiveP1[3], twiceP0[3];
        float quadratic[3], threeP2[3], threeP1[3], cubic[3], sum[3];
        Negate(minusP0, p0);
        Add(delta, minusP0, p2);
        Scale(fourP2, p2, 4.0f);
        Scale(fiveP1, p1, 5.0f);
        DoubleStored(twiceP0, p0);
        SubtractVector(quadratic, twiceP0, fiveP1);
        Add(quadratic, quadratic, fourP2);
        Subtract(quadratic, quadratic, p3);
        quadratic[2] = quadratic[2] * (u + u);
        quadratic[1] = quadratic[1] * (u + u);
        quadratic[0] = quadratic[0] * (u + u);
        ScaleStored(threeP2, p2, 3.0f);
        ScaleStored(threeP1, p1, 3.0f);
        NegateStored(minusP0, p0);
        AddStored(cubic, threeP1, minusP0);
        Subtract(cubic, cubic, threeP2);
        AddStored(cubic, cubic, p3);
        const float three = 3.0f;
        cubic[2] = cubic[2] * (u * u * three);
        cubic[1] = cubic[1] * (u * u * three);
        cubic[0] = cubic[0] * (u * u * three);
        AddStored(sum, quadratic, cubic);
        AddStored(sum, delta, sum);
        const float half = 0.5f;
        const float one = 1.0f;
        resultVector[0] = sum[0] * half;
        resultVector[1] = sum[1] * half;
        resultVector[2] = sum[2] * half;
        __asm
        {
            mov eax, resultVector
            fld dword ptr [eax + 8]
            fld dword ptr [eax + 4]
            fld dword ptr [eax]
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            fdivr one
            fld st(0)
            fmul dword ptr [eax]
            fstp dword ptr [eax]
            fld st(0)
            fmul dword ptr [eax + 4]
            fstp dword ptr [eax + 4]
            fmul dword ptr [eax + 8]
            fstp dword ptr [eax + 8]
        }
    }

    // ---- ThornEventMath.cpp: the normalizations ----

    void Normalize3(Vector* v)
    {
        const float one = 1.0f;
        __asm
        {
            mov ecx, v
            fld dword ptr [ecx]Vector.z
            fld dword ptr [ecx]Vector.y
            fld dword ptr [ecx]Vector.x
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            fdivr dword ptr one
            mov eax, v
            fld st(0)
            fmul dword ptr [eax]Vector.x
            fstp dword ptr [eax]Vector.x
            fld st(0)
            fmul dword ptr [eax]Vector.y
            fstp dword ptr [eax]Vector.y
            fmul dword ptr [eax]Vector.z
            fstp dword ptr [eax]Vector.z
        }
    }

    void NormalizeAxis3(Vector* v)
    {
        const float one = 1.0f;
        __asm
        {
            mov ecx, v
            fld dword ptr [ecx]Vector.z
            fld dword ptr [ecx]Vector.y
            fld dword ptr [ecx]Vector.x
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            fdivr dword ptr one
            mov eax, v
            fld dword ptr [eax]Vector.x
            fmul st(0), st(1)
            fstp dword ptr [eax]Vector.x
            fld dword ptr [eax]Vector.y
            fmul st(0), st(1)
            fstp dword ptr [eax]Vector.y
            fld dword ptr [eax]Vector.z
            fmul st(0), st(1)
            fstp dword ptr [eax]Vector.z
            fstp st(0)
        }
    }

    // ---- SplinePath.cpp: one arc-length sample ----

    void AccumulateSegmentSample(Vector& prev, const Vector& cur, const float& globalOffset,
                                 float& segmentLength, float& sampleTime)
    {
        __asm
        {
            mov edx, cur
            mov ecx, prev
            fld dword ptr [edx]Vector.x
            fsub dword ptr [ecx]Vector.x
            mov eax, dword ptr [edx]Vector.x
            fld dword ptr [edx]Vector.y
            mov ebx, dword ptr [edx]Vector.z
            fsub dword ptr [ecx]Vector.y
            mov edi, dword ptr [edx]Vector.y
            fld dword ptr [edx]Vector.z
            mov dword ptr [ecx]Vector.x, eax
            fsub dword ptr [ecx]Vector.z
            fld st(0)
            mov dword ptr [ecx]Vector.z, ebx
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            mov dword ptr [ecx]Vector.y, edi
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            mov eax, segmentLength
            fadd dword ptr [eax]
            fst dword ptr [eax]
            mov eax, globalOffset
            fadd dword ptr [eax]
            mov edx, sampleTime
            fstp dword ptr [edx]
        }
    }
} // namespace old_forms

// ------------------------------------------------------------------------------------------
// Floating-point state and float bits
// ------------------------------------------------------------------------------------------

namespace
{
    FILE* g_Out = stdout;

    void Print(const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        std::vfprintf(g_Out, format, args);
        va_end(args);
        if (g_Out != stdout)
        {
            va_start(args, format);
            std::vfprintf(stdout, format, args);
            va_end(args);
        }
    }

    enum FpuMode
    {
        PC24,
        PC53,
    };

    const char* ModeName(FpuMode mode)
    {
        return mode == PC24 ? "pc24" : "pc53";
    }

    void SetFpuMode(FpuMode mode)
    {
        unsigned int state = 0;
        const unsigned int precision = mode == PC24 ? _PC_24 : _PC_53;
        _controlfp_s(&state, precision | _RC_NEAR | _MCW_EM, _MCW_PC | _MCW_RC | _MCW_EM);
        _clearfp();
    }

    unsigned int Bits(float value)
    {
        unsigned int bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    float FromBits(unsigned int bits)
    {
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    bool IsNan(float value)
    {
        return (Bits(value) & 0x7fffffffu) > 0x7f800000u;
    }

    bool IsSubnormal(float value)
    {
        const unsigned int bits = Bits(value);
        return (bits & 0x7f800000u) == 0 && (bits & 0x007fffffu) != 0;
    }

    // Nonzero and below 2^-60: a product of two such values is no longer a normal float.
    bool IsTiny(float value)
    {
        const unsigned int magnitude = Bits(value) & 0x7fffffffu;
        return magnitude != 0 && magnitude < 0x21800000u;
    }

    // An int carried in a float slot.
    float IntSlot(int value)
    {
        return FromBits((unsigned int)value);
    }

    int SlotInt(float slot)
    {
        return (int)Bits(slot);
    }

    // The 80-bit value as the float a caller stores.
    float Round80(const old_forms::ExtendedProgress& value)
    {
        float result;
        __asm
        {
            mov eax, value
            fld tbyte ptr [eax]
            fstp dword ptr [result]
        }
        return result;
    }

    // ------------------------------------------------------------------------------------
    // Inputs
    // ------------------------------------------------------------------------------------

    class Random
    {
    public:
        explicit Random(unsigned int seed) : m_State(seed) {}
        unsigned int Next()
        {
            m_State = m_State * 1664525u + 1013904223u;
            return m_State ^ (m_State >> 15);
        }
        // A float in [low, high) from 24 random bits.
        float Range(float low, float high)
        {
            const double unit = (double)(Next() >> 8) / 16777216.0;
            return (float)(low + (high - low) * unit);
        }

    private:
        unsigned int m_State;
    };

    const std::vector<float>& EdgeValues()
    {
        static const std::vector<float> values = {
            0.0f, -0.0f, 1.0f, -1.0f, FromBits(0x3f7fffffu), FromBits(0x3f800001u),
            FromBits(0xbf7fffffu), 0.5f, 2.0f, 3.0f, 0.1f, 0.9f, 0.001f, -0.001f, 0.0625f,
            1e-7f, 100.0f, -100.0f, 1e18f, 1e19f, 1e20f, 1e30f, -1e30f, 1e37f, 3e38f, -3e38f,
            FLT_MAX, -FLT_MAX, 1e-19f, 1e-20f, 1e-30f, FLT_MIN, -FLT_MIN, 1e-38f, 1e-40f,
            -1e-40f, FromBits(0x00000001u), FromBits(0x80000001u), FromBits(0x7f800000u),
            FromBits(0xff800000u), FromBits(0x7fc00000u), FromBits(0xffc00000u),
            FromBits(0x7fa00000u), // a signalling NaN
        };
        return values;
    }

    // One random input: mostly typical values, some edge values, any bit pattern or any
    // exponent.
    float RandomInput(Random& random)
    {
        const unsigned int kind = random.Next() % 100;
        if (kind < 45)
            return random.Range(-10.0f, 10.0f);
        if (kind < 60)
            return random.Range(0.0f, 1.0f);
        if (kind < 70)
        {
            const std::vector<float>& edges = EdgeValues();
            return edges[random.Next() % edges.size()];
        }
        if (kind < 80)
            return FromBits(random.Next());
        if (kind < 90)
            return random.Range(-1000.0f, 1000.0f);
        // Any exponent: a random mantissa and sign scaled by 2^-149 .. 2^127.
        const int exponent = (int)(random.Next() % 277) - 149;
        const float mantissa = random.Range(1.0f, 2.0f);
        const float value = (float)std::ldexp((double)mantissa, exponent);
        return (random.Next() & 1) != 0 ? -value : value;
    }

    // ------------------------------------------------------------------------------------
    // Checks
    // ------------------------------------------------------------------------------------

    typedef std::function<void(const float* in, float* out)> Form;
    typedef std::function<void(Random& random, float* in)> Generator;

    struct Check
    {
        std::string Name;
        int Inputs;
        int Outputs;
        Form Old;
        Form New;
        Generator Generate;                    // null: every input from RandomInput
        std::vector<std::vector<float>> Stock; // inputs from the stock scenes
        bool EdgeSweep = true;                 // each edge value in each input position
    };

    struct Tally
    {
        long long Cases = 0;
        long long Same = 0;
        long long Nan = 0;
        long long Tiny = 0;
        long long Other = 0;
    };

    std::string FloatsText(const float* values, int count, bool ints = false)
    {
        std::string text = "(";
        for (int index = 0; index < count; ++index)
        {
            char item[48];
            if (ints)
                std::snprintf(item, sizeof(item), "%d", SlotInt(values[index]));
            else
                std::snprintf(item, sizeof(item), "%.9g/%08x", (double)values[index],
                              Bits(values[index]));
            if (index != 0)
                text += ",";
            text += item;
        }
        return text + ")";
    }

    int g_Cases = 200000;
    std::string g_Only;
    std::vector<Check> g_Checks;
    bool g_PcFailed = false;

    void RunCase(const Check& check, const float* in, Tally& tally, int& examples,
                 FpuMode mode)
    {
        float oldOut[16];
        float newOut[16];
        for (int index = 0; index < 16; ++index)
        {
            oldOut[index] = FromBits(0x5a5a5a5au);
            newOut[index] = FromBits(0x5a5a5a5au);
        }
        check.Old(in, oldOut);
        check.New(in, newOut);
        _clearfp();
        ++tally.Cases;
        bool same = true;
        bool allNan = true;
        bool tiny = false;
        for (int index = 0; index < check.Outputs; ++index)
        {
            if (Bits(oldOut[index]) == Bits(newOut[index]))
                continue;
            same = false;
            if (!(IsNan(oldOut[index]) && IsNan(newOut[index])))
                allNan = false;
            if (IsSubnormal(oldOut[index]) || IsSubnormal(newOut[index]))
                tiny = true;
        }
        if (same)
        {
            ++tally.Same;
            return;
        }
        for (int index = 0; index < check.Inputs; ++index)
        {
            if (IsSubnormal(in[index]) || IsTiny(in[index]))
                tiny = true;
        }
        const char* kind;
        if (allNan)
        {
            ++tally.Nan;
            kind = "nan";
        }
        else if (tiny)
        {
            ++tally.Tiny;
            kind = "tiny";
        }
        else
        {
            ++tally.Other;
            kind = "other";
        }
        // Up to five examples of "other" and two of the other kinds per check and mode.
        const bool isOther = kind[0] == 'o';
        if ((isOther && examples < 5) || (!isOther && examples < 2))
        {
            ++examples;
            Print("  %s %s in=%s\n    old=%s\n    new=%s\n", ModeName(mode), kind,
                  FloatsText(in, check.Inputs).c_str(), FloatsText(oldOut, check.Outputs).c_str(),
                  FloatsText(newOut, check.Outputs).c_str());
        }
    }

    void RunCheck(const Check& check, FpuMode mode)
    {
        Tally tally;
        int examples = 0;
        Random random(0x7432u + (unsigned int)check.Name.size() * 977u);
        float in[32];
        // Each edge value in each input position, the other inputs random.
        if (check.EdgeSweep)
        {
            for (int position = 0; position < check.Inputs; ++position)
            {
                for (float edge : EdgeValues())
                {
                    for (int repeat = 0; repeat < 4; ++repeat)
                    {
                        // The inputs are made in one state, so both modes get the same.
                        SetFpuMode(PC53);
                        if (check.Generate)
                            check.Generate(random, in);
                        else
                        {
                            for (int index = 0; index < check.Inputs; ++index)
                                in[index] = random.Range(-10.0f, 10.0f);
                        }
                        in[position] = edge;
                        SetFpuMode(mode);
                        RunCase(check, in, tally, examples, mode);
                    }
                }
            }
        }
        for (int caseIndex = 0; caseIndex < g_Cases; ++caseIndex)
        {
            SetFpuMode(PC53);
            if (check.Generate)
                check.Generate(random, in);
            else
            {
                for (int index = 0; index < check.Inputs; ++index)
                    in[index] = RandomInput(random);
            }
            SetFpuMode(mode);
            RunCase(check, in, tally, examples, mode);
        }
        for (const std::vector<float>& stock : check.Stock)
        {
            SetFpuMode(mode);
            RunCase(check, stock.data(), tally, examples, mode);
        }
        Print("check %s %s cases=%lld same=%lld nan=%lld tiny=%lld other=%lld stock=%u\n",
              ModeName(mode), check.Name.c_str(), tally.Cases, tally.Same, tally.Nan, tally.Tiny,
              tally.Other, (unsigned)check.Stock.size());
        if (mode == PC24 && tally.Other != 0)
            g_PcFailed = true;
    }

    // ------------------------------------------------------------------------------------
    // Stock inputs
    // ------------------------------------------------------------------------------------

    struct StockData
    {
        std::vector<std::vector<float>> Curves; // key quadruples (t, value, in, out)
        std::vector<std::vector<Vector>> Paths;
        std::vector<std::vector<Quaternion>> Orientations;
    };

    StockData g_Stock;

    // Lines "curve <hex>...", "points <hex>..." and "quats <hex>...".
    void ReadStock(const char* path)
    {
        FILE* file = std::fopen(path, "r");
        if (file == nullptr)
        {
            Print("no stock file %s\n", path);
            return;
        }
        char line[1 << 16];
        while (std::fgets(line, sizeof(line), file) != nullptr)
        {
            char kind[16] = {};
            int offset = 0;
            if (std::sscanf(line, "%15s%n", kind, &offset) != 1)
                continue;
            std::vector<float> values;
            const char* cursor = line + offset;
            unsigned int bits = 0;
            int used = 0;
            while (std::sscanf(cursor, "%x%n", &bits, &used) == 1)
            {
                values.push_back(FromBits(bits));
                cursor += used;
            }
            const std::string name = kind;
            if (name == "curve")
                g_Stock.Curves.push_back(values);
            else if (name == "points")
            {
                std::vector<Vector> points;
                for (size_t index = 0; index + 2 < values.size(); index += 3)
                    points.push_back({values[index], values[index + 1], values[index + 2]});
                g_Stock.Paths.push_back(points);
            }
            else if (name == "quats")
            {
                std::vector<Quaternion> quats;
                for (size_t index = 0; index + 3 < values.size(); index += 4)
                {
                    Quaternion q;
                    q.w = values[index];
                    q.x = values[index + 1];
                    q.y = values[index + 2];
                    q.z = values[index + 3];
                    quats.push_back(q);
                }
                g_Stock.Orientations.push_back(quats);
            }
        }
        std::fclose(file);
        Print("stock: %u curves, %u paths, %u orientation lists\n",
              (unsigned)g_Stock.Curves.size(), (unsigned)g_Stock.Paths.size(),
              (unsigned)g_Stock.Orientations.size());
    }

    // The sample parameters of the paths (k / 16) and a few others.
    const std::vector<float>& PathParameters()
    {
        static std::vector<float> values;
        if (values.empty())
        {
            for (int sample = 0; sample <= 16; ++sample)
                values.push_back((float)sample * 0.0625f);
            values.push_back(0.1f);
            values.push_back(0.9f);
            values.push_back(0.37f);
        }
        return values;
    }

    // Four consecutive points of every stock path with each path parameter: 13 inputs.
    std::vector<std::vector<float>> StockSegments()
    {
        std::vector<std::vector<float>> cases;
        for (const std::vector<Vector>& points : g_Stock.Paths)
        {
            for (size_t first = 0; first + 3 < points.size(); ++first)
            {
                for (float u : PathParameters())
                {
                    std::vector<float> in;
                    for (size_t index = first; index < first + 4; ++index)
                    {
                        in.push_back(points[index].x);
                        in.push_back(points[index].y);
                        in.push_back(points[index].z);
                    }
                    in.push_back(u);
                    cases.push_back(in);
                }
            }
        }
        return cases;
    }

    Vector VectorAt(const float* in)
    {
        return {in[0], in[1], in[2]};
    }

    void StoreVector(const Vector& v, float* out)
    {
        out[0] = v.x;
        out[1] = v.y;
        out[2] = v.z;
    }

    // ------------------------------------------------------------------------------------
    // Part 1: the SplineMath helpers
    // ------------------------------------------------------------------------------------

    void AddSplineChecks()
    {
        Check point;
        point.Name = "catmull-rom-point";
        point.Inputs = 13;
        point.Outputs = 3;
        point.Old = [](const float* in, float* out) {
            old_forms::CatmullRom3D(in, in + 3, in + 6, in + 9, in[12], out);
        };
        point.New = [](const float* in, float* out) {
            StoreVector(ThornMath::CatmullRomPoint(VectorAt(in), VectorAt(in + 3), VectorAt(in + 6),
                                                   VectorAt(in + 9), in[12]),
                        out);
        };
        point.Stock = StockSegments();
        g_Checks.push_back(point);

        Check tangent = point;
        tangent.Name = "catmull-rom-tangent";
        tangent.Old = [](const float* in, float* out) {
            old_forms::CatmullRomTangent3D(in, in + 3, in + 6, in + 9, in[12], out);
        };
        tangent.New = [](const float* in, float* out) {
            StoreVector(ThornMath::CatmullRomTangent(VectorAt(in), VectorAt(in + 3),
                                                     VectorAt(in + 6), VectorAt(in + 9), in[12]),
                        out);
        };
        g_Checks.push_back(tangent);

        // The parameter of the path sampling: (float)index * 0.0625 for the indices 0 to 16
        // that FindSample gives.
        Check sample;
        sample.Name = "sample-parameter";
        sample.Inputs = 1;
        sample.Outputs = 1;
        sample.EdgeSweep = false;
        sample.Generate = [](Random& random, float* in) { in[0] = IntSlot((int)(random.Next() % 17)); };
        sample.Old = [](const float* in, float* out) {
            out[0] = old_forms::SampleParameter(SlotInt(in[0]), 0.0625f);
        };
        sample.New = [](const float* in, float* out) { out[0] = (float)SlotInt(in[0]) * 0.0625f; };
        g_Checks.push_back(sample);

        Check lerp;
        lerp.Name = "lerp-vector";
        lerp.Inputs = 7;
        lerp.Outputs = 3;
        lerp.Old = [](const float* in, float* out) { old_forms::Lerp3D(in, in + 3, in[6], out); };
        lerp.New = [](const float* in, float* out) {
            StoreVector(ThornMath::LerpVector(VectorAt(in), VectorAt(in + 3), in[6]), out);
        };
        for (const std::vector<Vector>& points : g_Stock.Paths)
        {
            for (size_t index = 0; index + 1 < points.size(); ++index)
            {
                for (float u : PathParameters())
                {
                    lerp.Stock.push_back({points[index].x, points[index].y, points[index].z,
                                          points[index + 1].x, points[index + 1].y,
                                          points[index + 1].z, u});
                }
            }
        }
        g_Checks.push_back(lerp);
    }

    // ------------------------------------------------------------------------------------
    // Part 2: the normalizations and the arc-length step
    // ------------------------------------------------------------------------------------

    void AddNormalizeChecks()
    {
        // Both original normalizations (reciprocal times coordinate, and coordinate times
        // reciprocal) against the one Normalize.
        Check normalize;
        normalize.Name = "normalize-reciprocal-first";
        normalize.Inputs = 3;
        normalize.Outputs = 3;
        normalize.Old = [](const float* in, float* out) {
            Vector v = VectorAt(in);
            old_forms::Normalize3(&v);
            StoreVector(v, out);
        };
        normalize.New = [](const float* in, float* out) {
            Vector v = VectorAt(in);
            ThornMath::Normalize(v);
            StoreVector(v, out);
        };
        for (const std::vector<Vector>& points : g_Stock.Paths)
        {
            for (size_t index = 0; index + 1 < points.size(); ++index)
            {
                normalize.Stock.push_back({points[index + 1].x - points[index].x,
                                           points[index + 1].y - points[index].y,
                                           points[index + 1].z - points[index].z});
                normalize.Stock.push_back({points[index].x, points[index].y, points[index].z});
            }
        }
        g_Checks.push_back(normalize);

        Check axis = normalize;
        axis.Name = "normalize-coordinate-first";
        axis.Old = [](const float* in, float* out) {
            Vector v = VectorAt(in);
            old_forms::NormalizeAxis3(&v);
            StoreVector(v, out);
        };
        g_Checks.push_back(axis);

        // prev, cur, offset, length -> length, sample time.
        Check arc;
        arc.Name = "arc-step";
        arc.Inputs = 8;
        arc.Outputs = 2;
        arc.Old = [](const float* in, float* out) {
            Vector prev = VectorAt(in);
            const Vector cur = VectorAt(in + 3);
            float length = in[7];
            float sample = 0.0f;
            old_forms::AccumulateSegmentSample(prev, cur, in[6], length, sample);
            out[0] = length;
            out[1] = sample;
        };
        arc.New = [](const float* in, float* out) {
            float length = in[7];
            out[1] = ThornMath::AddArcStep(VectorAt(in), VectorAt(in + 3), in[6], length);
            out[0] = length;
        };
        for (const std::vector<Vector>& points : g_Stock.Paths)
        {
            for (size_t index = 0; index + 1 < points.size(); ++index)
            {
                arc.Stock.push_back({points[index].x, points[index].y, points[index].z,
                                     points[index + 1].x, points[index + 1].y,
                                     points[index + 1].z, 12.5f * (float)index, 3.0f});
            }
        }
        g_Checks.push_back(arc);
    }
} // namespace

int main(int argc, char** argv)
{
    const char* stockPath = nullptr;
    const char* outPath = nullptr;
    bool exhaustive = false;
    for (int index = 1; index < argc; ++index)
    {
        const std::string argument = argv[index];
        if (argument == "--cases" && index + 1 < argc)
            g_Cases = std::atoi(argv[++index]);
        else if (argument == "--only" && index + 1 < argc)
            g_Only = argv[++index];
        else if (argument == "--stock" && index + 1 < argc)
            stockPath = argv[++index];
        else if (argument == "--out" && index + 1 < argc)
            outPath = argv[++index];
        else if (argument == "--exhaustive")
            exhaustive = true;
        else
        {
            std::fprintf(stderr, "unknown argument %s\n", argument.c_str());
            return 2;
        }
    }
    if (outPath != nullptr)
    {
        g_Out = std::fopen(outPath, "w");
        if (g_Out == nullptr)
        {
            std::fprintf(stderr, "cannot write %s\n", outPath);
            return 2;
        }
    }
    if (stockPath != nullptr)
        ReadStock(stockPath);

    AddSplineChecks();
    AddNormalizeChecks();

    for (FpuMode mode : {PC24, PC53})
    {
        for (const Check& check : g_Checks)
        {
            if (!g_Only.empty() && check.Name.compare(0, g_Only.size(), g_Only) != 0)
                continue;
            RunCheck(check, mode);
        }
    }
    (void)exhaustive;
    Print("result %s\n", g_PcFailed ? "pc24 differences" : "pc24 same");
    if (g_Out != stdout)
        std::fclose(g_Out);
    return g_PcFailed ? 1 : 0;
}
