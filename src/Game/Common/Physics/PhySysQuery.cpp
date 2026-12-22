// Reads and changes the body of an object: mass, damping, speed, impulses, collisions and radius.
// Also the searches along rays and in spheres.
//
// Retail: Common.dll, Common\physys.cpp and Common\PhyObj.cpp.

#include "PhySysInternal.h"
#include "Common/RemotePhysics.h"
#include "Common/PhyCollisionStateManager.h"
#include "Decomp/BitCast.h"
#include "ivp_utility/ivp_core_trap.h"
#include "X86Math/X86Math.h"

using namespace CmnPhySys;

// Constants local to this file.
namespace
{
    constexpr uint32_t HULL_FLAG_MASK = 0xffu;
    constexpr uint32_t USE_HULL = 1u;
    // In metres.
    constexpr double MIN_BEAM_TRACE_LENGTH = 0.0001;
} // namespace

// An object can be without a body. A query then returns 0, and a change does nothing.

// change_mass also changes the inertia, so the old one is written back.
// Retail: 0x062841c0
void __cdecl PhySys::SetMass(CObject* object, float mass)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_Core* const core = object->BodyPtr->core;
    Vector const savedInertia = core->RotInertia;
    object->BodyPtr->change_mass(mass);
    object->BodyPtr->core->set_rotation_inertia(&savedInertia);
}

// Retail: 0x06284220
float __cdecl PhySys::GetMass(CObject const* object)
{
    if (object->BodyPtr == nullptr)
        return 0.0f;
    return object->BodyPtr->core->Mass;
}

// Retail: 0x06284240
void __cdecl PhySys::SetMomentOfInertia(CObject* object, Vector const& inertia)
{
    if (object->BodyPtr == nullptr)
        return;
    Vector const copy = inertia;
    object->BodyPtr->core->set_rotation_inertia(&copy);
}

// Retail: 0x06284290
Vector __cdecl PhySys::GetMomentOfInertia(CObject const* object)
{
    Vector result = {0.0f, 0.0f, 0.0f};
    if (object->BodyPtr == nullptr)
        return result;
    IVP_Core const* const core = object->BodyPtr->core;
    result.x = core->RotInertia.x;
    result.y = core->RotInertia.y;
    result.z = core->RotInertia.z;
    return result;
}

// Retail: 0x06285570
void __cdecl PhySys::GetDamping(CObject const* object, float& outLinear, Vector& outAngular)
{
    if (object->BodyPtr == nullptr)
    {
        outLinear = 0.0f;
        outAngular = {0.0f, 0.0f, 0.0f};
        return;
    }
    IVP_Core const* const core = object->BodyPtr->core;
    outLinear = core->SpeedDamp;
    outAngular.x = core->RotSpeedDamp.x;
    outAngular.y = core->RotSpeedDamp.y;
    outAngular.z = core->RotSpeedDamp.z;
}

// Retail: 0x062855c0
void __cdecl PhySys::SetDamping(CObject* object, float linear, Vector const& angular)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_Core* const core = object->BodyPtr->core;
    core->SpeedDamp = linear;
    core->RotSpeedDamp.x = angular.x;
    core->RotSpeedDamp.y = angular.y;
    core->RotSpeedDamp.z = angular.z;
    core->CenterOfMassX = 0.0f;
}

// In multiplayer a remote controller has a velocity of its own.
// Retail: 0x062857f0
Vector __cdecl PhySys::GetVelocity(CObject const* object)
{
    Vector result = {0.0f, 0.0f, 0.0f};

    if (!SinglePlayer())
    {
        IVP_Controller* const rc = object->GolemController;
        if (rc != nullptr)
        {
            CRemotePhysicsController* const remote = dynamic_cast<CRemotePhysicsController*>(rc);
            if (remote != nullptr)
                return remote->GetVelocity();
        }
    }

    IVP_Real_Object const* const body = object->BodyPtr;
    if (body != nullptr)
    {
        result.x = body->core->Speed.x;
        result.y = body->core->Speed.y;
        result.z = body->core->Speed.z;
    }
    return result;
}

// Retail: 0x06285740
void __cdecl PhySys::AddToVelocity(CObject* object, Vector const& delta)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_U_Point speedWs;
    speedWs.set(delta.x, delta.y, delta.z);
    object->BodyPtr->async_add_speed_object_ws(&speedWs);
}

