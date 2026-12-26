// Phantoms: invisible bodies that tell a listener which objects enter and leave them.
//
// Other files only have pointers to a CPhantom.
//
// Retail: Common.dll, struct PhySys::Phantom.

#include "PhySysInternal.h"
#include "HullSurfaces.h"
#include "Common/Hierarchy.h"
#include "Math/VectorX87.h"
#include "IVP/ivp_phantom.h"
#include "ivp_utility/ivp_core_trap.h"
#include "ivp_utility/ivp_malloc.h"

#include <algorithm>

using namespace CmnPhySys;

namespace
{
    // FlagsHi of a static body.
    constexpr uint32_t START_STATIC = 1;
    constexpr float MIN_NORMIZE_LENGTH_SQ = 1e-10f;
    // A face with a smaller denominator is degenerate.
    constexpr float DEGENERATE_FACE_DENOM = 1e-5f;
} // namespace

namespace PhySys
{
    struct CPhantom : public IVP_Listener_Set_Active<IVP_Real_Object>  // retail: Phantom
    {
        CPhantom()
            : Body(nullptr)
            , Surface(nullptr)
            , SurfaceManager(nullptr)
            , Listener(nullptr)
            , Owner(nullptr)
        {
        }

        ~CPhantom();

        void element_added(IVP_U_Set_Active<IVP_Real_Object>* set, IVP_Real_Object* elem) override;
        void element_removed(IVP_U_Set_Active<IVP_Real_Object>* set, IVP_Real_Object* elem) override;
        void pset_is_going_to_be_deleted(IVP_U_Set_Active<IVP_Real_Object>* set) override;

        void ConvertToPhantom(const PhantomParms& parms);

        IVP_Real_Object* Body;
        IVP_Compact_Surface* Surface;               // owned, only for a box
        IVP_SurfaceManager_Polygon* SurfaceManager; // owned, for a box or a part
        CObjectCB* Listener;
        CObject* Owner;                             // set by AttachPhantom
    };
}

PhySys::CPhantom::~CPhantom()
{
    if (Body != nullptr)
        PhySys_DeleteBody(Body);
    if (Surface != nullptr)
        ivp_free_aligned(Surface);
    delete SurfaceManager;
}

// Retail: 0x0628aa70
void PhySys::CPhantom::element_added(IVP_U_Set_Active<IVP_Real_Object>* /*Set*/, IVP_Real_Object* elem)
{
    if (Listener == nullptr)
        return;
    CObject* const client = static_cast<CObject*>(elem->client_data);
    if (client == nullptr)
        return;
    Listener->Added(client);
}

// Retail: 0x0628aa90
void PhySys::CPhantom::element_removed(IVP_U_Set_Active<IVP_Real_Object>* /*Set*/, IVP_Real_Object* elem)
{
    if (Listener == nullptr)
        return;
    CObject* const client = static_cast<CObject*>(elem->client_data);
    if (client == nullptr)
        return;
    Listener->Deleted(client);
}

// Retail: 0x0628aab0
void PhySys::CPhantom::pset_is_going_to_be_deleted(IVP_U_Set_Active<IVP_Real_Object>* /*Set*/)
{
    Listener = nullptr;
}

void PhySys::CPhantom::ConvertToPhantom(const PhantomParms& parms)
{
    IVP_Template_Phantom phantomTemplate;
    phantomTemplate.manage_intruding_objects = 1;
    phantomTemplate.client_data = (void*)(uintptr_t)parms.ResolveCompoundMindists;
    Body->convert_to_phantom(&phantomTemplate);

    CObjectCB* const listener = parms.Listener;
    if (listener != nullptr)
    {
        Listener = listener;
        Body->controller_phantom->set_of_objects->listeners.Add(this);
    }
}

