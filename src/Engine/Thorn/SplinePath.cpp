// The spline path objects of Thorn: CV_CRSplinePath (position) and CV_CROrientationSplinePath
// (position plus orientation), sampled Catmull-Rom splines with the ICRSpline, IMotionPath and
// IPersistString facets.
//
// One class, CSplinePath, serves both component names; m_Orientation selects the variant.
// ThornCreateSplinePath is the entry point the factories in Thorn.cpp call; the arithmetic is in
// SplineMath.h, the quaternion and look-at helpers in SplineQuaternion.cpp. See
// docs/re/thorn.md. The comment below describes the evaluators.
//
// Retail: Thorn.dll, Src\THORN\SplinePath.cpp, CV_CRSplinePath and CV_CROrientationSplinePath.

#include "ThornInternal.h"
#include "Decomp/BitCast.h"
#include "SplineMath.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

// Position: two Catmull-Rom samples, then a lerp.
// Tangent: two Catmull-Rom tangent samples, then a lerp.
// Orientation: two Catmull-Rom quaternion samples, then the math engine's QuatSlerp.
// IMotionPath::GetOrientationAt and GetTransformAt: the position variant turns the tangent into
// a rotation, the orientation variant evaluates the orientation spline. CSplinePath's
// IMotionPath overrides branch on m_Orientation.

// Helpers local to this file.
namespace
{
    const Genresult SPLINE_POSITION_ONLY = -7;
    const Genresult SPLINE_ORIENTATION_NOT_READY = -8;

    const int CR_SAMPLES = 16;
    const float CR_STEP = 0.0625f;
    const int SAMPLES_PER_SEGMENT = CR_SAMPLES + 1;
    const int FIRST_LIVE = 1; // Index 0 is the start ghost.
    const Quaternion IDENTITY_QUATERNION = {1.0f, 0.0f, 0.0f, 0.0f};
} // namespace

void CoreQuatSlerpWithMath(CI3DMathEngine* math, Quaternion& dst,
    const Quaternion& a, const Quaternion& b, const float* t)
{
    Quaternion inputA;
    Quaternion inputB;
    Quaternion result;
    inputA = a;
    inputB = b;
    // QuatSlerp with the weight passed as a raw 32-bit word.
    I3DMathEngineQuatSlerpRaw(math, result, inputA, inputB, t);
    dst = result;
}

void CoreQuatSlerp(Quaternion& dst, const Quaternion& a, const Quaternion& b, const float* t)
{
    CI3DMathEngine* math = AcquireThornMathEngine();
    CoreQuatSlerpWithMath(math, dst, a, b, t);
}

