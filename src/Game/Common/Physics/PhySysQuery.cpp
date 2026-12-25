// Reads and changes the body of an object: mass, damping, speed, impulses, collisions and radius.
// Also the searches along rays and in spheres.
//
// Retail: Common.dll, Common\physys.cpp and Common\PhyObj.cpp.

#include "PhySysInternal.h"
#include "Common/RemotePhysics.h"
#include "Common/PhyCollisionStateManager.h"
#include "ivp_utility/ivp_core_trap.h"
#include "X86Math/X86Math.h"

using namespace CmnPhySys;

// Constants local to this file.
namespace
{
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
    const IVP_Core* const core = object->BodyPtr->core;
    const Vector savedInertia = core->RotInertia;
    object->BodyPtr->change_mass(mass);
    object->BodyPtr->core->set_rotation_inertia(&savedInertia);
}

// Retail: 0x06284220
float __cdecl PhySys::GetMass(const CObject* object)
{
    if (object->BodyPtr == nullptr)
        return 0.0f;
    return object->BodyPtr->core->Mass;
}

void __cdecl PhySys::SetEffectiveMass(CObject* object, float mass)
{
    if (object->BodyPtr == nullptr)
        return;
    object->BodyPtr->core->InvMass = 1.0f / mass;
}

// Retail: 0x06284240
void __cdecl PhySys::SetMomentOfInertia(CObject* object, const Vector& inertia)
{
    if (object->BodyPtr == nullptr)
        return;
    const Vector copy = inertia;
    object->BodyPtr->core->set_rotation_inertia(&copy);
}

// Retail: 0x06284290
Vector __cdecl PhySys::GetMomentOfInertia(const CObject* object)
{
    Vector result = {0.0f, 0.0f, 0.0f};
    if (object->BodyPtr == nullptr)
        return result;
    const IVP_Core* const core = object->BodyPtr->core;
    result.x = core->RotInertia.x;
    result.y = core->RotInertia.y;
    result.z = core->RotInertia.z;
    return result;
}

// Retail: 0x06285570
void __cdecl PhySys::GetDamping(const CObject* object, float& outLinear, Vector& outAngular)
{
    if (object->BodyPtr == nullptr)
    {
        outLinear = 0.0f;
        outAngular = {0.0f, 0.0f, 0.0f};
        return;
    }
    const IVP_Core* const core = object->BodyPtr->core;
    outLinear = core->SpeedDamp;
    outAngular.x = core->RotSpeedDamp.x;
    outAngular.y = core->RotSpeedDamp.y;
    outAngular.z = core->RotSpeedDamp.z;
}

// Retail: 0x062855c0
void __cdecl PhySys::SetDamping(CObject* object, float linear, const Vector& angular)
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
Vector __cdecl PhySys::GetVelocity(const CObject* object)
{
    Vector result = {0.0f, 0.0f, 0.0f};

    if (!SinglePlayer())
    {
        IVP_Controller* const rc = object->GolemController;
        if (rc != nullptr)
        {
            const CRemotePhysicsController* const remote = dynamic_cast<CRemotePhysicsController*>(rc);
            if (remote != nullptr)
                return remote->GetVelocity();
        }
    }

    const IVP_Real_Object* const body = object->BodyPtr;
    if (body != nullptr)
    {
        result.x = body->core->Speed.x;
        result.y = body->core->Speed.y;
        result.z = body->core->Speed.z;
    }
    return result;
}

// Retail: 0x06285740
void __cdecl PhySys::AddToVelocity(CObject* object, const Vector& delta)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_U_Point speedWs;
    speedWs.set(delta.x, delta.y, delta.z);
    object->BodyPtr->async_add_speed_object_ws(&speedWs);
}

// Retail: 0x062857a0
Vector __cdecl PhySys::GetAngularVelocityOS(const CObject* object)
{
    Vector result = {0.0f, 0.0f, 0.0f};
    if (object->BodyPtr == nullptr)
        return result;
    const IVP_Core* const core = object->BodyPtr->core;
    result.x = core->RotSpeed.x;
    result.y = core->RotSpeed.y;
    result.z = core->RotSpeed.z;
    return result;
}