namespace CmnPhySys
{
    // 1 without a phantom, else 0.
    // Retail: 0x0628b740
    int PhySys_GetPhantomPosition(PhySys::CPhantom* phantom, Vector* outPosition)
    {
        if (phantom == nullptr)
            return 1;
        IVP_U_Quat rotation;
        IVP_U_Point position;
        phantom->Body->calc_at_time_AT(&rotation, &position);
        outPosition->x = position.x;
        outPosition->y = position.y;
        outPosition->z = position.z;
        return 0;
    }

    // 1 without a phantom, else 0. The orientation stays.
    // Retail: 0x0628b6e0
    int PhySys_SetPhantomPosition(PhySys::CPhantom* phantom, const Vector* newPosition)
    {
        if (phantom == nullptr)
            return 1;
        IVP_Real_Object* const body = phantom->Body;
        IVP_U_Point target;
        target.set(newPosition->x, newPosition->y, newPosition->z);
        IVP_U_Quat rotation;
        IVP_U_Point position;
        body->calc_at_time_AT(&rotation, &position);
        body->beam_object_to_new_position(&rotation, &target, 0);
        return 0;
    }
}

// halfExtents is half the size of the box.
// Retail: 0x0628aac0
int __cdecl PhySys::CreatePhantom(const PhantomParms& parms, const Vector& halfExtents, CPhantom*& outPhantom)
{
    IVP_RealObjectConstructionTemplate bodyTemplate;
    bodyTemplate.set_short_name(parms.Name);
    bodyTemplate.FlagsHi = parms.PhysicalUnmoveable;

    // The system must exist, see PhySys_FindSystem.
    const CPhysicalSystem& system = PhySys_FindSystem(parms.SystemID);

    CPhantom* const newPhantom = new CPhantom();

    newPhantom->Surface = CreateBoxSurface(halfExtents);
    newPhantom->SurfaceManager = new IVP_SurfaceManager_Polygon(newPhantom->Surface);

    IVP_U_Point position;
    position.set(parms.Position.x, parms.Position.y, parms.Position.z);

    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(parms.Orientation, rotation);

    bodyTemplate.Material = g_PhySysMaterial;

    newPhantom->Body = system.Environment->create_polygon(newPhantom->SurfaceManager, &bodyTemplate,
                                                          &rotation, &position);

    newPhantom->ConvertToPhantom(parms);

    outPhantom = newPhantom;
    return 0;
}

// Retail: 0x0628b0a0
int __cdecl PhySys::CreatePhantom(const PhantomParms& parms, float radius, CPhantom*& outPhantom)
{
    IVP_RealObjectConstructionTemplate bodyTemplate;
    bodyTemplate.set_short_name(parms.Name);
    bodyTemplate.FlagsHi = parms.PhysicalUnmoveable;

    // The system must exist, see PhySys_FindSystem.
    CPhysicalSystem& system = PhySys_FindSystem(parms.SystemID);

    CPhantom* const newPhantom = new CPhantom();

    newPhantom->Body = system.CreateBallBody(parms.Position, parms.Orientation, radius, &bodyTemplate);

    newPhantom->ConvertToPhantom(parms);

    outPhantom = newPhantom;
    return 0;
}

// The phantom uses the surface of the part, which must outlive it.
// Retail: 0x0628b200
int __cdecl PhySys::CreatePhantom(const PhantomParms& parms, const PhyArch::Part& part,
                                   CPhantom*& outPhantom)
{
    // A part without a surface gives 1 and a null phantom.
    if (part.Surface == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__, "Failed to create Phantom surface.");
        outPhantom = nullptr;
        return 1;
    }

    CPhantom* const newPhantom = new CPhantom();

    IVP_RealObjectConstructionTemplate bodyTemplate;
    bodyTemplate.set_short_name(parms.Name);
    bodyTemplate.FlagsHi = parms.PhysicalUnmoveable;

    // The system must exist, see PhySys_FindSystem.
    const CPhysicalSystem& system = PhySys_FindSystem(parms.SystemID);

    newPhantom->SurfaceManager = new IVP_SurfaceManager_Polygon(part.Surface);

    IVP_U_Point position;
    position.set(parms.Position.x, parms.Position.y, parms.Position.z);

    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(parms.Orientation, rotation);

    bodyTemplate.Material = g_PhySysMaterial;

    newPhantom->Body = system.Environment->create_polygon(newPhantom->SurfaceManager, &bodyTemplate,
                                                          &rotation, &position);

    newPhantom->ConvertToPhantom(parms);

    outPhantom = newPhantom;
    return 0;
}