// Types and helpers local to this file.
namespace
{
    // The tangent-to-matrix step of GetOrientationAt, in x87 code. Plain C++ rounds differently
    // at 24-bit precision with round-down: for a subnormal tangent the matrix X comes out one ulp
    // below 1.0 in Release, and Debug raises extra denormal-operand flags through reloads.
    void BuildTangentMatrix(const Vector& tangent, Matrix* mat9)
    {
        float scratch[27];
        std::memcpy(scratch + 3, &tangent, sizeof(tangent));
        const float one = 1.0f;
        const float zero = 0.0f;
        __asm
        {
            lea edx, scratch
            fld dword ptr [edx + 14h]
            fmul dword ptr [edx + 14h]
            fld dword ptr [edx + 10h]
            fmul dword ptr [edx + 10h]
            faddp st(1), st(0)
            fld dword ptr [edx + 0ch]
            fmul dword ptr [edx + 0ch]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fld dword ptr [edx + 0ch]
            fmul st(0), st(1)
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx + 10h]
            fmul st(0), st(1)
            fstp dword ptr [edx + 10h]
            fld dword ptr [edx + 14h]
            fmul st(0), st(1)
            fstp dword ptr [edx + 14h]
            fstp st(0)
            fld dword ptr [edx + 0ch]
            fchs
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx + 10h]
            fchs
            fstp dword ptr [edx + 10h]
            fld dword ptr [edx + 14h]
            fchs
            fstp dword ptr [edx + 14h]
            fld dword ptr [edx + 10h]
            fmul zero
            fld dword ptr [edx + 14h]
            fsub st(0), st(1)
            fstp dword ptr [edx + 18h]
            fld dword ptr [edx + 0ch]
            fmul zero
            fld dword ptr [edx + 14h]
            fmul zero
            fsubp st(1), st(0)
            fstp dword ptr [edx + 1ch]
            fsub dword ptr [edx + 0ch]
            fst dword ptr [edx + 20h]
            fmul dword ptr [edx + 20h]
            fld dword ptr [edx + 1ch]
            fmul dword ptr [edx + 1ch]
            faddp st(1), st(0)
            fld dword ptr [edx + 18h]
            fmul dword ptr [edx + 18h]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fstp dword ptr [edx + 68h]
            fld dword ptr [edx + 18h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 1ch]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 20h]
            fmul dword ptr [edx + 68h]
            fstp dword ptr [edx + 20h]
            fld dword ptr [edx + 10h]
            fmul dword ptr [edx + 20h]
            fld dword ptr [edx + 14h]
            fmul st(0), st(2)
            fsubp st(1), st(0)
            fld dword ptr [edx + 14h]
            fmul st(0), st(3)
            fld dword ptr [edx + 0ch]
            fmul dword ptr [edx + 20h]
            fsubp st(1), st(0)
            fstp dword ptr [edx + 28h]
            fld dword ptr [edx + 0ch]
            fmul st(0), st(2)
            fld dword ptr [edx + 10h]
            fmul st(0), st(4)
            fsubp st(1), st(0)
            fst dword ptr [edx + 2ch]
            fmul dword ptr [edx + 2ch]
            fld dword ptr [edx + 28h]
            fmul dword ptr [edx + 28h]
            faddp st(1), st(0)
            fld st(1)
            fmul st(0), st(2)
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fstp dword ptr [edx + 68h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 28h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 2ch]
            fmul dword ptr [edx + 68h]
            fstp dword ptr [edx + 5ch]
            fxch st(1)
            fstp dword ptr [edx + 44h]
            fstp dword ptr [edx + 50h]
            fxch st(1)
            fstp dword ptr [edx + 40h]
            fstp dword ptr [edx + 4ch]
        }
        // Raw copies: the values may be subnormal (see above).
        BitCopy(scratch[18], scratch[3]);
        BitCopy(scratch[21], scratch[4]);
        BitCopy(scratch[24], scratch[5]);
        BitCopy(scratch[22], scratch[8]);
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                BitCopy(mat9->e[row][column], scratch[16 + row * 3 + column]);
        }
    }

    void CatmullRomVec3(const Vector& p0, const Vector& p1, const Vector& p2, const Vector& p3, float u,
                        Vector& out)
    {
        ThornSplineMath::CatmullRom3D(&p0.x, &p1.x, &p2.x, &p3.x, u, &out.x);
    }

    void CatmullRomTangent(const Vector& p0, const Vector& p1, const Vector& p2, const Vector& p3,
                           float u, Vector& out)
    {
        ThornSplineMath::CatmullRomTangent3D(&p0.x, &p1.x, &p2.x, &p3.x, u, &out.x);
    }

    static const char PERSIST_OPEN[] = "OPEN";
    static const char PERSIST_CLOSED[] = "CLOSED";
    static const char PERSIST_FLAG_FMT[] = "%s, ";
    static const char PERSIST_VEC3_FMT[] = "{%f,%f,%f}, ";
    static const char PERSIST_QUAT_FMT[] = "{%f,%f,%f,%f}, ";
    static const char PERSIST_DIGITS[] = "0123456789.";
    static const char PERSIST_NUMBER_CHARS[] = "-0123456789.";
    static const unsigned long PERSIST_PREFIX_BYTES = 10;
    static const unsigned long PERSIST_VEC3_BYTES = 36;       // Per point, position variant.
    static const unsigned long PERSIST_ORIENT_VEC3_BYTES = 40; // Per point, orientation variant.
    static const unsigned long PERSIST_QUAT_BYTES = 51;       // Per quaternion.

    // Parses the next needed floats of a brace group: 3 for a point, 4 for a quaternion.
    bool ParsePersistFloats(const char** cursor, float* out, int needed)
    {
        float local[4];
        int index = 0;
        do
        {
            const char* number = strpbrk(*cursor, PERSIST_NUMBER_CHARS);
            if (number == nullptr)
            {
                if (index == 0)
                    *cursor = nullptr;
                return false;
            }
            strspn(number, PERSIST_DIGITS);
            const unsigned int span = (unsigned int)strspn(number, PERSIST_NUMBER_CHARS);
            if (span == 0)
                return false;
            local[index] = (float)atof(number);
            const char* after = number + span;
            *cursor = after;
            if (*after == '}' && index != needed - 1)
            {
                *cursor = nullptr;
                return false;
            }
            after += 1;
            index += 1;
            *cursor = after;
        } while (index < needed);

        if (index != needed)
            return false;
        if (needed == 3)
        {
            // The third float is loaded before the first output word, but
            // its explicit float store follows that first publication.
            volatile float x = local[0];
            volatile float y = local[1];
            const double z = (double)local[2];
            std::memcpy(out, const_cast<const float*>(&x), sizeof(float));
            volatile float storedZ = (float)z;
            std::memcpy(out + 1, const_cast<const float*>(&y), sizeof(float));
            std::memcpy(out + 2, const_cast<const float*>(&storedZ), sizeof(float));
            return true;
        }
        volatile float w = local[0];
        volatile float x = local[1];
        const double y = (double)local[2];
        std::memcpy(out, const_cast<const float*>(&w), sizeof(float));
        volatile float storedY = (float)y;
        const double z = (double)local[3];
        std::memcpy(out + 1, const_cast<const float*>(&x), sizeof(float));
        volatile float storedZ = (float)z;
        std::memcpy(out + 2, const_cast<const float*>(&storedY), sizeof(float));
        std::memcpy(out + 3, const_cast<const float*>(&storedZ), sizeof(float));
        return true;
    }

    // The chord differences and their norm stay in x87 registers at extended precision; plain
    // C++ spills them to double and rounds differently between Debug and Release. The sample is
    // stored directly, because reloading a returned subnormal float raises the denormal flag.
    void AccumulateSegmentSample(Vector& prev, const Vector& cur,
                                       const float& globalOffset, float& segmentLength,
                                       float& sampleTime)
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

    // Observe pending exceptions after Total is stored and before Time is published.
    __declspec(noinline) float ReadPublishedTotal(const float& total)
    {
        return total;
    }

    // The reciprocal of the total is not rounded before the 17 products.
    void NormalizeSegmentSamples(float* table, float total)
    {
        const float one = 1.0f;
        for (int index = 0; index < SAMPLES_PER_SEGMENT; ++index)
            table[index] = one / total * table[index];
    }

    // The points, orientations, times and arc-length sample rows of a loaded path, N + 3 entries
    // each for N points. Index 0 is the start ghost, FIRST_LIVE the first real point; the entries
    // after the last real point are the closing duplicate (closed paths) and the end ghost.
    struct SplineCore
    {
        std::vector<Vector> Points;
        std::vector<Quaternion> Quats;
        std::vector<float> Times;
        std::vector<std::vector<float>> SampleRows; // Row s: the 17 samples of segment s.
    };

    // Repairs the ghost entries after an entry changed. A closed path wraps around: the entries at
    // lastLive and lastLive + 1 repeat the first two real ones, and the start ghost repeats the
    // one before lastLive. An open path duplicates its two ends.
    template<typename ValueType>
    void ApplyEndGhosts(std::vector<ValueType>& values, int lastLive, bool closed)
    {
        if (closed)
        {
            values[lastLive] = values[FIRST_LIVE];
            values[lastLive + 1] = values[FIRST_LIVE + 1];
            values[0] = values[lastLive - 1];
        }
        else
        {
            values[0] = values[FIRST_LIVE];
            values[lastLive + 1] = values[lastLive];
        }
    }

    // A spline path, position or orientation variant (m_Orientation), with three real bases:
    // ICRSpline, IMotionPath and IPersistString.
    class CSplinePath final : public ICRSpline, public IMotionPath, public IPersistString
    {
    public:
        CSplinePath(bool orientation)
            : m_Outer(nullptr),
              m_Inner(this),
              m_LiveCount(0), m_LastLive(0), m_TotalLength(0.0f), m_Orientation(orientation),
              m_OrientationReady(false), m_Closed(false), m_InnerAllocated(false)
        {
            // The controlling unknown is the inner unknown until Aggregate() installs the
            // caller's outer.
            m_Outer = &m_Inner;
        }

        // Aggregation step: the controlling unknown is the caller's outer when aggregated, else
        // the embedded inner unknown. Returns the inner unknown, which the factory writes to the
        // descriptor's InnerOut.
        IDAComponent* Aggregate(IDAComponent* outer)
        {
            m_Outer = (outer != nullptr) ? outer : static_cast<IDAComponent*>(&m_Inner);
            return &m_Inner;
        }

        // QueryInterface, AddRef and Release of all facets forward to the controlling unknown.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Outer->QueryInterface(iid, out);
        }

        unsigned long DACOM_API AddRef() override { return m_Outer->AddRef(); }

        unsigned long DACOM_API Release() override { return m_Outer->Release(); }

        // The inner unknown's NON-delegating QueryInterface over the IID table. Case-sensitive
        // (strcmp, not ThornNameEqual). A hit AddRefs through
        // the facet's own delegating AddRef, so an aggregating outer sees it.
        Genresult NonDelegatingQueryInterface(const char* iid, void** out)
        {
            void* selectedInterface;
            if (std::strcmp(iid, IID_ICRSpline) == 0)
                selectedInterface = static_cast<ICRSpline*>(this);
            else if (std::strcmp(iid, IID_IMotionPath) == 0)
                selectedInterface = static_cast<IMotionPath*>(this);
            else if (std::strcmp(iid, IID_IPersistString) == 0)
                selectedInterface = static_cast<IPersistString*>(this);
            else
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            // The selected facet is retained across the delegating AddRef.
            AddRef();
            *out = selectedInterface;
            return GR_OK;
        }

        // Called by the inner unknown's Release when the count reaches zero.
        void DestroyFromInner() { delete this; }

        // Rejects a missing inner spline or an index at or beyond m_LastLive, then forwards to
        // SetPointInternal.
        // Retail: 0x06f34950
        Genresult DACOM_API SetPoint(unsigned int index, const Vector* point) override
        {
            if (!m_InnerAllocated || index >= (unsigned int)m_LastLive)
                return GR_GENERIC;
            return SetPointInternal((int)index, point);
        }

        Genresult DACOM_API LoadPoints(const Vector* points, unsigned long count) override
        {
            return LoadPointsInternal(points, (int)count);
        }

        // Update one live point, repair the endpoint ghosts, and
        // rebuild the arc-length samples. The public wrapper validates the
        // live-point index before reaching this mutator.
        // Retail: 0x06f22880
        Genresult SetPointInternal(int index, const Vector* point)
        {
            // SetPoint already restricts index < m_LastLive, so index+1 is valid.
            if ((unsigned int)index >= (unsigned int)PointCount())
                return GR_INVALID_PARMS;
            int storageIndex = index + 1;
            // The closing duplicate itself is redirected to FIRST_LIVE; the final real point at
            // m_LastLive-1 remains a separate record.
            if (m_Closed && storageIndex == m_LastLive)
                storageIndex = FIRST_LIVE;

            m_Core.Points[storageIndex] = *point;
            ApplyEndGhosts(m_Core.Points, m_LastLive, m_Closed);
            RebuildSampleTables();
            return GR_OK;
        }

        // Returns m_LastLive, which ApplyPersistGhosts sets to N+1 for a closed path and N for
        // an open path.
        // Retail: 0x06f34930
        unsigned long DACOM_API GetPointCount() override
        {
            if (!m_InnerAllocated)
                return 0;
            return (unsigned long)m_LastLive;
        }

        // Wrapper-level failure is -1; the inner accessors use -2 only after a valid wrapper
        // dispatch.
        // Retail: 0x06f34990
        Genresult DACOM_API GetPoint(unsigned int index, Vector* outPoint) override
        {
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return GR_GENERIC;
            return GetKeyPoint(index, outPoint);
        }

        // Retail: 0x06f349d0
        Genresult DACOM_API GetPointTime(unsigned int index, float* outTime) override
        {
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return GR_GENERIC;
            return GetKeyTime(index, outTime);
        }

        // Forward the requested open/closed state to the inner
        // path, repair its ghost points and rebuild normalized arc lengths.
        // Retail: 0x06f347a0
        Genresult DACOM_API SetClosed(bool closed) override
        {
            m_Closed = closed;
            ApplyPersistGhosts();
            RebuildSampleTables();
            return GR_OK;
        }

        // Retail: 0x06f347c0
        bool DACOM_API IsClosed() override
        {
            return m_Closed;
        }

        // A missing inner spline or an index at or beyond m_LastLive gives -1; otherwise the
        // result of the orientation setter is returned. The position variant returns -7 without
        // reading its inputs.
        // Retail: 0x06f351e0
        Genresult DACOM_API SetOrientation(unsigned int index, const Quaternion* orientation) override
        {
            if (!m_Orientation)
                return SPLINE_POSITION_ONLY;
            if (!m_InnerAllocated || index >= (unsigned int)m_LastLive)
                return GR_GENERIC;
            return SetOrientationInternal(index, orientation);
        }

        // Requires an inner spline and count equal to m_LastLive. Each orientation is forwarded;
        // the setter results are ignored. The position variant returns -7 without reading its
        // inputs.
        // Retail: 0x06f35220
        Genresult DACOM_API SetOrientations(unsigned int count,
                                            const Quaternion* orientations) override
        {
            if (!m_Orientation)
                return SPLINE_POSITION_ONLY;
            if (!m_InnerAllocated || count != (unsigned int)m_LastLive)
                return GR_GENERIC;
            for (unsigned int index = 0; index < count; ++index)
                SetOrientationInternal(index, &orientations[index]);
            return GR_OK;
        }

        // A missing inner spline or an index beyond m_LastLive fails; otherwise the raw getter's
        // result is returned. The position variant returns -7.
        // Retail: 0x06f353d0
        Genresult DACOM_API GetOrientation(unsigned int index, Quaternion* outOrientation) override
        {
            if (!m_Orientation)
                return SPLINE_POSITION_ONLY;
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return GR_GENERIC;
            return GetKeyOrientation(index, outOrientation);
        }

        // The position variant returns -7. The orientation variant converts the rotation to a
        // quaternion (MatrixToQuaternion of the shared spline math engine), sets the point
        // through SetPoint (failure -> -1) and then the orientation through SetOrientation,
        // returning that result.
        // Retail: 0x06f35270
        Genresult DACOM_API SetTransform(unsigned int index, const Transform* transform) override
        {
            if (!m_Orientation)
                return SPLINE_POSITION_ONLY;
            Quaternion orientation;
            AcquireThornMathEngine()->MatrixToQuaternion(orientation, transform->rotation);
            if (SetPoint(index, &transform->translation) != GR_OK)
                return GR_GENERIC;
            return SetOrientation(index, &orientation);
        }

        // Loads the positions as the path's points, then sets the orientations; the results of
        // both are ignored. The position variant returns -7.
        // Retail: 0x06f352f0
        Genresult DACOM_API SetTransforms(unsigned int count, const Transform* transforms) override
        {
            if (!m_Orientation)
                return SPLINE_POSITION_ONLY;
            if (!m_InnerAllocated)
                return GR_GENERIC;

            std::vector<Vector> positions(count);
            std::vector<Quaternion> orientations(count);
            for (unsigned int index = 0; index < count; ++index)
            {
                positions[index] = transforms[index].translation;
                AcquireThornMathEngine()->MatrixToQuaternion(orientations[index],
                                                             transforms[index].rotation);
            }

            LoadPoints(positions.data(), count);
            SetOrientations(count, orientations.data());
            return GR_OK;
        }

        // The position variant returns -7. The orientation variant accepts index == m_LastLive
        // (as GetOrientation does); the getter results are discarded; the rotation comes from
        // QuaternionToMatrix. The result is -1 even after the transform is written.
        // Retail: 0x06f35410
        Genresult DACOM_API GetTransform(unsigned int index, Transform* outTransform) override
        {
            if (!m_Orientation)
                return SPLINE_POSITION_ONLY;
            if (!m_InnerAllocated || (unsigned int)m_LastLive < index)
                return GR_GENERIC;
            Quaternion orientation;
            Vector position;
            GetKeyOrientation(index, &orientation);
            GetKeyPoint(index, &position);
            outTransform->translation = position;
            AcquireThornMathEngine()->QuaternionToMatrix(outTransform->rotation, orientation);
            return GR_GENERIC;
        }

        // IMotionPath facet. QueryInterface / AddRef / Release are the forwarding overrides
        // above.

        // Position paths take the rotation GetOrientationAt gives for the tangent; orientation
        // paths take the rotation of the orientation spline.
        // Retail: 0x06f34180
        Genresult DACOM_API GetTransformAt(float t, Transform* outTransform) override
        {
            if (!m_InnerAllocated)
                return GR_GENERIC;
            Vector position;
            if (m_Orientation)
            {
                EvalPosition(&t, &position);
                outTransform->translation = position;
                // A path whose orientation cannot be evaluated (an open one-point path) keeps the
                // caller's rotation.
                Quaternion orientation;
                if (!EvalOrientation(&t, &orientation))
                    return GR_GENERIC;
                AcquireThornMathEngine()->QuaternionToMatrix(outTransform->rotation, orientation);
                return GR_OK;
            }

            // Allocated valid rows cannot fail these evaluations; the guards
            // cover only the missing-row and no-output cases.
            if (!EvalPosition(&t, &position))
                return GR_GENERIC;
            outTransform->translation = position;
            Vector tangent;
            if (!EvalTangent(&t, &tangent))
                return GR_GENERIC;
            BuildTangentMatrix(tangent, &outTransform->rotation);
            return GR_OK;
        }

        // Checks the inner core, not the public facade.
        // Retail: 0x06f343f0
        Genresult DACOM_API GetPositionAt(float t, Vector* outPosition) override
        {
            if (!m_InnerAllocated)
                return GR_GENERIC;
            EvalPosition(&t, outPosition);
            return GR_OK;
        }

        // The orientation variant evaluates the orientation spline; an open one-point path
        // writes nothing and fails. The position variant converts the tangent's rotation.
        // Retail: 0x06f34420
        Genresult DACOM_API GetOrientationAt(float t, Quaternion* outOrientation) override
        {
            if (!m_InnerAllocated)
                return GR_GENERIC;
            if (m_Orientation)
                return EvalOrientation(&t, outOrientation) ? GR_OK : GR_GENERIC;

            Vector tangent;
            // A failed inner path has no defined tangent: empty or open one-point cores, or
            // segment zero, would read outside the row or neighbor array. It returns GR_GENERIC.
            if (!EvalTangent(&t, &tangent))
                return GR_GENERIC;
            Matrix rotation;
            BuildTangentMatrix(tangent, &rotation);
            AcquireThornMathEngine()->MatrixToQuaternion(*outOrientation, rotation);
            return GR_OK;
        }

        // Evaluates the tangent, not the full transform.
        // Retail: 0x06f34640
        Genresult DACOM_API GetTangentAt(float t, Vector* outTangent) override
        {
            if (!m_InnerAllocated)
                return GR_GENERIC;
            EvalTangent(&t, outTangent);
            return GR_OK;
        }

        // The un-normalised total arc length, which RebuildSampleTables accumulates and divides
        // the time table by. Without an inner spline the result is -1.
        // Retail: 0x06f34670
        Genresult DACOM_API GetPathLength(float* outLength) override
        {
            if (!m_InnerAllocated)
                return GR_GENERIC;
            *outLength = m_TotalLength;
            return GR_OK;
        }

        // IPersistString facet. QueryInterface / AddRef / Release are the forwarding overrides
        // above.

        // Reads "OPEN, " or "CLOSED, " and the points, in the orientation variant each followed
        // by its quaternion. A missing quaternion switches the rest of the input to positions
        // only; every orientation then becomes identity, including those already parsed.
        // Retail: 0x06f34cc0
        Genresult DACOM_API Load(const char* text) override
        {
            if (text == nullptr)
                return GR_GENERIC;

            const bool closed = (strncmp(text, PERSIST_CLOSED, sizeof(PERSIST_CLOSED) - 1) == 0);
            std::vector<Vector> points;
            std::vector<Quaternion> orientations;
            bool readQuaternions = m_Orientation;
            const char* cursor = text;
            while (cursor != nullptr)
            {
                Vector point;
                if (!ParsePersistFloats(&cursor, &point.x, 3))
                {
                    // The parser's cursor controls retry, including a failed
                    // later number which leaves that cursor nonnull.
                    continue;
                }
                points.push_back(point);
                if (readQuaternions)
                {
                    const char* savedCursor = cursor;
                    Quaternion orientation;
                    if (ParsePersistFloats(&cursor, &orientation.w, 4))
                        orientations.push_back(orientation);
                    else
                    {
                        cursor = savedCursor;
                        readQuaternions = false;
                    }
                }
            }

            // With one point or none, nothing is loaded and the result is -1.
            const unsigned int count = (unsigned int)points.size();
            if (count <= 1)
                return GR_GENERIC;
            if (m_Orientation && !readQuaternions)
                orientations.assign(count, IDENTITY_QUATERNION);

            LoadPointsInternal(points.data(), (int)count);
            if (m_Orientation)
                SetOrientations(count, orientations.data());
            m_Closed = closed;
            ApplyPersistGhosts();
            RebuildSampleTables();
            return GR_OK;
        }

        // Save the original count and closed flag, then leave the path open with
        // rebuilt endpoints even if the buffer fills during output.
        // Retail: 0x06f34bc0
        Genresult DACOM_API Save(char* buffer, unsigned long size) override
        {
            // The point count, then the size check against EstimateSize.
            const unsigned long savedCount = GetPointCount();
            const unsigned long requiredSize = EstimateSize();
            if (savedCount == 0 || requiredSize > size)
                return GR_GENERIC;

            const bool closedToken = m_Closed;
            const int used =
                sprintf(buffer, PERSIST_FLAG_FMT, closedToken ? PERSIST_CLOSED : PERSIST_OPEN);

            unsigned long offset = (unsigned long)used;

            // Forces OPEN ghosts, then writes savedCount points.
            m_Closed = false;
            ApplyPersistGhosts();
            RebuildSampleTables();

            unsigned int written = 0;
            while (written < savedCount)
            {
                Vector point;
                GetKeyPoint(written, &point);
                volatile double pointZ = (double)point.z;
                volatile double pointY = (double)point.y;
                volatile double pointX = (double)point.x;
                // The text stops at the end of the buffer; a cut point fails the save below.
                const int vecWrote = std::snprintf(buffer + offset, size - offset, PERSIST_VEC3_FMT,
                                                   (double)pointX, (double)pointY, (double)pointZ);
                if (vecWrote < 0 || (unsigned long)vecWrote >= size - offset)
                    break;
                offset += (unsigned long)vecWrote;

                if (m_Orientation)
                {
                    Quaternion quat;
                    GetKeyOrientation(written, &quat);
                    volatile double quatZ = (double)quat.z;
                    volatile double quatY = (double)quat.y;
                    volatile double quatX = (double)quat.x;
                    volatile double quatW = (double)quat.w;
                    const int quatWrote = std::snprintf(buffer + offset, size - offset, PERSIST_QUAT_FMT,
                                                        (double)quatW, (double)quatX, (double)quatY,
                                                        (double)quatZ);
                    if (quatWrote < 0 || (unsigned long)quatWrote >= size - offset)
                        break;
                    offset += (unsigned long)quatWrote;
                }

                if (offset >= size)
                    break;
                written += 1;
            }
            if (written != savedCount)
                return GR_GENERIC;
            return GR_OK;
        }

        // Retail: 0x06f34ca0
        unsigned long DACOM_API EstimateSize() override
        {
            const unsigned long positionCount = m_InnerAllocated
                ? (unsigned long)m_LastLive : 0ul;
            if (!m_Orientation)
                return positionCount * PERSIST_VEC3_BYTES + PERSIST_PREFIX_BYTES;

            const unsigned long orientationCount = m_InnerAllocated
                ? (unsigned long)m_LastLive : 0ul;
            return positionCount * PERSIST_ORIENT_VEC3_BYTES
                + orientationCount * PERSIST_QUAT_BYTES + PERSIST_PREFIX_BYTES;
        }

    private:
        // The number of entries of each core vector: N + 3, or 0 without points.
        int PointCount() const { return (int)m_Core.Points.size(); }

        // The raw spline accessors. They have their own bounds and error values even though the
        // public interface uses higher-level evaluation methods.
        Genresult GetKeyPoint(unsigned int index, Vector* outPoint) const
        {
            if (index >= (unsigned int)PointCount())
                return GR_INVALID_PARMS;
            *outPoint = m_Core.Points[index + 1];
            return GR_OK;
        }

        Genresult GetKeyTime(unsigned int index, float* outTime) const
        {
            if (index >= (unsigned int)PointCount())
                return GR_INVALID_PARMS;
            *outTime = m_Core.Times[index + 1];
            return GR_OK;
        }

        Genresult GetKeyOrientation(unsigned int index, Quaternion* outOrientation) const
        {
            if (!m_OrientationReady)
                return SPLINE_ORIENTATION_NOT_READY;
            if (index >= (unsigned int)PointCount())
                return GR_INVALID_PARMS;
            *outOrientation = m_Core.Quats[index + 1];
            return GR_OK;
        }

        // Frees the spline core, then builds a fresh one from the points and, for the
        // orientation variant, fills identity orientations.
        // Deviation: with count 0 the core stays empty. The original's sample-table rebuild
        // stores through a null time vector there and faults. With count 1 the point storage is
        // zeroed, and the start ghost reads it as P2.
        // Retail: 0x06f350d0
        Genresult LoadPointsInternal(const Vector* points, int count)
        {
            FreePath();
            m_Closed = false;
            if (count != 0)
            {
                try
                {
                    AllocateCore((unsigned int)count + 3);
                    m_LiveCount = count;
                    m_LastLive = count;
                    std::copy(points, points + count, m_Core.Points.begin() + FIRST_LIVE);
                    ApplyCtorGhosts();
                    RebuildSampleTables();
                }
                catch (...)
                {
                    FreePath();
                    throw;
                }
            }
            // The core counts as present only after construction.
            m_InnerAllocated = true;
            if (m_Orientation)
                FillIdentityQuats();
            return GR_OK;
        }

        void FreePath()
        {
            m_Core = SplineCore();
            m_LiveCount = 0;
            m_LastLive = 0;
            m_TotalLength = 0.0f;
            m_InnerAllocated = false;
            m_OrientationReady = false;
        }

        void AllocateCore(unsigned int size)
        {
            m_Core.Points.resize(size);
            m_Core.Times.resize(size);
            m_Core.SampleRows.resize(size);
            m_Core.Quats.resize(size);
        }

        void FillIdentityQuats()
        {
            if (m_LastLive == 0)
                return;
            m_OrientationReady = true;
            for (unsigned int index = 0; index < (unsigned int)m_LastLive; ++index)
                SetOrientationInternal(index, &IDENTITY_QUATERNION);
        }

        // Indexed orientation write followed by endpoint ghosts.
        // Retail: 0x06f22a20
        Genresult SetOrientationInternal(unsigned int index, const Quaternion* orientation)
        {
            if (!m_OrientationReady)
                return SPLINE_ORIENTATION_NOT_READY;
            if (index >= (unsigned int)PointCount())
                return GR_GENERIC;

            unsigned int storageIndex = index + 1;
            if (m_Closed && storageIndex == (unsigned int)m_LastLive)
                storageIndex = FIRST_LIVE;
            m_Core.Quats[storageIndex] = *orientation;
            ApplyEndGhosts(m_Core.Quats, m_LastLive, m_Closed);
            return GR_OK;
        }

        // Subtracts X, Y, Z in that order.
        static void SubtractGhostVector(Vector& outputVector, const Vector& a, const Vector& b)
        {
            outputVector.x = a.x - b.x;
            outputVector.y = a.y - b.y;
            outputVector.z = a.z - b.z;
        }

        // OPEN construction uses CR at 0.1/0.9, with different endpoint staging.
        void ApplyCtorGhosts()
        {
            std::vector<Vector>& points = m_Core.Points;
            m_LastLive = m_LiveCount;
            CatmullRomVec3(points[1], points[1], points[2], points[2], 0.1f, points[0]);
            Vector difference;
            SubtractGhostVector(difference, points[0], points[1]);
            Vector startGhost;
            SubtractGhostVector(startGhost, points[1], difference);
            points[0] = startGhost;

            const int endGhost = m_LiveCount + 1;
            CatmullRomVec3(points[m_LiveCount - 1], points[m_LiveCount - 1], points[m_LiveCount],
                           points[m_LiveCount], 0.9f, points[endGhost]);
            const Vector* lastPoint = &points[m_LiveCount];
            Vector* ghostPoint = &points[endGhost];
            // X and Y add the unrounded differences, Z the difference rounded to float.
            const float differenceZ = lastPoint->z - ghostPoint->z;
            const float x = lastPoint->x - ghostPoint->x + lastPoint->x;
            const float y = lastPoint->y - ghostPoint->y + lastPoint->y;
            const float z = differenceZ + lastPoint->z;
            *ghostPoint = {x, y, z};
        }

        // Ghost points after a persist load or SetClosed: OPEN duplicates the ends; CLOSED wraps
        // around.
        // Retail: 0x06f22500
        void ApplyPersistGhosts()
        {
            // A zero-point constructor produces no point storage. Ghost
            // copies apply to the successfully constructed nonempty core.
            if (m_LiveCount <= 0)
                return;
            m_LastLive = PointCount() - (m_Closed ? 2 : 3);
            ApplyEndGhosts(m_Core.Points, m_LastLive, m_Closed);
        }

        // Rebuilds the arc-length sample rows and the normalised time table. A path without
        // points (SetClosed before any point was set) has no tables and keeps none.
        // Retail: 0x06f22630
        void RebuildSampleTables()
        {
            if (m_Core.Times.empty())
                return;
            m_TotalLength = 0.0f;
            for (unsigned int segment = FIRST_LIVE; segment < (unsigned int)m_LastLive; ++segment)
            {
                Vector p0;
                Vector p1;
                Vector p2;
                Vector p3;
                NeighborPoints((int)segment, p0, p1, p2, p3);

                float segmentLength = 0.0f;
                const float incomingTotal = m_TotalLength;
                std::vector<float>& row = m_Core.SampleRows[segment];
                row.assign(SAMPLES_PER_SEGMENT, 0.0f);
                Vector prev;
                CatmullRomVec3(p0, p1, p2, p3, 0.0f, prev);
                row[0] = incomingTotal;
                for (int sample = 1; sample <= CR_SAMPLES; ++sample)
                {
                    Vector cur;
                    CatmullRomVec3(p0, p1, p2, p3, (float)sample * CR_STEP, cur);
                    AccumulateSegmentSample(prev, cur, incomingTotal, segmentLength, row[sample]);
                }
                // The total is stored before the time entry.
                m_TotalLength += segmentLength;
                m_Core.Times[segment + 1] = ReadPublishedTotal(m_TotalLength);
            }
            for (unsigned int segment = FIRST_LIVE; segment < (unsigned int)m_LastLive; ++segment)
                NormalizeSegmentSamples(m_Core.SampleRows[segment].data(), m_TotalLength);
            // These three stores follow all row normalizations.
            m_Core.Times[FIRST_LIVE] = 0.0f;
            m_Core.Times[0] = 0.0f;
            m_Core.Times[(unsigned int)m_LastLive + 1] = 0.0f;
            // The separate time normalization stage.
            for (unsigned int index = 0; index < (unsigned int)PointCount(); ++index)
                m_Core.Times[index] /= m_TotalLength;
        }

        void NeighborPoints(int seg, Vector& p0, Vector& p1, Vector& p2, Vector& p3) const
        {
            p0 = m_Core.Points[seg - 1];
            p1 = m_Core.Points[seg];
            p2 = m_Core.Points[seg + 1];
            p3 = m_Core.Points[seg + 2];
        }

        void NeighborQuats(int seg, Quaternion& q0, Quaternion& q1, Quaternion& q2, Quaternion& q3) const
        {
            q0 = m_Core.Quats[seg - 1];
            q1 = m_Core.Quats[seg];
            q2 = m_Core.Quats[seg + 1];
            q3 = m_Core.Quats[seg + 2];
        }

        bool FindPathSegment(const float* t, int& seg) const;
        bool FindSample(int seg, const float* t, int& sampleIndex, float& fraction) const;

        // Interpolate adjacent samples by arc length. Tangent samples are unit
        // vectors, but the interpolated result is passed on without normalisation.
        bool EvalTwoSample(const float* t, Vector* out, bool tangent) const
        {
            if (m_LiveCount <= 0)
                return false;
            if (!tangent)
            {
                // Endpoints are selected only by T, regardless of point count. An open
                // one-point path reaches the missing-row failure below.
                if (*t <= 0.0f)
                {
                    *out = m_Core.Points[FIRST_LIVE];
                    return true;
                }
                if (*t >= 1.0f)
                {
                    *out = m_Core.Points[m_LastLive];
                    return true;
                }
            }
            else if (m_LastLive <= FIRST_LIVE)
            {
                // An OPEN one-point core has no segment. CLOSED one-point
                // persistence owns [1,2): four initialized duplicate points
                // and a real 17-sample row (zero length normalizes to NaNs).
                return false;
            }

            int seg = 0;
            if (!FindPathSegment(t, seg))
                return false;
            int sampleIndex = 0;
            float fraction = 0.0f;
            if (!FindSample(seg, t, sampleIndex, fraction))
                return false;

            Vector p0;
            Vector p1;
            Vector p2;
            Vector p3;
            NeighborPoints(seg, p0, p1, p2, p3);

            const float u0 = ThornSplineMath::SampleParameter(sampleIndex, CR_STEP);
            const float u1 = ThornSplineMath::SampleParameter(sampleIndex + 1, CR_STEP);
            Vector a;
            Vector b;
            if (tangent)
            {
                CatmullRomTangent(p0, p1, p2, p3, u0, a);
                CatmullRomTangent(p0, p1, p2, p3, u1, b);
            }
            else
            {
                CatmullRomVec3(p0, p1, p2, p3, u0, a);
                CatmullRomVec3(p0, p1, p2, p3, u1, b);
            }
            ThornSplineMath::Lerp3D(&a.x, &b.x, fraction, &out->x);
            return true;
        }

        bool EvalPosition(const float* t, Vector* out) const { return EvalTwoSample(t, out, false); }

        bool EvalTangent(const float* t, Vector* out) const { return EvalTwoSample(t, out, true); }

        // Use the position path's distance table to blend two quaternion samples.
        bool EvalOrientation(const float* t, Quaternion* out) const
        {
            // Only the ready flag is tested. FreePath and a failed allocation clear it; the
            // identity setup for count 0 leaves it clear, so no count guard precedes the exit.
            if (!m_OrientationReady)
                return false;
            // Endpoints are selected only by T after the ready test. An open one-point path
            // reaches the missing-row failure below.
            if (*t <= 0.0f)
            {
                *out = m_Core.Quats[FIRST_LIVE];
                return true;
            }
            if (*t >= 1.0f)
            {
                *out = m_Core.Quats[m_LastLive];
                return true;
            }
            int seg = 0;
            if (!FindPathSegment(t, seg))
                return false;
            int sampleIndex = 0;
            float fraction = 0.0f;
            if (!FindSample(seg, t, sampleIndex, fraction))
                return false;

            Quaternion q0;
            Quaternion q1;
            Quaternion q2;
            Quaternion q3;
            NeighborQuats(seg, q0, q1, q2, q3);

            const float u0 = ThornSplineMath::SampleParameter(sampleIndex, CR_STEP);
            const float u1 = ThornSplineMath::SampleParameter(sampleIndex + 1, CR_STEP);
            Quaternion sampleA;
            Quaternion sampleB;
            EvalCrOrientation(q0, q1, q2, q3, u0, sampleA);
            EvalCrOrientation(q0, q1, q2, q3, u1, sampleB);
            CoreQuatSlerp(*out, sampleA, sampleB, &fraction);
            return true;
        }

        // The controlling unknown and the embedded inner unknown, which holds the reference
        // count.
        IDAComponent* m_Outer;
        CDacomInnerUnknown<CSplinePath> m_Inner;
        // The point count, the first live index and the sample row count are not stored: they
        // are the size of m_Core's vectors, FIRST_LIVE and m_LastLive.
        SplineCore m_Core;
        int m_LiveCount;         // N, the number of points loaded.
        int m_LastLive;          // N for an open path, N + 1 (the closing duplicate) for a closed one.
        float m_TotalLength;     // The arc length before normalisation.
        bool m_Orientation;
        bool m_OrientationReady; // Orientation storage is set up; separate from m_Orientation.
        bool m_Closed;
        bool m_InnerAllocated;   // The spline core exists.
    };

