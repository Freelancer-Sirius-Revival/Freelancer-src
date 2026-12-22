// The spline path objects of Thorn: CV_CRSplinePath (position) and CV_CROrientationSplinePath
// (position plus orientation), sampled Catmull-Rom splines with the ICRSpline, IMotionPath and
// IPersistString facets.
//
// One class, CSplinePath, serves both component names; m_Orientation selects the variant.
// The arithmetic is in ThornMath.h, the quaternion and look-at helpers in SplineQuaternion.cpp.
// The comment below describes the evaluators.
//
// Retail: Thorn.dll, Src\THORN\SplinePath.cpp, CV_CRSplinePath and CV_CROrientationSplinePath.

#include "ThornInternal.h"
#include "DACOM/AggregatedComponent.h"
#include "DACOM/DacomComponentFactory.h"
#include "ThornMath.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

// Every evaluation takes the two nearest samples and interpolates between them, so that t is
// proportional to the length of the path.

// Constants local to this file.
namespace
{
    const char* const NAME_SPLINE_PATH = "CV_CRSplinePath";
    const char* const NAME_ORIENTATION_SPLINE_PATH = "CV_CROrientationSplinePath";

    // The closed path uses one extra slot for the closing point.
    constexpr int OPEN_EXTRA_SLOTS = 3;
    constexpr int CLOSED_EXTRA_SLOTS = 2;
    constexpr float START_GHOST_T = 0.1f;
    constexpr float END_GHOST_T = 0.9f;

    const Genresult SPLINE_POSITION_ONLY = -7;
    const Genresult SPLINE_ORIENTATION_NOT_READY = -8;

    const int CR_SAMPLES = 16;
    const float CR_STEP = 0.0625f;
    const int SAMPLES_PER_SEGMENT = CR_SAMPLES + 1;
    const int FIRST_LIVE = 1; // entry 0 is the start ghost
    const Quaternion IDENTITY_QUATERNION = {1.0f, 0.0f, 0.0f, 0.0f};
} // namespace