// Retail: 0x0628b440
void __cdecl PhySys::DestroyPhantom(CPhantom* phantom)
{
    if (phantom == nullptr)
        return;

    auto& listeners = phantom->Body->controller_phantom->set_of_objects->listeners;
    if (listeners.Contains(phantom))
        listeners.RemoveElement(phantom);

    // Without DetachPhantom, because the body needs no core of its own any more.
    if (phantom->Owner != nullptr)
        phantom->Owner->Phantoms.remove(phantom);

    delete phantom;
}

// The phantom moves with the object from now on.
// Retail: 0x0628b560
int __cdecl PhySys::AttachPhantom(CObject* object, CPhantom* phantom)
{
    if (phantom == nullptr)
        return 1;

    IVP_U_Quat phantomRotation;
    IVP_U_Point phantomPosition;
    phantom->Body->calc_at_time_AT(&phantomRotation, &phantomPosition);

    const double dx = (double)(object->GetPosition().x) - phantomPosition.x;
    const double dy = (double)(object->GetPosition().y) - phantomPosition.y;
    const double dz = (double)(object->GetPosition().z) - phantomPosition.z;
    const float distance = (float)(sqrt((dz * dz + dy * dy) + dx * dx));

    IVP_Merge_Object_Into_Core(object->BodyPtr, phantom->Body, distance);

    object->Phantoms.push_back(phantom);
    phantom->Owner = object;
    return 0;
}

// The phantom keeps its Owner.
// Retail: 0x0628b610
int __cdecl PhySys::DetachPhantom(CPhantom* phantom)
{
    if (phantom == nullptr)
        return 1;

    IVP_RealObjectConstructionTemplate bodyTemplate;
    bodyTemplate.set_short_name(phantom->Owner->BodyPtr->name);
    bodyTemplate.FlagsHi = START_STATIC;
    bodyTemplate.Material = g_PhySysMaterial;

    // The phantom can be detached already.
    phantom->Owner->Phantoms.remove(phantom);

    IVP_Split_Object_From_Core(phantom->Body, &bodyTemplate);
    return 0;
}

// Retail: 0x0628b510
bool __cdecl PhySys::GetCollisionStatePhantom(const CPhantom* phantom)
{
    if (phantom == nullptr)
        return false;
    const IVP_Real_Object* const body = phantom->Body;
    if (body == nullptr)
        return false;
    return (body->flags & IVP_Real_Object::COLLISION_DETECTION_MASK) != 0;
}

// Retail: 0x0628b540
void __cdecl PhySys::SetCollisionStatePhantom(CPhantom* phantom, bool enable)
{
    if (phantom == nullptr)
        return;
    phantom->Body->enable_collision_detection(enable);
}

namespace
{
    // Retail: 0x0628be40
    double PhySys_Vec3Dot(const Vector& a, const Vector& b)
    {
        return ((double)b.z * a.z + (double)b.y * a.y) + (double)b.x * a.x;
    }
} // namespace

// dst = a + b * scale.
// Retail: 0x0628be60
void CmnPhySys::PhySys_Vec3AddMul(Vector& dst, const Vector& a, const Vector& b, float scale)
{
    const float rx = (float)((double)scale * b.x + a.x);
    const float ry = (float)((double)scale * b.y + a.y);
    const float rz = (float)((double)scale * b.z + a.z);
    dst.x = rx;
    dst.y = ry;
    dst.z = rz;
}

