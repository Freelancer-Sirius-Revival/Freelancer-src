// thorn_numeric.exe: the Thorn numeric test (with the replay test, T1). It creates Thorn's curve and path
// components through DACOM, feeds them fixed inputs and writes every result as exact bits:
//   - the twelve curve factories: keys added, replaced, read and deleted; Evaluate on a grid of
//     times with edge values (below 0, 0, the smallest steps, 1, above 1, very large, NaN,
//     infinity); WrapEvaluate over elapsed and period pairs, including period 0;
//   - both path factories (position and orientation spline): loaded from persist text and from
//     point arrays, opened and closed; transform, position, orientation and tangent along the
//     path; path length; point times; the saved text;
//   - seeded random curves and paths;
//   - with --data, every curve and path of the stock scenes, read from the loaded scenes.
// The lerps of playback (light, camera, audio, fog, reverb, particles, spatial, path and
// attach events) are tested through the replay test on the scenes in scenes/.
//
// Usage: thorn_numeric.exe --bin <folder> [--data <DATA folder>] [--fpu pc24|pc53] [--out <log>]
//                          [--only <group name start>] [--write-through]
// It prints "hash <sha256 of the log> lines <n> bytes <n>"; with --out it also writes the log.
// A line "group <name>" starts a case group; the runner hashes each group by itself.
//
// Each Evaluate result is written twice: as the float the caller stores and as the 80-bit
// x87 value the function returns (ten bytes in hex), because Thorn's playback reads the
// unrounded value.

#include "thorn_common.h"

#include <excpt.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <map>
#include <set>

using namespace abi;
using namespace thorn_test;

namespace
{
    Log g_Log;
    ICOManager* g_Manager = nullptr;
    FpuMode g_FpuMode = FPU_CLIENT;
    // With --only, only the groups whose name starts with this text run.
    std::string g_Only;

    // Starts a case group; false when --only leaves it out.
    bool BeginGroup(const std::string& name)
    {
        if (!g_Only.empty() && name.compare(0, g_Only.size(), g_Only) != 0)
            return false;
        g_Log.Line("group %s", name.c_str());
        return true;
    }

    // The curve factories Thorn registers. "LinearPCurve" is registered twice; a lookup by
    // name reaches only one of the two.
    const char* const CURVE_CLASSES[] = {
        "CatmullRomPCurve", "ThornParamCurve", "LinearPCurve", "ThornLPCurve",
        "SmoothPCurve",     "StepPCurve",      "RampUpPCurve", "RampDownPCurve",
        "BumpOutPCurve",    "BumpInPCurve",    "FreeFormPCurve",
    };

    const char* const PATH_CLASSES[] = {"CV_CRSplinePath", "CV_CROrientationSplinePath"};

    float FloatFromBits(unsigned int bits)
    {
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    // A fixed generator, so that the random cases are the same in every run.
    class Random
    {
    public:
        explicit Random(unsigned int seed) : m_State(seed) {}
        unsigned int Next()
        {
            m_State = m_State * 1664525u + 1013904223u;
            return m_State;
        }
        // A float in [low, high) made from 24 random bits.
        float Range(float low, float high)
        {
            const double unit = (double)(Next() >> 8) / 16777216.0;
            return (float)(low + (high - low) * unit);
        }

    private:
        unsigned int m_State;
    };

    std::string Hex80(const unsigned char bytes[10])
    {
        char text[24];
        // Sign and exponent first, then the 64-bit mantissa.
        std::snprintf(text, sizeof(text), "%02x%02x:%02x%02x%02x%02x%02x%02x%02x%02x", bytes[9],
                      bytes[8], bytes[7], bytes[6], bytes[5], bytes[4], bytes[3], bytes[2],
                      bytes[1], bytes[0]);
        return text;
    }

    std::string FloatBitsText(float value)
    {
        char text[16];
        std::snprintf(text, sizeof(text), "%08x", FloatBits(value));
        return FloatText(value) + "/" + text;
    }

    std::string FloatsBitsText(const float* values, int count)
    {
        std::string out = "(";
        for (int index = 0; index < count; ++index)
        {
            if (index != 0)
                out += ",";
            out += FloatBitsText(values[index]);
        }
        return out + ")";
    }

    // Some Thorn functions read stack slots they never wrote (see the bug list in the README).
    // Those slots hold whatever earlier calls left, often stack addresses, which differ in every
    // process. Filling the stack below the caller with zeros before each Thorn call makes such
    // reads give the same value in every run.
    __declspec(noinline) void ScrubStack()
    {
        volatile unsigned char area[32768];
        for (size_t index = 0; index < sizeof(area); ++index)
            area[index] = 0;
    }

    // ------------------------------------------------------------------------------------
    // Calls that keep the x87 return value
    // ------------------------------------------------------------------------------------

    // IParamCurve::Evaluate (vtable slot 3). The function returns its value on the x87 stack;
    // the call stores it as ten bytes, without rounding.
    void CallEvaluate(IParamCurve* curve, float t, unsigned char out[10])
    {
        void* function = (*reinterpret_cast<void***>(curve))[3];
        ScrubStack();
        __asm
        {
            push dword ptr [t]
            push dword ptr [curve]
            call dword ptr [function]
            mov eax, dword ptr [out]
            fstp tbyte ptr [eax]
        }
    }

    // IParamCurve::WrapEvaluate (vtable slot 12).
    void CallWrapEvaluate(IParamCurve* curve, int elapsed, int period, unsigned char out[10])
    {
        void* function = (*reinterpret_cast<void***>(curve))[12];
        ScrubStack();
        __asm
        {
            push dword ptr [period]
            push dword ptr [elapsed]
            push dword ptr [curve]
            call dword ptr [function]
            mov eax, dword ptr [out]
            fstp tbyte ptr [eax]
        }
    }

    // The 80-bit value as the float a caller stores.
    float Round80(const unsigned char bytes[10])
    {
        float value;
        __asm
        {
            mov eax, dword ptr [bytes]
            fld tbyte ptr [eax]
            fstp dword ptr [value]
        }
        return value;
    }

    // The text of one Evaluate result. For a NaN time the result is NaN, but the Hermite
    // curves read memory outside their knot array for it (a bug, listed in the README), so the
    // NaN's sign and payload change from run to run; only "nan" is written then.
    std::string EvalResultText(float t, const unsigned char result[10])
    {
        const float value = Round80(result);
        if (std::isnan(t) && std::isnan(value))
            return "nan";
        return FloatBitsText(value) + " " + Hex80(result);
    }

    // Runs `body` and turns a fault into a log line. Returns false after a fault.
    template <typename Body>
    bool Guarded(Body body)
    {
        unsigned int code = 0;
        __try
        {
            body();
            return true;
        }
        __except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER)
        {
        }
        // A fault may leave values on the x87 stack and exception flags set.
        _clearfp();
        __asm { fninit }
        SetFpuMode(g_FpuMode);
        g_Log.Line("  fault 0x%08x", code);
        return false;
    }

