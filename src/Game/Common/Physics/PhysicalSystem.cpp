// CPhysicalSystem, the physics of one star system: creates bodies, runs the simulation, collects
// collisions and answers queries.
//
// PhySys::Startup, Shutdown and Update are here, too. The class is declared in PhySysInternal.h.
//
// Retail: Common.dll, class PhysicalSystem.

#include "PhySysInternal.h"
#include "Common/DecompExtended.h"
#include "Common/Ship.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"

#include <algorithm>

using namespace CmnPhySys;

namespace PhySys
{
    // IVP needs a performance counter. This one counts nothing.
    class CPhyPerfCounter : public IVP_PerformanceCounter  // retail: PhyPerfCounter
    {
    public:
        virtual void start_pcount() override {}
        virtual void pcount(int32_t /*element*/) override {}
        virtual void stop_pcount() override {}

        // Retail: 0x06285e30
        virtual void environment_is_going_to_be_deleted(IVP_Environment* /*Env*/) override
        {
            delete this;
        }

        virtual void reset_and_print_performance_counters(float /*timeHi*/,
                                                          float /*timeLo*/) override {}

        // Retail: 0x063602c0
        virtual ~CPhyPerfCounter() {}
    };

    // Collisions turn ships only slowly.
    class CPhyAnomalyManager : public IVP_Anomaly_Manager
    {
    public:
        CPhyAnomalyManager() : IVP_Anomaly_Manager(1) {}

        virtual void LimitImpactSpin(const IVP_Core& core, Vector& rotSpeed) override;
    };
}

namespace
{
    // For the licensee "digitalanvil".
    constexpr uint32_t IVP_LICENSE_KEY = 0x11c2de34;
    // In seconds.
    constexpr double MAX_SIM_STEP = 0.0999;
    // In seconds. Multiplayer collects time up to this before it runs a step.
    constexpr double MIN_ACCUMULATED_STEP = 0.0051;
    // In seconds. A shorter rest is dropped.
    constexpr float MIN_REMAINDER_STEP = 1.0e-5f;
} // namespace

namespace
{
    // By system id, from the first PhySys::Startup to the last PhySys::Shutdown of the system.
    std::map<StarSystemID, CPhysicalSystem> s_PhysicalSystems;

    // In metres.
    float s_CollisionTolerance = 0.01f;

    void ApplyCollisionTolerance()
    {
        G_IVP_MindistSettings.SetCollisionTolerance(s_CollisionTolerance);
    }

    // The client predicts its own ship, so client and server need the same values.
    const DecompExtended::Key PHYSICS_KEYS[] = {
        DecompExtended::Float("Physics", "collision_tolerance", &s_CollisionTolerance, 0.01f,
                            DecompExtended::SIDE_MUST_MATCH, "m",
                            "Base distance for collisions in the physics simulation. Thresholds "
                            "for contact, friction and impact are calculated from it.")
            .Range(0.0001, 1.0),
        DecompExtended::Bool("Physics", "slow_motion_extra_damping", &g_IvpSlowMotionExtraDamping,
                           true, DecompExtended::SIDE_MUST_MATCH,
                           "Slow objects (ships, loot, planets) are slowed down additionally, so "
                           "they come to rest. false: planets keep turning, as in Freelancer: HD "
                           "Edition. Original clients and servers always slow them down."),
    };

    DecompExtended::Registration s_PhysicsKeysRegistration(PHYSICS_KEYS, ApplyCollisionTolerance);

    // The fourth value of the start point holds the part id.
    unsigned PhySys_PartIDOfEdge(const IVP_Compact_Edge* edge)
    {
        const IVP_U_Float_Point* point = edge->GetStartPoint();
        return BitCast<unsigned>(point->HesseVal);
    }
} // namespace

CPhysicalSystem::CPhysicalSystem(StarSystemID systemID)
    : IVP_Listener_Collision(IVP_LISTENER_COLLISION_CALLBACK_PRE_COLLISION)
    , IVP_Collision_Filter_Coll_Group_Ident(0)
    , SystemID(systemID)
    , Environment(nullptr)
    , RefCount(0)
    , StepCount(0)
{
}

// Retail: 0x0628c300
void CPhysicalSystem::event_object_deleted(IVP_Environment_Object_Notify_Event* event)
{
    CObject* const object = static_cast<CObject*>(event->Object->client_data);
    if (object == nullptr)
        return;
    MovingObjects.erase(object);
}

