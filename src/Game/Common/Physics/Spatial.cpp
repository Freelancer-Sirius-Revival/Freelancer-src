// Spatial partitions: NewSpatial, FreeSpatial, CBspPartition and CLinearPartition.
//
// Declared in Spatial.h.
//
// Retail: Common.dll.

#include "Common/Spatial.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"
#include "DACOM/CallDacomStricmp.h"

#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "Math/X87Trig.h"
#include "Math/VectorX87.h"

// Constants local to this file.
namespace
{
    // Squared. Two entries closer than this give no plane.
    constexpr double MIN_EDGE_LENGTH_SQ = 0.001;
    // The plane lies this far outside the radius of the entry.
    constexpr float SPLIT_PLANE_MARGIN = 0.1f;
    // An entry closer to the centroid has no direction.
    constexpr double MIN_CENTROID_OFFSET = 0.01;
    // A shorter mean direction is not used.
    constexpr double MIN_MEAN_DIRECTION_LENGTH = 0.25;
    // A node splits if the squared length of its normal is this close to 1.
    constexpr double UNIT_NORMAL_TOLERANCE = 0.05;
    // Squared. An entry closer to the centroid gives no plane.
    constexpr double MIN_SPLIT_OFFSET_SQ = 0.05;
    // A ray that approaches the plane slower than this does not cross it.
    constexpr double MIN_RAY_APPROACH = 0.001;
} // namespace

// Types and helpers local to this file.
namespace
{

    // Retail: 0x062c47a0
    double DotZyx(const Vector& a, const Vector& b)
    {
        return ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
    }

    // Retail: 0x06330960
    Vector DivideByScalar(const Vector& in, float s)
    {
        const double invD = 1.0 / (double)s;
        const float invF = (float)invD;
        Vector out;
        out.x = (float)(invF * in.x);
        out.y = (float)(invF * in.y);
        out.z = (float)(invD * in.z);
        return out;
    }

    enum BspSide : int
    {
        BSP_TOUCHING = 0,
        BSP_BEYOND = 1,
        BSP_BEHIND = 2,
        BSP_SIDE_COUNT = 3
    };

    const int BSP_LEAF_CAPACITY = 8;
    const int BSP_INVALID_SCORE = 9999;
    const int BSP_OPPOSITE_SIDE_MASK = BSP_BEYOND ^ BSP_BEHIND;

    // At least two of the groups must have entries.
    // Retail: 0x0632f980
    bool CountsValid(const unsigned counts[BSP_SIDE_COUNT])
    {
        const unsigned sum = counts[BSP_TOUCHING] + counts[BSP_BEYOND] + counts[BSP_BEHIND];
        return counts[BSP_TOUCHING] < sum && counts[BSP_BEYOND] < sum && counts[BSP_BEHIND] < sum;
    }

    // Lower is better. An entry that touches the plane counts twice.
    // Retail: 0x0632fff0
    unsigned ScoreCounts(const unsigned counts[BSP_SIDE_COUNT])
    {
        if (!CountsValid(counts))
        {
            return BSP_INVALID_SCORE;
        }
        const int diff = (int)(counts[BSP_BEHIND] - counts[BSP_BEYOND]);
        return (unsigned)((diff < 0 ? -diff : diff) + (int)counts[BSP_TOUCHING] * 2);
    }

    struct SpatialPlane
    {
        Vector Normal;
        float Distance;

        // Retail: 0x0632f920
        double SignedDistance(const Vector& p) const
        {
            return (((double)(p.z) * Normal.z + (double)(p.y) * Normal.y) +
                    (double)(p.x) * Normal.x) - Distance;
        }

        // Retail: 0x0632f3f0
        BspSide Classify(const Vector& p, float radius) const
        {
            const double s = SignedDistance(p);
            if (s > radius)
            {
                return BSP_BEYOND;
            }
            if (s < -(double)radius)
            {
                return BSP_BEHIND;
            }
            return BSP_TOUCHING;
        }

        void Build(const Vector& point, const Vector& direction);
        bool BuildFromEdge(const SpatialEntry& a, const SpatialEntry& b);
        void ComputeInitialSplit(const SpatialEntry* entries, int count);
        void ComputeCentroidSplit(const SpatialEntry* entries, int count);
    };

    BspSide ClassifyYXZ(const SpatialPlane& plane, const SpatialEntry& entry)
    {
        const double s = (((double)entry.Position.y * plane.Normal.y +
                           (double)entry.Position.x * plane.Normal.x) +
                          (double)plane.Normal.z * entry.Position.z) - plane.Distance;
        if (s > entry.Radius)
        {
            return BSP_BEYOND;
        }
        if (s < -(double)entry.Radius)
        {
            return BSP_BEHIND;
        }
        return BSP_TOUCHING;
    }

    // Retail: 0x0632f8b0
    void SpatialPlane::Build(const Vector& point, const Vector& direction)
    {
        Normal = direction;
        const double inv = 1.0 / LengthX87(Normal);
        const double x = inv * Normal.x;
        Normal.x = (float)x;
        const double y = inv * Normal.y;
        Normal.y = (float)y;
        const double z = inv * Normal.z;
        Normal.z = (float)z;
        Distance = (float)((z * point.z + y * point.y) + x * point.x);
    }