    // ------------------------------------------------------------------------------------
    // Inputs
    // ------------------------------------------------------------------------------------

    // Times for Evaluate and positions along paths: edge values first, then a regular grid.
    std::vector<float> TimeGrid()
    {
        std::vector<float> times = {
            -1.0f,
            -FloatFromBits(0x00000001u), // the smallest negative subnormal
            -0.0f,
            0.0f,
            FloatFromBits(0x00000001u), // the smallest subnormal
            FloatFromBits(0x00800000u), // the smallest normal
            1e-7f,
            0.001f,
            0.1f,
            1.0f / 3.0f,
            FloatFromBits(0x3effffffu), // just below 0.5
            0.5f,
            FloatFromBits(0x3f000001u), // just above 0.5
            0.9f,
            0.999f,
            FloatFromBits(0x3f7fffffu), // just below 1
            1.0f,
            FloatFromBits(0x3f800001u), // just above 1
            1.5f,
            2.0f,
            1e30f,
            -1e30f,
            FloatFromBits(0x7f800000u), // infinity
            FloatFromBits(0xff800000u), // minus infinity
            FloatFromBits(0x7fc00000u), // quiet NaN
            FloatFromBits(0xffc00000u), // the x87 default NaN
        };
        for (int step = 0; step <= 64; ++step)
            times.push_back((float)step / 64.0f);
        return times;
    }

    struct Key
    {
        float Time;
        float Value;
        float TangentIn;
        float TangentOut;
    };

    struct KeySet
    {
        const char* Name;
        std::vector<Key> Keys; // added with AddKey in this order
        std::vector<int> Deletes; // indices into the IDs AddKey returned, deleted after adding
        // AddKey accepts a NaN time; the values of such a curve then depend on memory
        // contents and change from run to run (a bug, listed in the README). Only the keys of
        // such a set are logged.
        bool KeysOnly = false;
    };

    std::vector<KeySet> KeySets()
    {
        const float nan = FloatFromBits(0x7fc00000u);
        const float tiny = FloatFromBits(0x00000001u);
        return {
            {"defaults", {}, {}},
            {"one-key", {{0.5f, 0.5f, 0, 0}}, {}},
            {"two-keys", {{0.25f, 2, 0, 0}, {0.75f, -1, 0, 0}}, {}},
            {"added-out-of-order", {{0.75f, -1, 0, 0}, {0.25f, 2, 0, 0}, {0.5f, 0, 0, 0}}, {}},
            {"endpoints", {{0, 0.3f, 1, -1}, {1, 0.7f, -1, 1}}, {}},
            {"endpoints-and-middle", {{0, 1, 0, 0}, {1, 0, 0, 0}, {0.5f, 1, 0, 0}}, {}},
            {"equal-times", {{0.5f, 0.2f, 0, 0}, {0.5f, 0.8f, 0, 0}}, {}},
            {"close-times", {{1e-7f, 1, 0, 0}, {2e-7f, -1, 0, 0}}, {}},
            {"close-to-one", {{FloatFromBits(0x3f7fffffu), 5, 0, 0}}, {}},
            {"tangents", {{0.3f, 0.5f, 5, -5}, {0.6f, 0.5f, -5, 5}}, {}},
            {"large-values", {{0.5f, 1e30f, 1e30f, -1e30f}}, {}},
            {"small-values", {{0.5f, 1e-40f, tiny, -tiny}}, {}},
            {"negative-values", {{0.2f, -1, 0, 0}, {0.4f, -2, 0, 0}, {0.6f, -0.5f, 0, 0}}, {}},
            {"rejected-times", {{-0.1f, 1, 0, 0}, {1.1f, 1, 0, 0}}, {}},
            {"nan-time", {{nan, 1, 0, 0}, {0.5f, 0.5f, 0, 0}}, {}, true},
            {"nan-value", {{0.5f, nan, 0, 0}}, {}},
            {"delete-middle", {{0.2f, 1, 0, 0}, {0.4f, 2, 0, 0}, {0.6f, 3, 0, 0}}, {1}},
            {"delete-first", {{0.2f, 1, 0, 0}, {0.4f, 2, 0, 0}, {0.6f, 3, 0, 0}}, {0}},
        };
    }