// Retail: 0x062857a0
Vector __cdecl PhySys::GetAngularVelocityOS(CObject const* object)
{
    Vector result = {0.0f, 0.0f, 0.0f};
    if (object->BodyPtr == nullptr)
        return result;
    IVP_Core const* const core = object->BodyPtr->core;
    result.x = core->RotSpeed.x;
    result.y = core->RotSpeed.y;
    result.z = core->RotSpeed.z;
    return result;
}

// Retail: 0x06285770
void __cdecl PhySys::AddToAngularVelocityOS(CObject* object, Vector const& delta)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_U_Point rotSpeedCs;
    rotSpeedCs.set(delta.x, delta.y, delta.z);
    object->BodyPtr->async_add_rot_speed_object_cs(&rotSpeedCs);
}

// Retail: 0x06285630
void __cdecl PhySys::AddImpulseAtPoint(CObject* object, Vector const& impulse, Vector const& point)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_U_Point impulseWs;
    impulseWs.set(impulse.x, impulse.y, impulse.z);
    IVP_U_Point pointWs;
    pointWs.set(point.x, point.y, point.z);
    object->BodyPtr->async_push_object_ws(&pointWs, &impulseWs);
}

// Retail: 0x06285680
void __cdecl PhySys::LinearImpulse(CObject* object, Vector const& direction, float magnitude)
{
    if (object->BodyPtr == nullptr)
        return;
    Vector const copy = direction;
    object->BodyPtr->core->push_core_linear(&copy, magnitude);
}

// Retail: 0x062856c0
void __cdecl PhySys::AngularImpulse(CObject* object, Vector const& axis, float magnitude)
{
    if (object->BodyPtr == nullptr)
        return;
    Vector const copy = axis;
    object->BodyPtr->core->push_core_angular_ws(&copy, magnitude);
}

// Retail: 0x06285700
void __cdecl PhySys::AngularImpulseOS(CObject* object, Vector const& axis, float magnitude)
{
    if (object->BodyPtr == nullptr)
        return;
    Vector const copy = axis;
    object->BodyPtr->core->push_core_angular_cs(&copy, magnitude);
}

// Retail: 0x06285620
void __cdecl PhySys::Wakeup(CObject* object)
{
    if (object->BodyPtr == nullptr)
        return;
    object->BodyPtr->EnsureInSimulation();
}

// Also true while a phantom prevents contact.
// Retail: 0x062858c0
bool __cdecl PhySys::GetCollisionState(CObject const* object)
{
    if (object->BodyPtr == nullptr)
        return false;
    return object->CollisionStateMgr->GetDesiredCollisionState();
}

// Retail: 0x062858e0
void __cdecl PhySys::SetCollisionState(CObject* object, bool enable)
{
    if (object->BodyPtr == nullptr)
        return;
    object->CollisionStateMgr->EnableCollisions(enable, true);
}

// Retail: 0x06284e10
char const* __cdecl PhySys::GetCollisionGroup(CObject const* object)
{
    if (object->BodyPtr == nullptr)
        return "";
    return object->BodyPtr->name;
}

// Retail: 0x06284e20
void __cdecl PhySys::SetCollisionGroup(CObject* object, char const* const group)
{
    IVP_Real_Object* const body = object->BodyPtr;
    if (body == nullptr)
        return;
    SafeStrcpy(body->name, (int)sizeof(body->name), group);
    object->BodyPtr->recheck_collision_filter();
}

// Retail: 0x06284570
Vector __cdecl PhySys::GetCenterOfMass(CObject const* object)
{
    if (object->BodyPtr == nullptr)
        return object->GetPosition();

    IVP_U_Matrix world;
    object->BodyPtr->get_m_world_f_object_AT(&world);

    Vector result;
    IVP_SurfaceManager* const manager = object->SurfaceManager;
    if (manager == nullptr)
    {
        result.x = world.vv.k[0];
        result.y = world.vv.k[1];
        result.z = world.vv.k[2];
        return result;
    }

    float center[3];
    manager->get_mass_center(center);

    // Guns aim at this position, so the rounding stays.
    IVP_U_Point const* const rows = world.rows;
    double const x0 = (double)(rows[0].k[0]) * center[0];
    double const y0 = (double)(rows[1].k[0]) * center[0];
    float const z0 = (float)((double)(rows[2].k[0]) * center[0]);
    float const x1 = (float)((double)(rows[0].k[1]) * center[1] + x0);
    float const y1 = (float)((double)(rows[1].k[1]) * center[1] + y0);
    double const z1 = (double)(rows[2].k[1]) * center[1] + z0;
    result.x = (float)((double)(rows[0].k[2]) * center[2] + x1 + world.vv.k[0]);
    result.y = (float)((double)(rows[1].k[2]) * center[2] + y1 + world.vv.k[1]);
    result.z = (float)((double)(rows[2].k[2]) * center[2] + z1 + world.vv.k[2]);
    return result;
}