    // The normal is the direction from a to b. The plane lies outside the radius of a, on the side
    // of the old normal. False if a and b are too close.
    // Retail: 0x0632fee0
    bool SpatialPlane::BuildFromEdge(const SpatialEntry& a, const SpatialEntry& b)
    {
        const float dx = b.Position.x - a.Position.x;
        const float dy = b.Position.y - a.Position.y;
        const float dz = b.Position.z - a.Position.z;
        const double distSq = ((double)dx * dx + (double)dz * dz) + (double)dy * dy;
        if (distSq <= MIN_EDGE_LENGTH_SQ)
        {
            return false;
        }

        const double push = (double)(a.Radius) + (double)SPLIT_PLANE_MARGIN;
        const double px = push * Normal.x + a.Position.x;
        const float pushY = (float)(push * Normal.y);
        const float pushZ = (float)(push * Normal.z);
        const double py = (double)pushY + a.Position.y;
        const double pz = (double)pushZ + a.Position.z;

        Normal.x = dx;
        Normal.y = dy;
        Normal.z = dz;
        const float len = (float)(std::sqrt(((double)dz * dz + (double)dy * dy) +
                                                       (double)dx * dx));
        const double inv = 1.0 / (double)len;
        const float nx = (float)(inv * Normal.x);
        Normal.x = nx;
        const float ny = (float)(inv * Normal.y);
        Normal.y = ny;
        const double nzD = inv * Normal.z;
        Normal.z = (float)nzD;
        Distance = (float)((nzD * pz + (double)ny * py) + (double)nx * px);
        return true;
    }

    struct SpatialSplit
    {
        unsigned Counts[BSP_SIDE_COUNT];
        SpatialPlane Plane;

        // Retail: 0x06330020
        void ClassifyEntries(const SpatialPlane& splitPlane, const SpatialEntry* entries, int count)
        {
            Plane = splitPlane;
            Counts[BSP_BEHIND] = 0;
            Counts[BSP_BEYOND] = 0;
            Counts[BSP_TOUCHING] = 0;
            for (int index = 0; index < count; ++index)
            {
                ++Counts[ClassifyYXZ(Plane, entries[index])];
            }
        }

        // Retail: 0x06330d90
        void ClassifyVector(const SpatialPlane& splitPlane, const std::vector<SpatialEntry>& entries)
        {
            Plane = splitPlane;
            Counts[BSP_BEHIND] = 0;
            Counts[BSP_BEYOND] = 0;
            Counts[BSP_TOUCHING] = 0;
            for (const SpatialEntry& entry : entries)
            {
                ++Counts[Plane.Classify(entry.Position, entry.Radius)];
            }
        }
    };

    // Starts with a plane through the centroid, then tries a plane for each pair.
    // Retail: 0x0632f480
    void SpatialPlane::ComputeInitialSplit(const SpatialEntry* entries, int count)
    {
        Vector centroid = {0.0f, 0.0f, 0.0f};
        for (int index = 0; index < count; ++index)
        {
            centroid += entries[index].Position;
        }
        centroid *= (float)(1.0 / (double)count);

        Vector direction;
        if (count == 2)
        {
            Vector delta = entries[0].Position - centroid;
            NormalizeX87(delta);
            direction = delta;
        }
        else
        {
            Vector sum = {0.0f, 0.0f, 0.0f};
            for (int index = 0; index < count; ++index)
            {
                const Vector delta = entries[index].Position - centroid;
                const double len = LengthX87(delta);
                if (len > MIN_CENTROID_OFFSET)
                {
                    sum += delta * (float)(1.0 / len);
                }
            }
            const double sumLen = LengthX87(sum);
            if (sumLen > MIN_MEAN_DIRECTION_LENGTH)
            {
                sum *= (float)(1.0 / sumLen);
                direction = sum;
            }
            else
            {
                Vector delta = entries[0].Position - centroid;
                NormalizeX87(delta);
                direction = delta;
            }
        }
        Build(centroid, direction);

        SpatialSplit best;
        best.Plane = *this;
        best.Counts[BSP_BEHIND] = 0;
        best.Counts[BSP_BEYOND] = 0;
        best.Counts[BSP_TOUCHING] = 0;
        for (int index = 0; index < count; ++index)
        {
            ++best.Counts[best.Plane.Classify(entries[index].Position, entries[index].Radius)];
        }
        unsigned bestScore = ScoreCounts(best.Counts);
        if (bestScore == 0)
        {
            return;
        }

        for (int first = 1; first - 1 < count; ++first)
        {
            const SpatialEntry& a = entries[first - 1];
            for (int second = first; second < count; ++second)
            {
                const Vector delta = entries[second].Position - a.Position;
                const double distSq = ((double)delta.y * delta.y + (double)delta.z * delta.z) +
                                      (double)delta.x * delta.x;
                if (distSq <= MIN_EDGE_LENGTH_SQ)
                {
                    continue;
                }
                const float push = (float)((double)a.Radius + (double)SPLIT_PLANE_MARGIN);
                const Vector point = a.Position + (Normal * push);
                Build(point, delta);

                SpatialSplit candidate;
                candidate.Plane = *this;
                candidate.Counts[BSP_BEHIND] = 0;
                candidate.Counts[BSP_BEYOND] = 0;
                candidate.Counts[BSP_TOUCHING] = 0;
                for (int index = 0; index < count; ++index)
                {
                    ++candidate.Counts[candidate.Plane.Classify(entries[index].Position, entries[index].Radius)];
                }
                const unsigned score = ScoreCounts(candidate.Counts);
                if (score >= bestScore)
                    continue;

                best = candidate;
                bestScore = score;
                if (score == 0)
                {
                    break; // only the inner loop
                }
            }
        }
        *this = best.Plane;
    }