    // ------------------------------------------------------------------------------------
    // Curves
    // ------------------------------------------------------------------------------------

    IParamCurve* CreateCurve(const char* className)
    {
        IDAComponent* component = CreateComponent(g_Manager, className);
        if (component == nullptr)
            return nullptr;
        IParamCurve* curve = nullptr;
        component->QueryInterface(IID_IParamCurve, reinterpret_cast<void**>(&curve));
        component->Release();
        return curve;
    }

    void LogCurveKeys(IParamCurve* curve)
    {
        const unsigned int count = curve->GetKeyCount();
        g_Log.Line("  keys %u class=%s name=%s", count, QuotedText(curve->GetClassID()).c_str(),
                   QuotedText(curve->GetDisplayName()).c_str());
        // One index past the end shows what GetKeyID gives for a missing index.
        for (unsigned int index = 0; index <= count; ++index)
        {
            const int id = curve->GetKeyID((int)index);
            float key[4] = {};
            const bool ok = curve->ReadKey(id, &key[0], &key[1], &key[2], &key[3]);
            g_Log.Line("  key %u id=%d ok=%d %s", index, id, (int)ok,
                       ok ? FloatsBitsText(key, 4).c_str() : "-");
        }
    }

    void LogCurveValues(IParamCurve* curve)
    {
        for (float t : TimeGrid())
        {
            Guarded([&] {
                unsigned char result[10] = {};
                CallEvaluate(curve, t, result);
                g_Log.Line("  eval %s = %s", FloatBitsText(t).c_str(),
                           EvalResultText(t, result).c_str());
            });
        }
        static const int WRAPS[][2] = {
            {0, 1000},  {1, 1000},  {500, 1000},  {999, 1000}, {1000, 1000},  {1500, 1000},
            {-250, 1000}, {250, -1000}, {7, 3},   {INT_MAX, 1000}, {INT_MIN, 1000},
            {123456, 700}, {5, 0},  {INT_MIN, -1},
        };
        for (const int* wrap : WRAPS)
        {
            g_Log.Line("  wrap %d %d", wrap[0], wrap[1]);
            Guarded([&] {
                unsigned char result[10] = {};
                CallWrapEvaluate(curve, wrap[0], wrap[1], result);
                g_Log.Line("  = %s %s", FloatBitsText(Round80(result)).c_str(),
                           Hex80(result).c_str());
            });
        }
    }

    void RunCurveCase(const char* className, const KeySet& keys)
    {
        if (!BeginGroup(std::string("curve ") + className + " " + keys.Name))
            return;
        IParamCurve* curve = CreateCurve(className);
        if (curve == nullptr)
        {
            g_Log.Line("  no curve");
            return;
        }
        std::vector<int> ids;
        for (const Key& key : keys.Keys)
        {
            ScrubStack();
            const int id = curve->AddKey(key.Time, key.Value, key.TangentIn, key.TangentOut);
            g_Log.Line("  add %s = %d", FloatsBitsText(&key.Time, 4).c_str(), id);
            ids.push_back(id);
        }
        for (int index : keys.Deletes)
            g_Log.Line("  delete %d = %d", ids[index], (int)curve->DeleteKey(ids[index]));
        // Deleting an endpoint and a missing key are refused.
        if (std::strcmp(keys.Name, "defaults") == 0)
        {
            g_Log.Line("  delete 0 = %d", (int)curve->DeleteKey(0));
            g_Log.Line("  delete 99 = %d", (int)curve->DeleteKey(99));
        }
        LogCurveKeys(curve);
        if (keys.KeysOnly)
            g_Log.Line("  values not checked");
        else
            LogCurveValues(curve);
        g_Log.Line("  release %lu", curve->Release());
    }

    // ReplaceKey on the endpoints and on an added key; then the values again.
    void RunReplaceCase(const char* className)
    {
        if (!BeginGroup(std::string("curve ") + className + " replace"))
            return;
        IParamCurve* curve = CreateCurve(className);
        if (curve == nullptr)
        {
            g_Log.Line("  no curve");
            return;
        }
        ScrubStack();
        const int id = curve->AddKey(0.4f, 0.6f, 0, 0);
        struct Replace
        {
            int ID;
            Key Values;
        };
        const Replace replaces[] = {
            {0, {0.5f, -1, 2, 2}},   // the time of an endpoint stays 0
            {1, {0.5f, 3, -2, -2}},  // the time of an endpoint stays 1
            {id, {0.7f, 0.1f, 0, 0}},
            {id, {0, 0.1f, 0, 0}},   // refused: at the start
            {id, {1, 0.1f, 0, 0}},   // refused: at the end
            {99, {0.5f, 0, 0, 0}},   // refused: no such key
        };
        for (const Replace& replace : replaces)
        {
            ScrubStack();
            const bool ok = curve->ReplaceKey(replace.ID, replace.Values.Time,
                                              replace.Values.Value,
                                              replace.Values.TangentIn,
                                              replace.Values.TangentOut);
            g_Log.Line("  replace %d %s = %d", replace.ID,
                       FloatsBitsText(&replace.Values.Time, 4).c_str(), (int)ok);
        }
        curve->Rebuild();
        LogCurveKeys(curve);
        LogCurveValues(curve);
        // A NaN time is accepted too; the values are not checked after it (see KeySet).
        ScrubStack();
        const bool nanOk = curve->ReplaceKey(id, FloatFromBits(0x7fc00000u), 0.1f, 0, 0);
        g_Log.Line("  replace %d nan = %d", id, (int)nanOk);
        LogCurveKeys(curve);
        g_Log.Line("  release %lu", curve->Release());
    }

