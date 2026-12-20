// Spatial partitions: NewSpatial and FreeSpatial, CBspPartition, CLinearPartition and the pool
// every BSP node is allocated from.
//
// The partitions answer sphere, frustum and ray queries over a set of objects. The classes are
// declared in Spatial.h.
//
// Retail: Common.dll.

#include "Common/Spatial.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"
#include "DACOM/CallDacomStricmp.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>
#include <vector>

#include "Math/X87Trig.h"
#include "Math/VectorX87.h"

// Floating point: x87 with 53-bit precision control. Intermediate values are double; a value
// stored as a float is rounded to float at that point. Summation orders are deliberate.

// Constants local to this file.
namespace
{
    // Two entries whose positions are this close (squared distance) build no edge plane.
    constexpr double MIN_EDGE_LENGTH_SQ = 0.001;
    // An edge plane is pushed out by the entry's radius plus this margin.
    constexpr float SPLIT_PLANE_MARGIN = 0.1f;
    // An entry this close to the centroid adds no direction to the mean direction.
    constexpr double MIN_CENTROID_OFFSET = 0.01;
    // A mean direction this short or shorter is not used; the first entry's direction is.
    constexpr double MIN_MEAN_DIRECTION_LENGTH = 0.25;
    // A node plane whose squared normal length is within this of 1 is a split plane.
    constexpr double UNIT_NORMAL_TOLERANCE = 0.05;
    // An entry whose squared distance to the centroid is below this gives no split candidate.
    constexpr double MIN_SPLIT_OFFSET_SQ = 0.05;
    // A ray whose approach speed to a plane is below this does not cross it.
    constexpr double MIN_RAY_APPROACH = 0.001;
} // namespace

// Types and helpers local to this file.
namespace
{
    // Zeroed by every sphere / ray query, read nowhere.
    unsigned s_SpatialQueryStatA = 0;
    unsigned s_SpatialQueryStatB = 0;
    // +1 per Add, -1 per Remove, over all partitions; read nowhere.
    int s_SpatialObjectCount = 0;

    // Retail: 0x062c47a0
    double Dot(Vector const& a, Vector const& b)
    {
        return ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
    }

    // Retail: 0x06288800
    Vector Subtract(Vector const& a, Vector const& b) // Out = a - b
    {
        Vector out;
        out.x = a.x - b.x;
        out.y = a.y - b.y;
        out.z = a.z - b.z;
        return out;
    }

    // Retail: 0x062887d0
    Vector AddVectors(Vector const& a, Vector const& b) // Out = a + b
    {
        Vector out;
        out.x = a.x + b.x;
        out.y = a.y + b.y;
        out.z = a.z + b.z;
        return out;
    }

    // Retail: 0x06288830
    Vector Scale(Vector const& v, float s) // Out = v * s
    {
        Vector out;
        out.x = s * v.x;
        out.y = s * v.y;
        out.z = s * v.z;
        return out;
    }

    // Retail: 0x062887a0
    void Accumulate(Vector& sum, Vector const& v) // sum += v (v + sum)
    {
        sum.x = v.x + sum.x;
        sum.y = v.y + sum.y;
        sum.z = v.z + sum.z;
    }

    // Retail: 0x062e25c0
    void ScaleInPlace(Vector& v, float s) // v *= s
    {
        v.x = s * v.x;
        v.y = s * v.y;
        v.z = s * v.z;
    }

    // Retail: 0x062dc410
    void DivideByLength(Vector& v, float len) // v *= 1 / len
    {
        double const inv = 1.0 / (double)len;
        v.x = (float)(inv * v.x);
        v.y = (float)(inv * v.y);
        v.z = (float)(inv * v.z);
    }