    // The normal is the mean direction from the centroid to the entries.
    // Retail: 0x063300e0
    void SpatialPlane::ComputeCentroidSplit(const SpatialEntry* entries, int count)
    {
        double sumX = 0.0;
        double sumY = 0.0;
        double sumZ = 0.0;
        for (int index = 0; index < count; ++index)
        {
            sumX += entries[index].Position.x;
            sumY += entries[index].Position.y;
            sumZ += entries[index].Position.z;
        }
        const float sumZF = (float)sumZ;
        const float inv = (float)(1.0 / (double)count);
        Vector centroid;
        centroid.x = (float)(sumX * inv);
        centroid.y = (float)(sumY * inv);
        centroid.z = (float)((double)sumZF * inv);

        Vector sum;
        double len = 0.0;
        bool useSum = false;
        if (count != 2)
        {
            sum = {0.0f, 0.0f, 0.0f};
            for (int index = 0; index < count; ++index)
            {
                const float dz = entries[index].Position.z - centroid.z;
                const float dy = entries[index].Position.y - centroid.y;
                const float dx = entries[index].Position.x - centroid.x;
                const double dLen = std::sqrt(((double)dz * dz + (double)dy * dy) +
                                              (double)dx * dx);
                if (dLen <= MIN_CENTROID_OFFSET)
                    continue;

                const double dInv = 1.0 / dLen;
                const float tx = (float)(dx * dInv);
                const float ty = (float)(dy * dInv);
                const float tz = (float)(dz * dInv);
                sum.x = tx + sum.x;
                sum.y = ty + sum.y;
                sum.z = tz + sum.z;
            }
            len = std::sqrt(((double)sum.z * sum.z + (double)sum.y * sum.y) +
                            (double)sum.x * sum.x);
            useSum = len > MIN_MEAN_DIRECTION_LENGTH;
        }
        if (!useSum)
        {
            // The direction to the first entry.
            sum = entries[0].Position - centroid;
            len = std::sqrt(((double)sum.z * sum.z + (double)sum.y * sum.y) +
                            (double)sum.x * sum.x);
        }
        const double inv2 = 1.0 / len;
        Normal.x = (float)(sum.x * inv2);
        Normal.y = (float)(sum.y * inv2);
        Normal.z = (float)(sum.z * inv2);
        NormalizeX87(Normal);
        Distance = (float)(DotZyx(centroid, Normal));
    }

    // A new node has a zero normal, so it is a leaf.
    struct SpatialNode
    {
        SpatialPlane Plane;
        std::unique_ptr<SpatialNode> Children[BSP_SIDE_COUNT];
        SpatialEntry Slots[BSP_LEAF_CAPACITY];

        bool HasFreeSlot() const { return Slots[BSP_LEAF_CAPACITY - 1].Object == nullptr; }

        bool IsSplit() const
        {
            return std::fabs(1.0 - LengthSquaredX87(Plane.Normal)) < UNIT_NORMAL_TOLERANCE;
        }

        unsigned CountUsed() const
        {
            unsigned used = 0;
            while (used < BSP_LEAF_CAPACITY && Slots[used].Object != nullptr)
            {
                ++used;
            }
            return used;
        }

        // False if the node is full.
        // Retail: 0x0632f440
        bool AddEntry(const SpatialEntry& entry)
        {
            const unsigned used = CountUsed();
            if (used >= BSP_LEAF_CAPACITY)
            {
                return false;
            }
            Slots[used] = entry;
            return true;
        }

        SpatialNode* AddChild(int side)
        {
            Children[side] = std::make_unique<SpatialNode>();
            return Children[side].get();
        }

        // Also searches the children.
        // Retail: 0x0632f140
        SpatialNode* FindObject(void* object)
        {
            const unsigned used = CountUsed();
            for (unsigned index = 0; index < used; ++index)
            {
                if (Slots[index].Object == object)
                {
                    return this;
                }
            }
            for (const std::unique_ptr<SpatialNode>& child : Children)
            {
                if (child != nullptr)
                {
                    SpatialNode* const found = child->FindObject(object);
                    if (found != nullptr)
                    {
                        return found;
                    }
                }
            }
            return nullptr;
        }
    };

} // namespace

// All entries in one array, which each query reads completely.
struct CLinearPartition : public ISpatialPartition  // retail: LinearPartition
{
private:
    std::vector<SpatialEntry> m_Entries;

public:
    // Retail: 0x0632ee30
    virtual ~CLinearPartition() override {}

    // Retail: 0x0632ea80
    virtual void Clear() override
    {
        m_Entries.clear();
    }

    // Does nothing, the entry stays.
    // Retail: 0x0632eae0
    virtual void Remove(void*) override
    {
    }

    // Retail: 0x0632eaf0
    virtual void Add(const SpatialEntry* entry) override
    {
        m_Entries.push_back(*entry);
    }

    // Retail: 0x0632ed10
    virtual void AddArray(const SpatialEntry* array, unsigned count) override
    {
        for (unsigned index = 0; index < count; ++index)
        {
            Add(&array[index]);
        }
    }

    // Always 0.
    virtual int QueryFrustum(const Geometry::Frustum*, SpatialQueryResult*) override { return 0; }