    void RunRandomCurves()
    {
        Random random(20261220u);
        for (int number = 0; number < 24; ++number)
        {
            const char* className = CURVE_CLASSES[number % (int)std::size(CURVE_CLASSES)];
            // The random numbers are drawn for every case, so that --only does not change them.
            const bool selected = BeginGroup("curve-random " + std::to_string(number) + " " + className);
            IParamCurve* curve = selected ? CreateCurve(className) : nullptr;
            if (curve == nullptr)
            {
                if (selected)
                    g_Log.Line("  no curve");
                continue;
            }
            const int count = 1 + (int)(random.Next() % 8);
            for (int index = 0; index < count; ++index)
            {
                Key key = {random.Range(0, 1), random.Range(-2, 2), random.Range(-4, 4),
                           random.Range(-4, 4)};
                ScrubStack();
                const int id = curve->AddKey(key.Time, key.Value, key.TangentIn, key.TangentOut);
                g_Log.Line("  add %s = %d", FloatsBitsText(&key.Time, 4).c_str(), id);
            }
            for (int id = 0; id < 2; ++id)
            {
                const float value = random.Range(-1, 1);
                const float tangentIn = random.Range(-4, 4);
                const float tangentOut = random.Range(-4, 4);
                ScrubStack();
                curve->ReplaceKey(id, (float)id, value, tangentIn, tangentOut);
            }
            LogCurveKeys(curve);
            LogCurveValues(curve);
            for (int sample = 0; sample < 32; ++sample)
            {
                const float t = random.Range(0, 1);
                unsigned char result[10] = {};
                CallEvaluate(curve, t, result);
                g_Log.Line("  eval %s = %s", FloatBitsText(t).c_str(),
                           EvalResultText(t, result).c_str());
            }
            curve->Release();
        }
    }

    // ------------------------------------------------------------------------------------
    // Paths
    // ------------------------------------------------------------------------------------

    struct Path
    {
        IDAComponent* Component = nullptr;
        IPersistString* Persist = nullptr;
        IMotionPath* Motion = nullptr;
        ICRSpline* Spline = nullptr;

        void Release()
        {
            if (Spline != nullptr)
                Spline->Release();
            if (Motion != nullptr)
                Motion->Release();
            if (Persist != nullptr)
                Persist->Release();
            if (Component != nullptr)
                Component->Release();
            *this = Path();
        }
    };

    Path CreatePath(const char* className)
    {
        Path path;
        path.Component = CreateComponent(g_Manager, className);
        if (path.Component == nullptr)
            return path;
        path.Component->QueryInterface(IID_IPersistString, reinterpret_cast<void**>(&path.Persist));
        path.Component->QueryInterface(IID_IMotionPath, reinterpret_cast<void**>(&path.Motion));
        path.Component->QueryInterface(IID_ICRSpline, reinterpret_cast<void**>(&path.Spline));
        return path;
    }

    // Save gets the size EstimateSize gives, in a much larger buffer: Save checks the size
    // only after each point, and points with long number text (1e15) go past the estimate.
    // The log shows how many bytes Save wrote.
    const unsigned long SAVE_MARGIN = 1 << 16;

    std::string SavedText(IPersistString* persist)
    {
        const unsigned long size = persist->EstimateSize();
        std::vector<char> buffer(size + SAVE_MARGIN, '\0');
        ScrubStack();
        const Genresult result = persist->Save(buffer.data(), size);
        buffer.back() = '\0';
        char head[64];
        std::snprintf(head, sizeof(head), "size=%lu r=%ld written=%u ", size, result,
                      (unsigned)std::strlen(buffer.data()));
        return head + QuotedText(buffer.data());
    }

    void LogPathPoints(ICRSpline* spline)
    {
        if (spline == nullptr)
            return;
        const unsigned long count = spline->GetPointCount();
        g_Log.Line("  points %lu closed=%ld", count, (long)spline->IsClosed());
        // One index past the end shows the result for a missing point.
        for (unsigned long index = 0; index <= count; ++index)
        {
            Vector point = {};
            float time = 0;
            Quaternion orientation = {};
            const Genresult pointResult = spline->GetPoint(index, &point);
            const Genresult timeResult = spline->GetPointTime(index, &time);
            const Genresult orientResult = spline->GetOrientation(index, &orientation);
            g_Log.Line("  point %lu %ld %s time %ld %s orient %ld %s", index, pointResult,
                       FloatsBitsText(&point.x, 3).c_str(), timeResult, FloatBitsText(time).c_str(),
                       orientResult, FloatsBitsText(&orientation.w, 4).c_str());
        }
    }