// Helpers local to this file.
namespace
{
    // False without a body. A phantom gives true but leaves outRadius as it is.
    // Retail: 0x062842e0
    bool PhySys_GetBodyRadius(CObject const* object, float* outRadius)
    {
        IVP_Real_Object* const body = object->BodyPtr;
        if (body == nullptr)
            return false;
        if (body->controller_phantom != nullptr)
            return true;

        float shapeRadius = 0.0f;
        if (body->object_type == IVP_POLYGON)
        {
            float massCenter[3];
            float radiusDeviation;
            object->SurfaceManager->get_mass_center(massCenter);
            object->SurfaceManager->get_radius_and_radius_dev_to_given_center(massCenter, &shapeRadius,
                                                                              &radiusDeviation);
        }
        else if (body->object_type == IVP_BALL)
        {
            IVP_U_Point const& shift = body->shift_core_f_object;
            double const x = shift.k[0];
            double const y = shift.k[1];
            double const z = shift.k[2];
            shapeRadius = (float)(sqrt((x * x + y * y) + z * z));
        }
        else
        {
            IVP_CoreTrap();
        }

        *outRadius = (float)((double)body->extra_radius + shapeRadius);
        return true;
    }

    float PhySys_GetChildrenRadius(Vector const& center, CObject const* owner, long instance,
                                   bool includeChildren, uint32_t useHullSlot);

    // The low byte of useHullSlot is the hull flag, and all its bits are the first value of the
    // radius. An object that sets no radius, such as a phantom, keeps this value: almost 0 for the
    // first object, the bits of an address for its children.
    // Retail: 0x06284390
    float PhySys_GetRadius(CObject const* object, bool includeChildren, uint32_t useHullSlot, Vector& outCenter)
    {
        if (object->BodyPtr == nullptr)
        {
            outCenter = object->GetPosition();
            return 0.0f;
        }

        float radius;
        BitCopy(radius, useHullSlot);
        uint32_t objectSlot = (uint32_t)(uintptr_t)object; // hull flag of the children
        switch (object->PhysicsControlMode)
        {
        case PhySys::ANIM_TECHNIQUE_NONE:
            if (!object->Phantoms.empty())
            {
                PhySys_GetBodyRadius(object, &radius);
                objectSlot = (objectSlot & ~HULL_FLAG_MASK) | USE_HULL;
            }
            else
            {
                radius = object->BodyPtr->get_upper_limit_radius();
                objectSlot &= ~HULL_FLAG_MASK;
            }
            break;
        case PhySys::ANIM_TECHNIQUE_GOLEM:
            if (includeChildren)
                radius = object->BodyPtr->get_upper_limit_radius();
            else
                radius = 0.0f;
            objectSlot &= ~HULL_FLAG_MASK;
            break;
        case PhySys::ANIM_TECHNIQUE_MERGED:
            if ((uint8_t)useHullSlot != 0)
            {
                PhySys_GetBodyRadius(object, &radius);
                objectSlot = (objectSlot & ~HULL_FLAG_MASK) | USE_HULL;
            }
            else
            {
                radius = 0.0f;
                objectSlot &= ~HULL_FLAG_MASK;
            }
            break;
        default:
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                  "PhySys::GetRadiusR(): Unknown anim_technique!");
            break;
        }

        outCenter = PhySys::GetCenterOfMass(object);

        if (!includeChildren && (uint8_t)objectSlot == 0)
            return radius;