    // Retail: 0x0632ed50
    virtual int QuerySphere(const Geometry::Sphere* sphere, SpatialQueryResult* result) override
    {
        for (const SpatialEntry& entry : m_Entries)
        {
            const double dx = (double)entry.Position.x - sphere->center.x;
            const double dy = (double)entry.Position.y - sphere->center.y;
            const double dz = (double)entry.Position.z - sphere->center.z;
            const double reach = (double)entry.Radius + sphere->radius;
            const double distSq = (dx * dx + dz * dz) + dy * dy;
            if (reach * reach > distSq && entry.Object != nullptr && result->Count < result->Capacity)
            {
                result->Items[result->Count] = entry.Object;
                ++result->Count;
            }
        }
        return (int)result->Count;
    }

    // Always 0.
    virtual int QueryRay(const SpatialRay*, SpatialQueryResult*) override { return 0; }
};

// A tree of planes. A leaf has up to 8 entries.
struct CBspPartition : public ISpatialPartition  // retail: BspPartition
{
private:
    std::unique_ptr<SpatialNode> m_Root;

public:
    // Retail: 0x0632eed0
    virtual void Clear() override
    {
        m_Root.reset();
    }

    virtual void Remove(void* object) override;
    virtual void Add(const SpatialEntry* entry) override;
    virtual void AddArray(const SpatialEntry* entries, unsigned count) override;
    virtual int QueryFrustum(const Geometry::Frustum* frustum, SpatialQueryResult* result) override;
    virtual int QuerySphere(const Geometry::Sphere* sphere, SpatialQueryResult* result) override;
    virtual int QueryRay(const SpatialRay* ray, SpatialQueryResult* result) override;

private:
    void InsertWalk(SpatialNode* node, const SpatialEntry* entry);
    void InsertSplit(SpatialNode* node, const SpatialEntry* entry);
    SpatialPlane SplitEntries(const std::vector<SpatialEntry>& entries, std::vector<SpatialEntry>& touching,
                               std::vector<SpatialEntry>& beyond, std::vector<SpatialEntry>& behind);
    void Build(SpatialNode* node, const std::vector<SpatialEntry>& entries);
    void QueryRayNode(const SpatialNode* node, const SpatialRay* ray, SpatialQueryResult* result);
    void QuerySphereNode(const SpatialNode* node, const Geometry::Sphere* sphere, SpatialQueryResult* result);
};

// Retail: 0x063311c0
void SpatialQueryResult::Append(void* object)
{
    if (object != nullptr && Count < Capacity)
    {
        Items[Count] = object;
        ++Count;
    }
}

// Helpers local to this file.
namespace
{
    // outSide is set in any case. An origin on the plane counts as behind it.
    // Retail: 0x063310c0
    bool IntersectRayPlane(const SpatialRay* ray, const SpatialPlane* plane, Vector* outHit, int* outSide)
    {
        const double s = (((double)ray->Origin.z * plane->Normal.z +
                           (double)ray->Origin.y * plane->Normal.y) +
                          (double)ray->Origin.x * plane->Normal.x) - plane->Distance;
        const double dn = ((double)ray->Direction.z * plane->Normal.z +
                           (double)ray->Direction.y * plane->Normal.y) +
                          (double)plane->Normal.x * ray->Direction.x;
        double num;
        double den;
        if (s > 0.0)
        {
            *outSide = BSP_BEYOND;
            num = s;
            den = -dn;
        }
        else
        {
            *outSide = BSP_BEHIND;
            num = -s;
            den = dn;
        }
        if (den < MIN_RAY_APPROACH)
        {
            return false;
        }
        const float t = (float)(num / den);
        if (t < 0.0f)
        {
            return false;
        }
        if (t > ray->Length)
        {
            return false;
        }
        outHit->x = (float)((double)t * ray->Direction.x + ray->Origin.x);
        outHit->y = (float)((double)t * ray->Direction.y + ray->Origin.y);
        outHit->z = (float)((double)t * ray->Direction.z + ray->Origin.z);
        return true;
    }

    // True if the origin is inside the sphere of the entry, or if the sphere is ahead and the ray
    // passes through it. The length of the ray does not count.
    bool RayHitsEntry(const SpatialRay* ray, const SpatialEntry& entry, Vector delta, double distExact)
    {
        const float dist = (float)distExact;
        if (distExact < entry.Radius)
        {
            return true;
        }
        delta /= dist;
        const double proj = DotZyx(ray->Direction, delta);
        if (proj < 0.0)
        {
            return false;
        }
        const double along = proj * dist;
        const double perpSq = (double)dist * dist - along * along;
        const double radiusSq = (double)entry.Radius * entry.Radius;
        return radiusSq > perpSq;
    }
} // namespace

// The planes stay as they are.
// Retail: 0x0632f060
void CBspPartition::Remove(void* object)
{
    if (m_Root == nullptr)
    {
        return;
    }
    SpatialNode* node = nullptr;
    const unsigned rootUsed = m_Root->CountUsed();
    for (unsigned index = 0; index < rootUsed; ++index)
    {
        if (m_Root->Slots[index].Object == object)
        {
            node = m_Root.get();
            break;
        }
    }
    if (node == nullptr)
    {
        for (int child = 0; child < BSP_SIDE_COUNT && node == nullptr; ++child)
        {
            if (m_Root->Children[child] != nullptr)
            {
                node = m_Root->Children[child]->FindObject(object);
            }
        }
        if (node == nullptr)
        {
            return;
        }
    }

    // The last entry moves into the gap.
    const unsigned used = node->CountUsed();
    for (unsigned index = 0; index < used; ++index)
    {
        if (node->Slots[index].Object == object)
        {
            node->Slots[index] = node->Slots[used - 1];
            node->Slots[used - 1].Object = nullptr;
            break;
        }
    }
}