// Retail: 0x0628c5b0
void CPhysicalSystem::event_object_revived(IVP_Environment_Object_Notify_Event* event)
{
    CObject* const object = static_cast<CObject*>(event->Object->client_data);
    if (object == nullptr)
        return;
    MovingObjects.insert(object);
}

// Retail: 0x0628c660
void CPhysicalSystem::event_object_frozen(IVP_Environment_Object_Notify_Event* event)
{
    CObject* const object = static_cast<CObject*>(event->Object->client_data);
    MovingObjects.erase(object);
}

namespace
{
    // Of the fastest turn that the ship can steer itself.
    constexpr float SHIP_COLLISION_SPIN_SHARE = 0.25f;

    void LimitSpinAxis(float& spin, float spinBefore, float turnRate)
    {
        const float limit = std::clamp(fabsf(spinBefore), SHIP_COLLISION_SPIN_SHARE * turnRate, turnRate);
        spin = std::clamp(spin, -limit, limit);
    }
}

// Fighters have so little inertia, above all for a roll, that a hit beside the center of mass spins
// them many times faster than they can steer (CB-352). A turn from before the impact can stay.
void PhySys::CPhyAnomalyManager::LimitImpactSpin(const IVP_Core& core, Vector& rotSpeed)
{
    const CShip* const ship =
        ObjectCast<CShip>(static_cast<const CObject*>(core.Objects.elems[0]->client_data), CObject::CLASS_SHIP);
    if (ship == nullptr)
        return;

    const Vector before = core.RotSpeed + core.RotSpeedChange;
    LimitSpinAxis(rotSpeed.x, before.x, ship->GetAngularSpeedXY(1.0f, 0.0f));
    LimitSpinAxis(rotSpeed.y, before.y, ship->GetAngularSpeedXY(0.0f, 1.0f));
    LimitSpinAxis(rotSpeed.z, before.z, ship->GetAngularSpeedZ(1.0f));
}

// Records contacts between two objects. A projectile no longer collides after its first contact,
// also with a body without an object.
// Retail: 0x0628c410
void CPhysicalSystem::event_pre_collision(IVP_Event_Collision* event)
{
    if ((double)(event->d_time_since_last_collision) <= g_PhySysConsts.MinTimeBetweenCollisions)
        return;

    const IVP_Contact_Situation* const situation = event->contact_situation;
    CObject* const objectA = static_cast<CObject*>(situation->objects[0]->client_data);
    CObject* const objectB = static_cast<CObject*>(situation->objects[1]->client_data);

    if (objectA != nullptr)
    {
        if (objectB != nullptr)
        {
            PhySys::CollisionEvent collision;
            collision.ObjectA = objectA;
            collision.ObjectB = objectB;
            collision.PartIDA = PhySys_PartIDOfEdge(situation->compact_edges[0]);
            collision.PartIDB = PhySys_PartIDOfEdge(situation->compact_edges[1]);
            collision.Point.x = situation->contact_point_ws[0];
            collision.Point.y = situation->contact_point_ws[1];
            collision.Point.z = situation->contact_point_ws[2];
            collision.SurfaceNormal.x = situation->surf_normal[0];
            collision.SurfaceNormal.y = situation->surf_normal[1];
            collision.SurfaceNormal.z = situation->surf_normal[2];
            collision.RelativeVelocity.x = situation->speed[0];
            collision.RelativeVelocity.y = situation->speed[1];
            collision.RelativeVelocity.z = situation->speed[2];
            Collisions.push_back(collision);
        }

        if (IsObjectClass(objectA, CObject::CLASS_PROJECTILE))
        {
            objectA->BodyPtr->disable_simulation();
            objectA->EnableCollisionsR(false);
        }
    }

    if (objectB != nullptr && IsObjectClass(objectB, CObject::CLASS_PROJECTILE))
    {
        objectB->BodyPtr->disable_simulation();
        objectB->EnableCollisionsR(false);
    }
}

// The collision filter of the game is asked only if the collision groups allow the pair.
// Retail: 0x0628c770
int32_t CPhysicalSystem::check_objects_for_collision_detection(IVP_Real_Object* a, IVP_Real_Object* b)
{
    const int32_t result = IVP_Collision_Filter_Coll_Group_Ident::check_objects_for_collision_detection(a, b);
    if (PhySys::g_CollisionFilter != nullptr && result == 1)
        return (int32_t)PhySys::g_CollisionFilter(a, b);
    return result;
}