// Types and helpers local to this file.
namespace
{
    static const char PERSIST_OPEN[] = "OPEN";
    static const char PERSIST_CLOSED[] = "CLOSED";
    static const char PERSIST_FLAG_FMT[] = "%s, ";
    static const char PERSIST_VEC3_FMT[] = "{%f,%f,%f}, ";
    static const char PERSIST_QUAT_FMT[] = "{%f,%f,%f,%f}, ";
    static const char PERSIST_DIGITS[] = "0123456789.";
    static const char PERSIST_NUMBER_CHARS[] = "-0123456789.";
    static const unsigned long PERSIST_PREFIX_BYTES = 10;
    static const unsigned long PERSIST_VEC3_BYTES = 36;       // per point of a path of positions
    static const unsigned long PERSIST_ORIENT_VEC3_BYTES = 40; // per point, with orientations
    static const unsigned long PERSIST_QUAT_BYTES = 51;       // per quaternion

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
            local[index] = (float)atof(number);
            const char* after = number + span;
            if (*after == '}' && index != needed - 1)
            {
                *cursor = nullptr;
                return false;
            }
            // The last number of the text can have no separator after it.
            if (*after != '\0')
                after += 1;
            index += 1;
            *cursor = after;
        } while (index < needed);

        for (int component = 0; component < needed; ++component)
        {
            out[component] = local[component];
        }
        return true;
    }

    void NormalizeSegmentSamples(float* table, float total)
    {
        const float one = 1.0f;
        for (int index = 0; index < SAMPLES_PER_SEGMENT; ++index)
            table[index] = one / total * table[index];
    }

    // The entries of a loaded path of N points, N + 3 of each. Entry 0 is the start ghost and
    // FIRST_LIVE the first point. After the last point come the closing point (closed paths) and
    // the end ghost.
    struct SplineCore
    {
        std::vector<Vector> Points;
        std::vector<Quaternion> Quats;
        std::vector<float> Times;
        std::vector<std::vector<float>> SampleRows; // distances of the 17 samples of a segment
    };

    // Sets the entries around the real points. On a closed path they repeat the points at the
    // other end; on an open path they repeat the end point.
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

    // A spline path, position or orientation variant (m_Orientation).
    class CSplinePath final
        : public CAggregatedComponent<CSplinePath, ICRSpline, IMotionPath, IPersistString>
    {
    public:
        CSplinePath()
            : m_LiveCount(0), m_LastLive(0), m_TotalLength(0.0f), m_Orientation(false),
              m_OrientationReady(false), m_Closed(false), m_InnerAllocated(false)
        {
        }

        // The component name selects the variant.
        Genresult InitializeFromDescriptor(const AggregatedComponentDesc* desc)
        {
            m_Orientation = std::strcmp(desc->InterfaceName, NAME_ORIENTATION_SPLINE_PATH) == 0;
            return GR_OK;
        }

        IDAComponent* FindInterface(const char* iid)
        {
            if (std::strcmp(iid, IID_ICRSpline) == 0)
                return static_cast<ICRSpline*>(this);
            if (std::strcmp(iid, IID_IMotionPath) == 0)
                return static_cast<IMotionPath*>(this);
            if (std::strcmp(iid, IID_IPersistString) == 0)
                return static_cast<IPersistString*>(this);
            return nullptr;
        }

        // Rejects a missing inner spline or an index at or beyond m_LastLive, then forwards to
        // SetPointInternal.
        // Retail: 0x06f34950
        Genresult DACOM_API SetPoint(unsigned int index, const Vector* point) override
        {
            if (!m_InnerAllocated || index >= (unsigned int)m_LastLive)
                return GR_GENERIC;
            SetPointInternal((int)index, point);
            return GR_OK;
        }

        Genresult DACOM_API LoadPoints(const Vector* points, unsigned long count) override
        {
            return LoadPointsInternal(points, (int)count);
        }

        // Moves one point. The index must be valid.
        // Retail: 0x06f22880
        void SetPointInternal(int index, const Vector* point)
        {
            int storageIndex = index + 1;
            // The closing point of a closed path stands for the first point.
            if (m_Closed && storageIndex == m_LastLive)
                storageIndex = FIRST_LIVE;

            m_Core.Points[storageIndex] = *point;
            ApplyEndGhosts(m_Core.Points, m_LastLive, m_Closed);
            RebuildSampleTables();
        }

        // For a closed path this includes the closing point.
        // Retail: 0x06f34930
        unsigned long DACOM_API GetPointCount() override
        {
            if (!m_InnerAllocated)
                return 0;
            return (unsigned long)m_LastLive;
        }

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

        // SPLINE_POSITION_ONLY without orientations.
        // Retail: 0x06f351e0
        Genresult DACOM_API SetOrientation(unsigned int index, const Quaternion* orientation) override
        {
            if (!m_Orientation)
                return SPLINE_POSITION_ONLY;
            if (!m_InnerAllocated || index >= (unsigned int)m_LastLive)
                return GR_GENERIC;
            SetOrientationInternal(index, orientation);
            return GR_OK;
        }

        // Count must be the number of points, with the closing point.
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

        // Retail: 0x06f353d0
        Genresult DACOM_API GetOrientation(unsigned int index, Quaternion* outOrientation) override
        {
            if (!m_Orientation)
                return SPLINE_POSITION_ONLY;
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return GR_GENERIC;
            return GetKeyOrientation(index, outOrientation);
        }

        // Retail: 0x06f35270
        Genresult DACOM_API SetTransform(unsigned int index, const Transform* transform) override
        {
            if (!m_Orientation)
                return SPLINE_POSITION_ONLY;
            Quaternion orientation = MatrixToQuaternion(transform->rotation);
            if (SetPoint(index, &transform->translation) != GR_OK)
                return GR_GENERIC;
            return SetOrientation(index, &orientation);
        }

        // The new positions rebuild the path. The results of the steps are ignored.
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
                orientations[index] = MatrixToQuaternion(transforms[index].rotation);
            }

            LoadPoints(positions.data(), count);
            SetOrientations(count, orientations.data());
            return GR_OK;
        }

        // Returns GR_GENERIC even after a successful read.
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
            outTransform->rotation = QuaternionToMatrix(orientation);
            return GR_GENERIC;
        }

        // Without orientations the rotation follows the tangent.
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
                // An open path with one point has no orientation. The caller's rotation then stays
                // unchanged.
                Quaternion orientation;
                if (!EvalOrientation(&t, &orientation))
                    return GR_GENERIC;
                outTransform->rotation = QuaternionToMatrix(orientation);
                return GR_OK;
            }

            if (!EvalPosition(&t, &position))
                return GR_GENERIC;
            outTransform->translation = position;
            Vector tangent;
            if (!EvalTangent(&t, &tangent))
                return GR_GENERIC;
            outTransform->rotation = ThornMath::TangentFrame(tangent);
            return GR_OK;
        }

        // Retail: 0x06f343f0
        Genresult DACOM_API GetPositionAt(float t, Vector* outPosition) override
        {
            if (!m_InnerAllocated)
                return GR_GENERIC;
            EvalPosition(&t, outPosition);
            return GR_OK;
        }

        // An open path with one point fails.
        // Retail: 0x06f34420
        Genresult DACOM_API GetOrientationAt(float t, Quaternion* outOrientation) override
        {
            if (!m_InnerAllocated)
                return GR_GENERIC;
            if (m_Orientation)
                return EvalOrientation(&t, outOrientation) ? GR_OK : GR_GENERIC;

            Vector tangent;
            if (!EvalTangent(&t, &tangent))
                return GR_GENERIC;
            Matrix rotation;
            rotation = ThornMath::TangentFrame(tangent);
            *outOrientation = MatrixToQuaternion(rotation);
            return GR_OK;
        }

        // Retail: 0x06f34640
        Genresult DACOM_API GetTangentAt(float t, Vector* outTangent) override
        {
            if (!m_InnerAllocated)
                return GR_GENERIC;
            EvalTangent(&t, outTangent);
            return GR_OK;
        }

        // Retail: 0x06f34670
        Genresult DACOM_API GetPathLength(float* outLength) override
        {
            if (!m_InnerAllocated)
                return GR_GENERIC;
            *outLength = m_TotalLength;
            return GR_OK;
        }

        // Reads "OPEN, " or "CLOSED, " and the points, with orientations each followed by its
        // quaternion. When one quaternion is missing, the rest is read as positions and every
        // orientation becomes the identity.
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
                    // The cursor is null when the text has no further point.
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

        // Leaves the path open, also when the buffer is too small for the text.
        // Retail: 0x06f34bc0
        Genresult DACOM_API Save(char* buffer, unsigned long size) override
        {
            const unsigned long savedCount = GetPointCount();
            const unsigned long requiredSize = EstimateSize();
            if (savedCount == 0 || requiredSize > size)
                return GR_GENERIC;

            const bool closedToken = m_Closed;
            const int used =
                sprintf(buffer, PERSIST_FLAG_FMT, closedToken ? PERSIST_CLOSED : PERSIST_OPEN);

            unsigned long offset = (unsigned long)used;

            m_Closed = false;
            ApplyPersistGhosts();
            RebuildSampleTables();

            unsigned int written = 0;
            while (written < savedCount)
            {
                Vector point;
                GetKeyPoint(written, &point);
                // The text stops at the end of the buffer; the save then fails.
                const int vecWrote = std::snprintf(buffer + offset, size - offset, PERSIST_VEC3_FMT,
                                                   (double)point.x, (double)point.y,
                                                   (double)point.z);
                if (vecWrote < 0 || (unsigned long)vecWrote >= size - offset)
                    break;
                offset += (unsigned long)vecWrote;

                if (m_Orientation)
                {
                    Quaternion quat;
                    GetKeyOrientation(written, &quat);
                    const int quatWrote = std::snprintf(buffer + offset, size - offset, PERSIST_QUAT_FMT,
                                                        (double)quat.w, (double)quat.x, (double)quat.y,
                                                        (double)quat.z);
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

            return positionCount * PERSIST_ORIENT_VEC3_BYTES
                + positionCount * PERSIST_QUAT_BYTES + PERSIST_PREFIX_BYTES;
        }

    private:
        int PointCount() const { return (int)m_Core.Points.size(); }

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

        // Without points the path stays empty (docs/deviations.md, guards).
        // Retail: 0x06f350d0
        Genresult LoadPointsInternal(const Vector* points, int count)
        {
            FreePath();
            m_Closed = false;
            if (count != 0)
            {
                try
                {
                    AllocateCore((unsigned int)count + OPEN_EXTRA_SLOTS);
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

        // Retail: 0x06f22a20
        void SetOrientationInternal(unsigned int index, const Quaternion* orientation)
        {
            unsigned int storageIndex = index + 1;
            if (m_Closed && storageIndex == (unsigned int)m_LastLive)
                storageIndex = FIRST_LIVE;
            m_Core.Quats[storageIndex] = *orientation;
            ApplyEndGhosts(m_Core.Quats, m_LastLive, m_Closed);
        }

        static void SubtractGhostVector(Vector& outputVector, const Vector& a, const Vector& b)
        {
            outputVector.x = a.x - b.x;
            outputVector.y = a.y - b.y;
            outputVector.z = a.z - b.z;
        }

        // The first end ghosts of a new path; ApplyPersistGhosts sets the later ones.
        void ApplyCtorGhosts()
        {
            std::vector<Vector>& points = m_Core.Points;
            points[0] =
                ThornMath::CatmullRomPoint(points[1], points[1], points[2], points[2], START_GHOST_T);
            Vector difference;
            SubtractGhostVector(difference, points[0], points[1]);
            Vector startGhost;
            SubtractGhostVector(startGhost, points[1], difference);
            points[0] = startGhost;

            const int endGhost = m_LiveCount + 1;
            points[endGhost] = ThornMath::CatmullRomPoint(points[m_LiveCount - 1], points[m_LiveCount - 1],
                                                          points[m_LiveCount], points[m_LiveCount],
                                                          END_GHOST_T);
            const Vector* lastPoint = &points[m_LiveCount];
            Vector* ghostPoint = &points[endGhost];
            const float differenceZ = lastPoint->z - ghostPoint->z;
            const float x = lastPoint->x - ghostPoint->x + lastPoint->x;
            const float y = lastPoint->y - ghostPoint->y + lastPoint->y;
            const float z = differenceZ + lastPoint->z;
            *ghostPoint = {x, y, z};
        }

        // Retail: 0x06f22500
        void ApplyPersistGhosts()
        {
            if (m_LiveCount <= 0)
                return;
            m_LastLive = PointCount() - (m_Closed ? CLOSED_EXTRA_SLOTS : OPEN_EXTRA_SLOTS);
            ApplyEndGhosts(m_Core.Points, m_LastLive, m_Closed);
        }

        // Rebuilds the distances of the samples and the times of the points.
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
                Vector prev = ThornMath::CatmullRomPoint(p0, p1, p2, p3, 0.0f);
                row[0] = incomingTotal;
                for (int sample = 1; sample <= CR_SAMPLES; ++sample)
                {
                    const Vector cur =
                        ThornMath::CatmullRomPoint(p0, p1, p2, p3, (float)sample * CR_STEP);
                    row[sample] = ThornMath::AddArcStep(prev, cur, incomingTotal, segmentLength);
                    prev = cur;
                }
                m_TotalLength += segmentLength;
                m_Core.Times[segment + 1] = m_TotalLength;
            }
            for (unsigned int segment = FIRST_LIVE; segment < (unsigned int)m_LastLive; ++segment)
                NormalizeSegmentSamples(m_Core.SampleRows[segment].data(), m_TotalLength);
            m_Core.Times[FIRST_LIVE] = 0.0f;
            m_Core.Times[0] = 0.0f;
            m_Core.Times[(unsigned int)m_LastLive + 1] = 0.0f;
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
        void FindSample(int seg, const float* t, int& sampleIndex, float& fraction) const;

        // The two nearest samples are interpolated by distance. The tangent is not of unit length.
        bool EvalTwoSample(const float* t, Vector* out, bool tangent) const
        {
            if (m_LiveCount <= 0)
                return false;
            if (!tangent)
            {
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
                // An open path with one point has no segment.
                return false;
            }

            int seg = 0;
            if (!FindPathSegment(t, seg))
                return false;
            int sampleIndex = 0;
            float fraction = 0.0f;
            FindSample(seg, t, sampleIndex, fraction);

            Vector p0;
            Vector p1;
            Vector p2;
            Vector p3;
            NeighborPoints(seg, p0, p1, p2, p3);

            const float u0 = (float)sampleIndex * CR_STEP;
            const float u1 = (float)(sampleIndex + 1) * CR_STEP;
            Vector a;
            Vector b;
            if (tangent)
            {
                a = ThornMath::CatmullRomTangent(p0, p1, p2, p3, u0);
                b = ThornMath::CatmullRomTangent(p0, p1, p2, p3, u1);
            }
            else
            {
                a = ThornMath::CatmullRomPoint(p0, p1, p2, p3, u0);
                b = ThornMath::CatmullRomPoint(p0, p1, p2, p3, u1);
            }
            *out = ThornMath::LerpVector(a, b, fraction);
            return true;
        }

        bool EvalPosition(const float* t, Vector* out) const { return EvalTwoSample(t, out, false); }

        bool EvalTangent(const float* t, Vector* out) const { return EvalTwoSample(t, out, true); }

        // The distances of the position samples also apply to the orientations.
        bool EvalOrientation(const float* t, Quaternion* out) const
        {
            // False for a path without points.
            if (!m_OrientationReady)
                return false;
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
            FindSample(seg, t, sampleIndex, fraction);

            Quaternion q0;
            Quaternion q1;
            Quaternion q2;
            Quaternion q3;
            NeighborQuats(seg, q0, q1, q2, q3);

            const float u0 = (float)sampleIndex * CR_STEP;
            const float u1 = (float)(sampleIndex + 1) * CR_STEP;
            Quaternion sampleA;
            Quaternion sampleB;
            EvalCrOrientation(q0, q1, q2, q3, u0, sampleA);
            EvalCrOrientation(q0, q1, q2, q3, u1, sampleB);
            *out = BlendQuaternions(sampleA, sampleB, fraction);
            return true;
        }

        // The point count, the first live index and the sample row count are not stored: they
        // are the size of m_Core's vectors, FIRST_LIVE and m_LastLive.
        SplineCore m_Core;
        int m_LiveCount;         // number of points loaded
        int m_LastLive;          // number of points with the closing point
        float m_TotalLength;     // length of the path
        bool m_Orientation;
        bool m_OrientationReady; // the orientations are set
        bool m_Closed;
        bool m_InnerAllocated;   // the path has been created
    };

    // Finds the segment that contains t; false when there is none.
    inline bool CSplinePath::FindPathSegment(const float* t, int& seg) const
    {
        unsigned int tableIndex = FIRST_LIVE;
        unsigned int segment = 0;
        const unsigned int last = (unsigned int)m_LastLive;
        while (tableIndex < last)
        {
            if (m_Core.Times[tableIndex] > *t)
                break;
            ++segment;
            ++tableIndex;
        }
        seg = (int)segment;
        return segment >= FIRST_LIVE && segment < last;
    }

    // The sample before t and the fraction to the next one.
    // Retail: 0x06f22f80
    inline void CSplinePath::FindSample(int seg, const float* t,
        int& sampleIndex, float& fraction) const
    {
        const std::vector<float>& row = m_Core.SampleRows[seg];
        const float* table = row.data();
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

        // A t at a sample belongs to the interval before it.
        if (!(*t > table[index]))
            --index;
        const float* interval = table + index;
        fraction = (float)(((double)*t - interval[0]) / ((double)interval[1] - interval[0]));
        sampleIndex = index;
    }
} // namespace

void RegisterSplinePaths()
{
    using FactoryType = CComponentFactoryOf<CSplinePath, ICRSpline>;
    RegisterComponentFactory<FactoryType>(NAME_SPLINE_PATH, DACOM_REGISTER_PRIORITY_LOWER);
    RegisterComponentFactory<FactoryType>(NAME_ORIENTATION_SPLINE_PATH, DACOM_REGISTER_PRIORITY_LOWER);
}