#pragma float_control(except, on, push)
    // The ratio is rounded to float on store.
    __declspec(noinline) float CalculateSampleRatio(const float* t,
        const float* interval, float& ratio)
    {
        ratio = (*t - interval[0]) / (interval[1] - interval[0]);
        return interval[0];
    }

    __declspec(noinline) float ReadPublishedRatio(const float& ratio)
    {
        return ratio;
    }

    // Walks the time table to the segment that contains T.
    inline bool CSplinePath::FindPathSegment(const float* t, int& seg) const
    {
        unsigned int tableIndex = FIRST_LIVE;
        unsigned int segment = 0;
        const unsigned int last = (unsigned int)m_LastLive;
        while (tableIndex < last)
        {
            // Stops only on ordered Times[Index] > T; equal, less and unordered advance.
            if (m_Core.Times[tableIndex] > *t)
                break;
            ++segment;
            ++tableIndex;
        }
        seg = (int)segment;
        // An absent row or point -1 fails; it is never clamped to another row.
        return segment >= FIRST_LIVE && segment < last;
    }

    // Locate sample i and lerp fraction inside the 17-entry table.
    // Retail: 0x06f22f80
    inline bool CSplinePath::FindSample(int seg, const float* t,
        int& sampleIndex, float& fraction) const
    {
        // The rows of segments FIRST_LIVE to m_LastLive - 1 hold samples.
        if (seg < 0 || seg >= m_LastLive)
            return false;
        const std::vector<float>& row = m_Core.SampleRows[seg];
        const float* table = row.data();
        // An exact table hit selects the preceding interval.
        int index = (int)row.size() / 2;
        int step = index;
        do
        {
            const int previousIndex = index;
            step /= 2;
            if (*t < table[previousIndex])
                step = -step;
            index = previousIndex + step;
            const int difference = previousIndex - index;
            step = (difference < 0) ? -difference : difference;
            if (index == previousIndex)
                break;
        } while (true);

        // Less, equal and unordered select the preceding interval.
        if (!(*t > table[index]))
            --index;
        // Divides unconditionally and stores the float ratio before the index.
        const float* interval = table + index;
        float ratio;
        (void)CalculateSampleRatio(t, interval, ratio);
        sampleIndex = index;
        fraction = ReadPublishedRatio(ratio);
        return true;
    }
#pragma float_control(pop)

    // Retail: 0x06f37400
    IDAComponent* CreateSplineObject(bool orientation, IDAComponent* outer,
                                     IDAComponent** outInnerUnknown)
    {
        if (outInnerUnknown != nullptr)
            *outInnerUnknown = nullptr;

        // Both variants are constructed without acquiring the math engine.
        CSplinePath* object = new (std::nothrow) CSplinePath(orientation);
        if (object == nullptr)
            return nullptr;
        IDAComponent* inner = object->Aggregate(outer);
        if (outInnerUnknown != nullptr)
            *outInnerUnknown = inner;
        return static_cast<ICRSpline*>(object);
    }
} // namespace

IDAComponent* ThornCreateSplinePath(const char* factoryName, bool orientation, IDAComponent* outer,
                                    IDAComponent** outInnerUnknown)
{
    (void)factoryName;
    return CreateSplineObject(orientation, outer, outInnerUnknown);
}