// Retail: 0x0628c7a0
void CPhysicalSystem::environment_will_be_deleted(IVP_Environment* /*Env*/)
{
    Environment = nullptr;
}

namespace
{
    // Retail: 0x0628cbe0
    void PhySys_SyncObjectFromBody(CObject* object)
    {
        IVP_U_Quat bodyQuat;
        IVP_U_Point bodyPos;
        object->BodyPtr->calc_at_time_AT(&bodyQuat, &bodyPos);

        // IVP_U_Quat ends with w, Quaternion starts with it.
        Vector position;
        position.x = bodyPos.x;
        position.y = bodyPos.y;
        position.z = bodyPos.z;
        Quaternion quat;
        quat.w = bodyQuat.w;
        quat.x = bodyQuat.x;
        quat.y = bodyQuat.y;
        quat.z = bodyQuat.z;

        const Matrix orientation = QuaternionToMatrix(quat);

        object->SetPosition(position);
        object->SetOrientation(orientation);

        // Writing the sphere back makes the engine compute the bounds again.
        if (object->GetIndex() != INVALID_INSTANCE_INDEX)
        {
            float extent;
            DALib::g_Engine->GetInstanceExtent(object->GetIndex(), INSTANCE_EXTENT_SELF, &extent, &position);
            DALib::g_Engine->SetInstanceExtent(object->GetIndex(), INSTANCE_EXTENT_SELF, extent, &position);
            PhySys_UpdateJointedChildren(object->GetIndex(), object);
        }

        if (IsObjectClass(object, CObject::CLASS_SIMPLE))
            static_cast<CSimple*>(object)->CachePhysicalProps();
    }
} // namespace

// The first reference creates the environment.
// Retail: 0x0628c900
void CPhysicalSystem::AddRef()
{
    const int previousRefCount = RefCount;
    RefCount = previousRefCount + 1;
    if (previousRefCount != 0)
        return;

    IVP_Environment_Create_Parms parms;
    parms.CollisionFilter = this;
    parms.PerformanceCounter = new PhySys::CPhyPerfCounter();
    parms.AnomalyManager = new PhySys::CPhyAnomalyManager();

    Environment = IVP_Environment_Manager::get_environment_manager()->create_environment(
        &parms, "digitalanvil", IVP_LICENSE_KEY);

    const float psiTime = 1.0f / g_PhySysConsts.PhysicalSimRate;
    G_IVP_MindistSettings.max_spawned_mindist_count = g_PhySysConsts.MaxSpawnedMindistCount;
    Environment->set_delta_PSI_time(psiTime);

    IVP_Range_Manager* const rangeManager = Environment->range_manager;
    rangeManager->look_ahead_time_world = g_PhySysConsts.RmgrLookAheadTimeWorld;
    rangeManager->look_ahead_max_radius_world = g_PhySysConsts.RmgrLookAheadMaxRadiusWorld;
    rangeManager->look_ahead_min_distance_world = g_PhySysConsts.RmgrLookAheadMinDistanceWorld;
    rangeManager->look_ahead_max_distance_world = g_PhySysConsts.RmgrLookAheadMaxDistanceWorld;
    rangeManager->look_ahead_min_seconds_world = g_PhySysConsts.RmgrLookAheadMinSecondsWorld;
    rangeManager->look_ahead_time_intra = g_PhySysConsts.RmgrLookAheadTimeIntra;
    rangeManager->look_ahead_max_radius_intra = g_PhySysConsts.RmgrLookAheadMaxRadiusIntra;
    rangeManager->look_ahead_min_distance_intra = g_PhySysConsts.RmgrLookAheadMinDistanceIntra;
    rangeManager->look_ahead_max_distance_intra = g_PhySysConsts.RmgrLookAheadMaxDistanceIntra;
    rangeManager->look_ahead_min_seconds_intra = g_PhySysConsts.RmgrLookAheadMinSecondsIntra;

    IVP_U_Point gravity;
    gravity.set(0.0f, 0.0f, 0.0f);
    Environment->set_gravity(&gravity);

    // Both functions take a void*, so the conversion to the base comes first.
    IVP_Listener_Object* const objectListener = this;
    IVP_Listener_Collision* const collisionListener = this;
    Environment->add_listener_object(objectListener);
    Environment->add_listener_collision(collisionListener);

    Environment->anomaly_limits->MaxVelocity = g_PhySysConsts.AnomLimitsMaxVelocity;
    Environment->anomaly_limits->MaxAngularVelocityPerPsi = g_PhySysConsts.AnomLimitsMaxAngularVelocityPerPsi;
}