        float const childRadius = PhySys_GetChildrenRadius(outCenter, object, object->GetIndex(),
                                                           includeChildren, objectSlot);
        if (childRadius > radius)
            return childRadius;
        return radius;
    }

    // The largest reach of a child, measured from center.
    // Retail: 0x06284480
    float PhySys_GetChildrenRadius(Vector const& center, CObject const* owner, long instance,
                                   bool includeChildren, uint32_t useHullSlot)
    {
        float maximum = 0.0f;
        for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
             child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
        {
            CObject const* const childObject = PhySys_InstanceObject(child);
            double candidate;
            if (childObject == owner)
            {
                candidate = PhySys_GetChildrenRadius(center, owner, child, includeChildren, useHullSlot);
            }
            else
            {
                Vector childCenter;
                float const childRadius = PhySys_GetRadius(childObject, includeChildren, useHullSlot, childCenter);
                double const dx = (double)childCenter.x - center.x;
                double const dy = (double)childCenter.y - center.y;
                double const dz = (double)childCenter.z - center.z;
                candidate = childRadius + sqrt((dz * dz + dx * dx) + dy * dy);
            }

            if (candidate > maximum)
                maximum = (float)candidate;
        }
        return maximum;
    }
} // namespace

// Retail: 0x06284370
float __cdecl PhySys::GetRadiusR(CObject const* object, bool includeChildren, Vector& outCenter)
{
    return PhySys_GetRadius(object, includeChildren, USE_HULL, outCenter);
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06284f70
    Matrix PhySys_Transpose(Matrix const& m)
    {
        Matrix out;
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                out.e[row][column] = m.e[column][row];
        }
        return out;
    }

    // Takes the phantoms and the jointed parts along.
    // Retail: 0x06284fc0
    void PhySys_BeamObject(CObject* object, Transform const* newXform, bool optimize)
    {
        IVP_U_Point position;
        position.set(newXform->translation.x, newXform->translation.y, newXform->translation.z);

        Quaternion const quat = MatrixToQuaternion(newXform->rotation);
        IVP_U_Quat rotation;
        rotation.x = quat.x;
        rotation.y = quat.y;
        rotation.z = quat.z;
        rotation.w = quat.w;

        if (object->BodyPtr != nullptr)
            object->BodyPtr->beam_object_to_new_position(&rotation, &position, optimize ? 1 : 0);

        if (!object->Phantoms.empty())
        {
            Matrix const invRotation = PhySys_Transpose(object->GetOrientation());
            for (void* phantom : object->Phantoms)
            {
                Vector phantomPosition;
                PhySys_GetPhantomPosition(phantom, &phantomPosition);
                Vector offset;
                offset.x = (float)((double)phantomPosition.x - object->GetPosition().x);
                offset.y = (float)((double)phantomPosition.y - object->GetPosition().y);
                offset.z = (float)((double)phantomPosition.z - object->GetPosition().z);

                Vector const local = RotateVector(invRotation, offset);

                Vector const newPosition = TransformPoint(*newXform, local);
                Vector target;
                target.x = newPosition.x;
                target.y = newPosition.y;
                target.z = newPosition.z;
                PhySys_SetPhantomPosition(phantom, &target);
            }
        }

        object->SetTransform(*newXform);
        PhySys_UpdateJointedChildren(object->GetIndex(), object);
    }

    // retail: PhySys::_BeamR_Children
    // invXform is the inverse of the old pose. A golem has a body to move, a merged part only gets
    // its new pose.
    // Retail: 0x06285190
    void PhySys_BeamR_Children(CObject* object, long instance, Transform const* newXform,
                               Transform const* invXform, bool optimize)
    {
        for (long childInstance = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); childInstance != INVALID_INSTANCE_INDEX;
             childInstance = PhySys_RelatedInstance(instance, RELATED_CHILDREN,childInstance))
        {
            CObject* const childObject = PhySys_InstanceObject(childInstance);
            if (childObject == object)
            {
                PhySys_BeamR_Children(object, childInstance, newXform, invXform, optimize);
                continue;
            }

            Transform const childOld = childObject->GetTransform();
            Transform const relative = MultiplyTransforms(*invXform, childOld);
            Transform childNew = MultiplyTransforms(*newXform, relative);

            if (childObject->PhysicsControlMode == PhySys::ANIM_TECHNIQUE_GOLEM)
            {
                PhySys_BeamObject(childObject, &childNew, optimize);
            }
            else if (childObject->PhysicsControlMode == PhySys::ANIM_TECHNIQUE_MERGED)
            {
                childObject->SetTransform(childNew);
                PhySys_UpdateJointedChildren(childInstance, childObject);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                      "Unknown anim_technique in PhySys::_BeamR_Children()");
            }

            PhySys_BeamR_Children(childObject, childInstance, newXform, invXform, optimize);
        }
    }
} // namespace