    void LogPathSamples(IMotionPath* motion, const std::vector<float>& times)
    {
        float length = 0;
        ScrubStack();
        const Genresult lengthResult = motion->GetPathLength(&length);
        g_Log.Line("  length %ld %s", lengthResult, FloatBitsText(length).c_str());
        for (float t : times)
        {
            Guarded([&] {
                Transform transform = {};
                Vector position = {};
                Quaternion orientation = {};
                Vector tangent = {};
                ScrubStack();
                const Genresult transformResult = motion->GetTransformAt(t, &transform);
                ScrubStack();
                const Genresult positionResult = motion->GetPositionAt(t, &position);
                ScrubStack();
                const Genresult orientResult = motion->GetOrientationAt(t, &orientation);
                ScrubStack();
                const Genresult tangentResult = motion->GetTangentAt(t, &tangent);
                g_Log.Line("  at %s xform %ld %s pos %ld %s orient %ld %s tangent %ld %s",
                           FloatBitsText(t).c_str(), transformResult,
                           FloatsBitsText(&transform.rotation.e[0][0], 12).c_str(),
                           positionResult, FloatsBitsText(&position.x, 3).c_str(), orientResult,
                           FloatsBitsText(&orientation.w, 4).c_str(), tangentResult,
                           FloatsBitsText(&tangent.x, 3).c_str());
            });
        }
    }

    void LogPath(Path& path)
    {
        LogPathPoints(path.Spline);
        if (path.Motion != nullptr)
            LogPathSamples(path.Motion, TimeGrid());
        // Save leaves a closed path open (see the Save code); the points afterwards show it.
        if (path.Persist != nullptr)
        {
            g_Log.Line("  save %s", SavedText(path.Persist).c_str());
            LogPathPoints(path.Spline);
        }
    }

    struct PathText
    {
        const char* Name;
        const char* Text;
    };

    const PathText POSITION_TEXTS[] = {
        {"empty", ""},
        {"one-point", "OPEN, {1,2,3}, "},
        {"two-points", "OPEN, {0,0,0}, {10,0,0}, "},
        {"three-points", "OPEN, {0,0,0}, {10,0,0}, {10,10,0}, "},
        {"four-points", "OPEN, {0,0,0}, {10,0,0}, {10,10,0}, {0,10,5}, "},
        {"seven-points", "OPEN, {0,0,0}, {1,0,0}, {3,1,0}, {6,3,1}, {10,6,3}, {15,10,6}, {21,15,10}, "},
        {"closed-three", "CLOSED, {0,0,0}, {100,0,0}, {100,0,100}, "},
        {"closed-four", "CLOSED, {0,0,0}, {100,0,0}, {100,0,100}, {0,0,100}, "},
        {"equal-points", "OPEN, {1,1,1}, {1,1,1}, {1,1,1}, "},
        {"two-equal-points", "OPEN, {5,5,5}, {5,5,5}, "},
        {"collinear", "OPEN, {0,0,0}, {1,0,0}, {2,0,0}, {3,0,0}, "},
        {"back-and-forth", "OPEN, {0,0,0}, {10,0,0}, {0,0,0}, {10,0,0}, "},
        {"close-points", "OPEN, {0,0,0}, {0.000001,0,0}, {0.000002,0.000001,0}, "},
        {"large-points", "OPEN, {-1000000000000000,0,0}, {1000000000000000,0,0}, {0,1000000000000000,0}, "},
        {"negative", "OPEN, {-1,-2,-3}, {-4.5,-5.25,-6.125}, {-7,-8,-9}, "},
        {"no-flag", "{0,0,0}, {1,1,1}, {2,0,2}, "},
        {"short-group", "OPEN, {1,2}, {3,4,5}, {6,7,8}, "},
        {"text-noise", "OPEN, x{1,2,3}y, z{4,5,6}, {7,8,9} trailing"},
    };

    const PathText ORIENTATION_TEXTS[] = {
        {"two-points", "OPEN, {0,0,0}, {1,0,0,0}, {0,0,50}, {0,0,1,0}, "},
        {"three-points", "OPEN, {0,0,0}, {1,0,0,0}, {0,0,50}, {0,0,1,0}, {50,0,50}, {0,0,0,1}, "},
        {"closed", "CLOSED, {0,0,0}, {1,0,0,0}, {10,0,0}, {0.70710678,0,0.70710678,0}, {10,0,10}, {0,0,1,0}, {0,0,10}, {0.70710678,0,-0.70710678,0}, "},
        {"opposite-quaternions", "OPEN, {0,0,0}, {1,0,0,0}, {1,0,0}, {-1,0,0,0}, {2,0,0}, {1,0,0,0}, "},
        {"unnormalized", "OPEN, {0,0,0}, {2,0,0,0}, {1,0,0}, {0,3,0,0}, {2,0,0}, {1,1,1,1}, "},
        {"zero-quaternion", "OPEN, {0,0,0}, {0,0,0,0}, {1,0,0}, {1,0,0,0}, "},
        {"missing-quaternion", "OPEN, {0,0,0}, {0,1,0,0}, {0,0,1}, "},
        {"equal-points", "OPEN, {1,1,1}, {1,0,0,0}, {1,1,1}, {0,1,0,0}, {1,1,1}, {0,0,1,0}, "},
        {"close-rotations", "OPEN, {0,0,0}, {1,0,0,0}, {1,0,0}, {0.99999999,0.0001,0,0}, {2,0,0}, {0.9999999,0,0.0002,0}, "},
    };