void CPhysicalSystem::Release()
{
    if (--RefCount == 0)
    {
        IVP_Environment* const env = Environment;
        if (env != nullptr)
        {
            env->destroy();
            ::operator delete(env);
        }
        Environment = nullptr;
    }
}

// In multiplayer the simulation runs only when enough time has been collected. Clears the
// collisions of the last call either way.
// Retail: 0x0628ca80
void CPhysicalSystem::Update(float dt)
{
    Collisions.clear();

    if (SinglePlayer())
    {
        // NaN counts as no elapsed time.
        if (std::isnan(dt))
            dt = 0.0f;
        if ((double)dt > MAX_SIM_STEP)
            dt = (float)MAX_SIM_STEP;
        SimulateStep(dt);
    }
    else
    {
        CollectedTime += (double)dt;
        if (CollectedTime > MIN_ACCUMULATED_STEP)
        {
            while (CollectedTime > MAX_SIM_STEP)
            {
                SimulateStep((float)MAX_SIM_STEP);
                CollectedTime -= MAX_SIM_STEP;
                for (CObject* object : MovingObjects)
                    PhySys_SyncObjectFromBody(object);
            }
            if (CollectedTime > (double)MIN_REMAINDER_STEP)
            {
                SimulateStep((float)CollectedTime);
            }
            CollectedTime = 0.0;
        }
    }

    for (CObject* object : MovingObjects)
        PhySys_SyncObjectFromBody(object);
}

void CPhysicalSystem::SimulateStep(float dt)
{
    Environment->simulate_dtime(dt);
    ++StepCount;
}

// Finds the nearest object on the way of the beam that is not in the beam's collision group. The
// beam moves to the hit point, and the hit becomes a collision.
// Retail: 0x0628ccf0
void CPhysicalSystem::GenerateCollisions(CBeam* beam, const Vector& direction, float length)
{
    const Vector start = beam->GetMoved() ? beam->GetStoredLastPos() : beam->GetPosition();

    IVP_Ray_Solver_Template rayTemplate;
    rayTemplate.ray_start_point.set(start.x, start.y, start.z);
    rayTemplate.ray_start_point.hesse = 0.0f;
    rayTemplate.ray_normized_direction.set(direction.x, direction.y, direction.z);
    rayTemplate.ray_normized_direction.hesse = 0.0f;
    rayTemplate.ray_length = length;
    rayTemplate.ray_flags = 0;

    IVP_Ray_Solver_Min_Hash solver(&rayTemplate);
    solver.check_ray_against_all_objects_in_sim(Environment);

    if (solver.min_hash.counter <= 0)
        return;

    for (;;)
    {
        const IVP_Ray_Hit* const hit = static_cast<IVP_Ray_Hit*>(solver.min_hash.find_min_elem());
        if (hit == nullptr)
            return;
        IVP_Real_Object* const hitObject = hit->hit_real_object;

        // The shooter's own group and bodies without an object are passed over.
        bool drop = false;
        if (hitObject->name[0] != 0 && beam->GetCollisionGroup()[0] != 0 &&
            strcmp(hitObject->name, beam->GetCollisionGroup()) == 0)
            drop = true;
        else if (hitObject->client_data == nullptr)
            drop = true;
        if (drop)
        {
            solver.min_hash.remove_min();
            continue;
        }

        CObject* const client = static_cast<CObject*>(hitObject->client_data);
        const float distance = solver.min_hash.stadium[1]->value;
        PhySys::CollisionEvent event;
        event.ObjectA = client;
        event.ObjectB = beam;
        event.PartIDA = (hit->hit_compact_ledge != nullptr) ? (unsigned)hit->hit_compact_ledge->ClientData
                                                            : 0;
        event.PartIDB = 0;

        Vector step;
        step.x = (float)((double)distance * rayTemplate.ray_normized_direction.x);
        step.y = (float)((double)distance * rayTemplate.ray_normized_direction.y);
        step.z = (float)((double)distance * rayTemplate.ray_normized_direction.z);
        Vector hitPoint;
        hitPoint.x = (float)((double)start.x + step.x);
        hitPoint.y = (float)((double)start.y + step.y);
        hitPoint.z = (float)((double)start.z + step.z);
        beam->SetPosition(hitPoint);
        event.Point = hitPoint;

        IVP_NarrowPhaseCacheSlot* const slot = hitObject->ResolveNarrowPhaseCacheSlot();
        IVP_U_Point normalWs;
        slot->rotate_slot_to_world_space(&hit->hit_surface_direction_os, &normalWs);
        hitObject->ReleaseNarrowPhaseCacheSlot(slot);
        event.SurfaceNormal.x = normalWs.x;
        event.SurfaceNormal.y = normalWs.y;
        event.SurfaceNormal.z = normalWs.z;

        IVP_U_Point hitPointWs;
        hitPointWs.set(hitPoint.x, hitPoint.y, hitPoint.z);
        hitPointWs.hesse = 0.0f;
        IVP_U_Point surfaceSpeed;
        client->BodyPtr->core->get_surface_speed(&hitPointWs, &surfaceSpeed);

        const Vector beamVelocity = beam->GetVelocity();
        event.RelativeVelocity.x = (float)((double)beamVelocity.x - surfaceSpeed.x);
        event.RelativeVelocity.y = (float)((double)beamVelocity.y - surfaceSpeed.y);
        event.RelativeVelocity.z = (float)((double)beamVelocity.z - surfaceSpeed.z);

        Collisions.push_back(event);
        return;
    }
}