// Retail: 0x06285770
void __cdecl PhySys::AddToAngularVelocityOS(CObject* object, const Vector& delta)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_U_Point rotSpeedCs;
    rotSpeedCs.set(delta.x, delta.y, delta.z);
    object->BodyPtr->async_add_rot_speed_object_cs(&rotSpeedCs);
}

// Retail: 0x06285630
void __cdecl PhySys::AddImpulseAtPoint(CObject* object, const Vector& impulse, const Vector& point)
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
void __cdecl PhySys::LinearImpulse(CObject* object, const Vector& direction, float magnitude)
{
    if (object->BodyPtr == nullptr)
        return;
    const Vector copy = direction;
    object->BodyPtr->core->push_core_linear(&copy, magnitude);
}

// Retail: 0x062856c0
void __cdecl PhySys::AngularImpulse(CObject* object, const Vector& axis, float magnitude)
{
    if (object->BodyPtr == nullptr)
        return;
    const Vector copy = axis;
    object->BodyPtr->core->push_core_angular_ws(&copy, magnitude);
}

// Retail: 0x06285700
void __cdecl PhySys::AngularImpulseOS(CObject* object, const Vector& axis, float magnitude)
{
    if (object->BodyPtr == nullptr)
        return;
    const Vector copy = axis;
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
bool __cdecl PhySys::GetCollisionState(const CObject* object)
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
const char* __cdecl PhySys::GetCollisionGroup(const CObject* object)
{
    if (object->BodyPtr == nullptr)
        return "";
    return object->BodyPtr->name;
}

// Retail: 0x06284e20
void __cdecl PhySys::SetCollisionGroup(CObject* object, const char* const group)
{
    IVP_Real_Object* const body = object->BodyPtr;
    if (body == nullptr)
        return;
    SafeStrcpy(body->name, (int)sizeof(body->name), group);
    object->BodyPtr->recheck_collision_filter();
}

// Retail: 0x06284570
Vector __cdecl PhySys::GetCenterOfMass(const CObject* object)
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
    const IVP_U_Point* const rows = world.rows;
    const double x0 = (double)(rows[0].k[0]) * center[0];
    const double y0 = (double)(rows[1].k[0]) * center[0];
    const float z0 = (float)((double)(rows[2].k[0]) * center[0]);
    const float x1 = (float)((double)(rows[0].k[1]) * center[1] + x0);
    const float y1 = (float)((double)(rows[1].k[1]) * center[1] + y0);
    const double z1 = (double)(rows[2].k[1]) * center[1] + z0;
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
    bool PhySys_GetBodyRadius(const CObject* object, float* outRadius)
    {
        const IVP_Real_Object* const body = object->BodyPtr;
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
            const IVP_U_Point& shift = body->shift_core_f_object;
            const double x = shift.k[0];
            const double y = shift.k[1];
            const double z = shift.k[2];
            shapeRadius = (float)(sqrt((x * x + y * y) + z * z));
        }
        else
        {
            IVP_CoreTrap();
        }

        *outRadius = (float)((double)body->extra_radius + shapeRadius);
        return true;
    }

    float PhySys_GetChildrenRadius(const Vector& center, const CObject* owner, long instance,
                                   bool includeChildren, bool useHull);

    // useHull: the body of a merged object counts. A body without a radius of its own, such as a
    // phantom, has the radius 0.
    // Retail: 0x06284390
    float PhySys_GetRadius(const CObject* object, bool includeChildren, bool useHull, Vector& outCenter)
    {
        if (object->BodyPtr == nullptr)
        {
            outCenter = object->GetPosition();
            return 0.0f;
        }

        float radius = 0.0f;
        bool childrenUseHull = false;
        switch (object->PhysicsControlMode)
        {
        case PhySys::ANIM_TECHNIQUE_NONE:
            if (!object->Phantoms.empty())
            {
                PhySys_GetBodyRadius(object, &radius);
                childrenUseHull = true;
            }
            else
            {
                radius = object->BodyPtr->get_upper_limit_radius();
            }
            break;
        case PhySys::ANIM_TECHNIQUE_GOLEM:
            if (includeChildren)
                radius = object->BodyPtr->get_upper_limit_radius();
            break;
        case PhySys::ANIM_TECHNIQUE_MERGED:
            if (useHull)
            {
                PhySys_GetBodyRadius(object, &radius);
                childrenUseHull = true;
            }
            break;
        default:
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                  "PhySys::GetRadiusR(): Unknown anim_technique!");
            break;
        }

        outCenter = PhySys::GetCenterOfMass(object);

        if (!includeChildren && !childrenUseHull)
            return radius;

        const float childRadius = PhySys_GetChildrenRadius(outCenter, object, object->GetIndex(),
                                                           includeChildren, childrenUseHull);
        if (childRadius > radius)
            return childRadius;
        return radius;
    }

    // The largest reach of a child, measured from center.
    // Retail: 0x06284480
    float PhySys_GetChildrenRadius(const Vector& center, const CObject* owner, long instance,
                                   bool includeChildren, bool useHull)
    {
        float maximum = 0.0f;
        for (long child = NextChildInstance(instance); child != INVALID_INSTANCE_INDEX; child = NextChildInstance(instance, child))
        {
            const CObject* const childObject = PhySys_InstanceObject(child);
            double candidate;
            if (childObject == owner)
            {
                candidate = PhySys_GetChildrenRadius(center, owner, child, includeChildren, useHull);
            }
            else
            {
                Vector childCenter;
                const float childRadius = PhySys_GetRadius(childObject, includeChildren, useHull, childCenter);
                const double dx = (double)childCenter.x - center.x;
                const double dy = (double)childCenter.y - center.y;
                const double dz = (double)childCenter.z - center.z;
                candidate = childRadius + sqrt((dz * dz + dx * dx) + dy * dy);
            }

            if (candidate > maximum)
                maximum = (float)candidate;
        }
        return maximum;
    }
} // namespace