    void RunPathText(const char* className, const PathText& text)
    {
        if (!BeginGroup(std::string("path ") + className + " " + text.Name))
            return;
        Path path = CreatePath(className);
        if (path.Persist == nullptr)
        {
            g_Log.Line("  no path");
            path.Release();
            return;
        }
        g_Log.Line("  interfaces persist=%d motion=%d spline=%d", path.Persist != nullptr,
                   path.Motion != nullptr, path.Spline != nullptr);
        ScrubStack();
        const Genresult loaded = path.Persist->Load(text.Text);
        g_Log.Line("  load %s = %ld", QuotedText(text.Text).c_str(), loaded);
        LogPath(path);
        path.Release();
    }

    // The spline interface: LoadPoints, SetClosed, SetPoint and SetOrientations.
    void RunPathEdits(const char* className)
    {
        if (!BeginGroup(std::string("path ") + className + " edits"))
            return;
        Path path = CreatePath(className);
        if (path.Spline == nullptr || path.Motion == nullptr)
        {
            g_Log.Line("  no spline");
            path.Release();
            return;
        }
        // Calls before any point exists.
        const Vector point = {1, 2, 3};
        {
            ScrubStack();
            const Genresult result = path.Spline->SetPoint(0, &point);
            g_Log.Line("  empty setpoint = %ld", result);
        }
        {
            ScrubStack();
            const Genresult result = path.Spline->SetClosed(false);
            g_Log.Line("  empty setclosed 0 = %ld", result);
        }
        LogPath(path);

        const Vector points[] = {{0, 0, 0}, {10, 0, 0}, {10, 0, 10}, {0, 5, 10}, {-5, 5, 5}};
        ScrubStack();
        const Genresult loaded5 = path.Spline->LoadPoints(points, 5);
        g_Log.Line("  loadpoints 5 = %ld", loaded5);
        LogPath(path);
        ScrubStack();
        const Genresult loaded1 = path.Spline->LoadPoints(points, 1);
        g_Log.Line("  loadpoints 1 = %ld", loaded1);
        LogPath(path);
        ScrubStack();
        const Genresult loaded4 = path.Spline->LoadPoints(points, 4);
        g_Log.Line("  loadpoints 4 = %ld", loaded4);
        {
            ScrubStack();
            const Genresult result = path.Spline->SetClosed(true);
            g_Log.Line("  setclosed 1 = %ld", result);
        }
        LogPath(path);
        {
            ScrubStack();
            const Genresult result = path.Spline->SetClosed(true);
            g_Log.Line("  setclosed 1 = %ld", result);
        }
        const Vector moved = {20, 20, 20};
        {
            ScrubStack();
            const Genresult result = path.Spline->SetPoint(0, &moved);
            g_Log.Line("  setpoint 0 = %ld", result);
        }
        {
            ScrubStack();
            const Genresult result = path.Spline->SetPoint(3, &moved);
            g_Log.Line("  setpoint 3 = %ld", result);
        }
        {
            ScrubStack();
            const Genresult result = path.Spline->SetPoint(4, &moved);
            g_Log.Line("  setpoint 4 = %ld", result);
        }
        {
            ScrubStack();
            const Genresult result = path.Spline->SetPoint(99, &moved);
            g_Log.Line("  setpoint 99 = %ld", result);
        }
        LogPath(path);
        {
            ScrubStack();
            const Genresult result = path.Spline->SetClosed(false);
            g_Log.Line("  setclosed 0 = %ld", result);
        }
        const Quaternion quaternions[] = {
            {1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0.5f, 0.5f, 0.5f, 0.5f}};
        {
            ScrubStack();
            const Genresult result = path.Spline->SetOrientations(4, quaternions);
            g_Log.Line("  setorientations 4 = %ld", result);
        }
        const Quaternion quaternion = {0, 0, 0, 1};
        {
            ScrubStack();
            const Genresult result = path.Spline->SetOrientation(2, &quaternion);
            g_Log.Line("  setorientation 2 = %ld", result);
        }
        {
            ScrubStack();
            const Genresult result = path.Spline->SetOrientation(9, &quaternion);
            g_Log.Line("  setorientation 9 = %ld", result);
        }
        LogPath(path);
        path.Release();
    }

    void RunRandomPaths()
    {
        Random random(4242u);
        for (int number = 0; number < 16; ++number)
        {
            const char* className = PATH_CLASSES[number % 2];
            if (!BeginGroup("path-random " + std::to_string(number) + " " + className))
                continue;
            Path path = CreatePath(className);
            if (path.Persist == nullptr)
            {
                g_Log.Line("  no path");
                path.Release();
                continue;
            }
            const bool closed = (random.Next() & 1) != 0;
            const int count = 2 + (int)(random.Next() % 7);
            std::string text = closed ? "CLOSED, " : "OPEN, ";
            char part[160];
            for (int index = 0; index < count; ++index)
            {
                std::snprintf(part, sizeof(part), "{%.6f,%.6f,%.6f}, ", random.Range(-1000, 1000),
                              random.Range(-1000, 1000), random.Range(-1000, 1000));
                text += part;
                if (number % 2 == 1)
                {
                    float q[4] = {random.Range(-1, 1), random.Range(-1, 1), random.Range(-1, 1),
                                  random.Range(-1, 1)};
                    const float norm = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
                    std::snprintf(part, sizeof(part), "{%.6f,%.6f,%.6f,%.6f}, ", q[0] / norm,
                                  q[1] / norm, q[2] / norm, q[3] / norm);
                    text += part;
                }
            }
            ScrubStack();
            const Genresult loaded = path.Persist->Load(text.c_str());
            g_Log.Line("  load %s = %ld", QuotedText(text.c_str()).c_str(), loaded);
            LogPath(path);
            if (path.Motion != nullptr)
            {
                std::vector<float> times;
                for (int sample = 0; sample < 32; ++sample)
                    times.push_back(random.Range(0, 1));
                LogPathSamples(path.Motion, times);
            }
            path.Release();
        }
    }