namespace CmnPhySys
{
    void PhySys_OrientationToIvpQuat(const Matrix& orientation, IVP_U_Quat& out)
    {
        const Quaternion quat = MatrixToQuaternion(orientation);
        out.x = quat.x;
        out.y = quat.y;
        out.z = quat.z;
        out.w = quat.w;
    }
}

// Retail: 0x0628c7b0
void CPhysicalSystem::CreatePolygonBody(CObject* object,
                                        IVP_RealObjectConstructionTemplate* bodyTemplate)
{
    IVP_U_Point position;
    position.set(object->GetPosition().x, object->GetPosition().y, object->GetPosition().z);

    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(object->GetOrientation(), rotation);

    if (bodyTemplate->Material == nullptr)
        bodyTemplate->Material = g_PhySysMaterial;

    IVP_Polygon* const body = Environment->create_polygon(object->SurfaceManager, bodyTemplate,
                                                          &rotation, &position);

    object->SetBody(body, SystemID);
    body->client_data = object;
}

// The ball has no object.
// Retail: 0x0628c860
IVP_Ball* CPhysicalSystem::CreateBallBody(const Vector& position, const Matrix& orientation, float radius,
                                         IVP_RealObjectConstructionTemplate* bodyTemplate)
{
    IVP_U_Point ballPosition;
    ballPosition.set(position.x, position.y, position.z);

    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(orientation, rotation);

    if (bodyTemplate->Material == nullptr)
        bodyTemplate->Material = g_PhySysMaterial;

    float ballRadius = radius;
    return Environment->create_ball(&ballRadius, bodyTemplate, &rotation, &ballPosition);
}

CPhysicalSystem& CmnPhySys::PhySys_FindSystem(StarSystemID systemID)
{
    return s_PhysicalSystems.find(systemID)._Ptr->_Myval.second;
}

CPhysicalSystem* CmnPhySys::PhySys_FindSystemOrNull(StarSystemID systemID)
{
    const std::map<StarSystemID, CPhysicalSystem>::iterator it = s_PhysicalSystems.find(systemID);
    return it != s_PhysicalSystems.end() ? &it->second : nullptr;
}

// Adds a reference to the system, and creates it first if necessary.
// Retail: 0x06289510
void __cdecl PhySys::Startup(StarSystemID systemID)
{
    if (g_PhySysMaterial == nullptr)
    {
        g_PhySysMaterial = new IVP_Material_Simple((float)g_PhySysConsts.MaterialFriction,
                                                   (float)g_PhySysConsts.MaterialElasticity);
    }

    std::map<StarSystemID, CPhysicalSystem>::iterator it = s_PhysicalSystems.find(systemID);
    if (it == s_PhysicalSystems.end())
    {
        // IVP keeps the address of the system, so it is built inside the map.
        it = s_PhysicalSystems.emplace(std::piecewise_construct, std::forward_as_tuple(systemID),
                                       std::forward_as_tuple(systemID)).first;
    }

    it->second.AddRef();
}