namespace
{
    // dst can be a or b.
    // Retail: 0x0628bed0
    void PhySys_Vec3Cross(Vector& dst, const Vector& a, const Vector& b)
    {
        const double rz = (double)a.x * b.y - (double)a.y * b.x;
        const double ry = (double)b.x * a.z - (double)a.x * b.z;
        const double rx = (double)a.y * b.z - (double)a.z * b.y;
        dst.x = (float)rx;
        dst.y = (float)ry;
        dst.z = (float)rz;
    }

    // False if v is too short. Not the normize() of ivp_math.h: that one tests with >.
    // Retail: 0x06347ef0
    bool PhySys_Vec3Normize(Vector& v)
    {
        const double quadLen = ((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z;
        if (quadLen < MIN_NORMIZE_LENGTH_SQ)
            return false;
        const double inv = 1.0 / sqrt(quadLen);
        v.x = (float)(inv * v.x);
        v.y = (float)(inv * v.y);
        v.z = (float)(inv * v.z);
        return true;
    }

    // Retail: 0x0628bf10
    void PhySys_Vec3CrossNormalize(Vector& dst, const Vector& a, const Vector& b)
    {
        PhySys_Vec3Cross(dst, a, b);
        PhySys_Vec3Normize(dst);
    }

    // The point between a and b that is nearest to p.
    // Retail: 0x0628bf80
    void PhySys_ClosestPointOnSegment(const Vector& p, const Vector& a, const Vector& b, Vector& out)
    {
        const float dyF = (float)((double)a.y - p.y);
        const double dz = (double)a.z - p.z;
        const double dx = (double)a.x - p.x;
        const float exF = (float)((double)b.x - a.x);
        const float eyF = (float)((double)b.y - a.y);
        const double ez = (double)b.z - a.z;
        const float ezF = (float)ez;

        const double s = (dz * ez + (double)eyF * dyF) + (double)exF * dx;
        const double l = ((double)ezF * ezF + (double)eyF * eyF) + (double)exF * exF;
        double t = -(s / l);
        if (t < 0.0f)
            t = 0.0f;
        else if (t > 1.0f)
            t = 1.0f;

        const float outY = (float)((double)eyF * t + a.y);
        const float outZ = (float)((double)ezF * t + a.z);
        const float outX = (float)((double)exF * t + a.x);
        out.y = outY;
        out.z = outZ;
        out.x = outX;
    }
} // namespace

// The values of IVP_Synapse_Real::status.
enum PhySysSynapseFeature
{
    PHY_SYS_SYNAPSE_VERTEX = 0,
    PHY_SYS_SYNAPSE_EDGE   = 1,
    PHY_SYS_SYNAPSE_FACE   = 2,
    PHY_SYS_SYNAPSE_BALL   = 3
};

namespace
{
    // From the space of the slot into world space.
    void PhySys_SlotPointToWorld(IVP_NarrowPhaseCacheSlot* slot,
                                  const IVP_U_Float_Point* localPoint, Vector& outWorld)
    {
        IVP_U_Point local;
        local.set(localPoint->X, localPoint->Y, localPoint->Z);
        IVP_U_Point world;
        slot->transform_slot_to_world_space(&local, &world);
        outWorld = {world.x, world.y, world.z};
    }

    // out stays as it is for a degenerate triangle.
    void ClosestPointOnTriangle(const Vector& queryPos, const Vector& v0, const Vector& v1,
                                const Vector& v2, Vector& out)
    {
        const Vector edge0 = v1 - v0;
        const Vector edge1 = v2 - v0;

        Vector normal;
        PhySys_Vec3CrossNormalize(normal, edge1, edge0);
        Vector tangent;
        PhySys_Vec3Cross(tangent, normal, edge1);

        const double denom = PhySys_Vec3Dot(edge0, tangent);
        if (denom > -DEGENERATE_FACE_DENOM && denom < DEGENERATE_FACE_DENOM)
            return;

        const float invDenom = (float)(1.0 / denom);

        const Vector queryMinusV0 = queryPos - v0;

        // The weights of v1 and v2.
        const float weightV1 = (float)(PhySys_Vec3Dot(queryMinusV0, tangent) * invDenom);
        Vector crossQE0;
        PhySys_Vec3Cross(crossQE0, queryMinusV0, edge0);
        const float weightV2 = (float)(PhySys_Vec3Dot(normal, crossQE0) * invDenom);

        // The query point projected onto the face.
        out = v0 * (float)((1.0 - weightV1) - weightV2);
        PhySys_Vec3AddMul(out, out, v1, weightV1);
        PhySys_Vec3AddMul(out, out, v2, weightV2);

        const bool outside = (weightV1 < 0.0f) || (weightV1 > 1.0f) ||
                              (weightV2 < 0.0f) || (weightV2 > 1.0f) ||
                              (((double)weightV2 + weightV1) > 1.0f);
        if (!outside)
            return;

        // The nearest point on the three edges, measured from the projection and not from the
        // query point.
        Vector candV0V1;
        Vector candV0V2;
        Vector candV1V2;
        PhySys_ClosestPointOnSegment(out, v0, v1, candV0V1);
        PhySys_ClosestPointOnSegment(out, v0, v2, candV0V2);
        PhySys_ClosestPointOnSegment(out, v1, v2, candV1V2);

        const float distV0V1Sq = (float)LengthSquaredX87(out - candV0V1);
        const float distV0V2Sq = (float)LengthSquaredX87(out - candV0V2);
        const double distV1V2Sq = LengthSquaredX87(out - candV1V2);

        // Only NaN gets to the last branch.
        if (distV0V1Sq <= distV0V2Sq && distV0V1Sq <= distV1V2Sq)
            out = candV0V1;
        else if (distV0V2Sq <= distV0V1Sq && distV0V2Sq <= distV1V2Sq)
            out = candV0V2;
        else if (distV1V2Sq <= distV0V1Sq)
            out = candV1V2;
        else
            IVP_CoreTrap();
    }

    // The point on a corner, edge, face or ball that is nearest to the query point, in world space.
    // A degenerate face leaves out as it is.
    // Retail: 0x0628b7a0
    void PhySys_CalcClosestPointOnSynapse(const Vector& queryPos, const IVP_Synapse_Real* syn, Vector& out)
    {
        IVP_Real_Object* const object = syn->l_obj;

        // Must be released before the return.
        IVP_NarrowPhaseCacheSlot* const slot = object->ResolveNarrowPhaseCacheSlot();

        switch ((int)syn->status)
        {
        case PHY_SYS_SYNAPSE_VERTEX:
        {
            const IVP_Compact_Edge* const edge =
                syn->edge;
            const IVP_Compact_Ledge* const ledge = edge->GetCompactLedge();
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(edge), out);
            break;
        }

        case PHY_SYS_SYNAPSE_EDGE:
        {
            const IVP_Compact_Edge* const edge =
                syn->edge;
            const IVP_Compact_Ledge* const ledge = edge->GetCompactLedge();

            Vector a;
            Vector b;
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(edge), a);
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(edge->GetOppositeEdge()), b);

            const Vector aMinusQuery = a - queryPos;
            const Vector dir = b - a;

            const float numF = (float)(PhySys_Vec3Dot(aMinusQuery, dir));
            const double t = -((double)numF / PhySys_Vec3Dot(dir, dir));
            float tf = (float)t;
            if (t < 0.0 || tf > 1.0f)
            {
                const float oldTF = tf;
                tf = 0.0f;
                if (oldTF >= 0.0f)
                    tf = 1.0f;
            }

            PhySys_Vec3AddMul(out, a, dir, tf);
            break;
        }

        case PHY_SYS_SYNAPSE_FACE:
        {
            const IVP_Compact_Edge* const edge =
                syn->edge;
            const IVP_Compact_Ledge* const ledge = edge->GetCompactLedge();
            const IVP_Compact_Triangle* const tri = edge->GetCompactTriangle();

            Vector v0;
            Vector v1;
            Vector v2;
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(tri->GetEdge(0)), v0);
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(tri->GetEdge(1)), v1);
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(tri->GetEdge(2)), v2);

            ClosestPointOnTriangle(queryPos, v0, v1, v2, out);
            break;
        }

        case PHY_SYS_SYNAPSE_BALL:
        {
            // The point on the ball that faces the query point.
            const IVP_Core* const core = object->core;
            Vector center;
            center.x = core->MWorldFCore.vv.k[0];
            center.y = core->MWorldFCore.vv.k[1];
            center.z = core->MWorldFCore.vv.k[2];

            out = center;

            Vector dir = out - queryPos;
            PhySys_Vec3Normize(dir);

            const float radius = object->get_upper_limit_radius();
            PhySys_Vec3AddMul(out, out, dir, -radius);
            break;
        }

        default:
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: PhySys::CalcClosestPointOnSynapse(): Unknown IVP_Synapse type (%d).",
                  __FILE__, __LINE__, (int)syn->status);
            out = {0.0f, 0.0f, 0.0f};
            break;
        }

        object->ReleaseNarrowPhaseCacheSlot(slot);
    }
} // namespace