// The objects below keep their place relative to this one.
// Retail: 0x06284e50
void __cdecl PhySys::BeamR(CObject* object, Vector const& pos, Matrix const& orient,
                            bool optimizeForRepeatedCalls)
{
    Transform newXform;
    newXform.rotation = orient;
    newXform.translation.x = pos.x;
    newXform.translation.y = pos.y;
    newXform.translation.z = pos.z;

    Vector const rotated = InverseRotateVector(object->GetOrientation(), object->GetPosition());
    Transform invXform;
    invXform.rotation = PhySys_Transpose(object->GetOrientation());
    invXform.translation.x = -rotated.x;
    invXform.translation.y = -rotated.y;
    invXform.translation.z = -rotated.z;

    PhySys_BeamObject(object, &newXform, optimizeForRepeatedCalls);
    PhySys_BeamR_Children(object, object->GetIndex(), &newXform, &invXform, optimizeForRepeatedCalls);
}

// Helpers local to this file.
namespace
{
    // The nearest hits come first. Hits without an object are left out. Normal stays as it is,
    // unlike in CPhysicalSystem::FindRayCollisions.
    // Retail: 0x06289c90
    int PhySys_FindRayIntersectObject(CObject* object, IVP_Ray_Solver_Template const* rayTemplate,
                                      PhySys::RayHit* hits, int maxHits)
    {
        if (object->BodyPtr == nullptr)
            return 0;

        IVP_Ray_Solver_Min_Hash solver(rayTemplate);
        solver.check_ray_against_object(object->BodyPtr);

        const float startX = rayTemplate->ray_start_point.x;
        const float startY = rayTemplate->ray_start_point.y;
        const float startZ = rayTemplate->ray_start_point.z;
        const float dirX = rayTemplate->ray_normized_direction.x;
        const float dirY = rayTemplate->ray_normized_direction.y;
        const float dirZ = rayTemplate->ray_normized_direction.z;

        int count = 0;
        PhySys::RayHit* out = hits;
        for (;;)
        {
            IVP_Ray_Hit* const hit = static_cast<IVP_Ray_Hit*>(solver.min_hash.find_min_elem());
            if (hit == nullptr || count >= maxHits)
                break;

            CObject* const client = static_cast<CObject*>(hit->hit_real_object->client_data);
            if (client != nullptr)
            {
                out->Object = client;

                const double distance = hit->hit_distance;
                const double scaledX = dirX * distance;
                const float scaledY = (float)(dirY * distance);
                const float scaledZ = (float)(dirZ * distance);
                out->Point.x = (float)(scaledX + startX);
                out->Point.y = (float)((double)scaledY + startY);
                out->Point.z = (float)((double)scaledZ + startZ);

                out->PartID = (hit->hit_compact_ledge != nullptr)
                                  ? (unsigned)hit->hit_compact_ledge->ClientData
                                  : 0;
                ++count;
                ++out;
            }

            solver.min_hash.remove(hit);
        }
        return count;
    }
} // namespace

// An unknown system gives 0.
// Retail: 0x06289c20
int __cdecl PhySys::FindRayCollisions(unsigned systemID, Vector const& from, Vector const& to,
                                       RayHit* hits, int maxHits)
{
    std::map<unsigned, CPhysicalSystem>::iterator systemIt = g_PhysicalSystems.find(systemID);
    if (systemIt == g_PhysicalSystems.end())
        return 0;

    return systemIt->second.FindRayCollisions(from, to, hits, maxHits);
}