// An empty tree starts with a split at x = 0.
// Retail: 0x0632f1b0
void CBspPartition::Add(const SpatialEntry* entry)
{
    SpatialNode* node = m_Root.get();
    if (node != nullptr)
    {
        if (node->IsSplit())
        {
            InsertWalk(node, entry);
        }
        else if (node->HasFreeSlot())
        {
            node->AddEntry(*entry);
        }
        else
        {
            node->Plane.ComputeInitialSplit(node->Slots, BSP_LEAF_CAPACITY);
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                SpatialEntry& slot = node->Slots[index];
                const int side = node->Plane.Classify(slot.Position, slot.Radius);
                SpatialNode* child = node->Children[side].get();
                if (child != nullptr)
                {
                    InsertSplit(child, &slot);
                }
                else
                {
                    node->AddChild(side)->AddEntry(slot);
                }
                slot.Object = nullptr;
            }
            InsertWalk(node, entry);
        }
        return;
    }

    m_Root = std::make_unique<SpatialNode>();
    node = m_Root.get();
    node->Plane.Normal.x = 1.0f;
    node->Plane.Normal.y = 0.0f;
    node->Plane.Normal.z = 0.0f;
    {
        const double inv = 1.0 / LengthX87(node->Plane.Normal);
        const double x = inv * node->Plane.Normal.x;
        node->Plane.Normal.x = (float)x;
        const double y = inv * node->Plane.Normal.y;
        node->Plane.Normal.y = (float)y;
        const double z = inv * node->Plane.Normal.z;
        node->Plane.Normal.z = (float)z;
        node->Plane.Distance = (float)(((z + y) + x) * (double)(0.0f));
    }
    if (node->IsSplit())
    {
        InsertWalk(node, entry);
    }
    else if (node->HasFreeSlot())
    {
        node->AddEntry(*entry);
    }
    else
    {
        node->Plane.ComputeInitialSplit(node->Slots, BSP_LEAF_CAPACITY);
        for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
        {
            InsertWalk(node, &node->Slots[index]);
            node->Slots[index].Object = nullptr;
        }
        InsertWalk(node, entry);
    }
}

// Splits each full leaf on the way.
// Retail: 0x0632fa30
void CBspPartition::InsertWalk(SpatialNode* node, const SpatialEntry* entry)
{
    for (;;)
    {
        const int side = node->Plane.Classify(entry->Position, entry->Radius);
        SpatialNode* child = node->Children[side].get();
        if (child == nullptr)
        {
            node->AddChild(side)->AddEntry(*entry);
            return;
        }
        if (!child->IsSplit())
        {
            if (child->HasFreeSlot())
            {
                child->AddEntry(*entry);
                return;
            }
            child->Plane.ComputeInitialSplit(child->Slots, BSP_LEAF_CAPACITY);
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                InsertWalk(child, &child->Slots[index]);
                child->Slots[index].Object = nullptr;
            }
        }
        node = child;
    }
}

// Helpers local to this file.
namespace
{
    // The plane through the centroid first, then a plane for each pair.
    void ChooseLeafSplitPlane(SpatialNode* node)
    {
        node->Plane.ComputeCentroidSplit(node->Slots, BSP_LEAF_CAPACITY);
        SpatialSplit best;
        best.ClassifyEntries(node->Plane, node->Slots, BSP_LEAF_CAPACITY);
        unsigned bestScore = ScoreCounts(best.Counts);
        if (bestScore == 0)
            return;

        for (int first = 1; first - 1 < BSP_LEAF_CAPACITY; ++first)
        {
            for (int second = first; second < BSP_LEAF_CAPACITY; ++second)
            {
                if (!node->Plane.BuildFromEdge(node->Slots[first - 1], node->Slots[second]))
                    continue;
                SpatialSplit candidate;
                candidate.ClassifyEntries(node->Plane, node->Slots, BSP_LEAF_CAPACITY);
                const unsigned score = ScoreCounts(candidate.Counts);
                if (score >= bestScore)
                    continue;

                best = candidate;
                bestScore = score;
                if (score == 0)
                    break; // only the inner loop
            }
        }
        node->Plane = best.Plane;
    }
} // namespace

// Like InsertWalk, but a full leaf uses ChooseLeafSplitPlane.
// Retail: 0x0632fbe0
void CBspPartition::InsertSplit(SpatialNode* node, const SpatialEntry* entry)
{
    for (;;)
    {
        if (!node->IsSplit())
        {
            if (node->HasFreeSlot())
            {
                node->AddEntry(*entry);
                return;
            }

            ChooseLeafSplitPlane(node);

            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                SpatialEntry& slot = node->Slots[index];
                const int side = node->Plane.Classify(slot.Position, slot.Radius);
                SpatialNode* child = node->Children[side].get();
                if (child != nullptr)
                {
                    InsertSplit(child, &slot);
                }
                else
                {
                    node->AddChild(side)->AddEntry(slot);
                }
                slot.Object = nullptr;
            }
        }

        const int side = node->Plane.Classify(entry->Position, entry->Radius);
        SpatialNode* child = node->Children[side].get();
        if (child != nullptr)
        {
            node = child;
            continue;
        }
        node->AddChild(side)->AddEntry(*entry);
        return;
    }
}