// Retail: 0x06284370
float __cdecl PhySys::GetRadiusR(const CObject* object, bool includeChildren, Vector& outCenter)
{
    return PhySys_GetRadius(object, includeChildren, true, outCenter);
}

// Helpers local to this file.
namespace
{
    // Takes the phantoms and the jointed parts along.
    // Retail: 0x06284fc0
    void PhySys_BeamObject(CObject* object, const Transform* newXform, bool optimize)
    {
        IVP_U_Point position;
        position.set(newXform->translation.x, newXform->translation.y, newXform->translation.z);

        const Quaternion quat = MatrixToQuaternion(newXform->rotation);
        IVP_U_Quat rotation;
        rotation.x = quat.x;
        rotation.y = quat.y;
        rotation.z = quat.z;
        rotation.w = quat.w;

        if (object->BodyPtr != nullptr)
            object->BodyPtr->beam_object_to_new_position(&rotation, &position, optimize ? 1 : 0);

        if (!object->Phantoms.empty())
        {
            const Matrix invRotation = Transpose(object->GetOrientation());
            for (void* phantom : object->Phantoms)
            {
                Vector phantomPosition;
                PhySys_GetPhantomPosition(phantom, &phantomPosition);
                Vector offset;
                offset.x = (float)((double)phantomPosition.x - object->GetPosition().x);
                offset.y = (float)((double)phantomPosition.y - object->GetPosition().y);
                offset.z = (float)((double)phantomPosition.z - object->GetPosition().z);

                const Vector local = RotateVector(invRotation, offset);

                const Vector newPosition = TransformPoint(*newXform, local);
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
    void PhySys_BeamR_Children(CObject* object, long instance, const Transform* newXform,
                               const Transform* invXform, bool optimize)
    {
        for (long childInstance = NextChildInstance(instance); childInstance != INVALID_INSTANCE_INDEX; childInstance = NextChildInstance(instance, childInstance))
        {
            CObject* const childObject = PhySys_InstanceObject(childInstance);
            if (childObject == object)
            {
                PhySys_BeamR_Children(object, childInstance, newXform, invXform, optimize);
                continue;
            }

            const Transform childOld = childObject->GetTransform();
            const Transform relative = MultiplyTransforms(*invXform, childOld);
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
void __cdecl PhySys::BeamR(CObject* object, const Vector& pos, const Matrix& orient,
                            bool optimizeForRepeatedCalls)
{
    Transform newXform;
    newXform.rotation = orient;
    newXform.translation.x = pos.x;
    newXform.translation.y = pos.y;
    newXform.translation.z = pos.z;

    const Vector rotated = InverseRotateVector(object->GetOrientation(), object->GetPosition());
    Transform invXform;
    invXform.rotation = Transpose(object->GetOrientation());
    invXform.translation = -rotated;

    PhySys_BeamObject(object, &newXform, optimizeForRepeatedCalls);
    PhySys_BeamR_Children(object, object->GetIndex(), &newXform, &invXform, optimizeForRepeatedCalls);
}

// Helpers local to this file.
namespace
{
    // The nearest hits come first. Hits without an object are left out. Normal stays as it is,
    // unlike in CPhysicalSystem::FindRayCollisions.
    // Retail: 0x06289c90
    int PhySys_FindRayIntersectObject(const CObject* object, const IVP_Ray_Solver_Template* rayTemplate,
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
int __cdecl PhySys::FindRayCollisions(unsigned systemID, const Vector& from, const Vector& to,
                                       RayHit* hits, int maxHits)
{
    std::map<unsigned, CPhysicalSystem>::iterator systemIt = g_PhysicalSystems.find(systemID);
    if (systemIt == g_PhysicalSystems.end())
        return 0;

    return systemIt->second.FindRayCollisions(from, to, hits, maxHits);
}

// Only the body of this object. The normals in hits stay as they are.
// Retail: 0x06289ef0
int __cdecl PhySys::FindRayIntersect(const CObject* object, const Vector& from, const Vector& to,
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
int __cdecl PhySys::FindSphereCollisions(unsigned systemID, const Vector& center, float radius,
                                          CObject** outObjects, int maxObjects)
{
    return PhySys_FindSystem(systemID).FindSphereCollisions(center, radius, outObjects, maxObjects);
}

// The ray goes from the last position to the current one. A very short way is skipped.
// Retail: 0x06289b20
void __cdecl PhySys::GenerateCollisions(CBeam* beam)
{
    const Vector& source = (beam->GetMoved() != 0) ? beam->GetStoredLastPos() : beam->GetPosition();
    Vector delta;
    delta.x = (float)((double)(beam->GetPosition().x) - source.x);
    delta.y = (float)((double)(beam->GetPosition().y) - source.y);
    const double deltaZExact = (double)(beam->GetPosition().z) - source.z;
    delta.z = (float)deltaZExact;

    const double lengthX87 = sqrt((deltaZExact * delta.z + (double)delta.x * delta.x) +
                                  (double)delta.y * delta.y);
    const float length = (float)lengthX87;
    // Also true for NaN, from a shot at its own muzzle.
    if (!(lengthX87 > MIN_BEAM_TRACE_LENGTH))
        return;

    const Universe::ISystem* const system = beam->GetObjectDatabase()->GetZoneDB();
    const unsigned systemID = system->GetID();

    // The system must exist, see PhySys_FindSystem.
    CPhysicalSystem& physSystem = PhySys_FindSystem(systemID);

    const double invLength = 1.0 / (double)length;
    delta.x = (float)(delta.x * invLength);
    delta.y = (float)(delta.y * invLength);
    delta.z = (float)(delta.z * invLength);

    physSystem.GenerateCollisions(beam, delta, length);
}

// The range is valid until the next Update.
// Retail: 0x06289a20
void __cdecl PhySys::GetCollisions(unsigned systemID, const CollisionEvent*& begin,
                                    const CollisionEvent*& end)
{
    // The system must exist, see PhySys_FindSystem.
    const std::vector<CollisionEvent>& collisions = PhySys_FindSystem(systemID).Collisions;
    begin = collisions.data();
    end = collisions.data() + collisions.size();
}

void PhySys_ForgetCollisions(const CObject* object)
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
    const IVP_Environment* const environment = PhySys_FindSystem(systemID).Environment;
    IVP_Time result;
    result.time_base = environment->current_time.time_base;
    result.time_offset = environment->current_time.time_offset;
    return result;
}