// The point of an object in a spherical phantom that is nearest to its centre. typeMask and
// excludedIDs are for the root of the object.
// Retail: 0x0628c080
bool __cdecl PhySys::GetClosestPhantomIntruderPos(const CPhantom* phantom, unsigned typeMask,
                                                    const std::vector<WorldObjectID>& excludedIDs,
                                                    CSimple*& outObject, Vector& outPos)
{
    // Without a result outObject and outPos stay as they are.
    if (phantom == nullptr)
        return false;
    const IVP_Real_Object* const body = phantom->Body;
    if (body->object_type != IVP_BALL)
        return false;

    IVP_U_Point queryPoint;
    body->get_core_position_ws(&queryPoint);
    Vector queryPos;
    queryPos.x = queryPoint.x;
    queryPos.y = queryPoint.y;
    queryPos.z = queryPoint.z;

    const IVP_Controller_Phantom* const controller = body->controller_phantom;
    float bestDistSq = FLT_MAX;
    for (int slot = controller->mindist_set.SizeMm; slot >= 0; --slot)
    {
        const IVP_Mindist_Base* const mindist =
            static_cast<IVP_Mindist_Base*>(controller->mindist_set.Elems[slot].Elem);
        if (mindist == nullptr)
            continue;

        const IVP_Synapse_Real* synapse = &mindist->synapse[0];
        if (synapse->l_obj == body)
            synapse = &mindist->synapse[1];

        const IVP_Real_Object* const intruder = synapse->l_obj;
        if (intruder->controller_phantom != nullptr)
            continue;

        CObject* const root = GetRoot(static_cast<CObject*>(intruder->client_data));
        if (root == nullptr)
            continue;
        if (!IsObjectClass(root, CObject::CLASS_SIMPLE))
            continue;
        CSimple* const simple = static_cast<CSimple*>(root);
        if ((simple->GetType() & typeMask) == 0)
            continue;
        if (std::find(excludedIDs.begin(), excludedIDs.end(), simple->GetID()) != excludedIDs.end())
            continue;

        Vector closest;
        PhySys_CalcClosestPointOnSynapse(queryPos, synapse, closest);

        const double dx = (double)closest.x - queryPos.x;
        const double dy = (double)closest.y - queryPos.y;
        const double dz = (double)closest.z - queryPos.z;
        const double distSq = (dy * dy + dz * dz) + dx * dx;

        if (distSq < bestDistSq)
        {
            bestDistSq = (float)distSq;
            outPos = closest;
            outObject = simple;
        }
    }

    return bestDistSq < FLT_MAX;
}