// Retail: 0x06330630
SpatialPlane CBspPartition::SplitEntries(const std::vector<SpatialEntry>& entries, std::vector<SpatialEntry>& touching,
                                         std::vector<SpatialEntry>& beyond, std::vector<SpatialEntry>& behind)
{
    const int count = (int)entries.size();
    Vector sum = {0.0f, 0.0f, 0.0f};
    for (int index = 0; index < count; ++index)
    {
        sum += entries[index].Position;
    }
    const Vector centroid = DivideByScalar(sum, (float)count);

    // Stays zero if all entries are at the centroid.
    int bestScore = BSP_INVALID_SCORE;
    SpatialPlane best;
    memset(&best, 0, sizeof(best));
    for (int index = 0; index < count; ++index)
    {
        const Vector delta = entries[index].Position - centroid;
        const double distSq = ((double)delta.y * delta.y + (double)delta.z * delta.z) +
                              (double)delta.x * delta.x;
        if (distSq < MIN_SPLIT_OFFSET_SQ)
        {
            continue;
        }
        SpatialPlane candidate;
        candidate.Normal = delta;
        const double inv = 1.0 / LengthX87(candidate.Normal);
        candidate.Normal.x = (float)(candidate.Normal.x * inv);
        candidate.Normal.y = (float)(candidate.Normal.y * inv);
        candidate.Normal.z = (float)(candidate.Normal.z * inv);
        candidate.Distance = (float)(DotZyx(candidate.Normal, centroid));

        unsigned counts[BSP_SIDE_COUNT] = { 0, 0, 0 };
        for (const SpatialEntry& entry : entries)
        {
            ++counts[candidate.Classify(entry.Position, entry.Radius)];
        }
        const int score = (int)ScoreCounts(counts);
        if (score < bestScore)
        {
            bestScore = score;
            best = candidate;
            if (score == 0)
            {
                break;
            }
        }
    }

    for (int index = 0; index < count; ++index)
    {
        const SpatialEntry& entry = entries[index];
        const int side = best.Classify(entry.Position, entry.Radius);
        if (side == BSP_BEYOND)
        {
            beyond.push_back(entry);
        }
        else if (side == BSP_BEHIND)
        {
            behind.push_back(entry);
        }
        else
        {
            touching.push_back(entry);
        }
    }
    return best;
}

// Only for an empty tree. Otherwise the entries are dropped.
// Retail: 0x06330340
void CBspPartition::AddArray(const SpatialEntry* entries, unsigned count)
{
    std::vector<SpatialEntry> all;
    if (count != 0)
    {
        all.reserve((int)count >= 0 ? count : 0);
        for (unsigned index = 0; index < count; ++index)
        {
            all.push_back(entries[index]);
        }
    }

    if (m_Root != nullptr)
    {
        return;
    }
    m_Root = std::make_unique<SpatialNode>();
    if (all.size() <= BSP_LEAF_CAPACITY)
    {
        for (const SpatialEntry& entry : all)
        {
            m_Root->AddEntry(entry);
        }
        return;
    }

    std::vector<SpatialEntry> touching;
    std::vector<SpatialEntry> beyond;
    std::vector<SpatialEntry> behind;
    m_Root->Plane = SplitEntries(all, touching, beyond, behind);
    for (const SpatialEntry& entry : touching)
    {
        InsertWalk(m_Root.get(), &entry);
    }
    if (!beyond.empty())
    {
        Build(m_Root->AddChild(BSP_BEYOND), beyond);
    }
    if (!behind.empty())
    {
        Build(m_Root->AddChild(BSP_BEHIND), behind);
    }
}

// Retail: 0x06330990
void CBspPartition::Build(SpatialNode* node, const std::vector<SpatialEntry>& entries)
{
    if (entries.size() <= BSP_LEAF_CAPACITY)
    {
        for (const SpatialEntry& entry : entries)
        {
            node->AddEntry(entry);
        }
        return;
    }

    std::vector<SpatialEntry> touching;
    std::vector<SpatialEntry> beyond;
    std::vector<SpatialEntry> behind;

    const int count = (int)entries.size();
    Vector sum = {0.0f, 0.0f, 0.0f};
    for (int index = 0; index < count; ++index)
    {
        sum += entries[index].Position;
    }
    const Vector centroid = DivideByScalar(sum, (float)count);

    // Stays zero if all entries are at the centroid.
    int bestScore = BSP_INVALID_SCORE;
    SpatialPlane best;
    memset(&best, 0, sizeof(best));
    for (int index = 0; index < count; ++index)
    {
        const Vector delta = entries[index].Position - centroid;
        if (LengthSquaredX87(delta) < MIN_SPLIT_OFFSET_SQ)
        {
            continue;
        }
        SpatialPlane candidate;
        candidate.Build(centroid, delta);
        SpatialSplit split;
        split.ClassifyVector(candidate, entries);
        const int score = (int)ScoreCounts(split.Counts);
        if (score >= bestScore)
            continue;

        best = candidate;
        bestScore = score;
        if (score == 0)
        {
            break;
        }
    }

    for (int index = 0; index < count; ++index)
    {
        const SpatialEntry& entry = entries[index];
        const int side = best.Classify(entry.Position, entry.Radius);
        if (side == BSP_BEYOND)
        {
            beyond.push_back(entry);
        }
        else if (side == BSP_BEHIND)
        {
            behind.push_back(entry);
        }
        else
        {
            touching.push_back(entry);
        }
    }
    node->Plane = best;

    for (const SpatialEntry& entry : touching)
    {
        const int side = node->Plane.Classify(entry.Position, entry.Radius);
        SpatialNode* child = node->Children[side].get();
        if (child != nullptr)
        {
            InsertSplit(child, &entry);
        }
        else
        {
            node->AddChild(side)->AddEntry(entry);
        }
    }
    if (!beyond.empty())
    {
        Build(node->AddChild(BSP_BEYOND), beyond);
    }
    if (!behind.empty())
    {
        Build(node->AddChild(BSP_BEHIND), behind);
    }
}