    // Out = in / s, through one reciprocal that x and y use rounded to
    // float and z uses at full precision.
    // Retail: 0x06330960
    Vector DivideByScalar(Vector const& in, float s)
    {
        double const invD = 1.0 / (double)s;
        float const invF = (float)invD;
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

    int const BSP_LEAF_CAPACITY = 8;
    int const BSP_INVALID_SCORE = 9999;
    unsigned const BSP_NODES_PER_BLOCK = 200;
    int const BSP_OPPOSITE_SIDE_MASK = BSP_BEYOND ^ BSP_BEHIND;

    // A valid split leaves at least two groups occupied.
    // Retail: 0x0632f980
    bool CountsValid(unsigned const counts[BSP_SIDE_COUNT])
    {
        unsigned const sum = counts[BSP_TOUCHING] + counts[BSP_BEYOND] + counts[BSP_BEHIND];
        return counts[BSP_TOUCHING] < sum && counts[BSP_BEYOND] < sum && counts[BSP_BEHIND] < sum;
    }

    // Penalize uneven splits and count each touching entry twice.
    // Retail: 0x0632fff0
    unsigned ScoreCounts(unsigned const counts[BSP_SIDE_COUNT])
    {
        if (!CountsValid(counts))
        {
            return BSP_INVALID_SCORE;
        }
        int const diff = (int)(counts[BSP_BEHIND] - counts[BSP_BEYOND]);
        return (unsigned)((diff < 0 ? -diff : diff) + (int)counts[BSP_TOUCHING] * 2);
    }

    // The split plane of a BSP node: unit normal and distance from the origin.
    struct SpatialPlane
    {
        Vector Normal;
        float Distance;

        // Retail: 0x0632f920
        double SignedDistance(Vector const& p) const
        {
            return (((double)(p.z) * Normal.z + (double)(p.y) * Normal.y) +
                    (double)(p.x) * Normal.x) - Distance;
        }

        // An unordered distance counts as touching.
        // Retail: 0x0632f3f0
        int Classify(Vector const& p, float radius) const
        {
            double const s = SignedDistance(p);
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

        void Build(Vector const& point, Vector const& direction);
        bool BuildFromEdge(SpatialEntry const& a, SpatialEntry const& b);
        void ComputeInitialSplit(SpatialEntry const* entries, int count);
        void ComputeCentroidSplit(SpatialEntry const* entries, int count);
    };

    // The side test of SpatialSplit::ClassifyEntries: ((p.y*n.y + p.x*n.x) + n.z*p.z) - d.
    int ClassifyYXZ(SpatialPlane const& plane, SpatialEntry const& entry)
    {
        double const s = (((double)entry.Position.y * plane.Normal.y +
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

    // The plane through point whose normal is direction normalised. The
    // normalised components stay on the x87 stack for the distance, so they are used unrounded.
    // Retail: 0x0632f8b0
    void SpatialPlane::Build(Vector const& point, Vector const& direction)
    {
        Normal = direction;
        double const inv = 1.0 / LengthX87(Normal);
        double const x = inv * Normal.x;
        Normal.x = (float)x;
        double const y = inv * Normal.y;
        Normal.y = (float)y;
        double const z = inv * Normal.z;
        Normal.z = (float)z;
        Distance = (float)((z * point.z + y * point.y) + x * point.x);
    }

    // The plane perpendicular to b - a through a's position pushed out along the
    // current normal by a's radius + SPLIT_PLANE_MARGIN. Fails when the squared distance of the
    // two positions is not above MIN_EDGE_LENGTH_SQ.
    // Retail: 0x0632fee0
    bool SpatialPlane::BuildFromEdge(SpatialEntry const& a, SpatialEntry const& b)
    {
        float const dx = b.Position.x - a.Position.x;
        float const dy = b.Position.y - a.Position.y;
        float const dz = b.Position.z - a.Position.z;
        double const distSq = ((double)dx * dx + (double)dz * dz) + (double)dy * dy;
        if (!(distSq > MIN_EDGE_LENGTH_SQ))
        {
            return false;
        }

        double const push = (double)(a.Radius) + (double)SPLIT_PLANE_MARGIN;
        double const px = push * Normal.x + a.Position.x;
        float const pushY = (float)(push * Normal.y);
        float const pushZ = (float)(push * Normal.z);
        double const py = (double)pushY + a.Position.y;
        double const pz = (double)pushZ + a.Position.z;

        Normal.x = dx;
        Normal.y = dy;
        Normal.z = dz;
        float const len = (float)(std::sqrt(((double)dz * dz + (double)dy * dy) +
                                                       (double)dx * dx));
        double const inv = 1.0 / (double)len;
        float const nx = (float)(inv * Normal.x);
        Normal.x = nx;
        float const ny = (float)(inv * Normal.y);
        Normal.y = ny;
        double const nzD = inv * Normal.z;
        Normal.z = (float)nzD;
        Distance = (float)((nzD * pz + (double)ny * py) + (double)nx * px);
        return true;
    }

    // The per-side counts of a candidate plane and a copy of it.
    struct SpatialSplit
    {
        unsigned Counts[BSP_SIDE_COUNT];
        SpatialPlane Plane;

        // Retail: 0x06330020
        void ClassifyEntries(SpatialPlane const& splitPlane, SpatialEntry const* entries, int count)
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

        // The vector's bounds are read again on every pass.
        // Retail: 0x06330d90
        void ClassifyVector(SpatialPlane const& splitPlane, std::vector<SpatialEntry> const& entries)
        {
            Plane = splitPlane;
            Counts[BSP_BEHIND] = 0;
            Counts[BSP_BEYOND] = 0;
            Counts[BSP_TOUCHING] = 0;
            for (size_t index = 0; index < entries.size(); ++index)
            {
                ++Counts[Plane.Classify(entries[index].Position, entries[index].Radius)];
            }
        }
    };

    // Start from the centroid plane of the entries, then try the plane of every ordered pair
    // (i < j) and keep the best split.
    // Retail: 0x0632f480
    void SpatialPlane::ComputeInitialSplit(SpatialEntry const* entries, int count)
    {
        Vector centroid = {0.0f, 0.0f, 0.0f};
        for (int index = 0; index < count; ++index)
        {
            Accumulate(centroid, entries[index].Position);
        }
        ScaleInPlace(centroid, (float)(1.0 / (double)count));

        Vector direction;
        if (count == 2)
        {
            Vector delta = Subtract(entries[0].Position, centroid);
            NormalizeX87(delta);
            direction = delta;
        }
        else
        {
            Vector sum = {0.0f, 0.0f, 0.0f};
            for (int index = 0; index < count; ++index)
            {
                Vector const delta = Subtract(entries[index].Position, centroid);
                double const len = LengthX87(delta);
                if (len > MIN_CENTROID_OFFSET) // strictly greater
                {
                    Accumulate(sum, Scale(delta, (float)(1.0 / len)));
                }
            }
            double const sumLen = LengthX87(sum);
            if (sumLen > MIN_MEAN_DIRECTION_LENGTH)
            {
                ScaleInPlace(sum, (float)(1.0 / sumLen));
                direction = sum;
            }
            else
            {
                Vector delta = Subtract(entries[0].Position, centroid);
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
            SpatialEntry const& a = entries[first - 1];
            for (int second = first; second < count; ++second)
            {
                Vector const delta = Subtract(entries[second].Position, a.Position);
                double const distSq = ((double)delta.y * delta.y + (double)delta.z * delta.z) +
                                      (double)delta.x * delta.x;
                if (!(distSq > MIN_EDGE_LENGTH_SQ))
                {
                    continue;
                }
                float const push = (float)((double)a.Radius + (double)SPLIT_PLANE_MARGIN);
                Vector const point = AddVectors(a.Position, Scale(Normal, push));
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
                unsigned const score = ScoreCounts(candidate.Counts);
                if (score >= bestScore)
                    continue;

                best = candidate;
                bestScore = score;
                if (score == 0)
                {
                    break; // leaves this row only; the outer loop runs on
                }
            }
        }
        *this = best.Plane;
    }

    // The plane through the centroid whose normal is the mean direction from the centroid to
    // the entries.
    // Retail: 0x063300e0
    void SpatialPlane::ComputeCentroidSplit(SpatialEntry const* entries, int count)
    {
        // The three sums stay on the x87 stack for the whole loop.
        double sumX = 0.0;
        double sumY = 0.0;
        double sumZ = 0.0;
        for (int index = 0; index < count; ++index)
        {
            sumX += entries[index].Position.x;
            sumY += entries[index].Position.y;
            sumZ += entries[index].Position.z;
        }
        float const sumZF = (float)sumZ;
        float const inv = (float)(1.0 / (double)count);
        Vector centroid;
        centroid.x = (float)(sumX * inv);
        centroid.y = (float)(sumY * inv);
        centroid.z = (float)((double)sumZF * inv);

        Vector sum;
        double len = 0.0;
        bool useSum = false;
        if (count != 2)
        {
            sum.x = 0.0f;
            sum.y = 0.0f;
            sum.z = 0.0f;
            for (int index = 0; index < count; ++index)
            {
                float const dz = entries[index].Position.z - centroid.z;
                float const dy = entries[index].Position.y - centroid.y;
                float const dx = entries[index].Position.x - centroid.x;
                double const dLen = std::sqrt(((double)dz * dz + (double)dy * dy) +
                                              (double)dx * dx);
                if (!(dLen > MIN_CENTROID_OFFSET))
                    continue;

                double const dInv = 1.0 / dLen;
                float const tx = (float)(dx * dInv);
                float const ty = (float)(dy * dInv);
                float const tz = (float)(dz * dInv);
                sum.x = tx + sum.x;
                sum.y = ty + sum.y;
                sum.z = tz + sum.z;
            }
            len = std::sqrt(((double)sum.z * sum.z + (double)sum.y * sum.y) +
                            (double)sum.x * sum.x);
            useSum = len > MIN_MEAN_DIRECTION_LENGTH; // strictly greater
        }
        if (!useSum)
        {
            // Two entries, or no usable mean direction: towards the first entry.
            sum.z = entries[0].Position.z - centroid.z;
            sum.y = entries[0].Position.y - centroid.y;
            sum.x = entries[0].Position.x - centroid.x;
            len = std::sqrt(((double)sum.z * sum.z + (double)sum.y * sum.y) +
                            (double)sum.x * sum.x);
        }
        double const inv2 = 1.0 / len;
        Normal.x = (float)(sum.x * inv2);
        Normal.y = (float)(sum.y * inv2);
        Normal.z = (float)(sum.z * inv2);
        NormalizeX87(Normal);
        Distance = (float)(Dot(centroid, Normal));
    }

    // A node is a split node while its normal has unit length
    // (|1 - |n|^2| < UNIT_NORMAL_TOLERANCE); a fresh node is all zero, so it starts as a leaf.
    struct SpatialNode
    {
        SpatialPlane Plane;
        SpatialNode* Children[BSP_SIDE_COUNT];
        SpatialEntry Slots[BSP_LEAF_CAPACITY];

        bool HasFreeSlot() const { return Slots[BSP_LEAF_CAPACITY - 1].Object == nullptr; }

        bool IsSplit() const
        {
            // Not below UNIT_NORMAL_TOLERANCE, or unordered, is a leaf.
            return std::fabs(1.0 - LengthSquaredX87(Plane.Normal)) < UNIT_NORMAL_TOLERANCE;
        }

        // The used slots: counted up to the first empty one.
        unsigned CountUsed() const
        {
            unsigned used = 0;
            while (used < BSP_LEAF_CAPACITY && Slots[used].Object != nullptr)
            {
                ++used;
            }
            return used;
        }

        // Copy the entry into the first empty slot; false when all eight are used.
        // Retail: 0x0632f440
        bool AddEntry(SpatialEntry const& entry)
        {
            unsigned const used = CountUsed();
            if (used >= BSP_LEAF_CAPACITY)
            {
                return false;
            }
            Slots[used] = entry;
            return true;
        }

        // The node holding object, searching this node's used slots and then the
        // three children depth first.
        // Retail: 0x0632f140
        SpatialNode* FindObject(void* object)
        {
            unsigned const used = CountUsed();
            for (unsigned index = 0; index < used; ++index)
            {
                if (Slots[index].Object == object)
                {
                    return this;
                }
            }
            for (int child = 0; child < BSP_SIDE_COUNT; ++child)
            {
                if (Children[child] != nullptr)
                {
                    SpatialNode* const found = Children[child]->FindObject(object);
                    if (found != nullptr)
                    {
                        return found;
                    }
                }
            }
            return nullptr;
        }
    };

    // The zeroed node every new node is copied from, built on first use.
    SpatialNode const& SpatialNodeTemplate()
    {
        static SpatialNode const templateObject = []()
        {
            SpatialNode node;
            memset(&node, 0, sizeof(node));
            return node;
        }();
        return templateObject;
    }

    // The one list every BSP node of every partition lives in. Nodes are carved from 200-node
    // malloc blocks (BuyNode) and go back onto a free chain when erased; the blocks are
    // released only when the list is destroyed at exit.
    class SpatialNodeList
    {
    public:
        SpatialNodeList();
        ~SpatialNodeList();

        // Append a copy of the template and return its value.
        SpatialNode* PushBack();

        // Unlink the list node whose value is node, if any, and chain it onto the free nodes.
        void Erase(SpatialNode* node);

    private:
        struct FListNode
        {
            FListNode* Next;    // also the free-chain link
            FListNode* Prev;
            SpatialNode Value;
        };

        // One malloc block of m_Blocks.
        struct Block
        {
            FListNode* Memory; // 200 nodes
            unsigned Bytes;
        };

        FListNode* BuyNode();

        std::list<Block> m_Blocks;
        FListNode* m_FreeNodes;
        unsigned m_LiveNodes;       // nodes handed out by BuyNode, the head included
        FListNode* m_Head;
        unsigned m_Size;
    };

    // Retail: 0x0632e850
    SpatialNodeList::SpatialNodeList()
        : m_FreeNodes(nullptr), m_LiveNodes(0), m_Head(nullptr), m_Size(0)
    {
        m_Head = BuyNode();
        m_Head->Next = m_Head;
        m_Head->Prev = m_Head;
    }

    // Retail: 0x06331950
    SpatialNodeList::~SpatialNodeList()
    {
        // Every node, then the head, goes onto the free chain; then the blocks are freed.
        FListNode* node = m_Head->Next;
        while (node != m_Head)
        {
            FListNode* const next = node->Next;
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            node->Next = m_FreeNodes;
            m_FreeNodes = node;
            --m_LiveNodes;
            --m_Size;
            node = next;
        }
        m_Head->Next = m_FreeNodes;
        m_FreeNodes = m_Head;
        --m_LiveNodes;
        m_Head = nullptr;
        m_Size = 0;
        for (std::list<Block>::iterator it = m_Blocks.begin(); it != m_Blocks.end(); ++it)
        {
            if (it->Memory != nullptr)
            {
                free(it->Memory);
                it->Memory = nullptr;
                it->Bytes = 0;
            }
        }
        m_Blocks.clear();
    }

    // Take a node from the free list, allocating a whole block when the list is empty.
    // Retail: 0x06332140
    SpatialNodeList::FListNode* SpatialNodeList::BuyNode()
    {
        if (m_FreeNodes == nullptr)
        {
            Block block;
            block.Memory = nullptr;
            block.Bytes = 0;
            m_Blocks.push_back(block);
            Block& added = m_Blocks.back();
            unsigned const bytes = (unsigned)sizeof(FListNode) * BSP_NODES_PER_BLOCK;
            added.Memory = static_cast<FListNode*>(malloc(bytes));
            added.Bytes = bytes;
            for (unsigned index = 0; index < BSP_NODES_PER_BLOCK; ++index)
            {
                FListNode* const node = &added.Memory[index];
                node->Next = m_FreeNodes;
                m_FreeNodes = node;
            }
        }
        ++m_LiveNodes;
        FListNode* const node = m_FreeNodes;
        if (node != nullptr)
        {
            m_FreeNodes = node->Next;
        }
        return node;
    }

    // Retail: 0x0632f9b0
    SpatialNode* SpatialNodeList::PushBack()
    {
        SpatialNode const& templateObject = SpatialNodeTemplate();
        FListNode* const node = BuyNode();
        node->Next = m_Head;
        node->Prev = m_Head->Prev;
        m_Head->Prev = node;
        node->Prev->Next = node;
        node->Value = templateObject;
        ++m_Size;
        return &m_Head->Prev->Value;
    }

    void SpatialNodeList::Erase(SpatialNode* value)
    {
        for (FListNode* node = m_Head->Next; node != m_Head; node = node->Next)
        {
            if (&node->Value != value)
                continue;

            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            node->Next = m_FreeNodes;
            m_FreeNodes = node;
            --m_LiveNodes;
            --m_Size;
            return;
        }
    }

    SpatialNodeList s_SpatialNodes;
} // namespace

// ============================================================================
// CLinearPartition: every entry in one array, every query a full scan.
// ============================================================================
struct CLinearPartition : public ISpatialPartition  // retail: LinearPartition
{
private:
    std::vector<SpatialEntry> m_Entries;

public:
    // The array is released.
    // Retail: 0x0632ee30
    virtual ~CLinearPartition() override {}

    // Returns 0.
    // Retail: 0x06325390
    virtual int Slot04() override { return 0; }

    // erase(begin, end). The object count is not touched.
    // Retail: 0x0632ea80
    virtual void Clear() override
    {
        m_Entries.clear();
    }

    // Only the global object count drops; the entry stays in the array.
    // Retail: 0x0632eae0
    virtual void Remove(void*) override
    {
        --s_SpatialObjectCount;
    }

    // insert(end(), 1, *Entry), then count it.
    // Retail: 0x0632eaf0
    virtual void Add(SpatialEntry const* entry) override
    {
        m_Entries.push_back(*entry);
        ++s_SpatialObjectCount;
    }

    // Add for each entry.
    // Retail: 0x0632ed10
    virtual void AddArray(SpatialEntry const* array, unsigned count) override
    {
        for (unsigned index = 0; index < count; ++index)
        {
            Add(&array[index]);
        }
    }

    // Returns 0.
    virtual int QueryFrustum(Geometry::Frustum const*, SpatialQueryResult*) override { return 0; }

    // Every entry whose sphere overlaps the query sphere (strictly), in array
    // order. The differences stay unrounded on the x87 stack.
    // Retail: 0x0632ed50
    virtual int QuerySphere(Geometry::Sphere const* sphere, SpatialQueryResult* result) override
    {
        s_SpatialQueryStatB = 0;
        s_SpatialQueryStatA = 0;
        for (size_t index = 0; index < m_Entries.size(); ++index)
        {
            SpatialEntry const& entry = m_Entries[index];
            double const dx = (double)entry.Position.x - sphere->center.x;
            double const dy = (double)entry.Position.y - sphere->center.y;
            double const dz = (double)entry.Position.z - sphere->center.z;
            double const reach = (double)entry.Radius + sphere->radius;
            double const distSq = (dx * dx + dz * dz) + dy * dy;
            if (reach * reach > distSq && entry.Object != nullptr && result->Count < result->Capacity)
            {
                result->Items[result->Count] = entry.Object;
                ++result->Count;
            }
        }
        return (int)result->Count;
    }

    // Returns 0.
    virtual int QueryRay(SpatialRay const*, SpatialQueryResult*) override { return 0; }

    // Zero six dwords.
    // Retail: 0x0632edf0
    virtual void Slot24(unsigned long out[6]) override
    {
        memset(out, 0, 6 * sizeof(unsigned long));
    }
};

// ============================================================================
// CBspPartition: a BSP tree of split planes with 8-entry leaves.
// ============================================================================
struct CBspPartition : public ISpatialPartition  // retail: BspPartition
{
private:
    SpatialNode* m_Root;
    int m_EntryCount;     // entries stored in the leaves

public:
    CBspPartition() : m_Root(nullptr), m_EntryCount(0) {}

    // The same teardown as Clear.
    // Retail: 0x06331890
    virtual ~CBspPartition() override
    {
        Release();
    }

    // Retail: 0x06325390
    virtual int Slot04() override { return 0; }

    // Retail: 0x0632eed0
    virtual void Clear() override
    {
        Release();
    }

    virtual void Remove(void* object) override;
    virtual void Add(SpatialEntry const* entry) override;
    virtual void AddArray(SpatialEntry const* entries, unsigned count) override;
    virtual int QueryFrustum(Geometry::Frustum const* frustum, SpatialQueryResult* result) override;
    virtual int QuerySphere(Geometry::Sphere const* sphere, SpatialQueryResult* result) override;
    virtual int QueryRay(SpatialRay const* ray, SpatialQueryResult* result) override;

    // Shared with CLinearPartition.
    // Retail: 0x0632edf0
    virtual void Slot24(unsigned long out[6]) override
    {
        memset(out, 0, 6 * sizeof(unsigned long));
    }

private:
    void Release();
    void FreeNode(SpatialNode* node);
    void InsertWalk(SpatialNode* node, SpatialEntry const* entry);
    void InsertSplit(SpatialNode* node, SpatialEntry const* entry);
    SpatialPlane SplitEntries(std::vector<SpatialEntry> const& entries, std::vector<SpatialEntry>& touching,
                               std::vector<SpatialEntry>& beyond, std::vector<SpatialEntry>& behind);
    void Build(SpatialNode* node, std::vector<SpatialEntry> const& entries);
    void QueryRayNode(SpatialNode* node, SpatialRay const* ray, SpatialQueryResult* result);
    void QuerySphereNode(SpatialNode* node, Geometry::Sphere const* sphere, SpatialQueryResult* result);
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
    // Set the origin side even on failure. An origin on the plane counts as behind.
    // Retail: 0x063310c0
    bool IntersectRayPlane(SpatialRay const* ray, SpatialPlane const* plane, Vector* outHit, int* outSide)
    {
        double const s = (((double)ray->Origin.z * plane->Normal.z +
                           (double)ray->Origin.y * plane->Normal.y) +
                          (double)ray->Origin.x * plane->Normal.x) - plane->Distance;
        double const dn = ((double)ray->Direction.z * plane->Normal.z +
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
        if (den < MIN_RAY_APPROACH) // strictly below (NaN continues)
        {
            return false;
        }
        float const t = (float)(num / den);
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

    // The leaf test of both ray walks: the entry's sphere contains the origin, or it lies
    // ahead of the origin and the ray passes closer than its radius. dist is the stored float
    // that is reused; distExact is the value compared against the radius first.
    bool RayHitsEntry(SpatialRay const* ray, SpatialEntry const& entry, Vector delta, double distExact)
    {
        float const dist = (float)distExact;
        if (distExact < entry.Radius) // strictly below
        {
            return true;
        }
        DivideByLength(delta, dist);
        double const proj = Dot(ray->Direction, delta);
        if (proj < 0.0)
        {
            return false;
        }
        double const along = proj * dist;
        double const perpSq = (double)dist * dist - along * along;
        double const radiusSq = (double)entry.Radius * entry.Radius;
        return radiusSq > perpSq;
    }
} // namespace

void CBspPartition::Release()
{
    if (m_Root == nullptr)
    {
        return;
    }
    if (m_Root->IsSplit())
    {
        for (int child = 0; child < BSP_SIDE_COUNT; ++child)
        {
            FreeNode(m_Root->Children[child]);
        }
    }
    s_SpatialNodes.Erase(m_Root);
    m_Root = nullptr;
    m_EntryCount = 0;
}

// Retail: 0x0632efa0
void CBspPartition::FreeNode(SpatialNode* node)
{
    if (node == nullptr)
    {
        return;
    }
    if (node->IsSplit())
    {
        for (int child = 0; child < BSP_SIDE_COUNT; ++child)
        {
            FreeNode(node->Children[child]);
        }
    }
    s_SpatialNodes.Erase(node);
}

// Remove the first match without rebalancing the tree or reducing m_EntryCount.
// Retail: 0x0632f060
void CBspPartition::Remove(void* object)
{
    // An empty or cleared partition has no root and holds no object.
    if (m_Root == nullptr)
    {
        return;
    }
    SpatialNode* node = nullptr;
    unsigned const rootUsed = m_Root->CountUsed();
    for (unsigned index = 0; index < rootUsed; ++index)
    {
        if (m_Root->Slots[index].Object == object)
        {
            node = m_Root;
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

    // The last used slot moves into the hole and is cleared. m_EntryCount is not touched.
    unsigned const used = node->CountUsed();
    for (unsigned index = 0; index < used; ++index)
    {
        if (node->Slots[index].Object == object)
        {
            node->Slots[index] = node->Slots[used - 1];
            node->Slots[used - 1].Object = nullptr;
            break;
        }
    }
    --s_SpatialObjectCount;
}

// A single insertion into an empty partition starts with a split at x = 0.
// Retail: 0x0632f1b0
void CBspPartition::Add(SpatialEntry const* entry)
{
    SpatialNode* node = m_Root;
    if (node != nullptr)
    {
        if (node->IsSplit())
        {
            InsertWalk(node, entry);
        }
        else if (node->HasFreeSlot())
        {
            node->AddEntry(*entry);
            ++m_EntryCount;
        }
        else
        {
            // A full root leaf: split it and push its eight entries down with InsertSplit.
            node->Plane.ComputeInitialSplit(node->Slots, BSP_LEAF_CAPACITY);
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                SpatialEntry& slot = node->Slots[index];
                int const side = node->Plane.Classify(slot.Position, slot.Radius);
                SpatialNode* child = node->Children[side];
                if (child != nullptr)
                {
                    InsertSplit(child, &slot);
                }
                else
                {
                    child = s_SpatialNodes.PushBack();
                    node->Children[side] = child;
                    child->AddEntry(slot);
                    ++m_EntryCount;
                }
                slot.Object = nullptr;
                --m_EntryCount;
            }
            InsertWalk(node, entry);
        }
        ++s_SpatialObjectCount;
        return;
    }

    // The first root is a split node on the plane x = 0 (normal (1,0,0) normalised in place,
    // distance (z + y + x) * 0).
    node = s_SpatialNodes.PushBack();
    m_Root = node;
    node->Plane.Normal.x = 1.0f;
    node->Plane.Normal.y = 0.0f;
    node->Plane.Normal.z = 0.0f;
    {
        double const inv = 1.0 / LengthX87(node->Plane.Normal);
        double const x = inv * node->Plane.Normal.x;
        node->Plane.Normal.x = (float)x;
        double const y = inv * node->Plane.Normal.y;
        node->Plane.Normal.y = (float)y;
        double const z = inv * node->Plane.Normal.z;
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
        ++m_EntryCount;
    }
    else
    {
        node->Plane.ComputeInitialSplit(node->Slots, BSP_LEAF_CAPACITY);
        for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
        {
            InsertWalk(node, &node->Slots[index]);
            node->Slots[index].Object = nullptr;
            --m_EntryCount;
        }
        InsertWalk(node, entry);
    }
    ++s_SpatialObjectCount;
}

// Descend from a split node, redistributing each full leaf before inserting the new entry.
// Retail: 0x0632fa30
void CBspPartition::InsertWalk(SpatialNode* node, SpatialEntry const* entry)
{
    for (;;)
    {
        // Written out in place: ((n.y*p.y + n.z*p.z) + p.x*n.x) - d, the same value as Classify.
        int const side = node->Plane.Classify(entry->Position, entry->Radius);
        SpatialNode* child = node->Children[side];
        if (child == nullptr)
        {
            child = s_SpatialNodes.PushBack();
            node->Children[side] = child;
            child->AddEntry(*entry);
            ++m_EntryCount;
            return;
        }
        if (!child->IsSplit())
        {
            if (child->HasFreeSlot())
            {
                child->AddEntry(*entry);
                ++m_EntryCount;
                return;
            }
            child->Plane.ComputeInitialSplit(child->Slots, BSP_LEAF_CAPACITY);
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                InsertWalk(child, &child->Slots[index]);
                child->Slots[index].Object = nullptr;
                --m_EntryCount;
            }
        }
        node = child;
    }
}

// Redistribute entries during a split. Full leaves here start with ComputeCentroidSplit.
// Retail: 0x0632fbe0
void CBspPartition::InsertSplit(SpatialNode* node, SpatialEntry const* entry)
{
    for (;;)
    {
        if (!node->IsSplit())
        {
            if (node->HasFreeSlot())
            {
                node->AddEntry(*entry);
                ++m_EntryCount;
                return;
            }

            // A full leaf: centroid plane first, then every edge plane over pairs (i < j).
            node->Plane.ComputeCentroidSplit(node->Slots, BSP_LEAF_CAPACITY);
            SpatialSplit best;
            best.ClassifyEntries(node->Plane, node->Slots, BSP_LEAF_CAPACITY);
            unsigned bestScore = ScoreCounts(best.Counts);
            if (bestScore != 0)
            {
                for (int first = 1; first - 1 < BSP_LEAF_CAPACITY; ++first)
                {
                    for (int second = first; second < BSP_LEAF_CAPACITY; ++second)
                    {
                        if (!node->Plane.BuildFromEdge(node->Slots[first - 1], node->Slots[second]))
                        {
                            continue;
                        }
                        SpatialSplit candidate;
                        candidate.ClassifyEntries(node->Plane, node->Slots, BSP_LEAF_CAPACITY);
                        unsigned const score = ScoreCounts(candidate.Counts);
                        if (score >= bestScore)
                            continue;

                        best = candidate;
                        bestScore = score;
                        if (score == 0)
                        {
                            break; // leaves this row only
                        }
                    }
                }
                node->Plane = best.Plane;
            }

            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                SpatialEntry& slot = node->Slots[index];
                int const side = node->Plane.Classify(slot.Position, slot.Radius);
                SpatialNode* child = node->Children[side];
                if (child != nullptr)
                {
                    InsertSplit(child, &slot);
                }
                else
                {
                    child = s_SpatialNodes.PushBack();
                    node->Children[side] = child;
                    child->AddEntry(slot);
                    ++m_EntryCount;
                }
                slot.Object = nullptr;
                --m_EntryCount;
            }
        }

        int const side = node->Plane.Classify(entry->Position, entry->Radius);
        SpatialNode* child = node->Children[side];
        if (child != nullptr)
        {
            node = child;
            continue;
        }
        child = s_SpatialNodes.PushBack();
        node->Children[side] = child;
        child->AddEntry(*entry);
        ++m_EntryCount;
        return;
    }
}

// Choose a root plane through the centroid and group the entries by side in input order.
// Retail: 0x06330630
SpatialPlane CBspPartition::SplitEntries(std::vector<SpatialEntry> const& entries, std::vector<SpatialEntry>& touching,
                                         std::vector<SpatialEntry>& beyond, std::vector<SpatialEntry>& behind)
{
    int const count = (int)entries.size();
    Vector sum = {0.0f, 0.0f, 0.0f};
    for (int index = 0; index < count; ++index)
    {
        Accumulate(sum, entries[index].Position);
    }
    Vector const centroid = DivideByScalar(sum, (float)count);

    // The best plane starts at zero and stays so when no candidate wins, for example when
    // every entry sits on the centroid.
    int bestScore = BSP_INVALID_SCORE;
    SpatialPlane best;
    memset(&best, 0, sizeof(best));
    for (int index = 0; index < count; ++index)
    {
        Vector const delta = Subtract(entries[index].Position, centroid);
        double const distSq = ((double)delta.y * delta.y + (double)delta.z * delta.z) +
                              (double)delta.x * delta.x;
        if (distSq < MIN_SPLIT_OFFSET_SQ) // strictly below
        {
            continue;
        }
        SpatialPlane candidate;
        candidate.Normal = delta;
        double const inv = 1.0 / LengthX87(candidate.Normal);
        candidate.Normal.x = (float)(candidate.Normal.x * inv);
        candidate.Normal.y = (float)(candidate.Normal.y * inv);
        candidate.Normal.z = (float)(candidate.Normal.z * inv);
        candidate.Distance = (float)(Dot(candidate.Normal, centroid));

        unsigned counts[BSP_SIDE_COUNT] = { 0, 0, 0 };
        for (size_t other = 0; other < entries.size(); ++other)
        {
            ++counts[candidate.Classify(entries[other].Position, entries[other].Radius)];
        }
        int const score = (int)ScoreCounts(counts);
        if (score < bestScore) // signed comparison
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
        SpatialEntry const& entry = entries[index];
        int const side = best.Classify(entry.Position, entry.Radius);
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

// Build a new tree only if there is no root. A second batch is discarded.
// Retail: 0x06330340
void CBspPartition::AddArray(SpatialEntry const* entries, unsigned count)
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
    m_Root = s_SpatialNodes.PushBack();
    if (all.size() <= BSP_LEAF_CAPACITY)
    {
        for (size_t index = 0; index < all.size(); ++index)
        {
            m_Root->AddEntry(all[index]);
            ++m_EntryCount;
        }
        return;
    }

    std::vector<SpatialEntry> touching;
    std::vector<SpatialEntry> beyond;
    std::vector<SpatialEntry> behind;
    m_Root->Plane = SplitEntries(all, touching, beyond, behind);
    for (size_t index = 0; index < touching.size(); ++index)
    {
        InsertWalk(m_Root, &touching[index]);
    }
    if (!beyond.empty())
    {
        SpatialNode* const child = s_SpatialNodes.PushBack();
        m_Root->Children[BSP_BEYOND] = child;
        Build(child, beyond);
    }
    if (!behind.empty())
    {
        SpatialNode* const child = s_SpatialNodes.PushBack();
        m_Root->Children[BSP_BEHIND] = child;
        Build(child, behind);
    }
}

// Build a subtree, inserting entries that touch the plane before building either side.
// Retail: 0x06330990
void CBspPartition::Build(SpatialNode* node, std::vector<SpatialEntry> const& entries)
{
    if (entries.size() <= BSP_LEAF_CAPACITY)
    {
        for (size_t index = 0; index < entries.size(); ++index)
        {
            node->AddEntry(entries[index]);
            ++m_EntryCount;
        }
        return;
    }

    std::vector<SpatialEntry> touching;
    std::vector<SpatialEntry> beyond;
    std::vector<SpatialEntry> behind;

    int const count = (int)entries.size();
    Vector sum = {0.0f, 0.0f, 0.0f};
    for (int index = 0; index < count; ++index)
    {
        Accumulate(sum, entries[index].Position);
    }
    Vector const centroid = DivideByScalar(sum, (float)count);

    // Same uninitialised-best case as SplitEntries; zero here.
    int bestScore = BSP_INVALID_SCORE;
    SpatialPlane best;
    memset(&best, 0, sizeof(best));
    for (int index = 0; index < count; ++index)
    {
        Vector const delta = Subtract(entries[index].Position, centroid);
        if (LengthSquaredX87(delta) < MIN_SPLIT_OFFSET_SQ)
        {
            continue;
        }
        SpatialPlane candidate;
        candidate.Build(centroid, delta);
        SpatialSplit split;
        split.ClassifyVector(candidate, entries);
        int const score = (int)ScoreCounts(split.Counts);
        if (score >= bestScore) // signed comparison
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
        SpatialEntry const& entry = entries[index];
        int const side = best.Classify(entry.Position, entry.Radius);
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

    for (size_t index = 0; index < touching.size(); ++index)
    {
        SpatialEntry const& entry = touching[index];
        int const side = node->Plane.Classify(entry.Position, entry.Radius);
        SpatialNode* child = node->Children[side];
        if (child != nullptr)
        {
            InsertSplit(child, &entry);
        }
        else
        {
            child = s_SpatialNodes.PushBack();
            node->Children[side] = child;
            child->AddEntry(entry);
            ++m_EntryCount;
        }
    }
    if (!beyond.empty())
    {
        SpatialNode* const child = s_SpatialNodes.PushBack();
        node->Children[BSP_BEYOND] = child;
        Build(child, beyond);
    }
    if (!behind.empty())
    {
        SpatialNode* const child = s_SpatialNodes.PushBack();
        node->Children[BSP_BEHIND] = child;
        Build(child, behind);
    }
}

// Approximate the frustum with a sphere based on the wider field of view.
// Retail: 0x063314c0
int CBspPartition::QueryFrustum(Geometry::Frustum const* frustum, SpatialQueryResult* result)
{
    // angleY unless it is (ordered) below angleX.
    float const angle = !(frustum->angleY < frustum->angleX) ? frustum->angleY : frustum->angleX;
    double const half = X87Tan((double)angle * 0.5) * frustum->distance;
    float radius;
    double offset;
    // Below or unordered takes this arm.
    if (!((double)frustum->distance >= half))
    {
        radius = (float)half;
        offset = frustum->distance;
    }
    else
    {
        double const r = (half * half + (double)frustum->distance * frustum->distance) /
                         ((double)frustum->distance + frustum->distance);
        radius = (float)r;
        offset = r;
    }
    Matrix const& m = frustum->xform.rotation;
    float const offsetX = (float)(m.e[0][2] * offset);
    double const offsetY = offset * m.e[1][2];
    float const offsetZ = (float)(m.e[2][2] * offset);
    Geometry::Sphere bounds;
    bounds.center.x = frustum->xform.translation.x - offsetX;
    bounds.center.y = (float)(frustum->xform.translation.y - offsetY);
    bounds.center.z = frustum->xform.translation.z - offsetZ;
    bounds.radius = radius;
    return QuerySphere(&bounds, result);
}

// Append strict overlaps, visiting the touching branch last at each split.
// Retail: 0x063315b0
int CBspPartition::QuerySphere(Geometry::Sphere const* sphere, SpatialQueryResult* result)
{
    s_SpatialQueryStatB = 0;
    s_SpatialQueryStatA = 0;
    SpatialNode* node = m_Root;
    while (node != nullptr)
    {
        if (!node->IsSplit())
        {
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                SpatialEntry const& slot = node->Slots[index];
                if (slot.Object == nullptr)
                {
                    break;
                }
                Vector const delta = Subtract(slot.Position, sphere->center);
                double const reach = (double)slot.Radius + sphere->radius;
                double const distSq = ((double)delta.x * delta.x + (double)delta.y * delta.y) +
                                      (double)delta.z * delta.z;
                if (reach * reach > distSq)
                {
                    result->Append(slot.Object);
                }
            }
            break;
        }
        double const s = Dot(sphere->center, node->Plane.Normal) - node->Plane.Distance;
        if (s > sphere->radius)
        {
            QuerySphereNode(node->Children[BSP_BEYOND], sphere, result);
        }
        else if (s < -(double)sphere->radius)
        {
            QuerySphereNode(node->Children[BSP_BEHIND], sphere, result);
        }
        else
        {
            QuerySphereNode(node->Children[BSP_BEYOND], sphere, result);
            QuerySphereNode(node->Children[BSP_BEHIND], sphere, result);
        }
        node = node->Children[BSP_TOUCHING];
    }
    return (int)result->Count;
}

// The recursive sphere test keeps coordinate differences in double precision.
// Retail: 0x06331730
void CBspPartition::QuerySphereNode(SpatialNode* node, Geometry::Sphere const* sphere, SpatialQueryResult* result)
{
    while (node != nullptr)
    {
        if (!node->IsSplit())
        {
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                SpatialEntry const& slot = node->Slots[index];
                if (slot.Object == nullptr)
                {
                    return;
                }
                // The differences stay unrounded on the x87 stack here.
                double const dx = (double)slot.Position.x - sphere->center.x;
                double const dy = (double)slot.Position.y - sphere->center.y;
                double const dz = (double)slot.Position.z - sphere->center.z;
                double const reach = (double)slot.Radius + sphere->radius;
                double const distSq = (dz * dz + dx * dx) + dy * dy;
                if (reach * reach > distSq)
                {
                    result->Append(slot.Object);
                }
            }
            return;
        }
        double const s = (((double)sphere->center.z * node->Plane.Normal.z +
                           (double)sphere->center.y * node->Plane.Normal.y) +
                          (double)node->Plane.Normal.x * sphere->center.x) - node->Plane.Distance;
        if (s > sphere->radius)
        {
            QuerySphereNode(node->Children[BSP_BEYOND], sphere, result);
        }
        else if (s < -(double)sphere->radius)
        {
            QuerySphereNode(node->Children[BSP_BEHIND], sphere, result);
        }
        else
        {
            QuerySphereNode(node->Children[BSP_BEYOND], sphere, result);
            QuerySphereNode(node->Children[BSP_BEHIND], sphere, result);
        }
        node = node->Children[BSP_TOUCHING];
    }
}

// Visit touching entries first. Ray length limits plane crossings only, so leaf hits
// can lie beyond the endpoint.
// Retail: 0x06330e70
int CBspPartition::QueryRay(SpatialRay const* ray, SpatialQueryResult* result)
{
    s_SpatialQueryStatB = 0;
    s_SpatialQueryStatA = 0;
    SpatialNode* const node = m_Root;
    if (node == nullptr)
    {
        return (int)result->Count;
    }

    if (!node->IsSplit())
    {
        for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
        {
            SpatialEntry const& slot = node->Slots[index];
            if (slot.Object == nullptr)
            {
                break;
            }
            Vector const delta = Subtract(slot.Position, ray->Origin);
            if (RayHitsEntry(ray, slot, delta, LengthX87(delta)))
            {
                result->Append(slot.Object);
            }
        }
        return (int)result->Count;
    }

    if (node->Children[BSP_TOUCHING] != nullptr)
    {
        QueryRayNode(node->Children[BSP_TOUCHING], ray, result);
    }
    Vector hit;
    int side = BSP_TOUCHING;
    if (!IntersectRayPlane(ray, &node->Plane, &hit, &side))
    {
        if (node->Children[side] != nullptr)
        {
            QueryRayNode(node->Children[side], ray, result);
        }
        return (int)result->Count;
    }

    int const other = side ^ BSP_OPPOSITE_SIDE_MASK;
    if (node->Children[side] != nullptr)
    {
        // The near side up to the hit point.
        SpatialRay nearRay;
        nearRay.Origin = ray->Origin;
        nearRay.Direction = ray->Direction;
        Vector const toHit = Subtract(hit, ray->Origin);
        nearRay.Length = (float)(std::sqrt(((double)toHit.z * toHit.z +
                                                    (double)toHit.x * toHit.x) +
                                                   (double)toHit.y * toHit.y));
        QueryRayNode(node->Children[side], &nearRay, result);
    }
    if (node->Children[other] == nullptr)
        return (int)result->Count;

    // The far side from the hit point, with the full length again.
    SpatialRay farRay;
    farRay.Origin = hit;
    farRay.Direction = ray->Direction;
    farRay.Length = ray->Length;
    QueryRayNode(node->Children[other], &farRay, result);
    return (int)result->Count;
}

// Shorten the near ray at the split. The far ray starts there with the full incoming length.
// Retail: 0x063311e0
void CBspPartition::QueryRayNode(SpatialNode* node, SpatialRay const* ray, SpatialQueryResult* result)
{
    while (node != nullptr)
    {
        if (!node->IsSplit())
        {
            for (int index = 0; index < BSP_LEAF_CAPACITY; ++index)
            {
                SpatialEntry const& slot = node->Slots[index];
                if (slot.Object == nullptr)
                {
                    return;
                }
                Vector const delta = Subtract(slot.Position, ray->Origin);
                double const dist = std::sqrt(((double)delta.y * delta.y + (double)delta.z * delta.z) +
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
            QueryRayNode(node->Children[BSP_TOUCHING], ray, result);
        }
        double const s = Dot(ray->Origin, node->Plane.Normal) - node->Plane.Distance;
        double const dn = ((double)ray->Direction.z * node->Plane.Normal.z +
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
        if (!(den < MIN_RAY_APPROACH))
        {
            t = (float)(num / den);
            crosses = !(t < 0.0f) && !(t > ray->Length);
        }
        if (!crosses)
        {
            node = node->Children[side];
            continue;
        }

        Vector const hit = AddVectors(ray->Origin, Scale(ray->Direction, t));
        int const other = side ^ BSP_OPPOSITE_SIDE_MASK;
        SpatialNode* const nearChild = node->Children[side];
        if (nearChild != nullptr)
        {
            // Unrounded differences on the x87 stack; only the length is stored.
            double const dx = (double)hit.x - ray->Origin.x;
            double const dy = (double)hit.y - ray->Origin.y;
            double const dz = (double)hit.z - ray->Origin.z;
            SpatialRay nearRay;
            nearRay.Origin = ray->Origin;
            nearRay.Direction = ray->Direction;
            nearRay.Length = (float)(std::sqrt((dz * dz + dx * dx) + dy * dy));
            QueryRayNode(nearChild, &nearRay, result);
        }
        SpatialNode* const farChild = node->Children[other];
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

// "QuadTree" is compared but has no partition behind it: it returns null like an unknown
// name.
// Retail: 0x0632e9f0
ISpatialPartition* __cdecl NewSpatial(char const* type)
{
    if (CallDacomStricmp(type, "BSP") == 0)
    {
        return new CBspPartition();
    }
    if (CallDacomStricmp(type, "Linear") == 0)
    {
        return new CLinearPartition();
    }
    CallDacomStricmp(type, "QuadTree");
    return nullptr;
}