// Removes a reference. The last system takes the material with it.
// Retail: 0x06289910
void __cdecl PhySys::Shutdown(StarSystemID systemID)
{
    std::map<StarSystemID, CPhysicalSystem>::iterator it = s_PhysicalSystems.find(systemID);
    if (it != s_PhysicalSystems.end())
    {
        CPhysicalSystem& system = it->second;
        system.Release();
        if (system.RefCount == 0)
            s_PhysicalSystems.erase(it);
    }

    if (!s_PhysicalSystems.empty())
        return;

    delete g_PhySysMaterial;
    g_PhySysMaterial = nullptr;
}

// Retail: 0x062899c0
void __cdecl PhySys::Update(StarSystemID systemID, float dt)
{
    // The system must exist, see PhySys_FindSystem.
    PhySys_FindSystem(systemID).Update(dt);
}

void PhySys_ForgetCollisions(const CObject* object)
{
    for (auto& [systemID, system] : s_PhysicalSystems)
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
    return !s_PhysicalSystems.empty();
}

// The nearest hits come first. Hits without an object are left out.
// Retail: 0x0628d1a0
int CPhysicalSystem::FindRayCollisions(const Vector& from, const Vector& to, PhySys::RayHit* hits, int maxHits)
{
    const float dx = (float)((double)to.x - from.x);
    const float dy = (float)((double)to.y - from.y);
    const float dz = (float)((double)to.z - from.z);

    const double length = sqrt(((double)dy * dy + (double)dz * dz) + (double)dx * dx);
    const double invLength = 1.0 / length;
    const float dirX = (float)(dx * invLength);
    const float dirY = (float)(dy * invLength);
    const float dirZ = (float)(dz * invLength);

    IVP_Ray_Solver_Template rayTemplate;
    rayTemplate.ray_start_point.set(from.x, from.y, from.z);
    rayTemplate.ray_start_point.hesse = 0.0f;
    rayTemplate.ray_normized_direction.set(dirX, dirY, dirZ);
    rayTemplate.ray_normized_direction.hesse = 0.0f;
    rayTemplate.ray_length = (float)length;
    rayTemplate.ray_flags = 0;

    IVP_Ray_Solver_Min_Hash solver(&rayTemplate);
    solver.check_ray_against_all_objects_in_sim(Environment);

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
            const float vx = (float)(dirX * distance);
            const float vy = (float)(dirY * distance);
            const float vz = (float)(dirZ * distance);
            out->Point.x = (float)((double)from.x + vx);
            out->Point.y = (float)((double)from.y + vy);
            out->Point.z = (float)((double)from.z + vz);

            Vector normalOs;
            normalOs.x = hit->hit_surface_direction_os.x;
            normalOs.y = hit->hit_surface_direction_os.y;
            normalOs.z = hit->hit_surface_direction_os.z;
            const Vector normalWs = RotateVector(client->GetOrientation(), normalOs);
            out->Normal.x = normalWs.x;
            out->Normal.y = normalWs.y;
            out->Normal.z = normalWs.z;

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

// Bodies without an object are left out.
// Retail: 0x0628d450
int CPhysicalSystem::FindSphereCollisions(const Vector& center, float radius, CObject** outObjects, int maxObjects)
{
    FIVP_Sphere_Query_Record record;
    record.Center.x = center.x;
    record.Center.y = center.y;
    record.Center.z = center.z;
    record.Radius = radius;
    record.MaxLedgeTreeDepth = 4;

    IVP_Sphere_Object_Query query;
    query.collect_objects(&record, Environment);

    int count = 0;
    for (int i = 0; i < (int)query.Found.n_elems; ++i)
    {
        if (count >= maxObjects)
        {
            break;
        }
        CObject* const client = static_cast<CObject*>(query.Found.elems[i]->client_data);
        if (client != nullptr)
        {
            outObjects[count] = client;
            ++count;
        }
    }
    return count;
}