// Uses the sphere around the frustum, so the result has objects outside of it, too.
// Retail: 0x063314c0
int CBspPartition::QueryFrustum(const Geometry::Frustum* frustum, SpatialQueryResult* result)
{
    const float angle = frustum->angleY >= frustum->angleX ? frustum->angleY : frustum->angleX;
    const double half = X87Tan((double)angle * 0.5) * frustum->distance;
    float radius;
    double offset;
    if ((double)frustum->distance < half)
    {
        radius = (float)half;
        offset = frustum->distance;
    }
    else
    {
        const double r = (half * half + (double)frustum->distance * frustum->distance) /
                         ((double)frustum->distance + frustum->distance);
        radius = (float)r;
        offset = r;
    }
    const Matrix& m = frustum->xform.rotation;
    const float offsetX = (float)(m.e[0][2] * offset);
    const double offsetY = offset * m.e[1][2];
    const float offsetZ = (float)(m.e[2][2] * offset);
    Geometry::Sphere bounds;
    bounds.center.x = frustum->xform.translation.x - offsetX;
    bounds.center.y = (float)(frustum->xform.translation.y - offsetY);
    bounds.center.z = frustum->xform.translation.z - offsetZ;
    bounds.radius = radius;
    return QuerySphere(&bounds, result);
}

// Retail: 0x063315b0
int CBspPartition::QuerySphere(const Geometry::Sphere* sphere, SpatialQueryResult* result)
{
    const SpatialNode* node = m_Root.get();
    while (node != nullptr)
    {
        if (!node->IsSplit())
        {
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                const SpatialEntry& slot = node->Slots[index];
                if (slot.Object == nullptr)
                {
                    break;
                }
                const Vector delta = slot.Position - sphere->center;
                const double reach = (double)slot.Radius + sphere->radius;
                const double distSq = ((double)delta.x * delta.x + (double)delta.y * delta.y) +
                                      (double)delta.z * delta.z;
                if (reach * reach > distSq)
                {
                    result->Append(slot.Object);
                }
            }
            break;
        }
        const double s = DotZyx(sphere->center, node->Plane.Normal) - node->Plane.Distance;
        if (s > sphere->radius)
        {
            QuerySphereNode(node->Children[BSP_BEYOND].get(), sphere, result);
        }
        else if (s < -(double)sphere->radius)
        {
            QuerySphereNode(node->Children[BSP_BEHIND].get(), sphere, result);
        }
        else
        {
            QuerySphereNode(node->Children[BSP_BEYOND].get(), sphere, result);
            QuerySphereNode(node->Children[BSP_BEHIND].get(), sphere, result);
        }
        node = node->Children[BSP_TOUCHING].get();
    }
    return (int)result->Count;
}

// Retail: 0x06331730
void CBspPartition::QuerySphereNode(const SpatialNode* node, const Geometry::Sphere* sphere, SpatialQueryResult* result)
{
    while (node != nullptr)
    {
        if (!node->IsSplit())
        {
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                const SpatialEntry& slot = node->Slots[index];
                if (slot.Object == nullptr)
                {
                    return;
                }
                const double dx = (double)slot.Position.x - sphere->center.x;
                const double dy = (double)slot.Position.y - sphere->center.y;
                const double dz = (double)slot.Position.z - sphere->center.z;
                const double reach = (double)slot.Radius + sphere->radius;
                const double distSq = (dz * dz + dx * dx) + dy * dy;
                if (reach * reach > distSq)
                {
                    result->Append(slot.Object);
                }
            }
            return;
        }
        const double s = (((double)sphere->center.z * node->Plane.Normal.z +
                           (double)sphere->center.y * node->Plane.Normal.y) +
                          (double)node->Plane.Normal.x * sphere->center.x) - node->Plane.Distance;
        if (s > sphere->radius)
        {
            QuerySphereNode(node->Children[BSP_BEYOND].get(), sphere, result);
        }
        else if (s < -(double)sphere->radius)
        {
            QuerySphereNode(node->Children[BSP_BEHIND].get(), sphere, result);
        }
        else
        {
            QuerySphereNode(node->Children[BSP_BEYOND].get(), sphere, result);
            QuerySphereNode(node->Children[BSP_BEHIND].get(), sphere, result);
        }
        node = node->Children[BSP_TOUCHING].get();
    }
}