    // ------------------------------------------------------------------------------------
    // Stock curves and paths
    // ------------------------------------------------------------------------------------

    void ListScenes(const std::string& root, const std::string& relative,
                    std::vector<std::string>* scenes)
    {
        WIN32_FIND_DATAA found;
        const std::string folder = relative.empty() ? root : root + "\\" + relative;
        HANDLE search = FindFirstFileA((folder + "\\*").c_str(), &found);
        if (search == INVALID_HANDLE_VALUE)
            return;
        do
        {
            const std::string name = found.cFileName;
            if (name == "." || name == "..")
                continue;
            const std::string path = relative.empty() ? name : relative + "\\" + name;
            if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
                ListScenes(root, path, scenes);
            else if (name.size() > 4 && _stricmp(name.c_str() + name.size() - 4, ".thn") == 0)
                scenes->push_back(path);
        } while (FindNextFileA(search, &found));
        FindClose(search);
    }

    std::string CurveKeysText(IParamCurve* curve)
    {
        std::string text = curve->GetClassID();
        const unsigned int count = curve->GetKeyCount();
        for (unsigned int index = 0; index < count; ++index)
        {
            float key[4] = {};
            curve->ReadKey(curve->GetKeyID((int)index), &key[0], &key[1], &key[2], &key[3]);
            text += " " + FloatsText(key, 4);
        }
        return text;
    }

    struct StockCase
    {
        std::string Scene;
        std::string Lines;
    };

    // Loads every stock scene into one script engine and evaluates each distinct curve and
    // path the first time it appears. The results are grouped by class.
    void RunStock(const std::string& dataFolder)
    {
        std::vector<std::string> scenes;
        ListScenes(dataFolder, "", &scenes);
        std::sort(scenes.begin(), scenes.end());

        IDAComponent* component = CreateComponent(g_Manager, "IScriptEngine");
        IScriptEngine* engine = nullptr;
        if (component != nullptr)
        {
            component->QueryInterface(IID_IScriptEngine, reinterpret_cast<void**>(&engine));
            component->Release();
        }
        if (!BeginGroup("stock-scenes"))
        {
            if (engine != nullptr)
                engine->Release();
            return;
        }
        g_Log.Line("  scenes %u engine=%d", (unsigned)scenes.size(), engine != nullptr);
        if (engine == nullptr)
            return;

        std::set<std::string> seenCurves;
        std::set<std::string> seenPaths;
        // Group name -> its lines, written after all scenes in name order.
        std::map<std::string, std::vector<std::string>> groups;
        const std::vector<float> times = TimeGrid();
        for (const std::string& scene : scenes)
        {
            std::string content;
            if (!ReadWholeFile(dataFolder + "\\" + scene, &content))
                continue;
            MemoryFileSystem file(scene, content);
            ScrubStack();
            const Genresult loaded = engine->Load(&file);
            FdumpLines().clear();
            if (loaded != GR_OK)
            {
                groups["stock-scenes"].push_back("  load failed " + scene);
                continue;
            }
            const unsigned long eventCount = engine->GetEventCount();
            for (unsigned long index = 0; index < eventCount; ++index)
            {
                const EventDesc* desc = engine->GetEventByIndex((int)index);
                if (desc == nullptr || desc->ParamCurve == nullptr)
                    continue;
                IParamCurve* curve = desc->ParamCurve;
                const std::string keys = CurveKeysText(curve);
                if (!seenCurves.insert(keys).second)
                    continue;
                std::vector<std::string>& lines =
                    groups[std::string("stock-curves ") + curve->GetClassID()];
                lines.push_back("  curve " + keys + " from " + scene);
                for (float t : times)
                {
                    unsigned char result[10] = {};
                    CallEvaluate(curve, t, result);
                    lines.push_back("  eval " + FloatBitsText(t) + " = " + EvalResultText(t, result));
                }
            }
            const unsigned long entityCount = engine->GetEntityCount();
            for (unsigned long order = 0; order < entityCount; ++order)
            {
                const EntitySnap* snap = engine->GetEntityDescInOrder((int)order);
                if (snap == nullptr || snap->Type != ENTITY_MOTION_PATH ||
                    snap->MotionPath.MotionPath == nullptr)
                    continue;
                IPersistString* persist = snap->MotionPath.MotionPath;
                // The saved text identifies the path; Save leaves a closed path open, so the
                // samples are taken on a fresh copy loaded from that text.
                const std::string saved = SavedText(persist);
                if (!seenPaths.insert(saved).second)
                    continue;
                const char* className = snap->MotionPath.PathType != nullptr
                                            ? snap->MotionPath.PathType
                                            : "CV_CRSplinePath";
                std::vector<std::string>& lines = groups[std::string("stock-paths ") + className];
                lines.push_back("  path " + saved + " from " + scene);
                std::vector<char> buffer(persist->EstimateSize() + SAVE_MARGIN, '\0');
                persist->Save(buffer.data(), (unsigned long)buffer.size() - SAVE_MARGIN);
                Path copy = CreatePath(className);
                if (copy.Persist == nullptr || copy.Motion == nullptr)
                {
                    lines.push_back("  no path");
                    copy.Release();
                    continue;
                }
                char text[64];
                ScrubStack();
                const Genresult copyLoaded = copy.Persist->Load(buffer.data());
                std::snprintf(text, sizeof(text), "  load = %ld", copyLoaded);
                lines.push_back(text);
                float length = 0;
                ScrubStack();
                const Genresult lengthResult = copy.Motion->GetPathLength(&length);
                std::snprintf(text, sizeof(text), "  length %ld ", lengthResult);
                lines.push_back(text + FloatBitsText(length));
                for (float t : times)
                {
                    Transform transform = {};
                    Vector tangent = {};
                    ScrubStack();
                    const Genresult transformResult = copy.Motion->GetTransformAt(t, &transform);
                    ScrubStack();
                    const Genresult tangentResult = copy.Motion->GetTangentAt(t, &tangent);
                    std::snprintf(text, sizeof(text), " xform %ld ", transformResult);
                    std::string line = "  at " + FloatBitsText(t) + text +
                                       FloatsBitsText(&transform.rotation.e[0][0], 12);
                    std::snprintf(text, sizeof(text), " tangent %ld ", tangentResult);
                    lines.push_back(line + text + FloatsBitsText(&tangent.x, 3));
                }
                copy.Release();
            }
        }
        engine->Release();
        // The load failures belong to the group "stock-scenes", which is open; the other
        // groups follow in name order.
        for (const std::string& line : groups["stock-scenes"])
            g_Log.Line("%s", line.c_str());
        for (const auto& group : groups)
        {
            if (group.first == "stock-scenes")
                continue;
            g_Log.Line("group %s", group.first.c_str());
            for (const std::string& line : group.second)
                g_Log.Line("%s", line.c_str());
        }
    }