// Only the body of this object. The normals in hits stay as they are.
// Retail: 0x06289ef0
int __cdecl PhySys::FindRayIntersect(CObject* object, Vector const& from, Vector const& to,
                                      RayHit* hits, int maxHits)
{
    const float dx = (float)((double)to.x - from.x);
    const float dy = (float)((double)to.y - from.y);
    const double dzExact = (double)to.z - from.z;
    const float dz = (float)dzExact;

    const double length = sqrt((dzExact * dz + (double)dx * dx) + (double)dy * dy);
    const double invLength = 1.0 / length;
    const float dirX = (float)(dx * invLength);
    const float dirY = (float)(dy * invLength);
    const float dirZ = (float)(invLength * dz);

    IVP_Ray_Solver_Template rayTemplate;
    rayTemplate.ray_start_point.set(from.x, from.y, from.z);
    rayTemplate.ray_start_point.hesse = 0.0f;
    rayTemplate.ray_normized_direction.set(dirX, dirY, dirZ);
    rayTemplate.ray_normized_direction.hesse = 0.0f;
    rayTemplate.ray_length = (float)length;
    rayTemplate.ray_flags = 0;

    return PhySys_FindRayIntersectObject(object, &rayTemplate, hits, maxHits);
}

// The system must exist, see PhySys_FindSystem.
// Retail: 0x06289ff0
int __cdecl PhySys::FindSphereCollisions(unsigned systemID, Vector const& center, float radius,
                                          CObject** outObjects, int maxObjects)
{
    return PhySys_FindSystem(systemID).FindSphereCollisions(center, radius, outObjects, maxObjects);
}

// The ray goes from the last position to the current one. A very short way is skipped.
// Retail: 0x06289b20
void __cdecl PhySys::GenerateCollisions(CBeam* beam)
{
    Vector const& source = (beam->GetMoved() != 0) ? beam->GetStoredLastPos() : beam->GetPosition();
    Vector delta;
    delta.x = (float)((double)(beam->GetPosition().x) - source.x);
    delta.y = (float)((double)(beam->GetPosition().y) - source.y);
    double const deltaZExact = (double)(beam->GetPosition().z) - source.z;
    delta.z = (float)deltaZExact;

    double const lengthX87 = sqrt((deltaZExact * delta.z + (double)delta.x * delta.x) +
                                  (double)delta.y * delta.y);
    float const length = (float)lengthX87;
    if (!(lengthX87 > MIN_BEAM_TRACE_LENGTH))
        return;

    Universe::ISystem const* const system = beam->GetObjectDatabase()->GetZoneDB();
    unsigned const systemID = system->GetID();

    // The system must exist, see PhySys_FindSystem.
    CPhysicalSystem& physSystem = PhySys_FindSystem(systemID);

    double const invLength = 1.0 / (double)length;
    delta.x = (float)(delta.x * invLength);
    delta.y = (float)(delta.y * invLength);
    delta.z = (float)(delta.z * invLength);

    physSystem.GenerateCollisions(beam, delta, length);
}

// The range is valid until the next Update.
// Retail: 0x06289a20
void __cdecl PhySys::GetCollisions(unsigned systemID, CollisionEvent const*& begin,
                                    CollisionEvent const*& end)
{
    // The system must exist, see PhySys_FindSystem.
    std::vector<CollisionEvent> const& collisions = PhySys_FindSystem(systemID).Collisions;
    begin = collisions.data();
    end = collisions.data() + collisions.size();
}

void PhySys_ForgetCollisions(CObject const* object)
{
    for (auto& [systemID, system] : g_PhysicalSystems)
    {
        for (PhySys::CollisionEvent& event : system.Collisions)
        {
            if (event.ObjectA == object)
                event.ObjectA = nullptr;
            if (event.ObjectB == object)
                event.ObjectB = nullptr;
        }
    }
}

// Retail: 0x06288960
bool __cdecl PhySys::AnyActive()
{
    return !g_PhysicalSystems.empty();
}

// Retail: 0x06289ad0
unsigned __cdecl PhySys::MovingObjectCount(unsigned systemID)
{
    // The system must exist, see PhySys_FindSystem.
    return (unsigned)PhySys_FindSystem(systemID).MovingObjects.size();
}

unsigned __cdecl PhySys::GetStepCount(unsigned systemID)
{
    std::map<unsigned, CPhysicalSystem>::iterator systemIt = g_PhysicalSystems.find(systemID);
    if (systemIt == g_PhysicalSystems.end())
        return 0;

    return systemIt->second.StepCount;
}

// Retail: 0x06289a70
IVP_Time __cdecl PhySys::GetCurrentTime(unsigned systemID)
{
    // The system must exist, see PhySys_FindSystem.
    IVP_Environment* const environment = PhySys_FindSystem(systemID).Environment;
    IVP_Time result;
    result.time_base = environment->current_time.time_base;
    result.time_offset = environment->current_time.time_offset;
    return result;
}