// An entry behind the end of the ray can be in the result, because the length only limits which
// planes the ray crosses.
// Retail: 0x06330e70
int CBspPartition::QueryRay(const SpatialRay* ray, SpatialQueryResult* result)
{
    const SpatialNode* const node = m_Root.get();
    if (node == nullptr)
    {
        return (int)result->Count;
    }

    if (!node->IsSplit())
    {
        for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
        {
            const SpatialEntry& slot = node->Slots[index];
            if (slot.Object == nullptr)
            {
                break;
            }
            const Vector delta = slot.Position - ray->Origin;
            if (RayHitsEntry(ray, slot, delta, LengthX87(delta)))
            {
                result->Append(slot.Object);
            }
        }
        return (int)result->Count;
    }

    if (node->Children[BSP_TOUCHING] != nullptr)
    {
        QueryRayNode(node->Children[BSP_TOUCHING].get(), ray, result);
    }
    Vector hit;
    int side = BSP_TOUCHING;
    if (!IntersectRayPlane(ray, &node->Plane, &hit, &side))
    {
        if (node->Children[side] != nullptr)
        {
            QueryRayNode(node->Children[side].get(), ray, result);
        }
        return (int)result->Count;
    }

    const int other = side ^ BSP_OPPOSITE_SIDE_MASK;
    if (node->Children[side] != nullptr)
    {
        // Up to the plane.
        SpatialRay nearRay;
        nearRay.Origin = ray->Origin;
        nearRay.Direction = ray->Direction;
        const Vector toHit = hit - ray->Origin;
        nearRay.Length = (float)(std::sqrt(((double)toHit.z * toHit.z +
                                                    (double)toHit.x * toHit.x) +
                                                   (double)toHit.y * toHit.y));
        QueryRayNode(node->Children[side].get(), &nearRay, result);
    }
    if (node->Children[other] == nullptr)
        return (int)result->Count;

    // From the plane on, with the full length again.
    SpatialRay farRay;
    farRay.Origin = hit;
    farRay.Direction = ray->Direction;
    farRay.Length = ray->Length;
    QueryRayNode(node->Children[other].get(), &farRay, result);
    return (int)result->Count;
}

// As in QueryRay.
// Retail: 0x063311e0
void CBspPartition::QueryRayNode(const SpatialNode* node, const SpatialRay* ray, SpatialQueryResult* result)
{
    while (node != nullptr)
    {
        if (!node->IsSplit())
        {
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                const SpatialEntry& slot = node->Slots[index];
                if (slot.Object == nullptr)
                {
                    return;
                }
                const Vector delta = slot.Position - ray->Origin;
                const double dist = std::sqrt(((double)delta.y * delta.y + (double)delta.z * delta.z) +
                                              (double)delta.x * delta.x);
                if (RayHitsEntry(ray, slot, delta, dist))
                {
                    result->Append(slot.Object);
                }
            }
            return;
        }

        if (node->Children[BSP_TOUCHING] != nullptr)
        {
            QueryRayNode(node->Children[BSP_TOUCHING].get(), ray, result);
        }
        const double s = DotZyx(ray->Origin, node->Plane.Normal) - node->Plane.Distance;
        const double dn = ((double)ray->Direction.z * node->Plane.Normal.z +
                           (double)ray->Direction.y * node->Plane.Normal.y) +
                          (double)ray->Direction.x * node->Plane.Normal.x;
        int side;
        double num;
        double den;
        if (s > 0.0)
        {
            side = BSP_BEYOND;
            num = s;
            den = -dn;
        }
        else
        {
            side = BSP_BEHIND;
            num = -s;
            den = dn;
        }
        bool crosses = false;
        float t = 0.0f;
        if (den >= MIN_RAY_APPROACH)
        {
            t = (float)(num / den);
            crosses = t >= 0.0f && t <= ray->Length;
        }
        if (!crosses)
        {
            node = node->Children[side].get();
            continue;
        }

        const Vector hit = ray->Origin + (ray->Direction * t);
        const int other = side ^ BSP_OPPOSITE_SIDE_MASK;
        const SpatialNode* const nearChild = node->Children[side].get();
        if (nearChild != nullptr)
        {
            const double dx = (double)hit.x - ray->Origin.x;
            const double dy = (double)hit.y - ray->Origin.y;
            const double dz = (double)hit.z - ray->Origin.z;
            SpatialRay nearRay;
            nearRay.Origin = ray->Origin;
            nearRay.Direction = ray->Direction;
            nearRay.Length = (float)(std::sqrt((dz * dz + dx * dx) + dy * dy));
            QueryRayNode(nearChild, &nearRay, result);
        }
        const SpatialNode* const farChild = node->Children[other].get();
        if (farChild == nullptr)
        {
            return;
        }
        SpatialRay farRay;
        farRay.Origin = hit;
        farRay.Direction = ray->Direction;
        farRay.Length = ray->Length;
        QueryRayNode(farChild, &farRay, result);
        return;
    }
}

// Retail: 0x06331940
void __cdecl FreeSpatial(ISpatialPartition* spatial)
{
    delete spatial;
}

// "BSP" or "Linear". Null for any other type.
// Retail: 0x0632e9f0
ISpatialPartition* __cdecl NewSpatial(const char* type)
{
    if (CallDacomStricmp(type, "BSP") == 0)
    {
        return new CBspPartition();
    }
    if (CallDacomStricmp(type, "Linear") == 0)
    {
        return new CLinearPartition();
    }
    return nullptr;
}