    // ------------------------------------------------------------------------------------
    // The run
    // ------------------------------------------------------------------------------------

    struct Options
    {
        std::string BinFolder;
        std::string DataFolder;
        std::string OutPath;
        FpuMode Mode = FPU_CLIENT;
    };

    void Run(const Options& options)
    {
        for (const KeySet& keys : KeySets())
        {
            for (const char* className : CURVE_CLASSES)
                RunCurveCase(className, keys);
        }
        for (const char* className : CURVE_CLASSES)
            RunReplaceCase(className);
        RunRandomCurves();

        for (const PathText& text : POSITION_TEXTS)
            RunPathText(PATH_CLASSES[0], text);
        for (const PathText& text : ORIENTATION_TEXTS)
            RunPathText(PATH_CLASSES[1], text);
        // Position texts given to the orientation factory: the quaternions are missing.
        for (const PathText& text : POSITION_TEXTS)
            RunPathText(PATH_CLASSES[1], text);
        for (const char* className : PATH_CLASSES)
            RunPathEdits(className);
        RunRandomPaths();

        if (!options.DataFolder.empty())
            RunStock(options.DataFolder);

        g_Log.Line("group end");
        g_Log.Line("  fpu=%x", FpuControl());
        for (const std::string& line : FdumpLines())
            g_Log.Line("  fdump %s", line.c_str());
    }

    bool ParseOptions(int argc, char** argv, Options* options)
    {
        for (int index = 1; index < argc; ++index)
        {
            const std::string arg = argv[index];
            const bool hasValue = index + 1 < argc;
            if (arg == "--bin" && hasValue)
                options->BinFolder = argv[++index];
            else if (arg == "--data" && hasValue)
                options->DataFolder = argv[++index];
            else if (arg == "--out" && hasValue)
                options->OutPath = argv[++index];
            else if (arg == "--only" && hasValue)
                g_Only = argv[++index];
            else if (arg == "--write-through")
                g_Log.SetWriteThrough(true);
            else if (arg == "--fpu" && hasValue)
            {
                const std::string mode = argv[++index];
                if (mode == "pc24")
                    options->Mode = FPU_CLIENT;
                else if (mode == "pc53")
                    options->Mode = FPU_DOUBLE;
                else
                    return false;
            }
            else
                return false;
        }
        return !options->BinFolder.empty();
    }
} // namespace

int main(int argc, char** argv)
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    Options options;
    if (!ParseOptions(argc, argv, &options))
    {
        std::fprintf(stderr, "usage: thorn_numeric --bin <folder> [--data <DATA folder>] "
                             "[--fpu pc24|pc53] [--out <log>]\n");
        return 64;
    }
    if (!options.OutPath.empty() && !g_Log.Open(options.OutPath.c_str()))
    {
        std::fprintf(stderr, "cannot write %s\n", options.OutPath.c_str());
        return 65;
    }
    g_FpuMode = options.Mode;
    SetFpuMode(g_FpuMode);
    std::string error;
    g_Manager = StartDacom(options.BinFolder, {"x86math.dll", "Thorn.dll"}, &error);
    int result = 0;
    if (g_Manager == nullptr)
    {
        g_Log.Line("error %s", error.c_str());
        result = 2;
    }
    else
    {
        SetFpuMode(g_FpuMode);
        g_Log.Line("group start");
        g_Log.Line("  fpu=%x mode=%s", FpuControl(), FpuModeName(g_FpuMode));
        FdumpCapture() = true;
        Run(options);
        FdumpCapture() = false;
    }
    std::printf("hash %s lines %llu bytes %llu\n", g_Log.Digest().c_str(), g_Log.LineCount(),
                g_Log.ByteCount());
    std::fflush(stdout);
    g_Log.Close();
    TerminateProcess(GetCurrentProcess(), (UINT)result);
    return result;
}
