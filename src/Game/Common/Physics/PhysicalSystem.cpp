// CPhysicalSystem, the game's wrapper for one Ipion physics environment (one star system):
// creating bodies, stepping the simulation, collision events and ray and sphere queries.
//
// PhySys::Startup, Shutdown and Update drive it. Also the CPhyPerfCounter that every
// CPhysicalSystem hands to its environment, which does nothing. The class is declared in
// PhySysInternal.h.
//
// Retail: Common.dll, class PhysicalSystem.

#include "PhySysInternal.h"
#include "Common/DecompExtended.h"
#include "Decomp/BitCast.h"

using namespace CmnPhySys;

// ============================================================================
// PhySys::CPhyPerfCounter -- the IVP performance counter every CPhysicalSystem hands to its
// environment. Every function is a no-op except the self-delete when the environment goes away
// and the destructor.
// ============================================================================
namespace PhySys
{
    class CPhyPerfCounter : public IVP_PerformanceCounter  // retail: PhyPerfCounter
    {
    public:
        // Retail: 0x06285df0
        CPhyPerfCounter()
            : Field_0x04(0)
            , Field_0x08(0)
        {
        }

        virtual void start_pcount() override {}
        virtual void pcount(int32_t /*element*/) override {}
        virtual void stop_pcount() override {}

        // The deleting destructor.
        // Retail: 0x06285e30
        virtual void environment_is_going_to_be_deleted(IVP_Environment* /*Env*/) override
        {
            delete this;
        }

        virtual void reset_and_print_performance_counters(float /*timeHi*/,
                                                          float /*timeLo*/) override {}

        // Retail: 0x063602c0
        virtual ~CPhyPerfCounter() {}

    private:
        // Zeroed by the ctor, never read.
        int32_t Field_0x04;
        uint8_t Field_0x08;
    };
}

// Constants local to this file.
namespace
{
    // The licence key create_environment checks with the "digitalanvil" licensee name.
    constexpr uint32_t IVP_LICENSE_KEY = 0x11c2de34;
    // Update: the longest simulation step in seconds.
    constexpr double MAX_SIM_STEP = 0.0999;
    // Update, multiplayer: the accumulated seconds above which the system steps.
    constexpr double MIN_ACCUMULATED_STEP = 0.0051;
    // Update, multiplayer: the shortest remainder step in seconds.
    constexpr float MIN_REMAINDER_STEP = 1.0e-5f;
} // namespace

// Helpers local to this file.
namespace
{
    // The multiplayer time accumulator Update keeps (one double for all
    // systems).
    double s_PhySysSimAccumulator = 0.0;

    // The collision tolerance IVP_Mindist_Settings derives its distances from; the settings
    // object is built at DLL load, so a changed value is handed to it again.
    float s_CollisionTolerance = 0.01f;

    void ApplyCollisionTolerance()
    {
        G_IVP_MindistSettings.SetCollisionTolerance(s_CollisionTolerance);
    }

    // The Ipion tuning globals; the client predicts its own ship, so both sides need the same.
    const DecompExtended::Key PHYSICS_KEYS[] = {
        DecompExtended::Float("Physics", "collision_tolerance", &s_CollisionTolerance, 0.01f,
                            DecompExtended::SIDE_MUST_MATCH, "m",
                            "Base distance used to calculate contact, friction and "
                            "impact thresholds throughout the physics simulation.")
            .Range(0.0001, 1.0),
        DecompExtended::Bool("Physics", "slow_motion_extra_damping", &g_IvpSlowMotionExtraDamping,
                           true, DecompExtended::SIDE_MUST_MATCH,
                           "Objects moving slowly get 0.1 extra linear and angular damping, so "
                           "they come to rest (ships, loot, planets alike). Off, planets keep "
                           "turning, as in Freelancer: HD Edition. On by default, because an "
                           "original client or server has it on."),
    };

    DecompExtended::Registration s_PhysicsKeysRegistration(PHYSICS_KEYS, ApplyCollisionTolerance);

    // The IVP_Compact_Edge part id: the fourth dword of the edge's start point.
    unsigned PhySys_PartIDOfEdge(IVP_Compact_Edge const* edge)
    {
        IVP_U_Float_Point const* point = edge->GetStartPoint();
        return BitCast<unsigned>(point->HesseVal);
    }
} // namespace

CPhysicalSystem::CPhysicalSystem(unsigned systemID)
    : IVP_Listener_Collision(IVP_LISTENER_COLLISION_CALLBACK_PRE_COLLISION)
    , IVP_Collision_Filter_Coll_Group_Ident(0)
    , SystemID(systemID)
    , Environment(nullptr)
    , RefCount(0)
    , StepCount(0)
{
}

// The object's client data is the CObject; a null one is skipped.
// Retail: 0x0628c300
void CPhysicalSystem::event_object_deleted(IVP_Environment_Object_Notify_Event* event)
{
    CObject* const object = static_cast<CObject*>(event->Object->client_data);
    if (object == nullptr)
        return;
    MovingObjects.erase(object);
}

// A null client is skipped, otherwise a unique insert.
// Retail: 0x0628c5b0
void CPhysicalSystem::event_object_revived(IVP_Environment_Object_Notify_Event* event)
{
    CObject* const object = static_cast<CObject*>(event->Object->client_data);
    if (object == nullptr)
        return;
    MovingObjects.insert(object);
}

// The same erase without the null test, so a null client erases a null key
// (normally absent).
// Retail: 0x0628c660
void CPhysicalSystem::event_object_frozen(IVP_Environment_Object_Notify_Event* event)
{
    CObject* const object = static_cast<CObject*>(event->Object->client_data);
    MovingObjects.erase(object);
}

// After the minimum interval, record contacts between game objects and disable any
// projectile involved, even when the other body has no game object.
// Retail: 0x0628c410
void CPhysicalSystem::event_pre_collision(IVP_Event_Collision* event)
{
    // Proceeds only when strictly greater (NaN returns).
    if (!((double)(event->d_time_since_last_collision) > PhySys::g_MinTimeBetweenCollisions))
        return;

    IVP_Contact_Situation* const situation = event->contact_situation;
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

        // A class with the three low bits set (the projectile classes) is taken out of
        // collision after its first contact.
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

// On the filter sub-object. When the base filter allows the pair (== 1) and a
// game filter is installed, the game filter's answer is returned instead.
// Retail: 0x0628c770
int32_t CPhysicalSystem::check_objects_for_collision_detection(IVP_Real_Object* a, IVP_Real_Object* b)
{
    int32_t const result = IVP_Collision_Filter_Coll_Group_Ident::check_objects_for_collision_detection(a, b);
    if (PhySys::g_CollisionFilter != nullptr && result == 1)
        return (int32_t)PhySys::g_CollisionFilter(a, b);
    return result;
}

// Only Environment is cleared; the base's self-delete is not called.
// Retail: 0x0628c7a0
void CPhysicalSystem::environment_will_be_deleted(IVP_Environment* /*Env*/)
{
    Environment = nullptr;
}

// Helpers local to this file.
namespace
{
    // Copy an IVP body's pose into its CObject.
    // Retail: 0x0628cbe0
    void PhySys_SyncObjectFromBody(CObject* object)
    {
        IVP_U_Quat bodyQuat;
        IVP_U_Point bodyPos;
        object->BodyPtr->calc_at_time_AT(&bodyQuat, &bodyPos);

        // The quaternion goes from IVP's (x, y, z, w) to the math engine's (w, x, y, z).
        Vector position;
        position.x = bodyPos.x;
        position.y = bodyPos.y;
        position.z = bodyPos.z;
        Quaternion quat;
        quat.w = bodyQuat.w;
        quat.x = bodyQuat.x;
        quat.y = bodyQuat.y;
        quat.z = bodyQuat.z;

        Matrix orientation;
        Acquire3DMathEngine()->QuaternionToMatrix(orientation, quat);

        object->SetPosition(position);
        object->SetOrientation(orientation);

        // Writing the sphere back invalidates the cached bounds up to the root.
        // The position copy is reused for the sphere centre.
        if (object->GetIndex() != INVALID_INSTANCE_INDEX)
        {
            float extent;
            DALib::g_Engine->GetInstanceExtent(object->GetIndex(), INSTANCE_EXTENT_SELF, &extent, &position);
            DALib::g_Engine->SetInstanceExtent(object->GetIndex(), INSTANCE_EXTENT_SELF, extent, &position);
            PhySys_UpdateJointedChildren(object->GetIndex(), object);
        }

        // CSimple-derived classes re-cache their physical properties.
        if (IsObjectClass(object, CObject::CLASS_SIMPLE))
            static_cast<CSimple*>(object)->CachePhysicalProps();
    }
} // namespace

// The first reference creates the environment and registers this system as a listener.
// Retail: 0x0628c900
void CPhysicalSystem::AddRef()
{
    int const previousRefCount = RefCount;
    RefCount = previousRefCount + 1;
    if (previousRefCount != 0)
        return;

    IVP_Environment_Create_Parms parms;
    parms.CollisionFilter = this;                              // implicit upcast to the filter base
    parms.PerformanceCounter = new PhySys::CPhyPerfCounter();

    Environment = IVP_Environment_Manager::get_environment_manager()->create_environment(
        &parms, "digitalanvil", IVP_LICENSE_KEY);

    // IVP's MAX_SPAWNED_MINDIST_COUNT is written between the division and the call.
    float const psiTime = 1.0f / PhySys::g_PhysicalSimRate;
    G_IVP_MindistSettings.max_spawned_mindist_count = PhySys::g_MaxSpawnedMindistCount;
    Environment->set_delta_PSI_time(psiTime);

    IVP_Range_Manager* const rangeManager = Environment->range_manager;
    rangeManager->look_ahead_time_world = PhySys::g_RmgrLookAheadTimeWorld;
    rangeManager->look_ahead_max_radius_world = PhySys::g_RmgrLookAheadMaxRadiusWorld;
    rangeManager->look_ahead_min_distance_world = PhySys::g_RmgrLookAheadMinDistanceWorld;
    rangeManager->look_ahead_max_distance_world = PhySys::g_RmgrLookAheadMaxDistanceWorld;
    rangeManager->look_ahead_min_seconds_world = PhySys::g_RmgrLookAheadMinSecondsWorld;
    rangeManager->look_ahead_time_intra = PhySys::g_RmgrLookAheadTimeIntra;
    rangeManager->look_ahead_max_radius_intra = PhySys::g_RmgrLookAheadMaxRadiusIntra;
    rangeManager->look_ahead_min_distance_intra = PhySys::g_RmgrLookAheadMinDistanceIntra;
    rangeManager->look_ahead_max_distance_intra = PhySys::g_RmgrLookAheadMaxDistanceIntra;
    rangeManager->look_ahead_min_seconds_intra = PhySys::g_RmgrLookAheadMinSecondsIntra;

    // Zero gravity (the fourth float is not written).
    IVP_U_Point gravity;
    gravity.set(0.0f, 0.0f, 0.0f);
    Environment->set_gravity(&gravity);

    // The IVP helpers take void*, so the base sub-objects are formed first (implicit upcasts).
    IVP_Listener_Object* const objectListener = this;
    IVP_Listener_Collision* const collisionListener = this;
    Environment->add_listener_object(objectListener);
    Environment->add_listener_collision(collisionListener);

    Environment->anomaly_limits->MaxVelocity = PhySys::g_AnomLimitsMaxVelocity;
    Environment->anomaly_limits->MaxAngularVelocityPerPsi = PhySys::g_AnomLimitsMaxAngularVelocityPerPsi;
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

// Clear last tick's contacts and sync moving objects even when multiplayer time is still
// accumulating. All multiplayer systems share the accumulator.
// Retail: 0x0628ca80
void CPhysicalSystem::Update(float dt)
{
    // The result is never used.
    timeGetTime();

    Collisions.clear();

    if (SinglePlayer())
    {
        // A step that is not a number becomes 0, the step of a frame without elapsed time;
        // the rest is clamped when strictly greater.
        if (std::isnan(dt))
            dt = 0.0f;
        if ((double)dt > MAX_SIM_STEP)
            dt = (float)MAX_SIM_STEP;
        SimulateStep(dt);
    }
    else
    {
        // Multiplayer: accumulate, and step only once above MIN_ACCUMULATED_STEP.
        s_PhySysSimAccumulator += (double)dt;
        if (s_PhySysSimAccumulator > MIN_ACCUMULATED_STEP)
        {
            // Whole MAX_SIM_STEP steps, each followed by a sync of the moving objects.
            while (s_PhySysSimAccumulator > MAX_SIM_STEP)
            {
                SimulateStep((float)MAX_SIM_STEP);
                s_PhySysSimAccumulator -= MAX_SIM_STEP;
                for (std::set<CObject*>::iterator it = MovingObjects.begin(); it != MovingObjects.end(); ++it)
                    PhySys_SyncObjectFromBody(*it);
            }
            // The remainder, when above MIN_REMAINDER_STEP.
            if (s_PhySysSimAccumulator > (double)MIN_REMAINDER_STEP)
            {
                SimulateStep((float)s_PhySysSimAccumulator);
            }
            s_PhySysSimAccumulator = 0.0;
        }
    }

    for (std::set<CObject*>::iterator it = MovingObjects.begin(); it != MovingObjects.end(); ++it)
        PhySys_SyncObjectFromBody(*it);
}

void CPhysicalSystem::SimulateStep(float dt)
{
    Environment->simulate_dtime(dt);
    ++StepCount;
}

// The beam's ray through this system's environment: the nearest hit whose object
// is not in the beam's collision group and has a client object moves the beam to the hit point
// and becomes one CollisionEvent.
// Retail: 0x0628ccf0
void CPhysicalSystem::GenerateCollisions(CBeam* beam, Vector const& direction, float length)
{
    // The start is the stored last position when the beam moved, else its position.
    Vector const& source = (beam->GetMoved() != 0) ? beam->GetStoredLastPos() : beam->GetPosition();
    Vector start = source;

    // When g_BulletLengthFudge * 0.5f < length (NaN skips): length += fudge, and the start is
    // pulled back by (direction * fudge) * 0.5f.
    const float fudge = PhySys::g_BulletLengthFudge;
    if ((double)fudge * 0.5f < length)
    {
        length = (float)((double)fudge + length);
        Vector scaled;
        scaled.x = (float)((double)fudge * direction.x);
        scaled.y = (float)((double)fudge * direction.y);
        scaled.z = (float)((double)fudge * direction.z);
        Vector half;
        half.x = (float)(0.5 * scaled.x);
        half.y = (float)(0.5 * scaled.y);
        half.z = (float)(0.5 * scaled.z);
        start.x = (float)((double)start.x - half.x);
        start.y = (float)((double)start.y - half.y);
        start.z = (float)((double)start.z - half.z);
    }

    // The direction is used as given (not normalised here). Both fourth floats are 0.
    IVP_Ray_Solver_Template rayTemplate;
    rayTemplate.ray_start_point.set(start.x, start.y, start.z);
    rayTemplate.ray_start_point.hesse = 0.0f;
    rayTemplate.ray_normized_direction.set(direction.x, direction.y, direction.z);
    rayTemplate.ray_normized_direction.hesse = 0.0f;
    rayTemplate.ray_length = length;
    rayTemplate.ray_flags = 0;

    // Against everything in the simulation.
    IVP_Ray_Solver_Min_Hash solver(&rayTemplate);
    solver.check_ray_against_all_objects_in_sim(Environment);

    if (solver.min_hash.counter <= 0)
        return;

    for (;;)
    {
        IVP_Ray_Hit* const hit = static_cast<IVP_Ray_Hit*>(solver.min_hash.find_min_elem());
        if (hit == nullptr)
            return;
        IVP_Real_Object* const hitObject = hit->hit_real_object;

        // A hit in the beam's own collision group (both names non-empty and equal), or one
        // without a client object, is dropped and the next one taken.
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

        // The distance is the min hash element's key.
        CObject* const client = static_cast<CObject*>(hitObject->client_data);
        const float distance = solver.min_hash.stadium[1]->value;
        PhySys::CollisionEvent event;
        event.ObjectA = client;
        event.ObjectB = beam;
        event.PartIDA = (hit->hit_compact_ledge != nullptr) ? (unsigned)hit->hit_compact_ledge->ClientData
                                                            : 0;
        event.PartIDB = 0;

        // The hit point start + direction * distance becomes the beam's position.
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

        // The object-space hit normal rotated to world space through the cache slot.
        IVP_NarrowPhaseCacheSlot* const slot = hitObject->ResolveNarrowPhaseCacheSlot();
        IVP_U_Point normalWs;
        slot->rotate_slot_to_world_space(&hit->hit_surface_direction_os, &normalWs);
        hitObject->ReleaseNarrowPhaseCacheSlot(slot);
        event.SurfaceNormal.x = normalWs.x;
        event.SurfaceNormal.y = normalWs.y;
        event.SurfaceNormal.z = normalWs.z;

        // The client body's surface speed at the hit point. The point's fourth float is 0.
        IVP_U_Point hitPointWs;
        hitPointWs.set(hitPoint.x, hitPoint.y, hitPoint.z);
        hitPointWs.hesse = 0.0f;
        IVP_U_Point surfaceSpeed;
        client->BodyPtr->core->get_surface_speed(&hitPointWs, &surfaceSpeed);

        const Vector beamVelocity = beam->GetVelocity();
        event.RelativeVelocity.x = (float)((double)beamVelocity.x - surfaceSpeed.x);
        event.RelativeVelocity.y = (float)((double)beamVelocity.y - surfaceSpeed.y);
        event.RelativeVelocity.z = (float)((double)beamVelocity.z - surfaceSpeed.z);

        // Only the first accepted hit is used.
        Collisions.push_back(event);
        return;
    }
}

namespace CmnPhySys
{
    // The pose conversion CreatePolygonBody / CreateBallBody inline: MatrixToQuaternion, then
    // the (W, X, Y, Z) result stored as IVP's (x, y, z, w).
    void PhySys_OrientationToIvpQuat(Matrix const& orientation, IVP_U_Quat& out)
    {
        Quaternion quat;
        Acquire3DMathEngine()->MatrixToQuaternion(quat, orientation);
        out.x = quat.x;
        out.y = quat.y;
        out.z = quat.z;
        out.w = quat.w;
    }
}

// Link the new body and the game object in both directions.
// Retail: 0x0628c7b0
void CPhysicalSystem::CreatePolygonBody(CObject* object,
                                        IVP_RealObjectConstructionTemplate* bodyTemplate)
{
    // The fourth float of the IVP_U_Point is not written.
    IVP_U_Point position;
    position.set(object->GetPosition().x, object->GetPosition().y, object->GetPosition().z);

    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(object->GetOrientation(), rotation);

    if (bodyTemplate->Material == nullptr)
        bodyTemplate->Material = g_PhySysMaterial;

    // Object->SurfaceManager is the one BuildPartIVP_Real stores.
    IVP_Polygon* const body = Environment->create_polygon(object->SurfaceManager, bodyTemplate,
                                                          &rotation, &position);

    object->SetBody(body, SystemID);
    body->client_data = object;
}

// The ball is not bound to a client object.
// Retail: 0x0628c860
IVP_Ball* CPhysicalSystem::CreateBallBody(Vector const& position, Matrix const& orientation, float radius,
                                         IVP_RealObjectConstructionTemplate* bodyTemplate)
{
    IVP_U_Point ballPosition;
    ballPosition.set(position.x, position.y, position.z);

    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(orientation, rotation);

    if (bodyTemplate->Material == nullptr)
        bodyTemplate->Material = g_PhySysMaterial;

    // The radius is passed by address.
    float ballRadius = radius;
    return Environment->create_ball(&ballRadius, bodyTemplate, &rotation, &ballPosition);
}

// ============================================================================
// PhySys::Startup / Shutdown
// ============================================================================

// Acquire the system's environment and create the shared material on first use.
// Retail: 0x06289510
void __cdecl PhySys::Startup(unsigned systemID)
{
    // The material singleton once (both constants doubles rounded to float),
    // then the system by id, created on a miss, and its reference count bumped.
    if (g_PhySysMaterial == nullptr)
    {
        g_PhySysMaterial = new IVP_Material_Simple((float)g_MaterialFriction,
                                                   (float)g_MaterialElasticity);
    }

    std::map<unsigned, CPhysicalSystem>::iterator it = g_PhysicalSystems.find(systemID);
    if (it == g_PhysicalSystems.end())
    {
        // The system is built in place in the map, since AddRef registers it with IVP by
        // address.
        it = g_PhysicalSystems.emplace(std::piecewise_construct, std::forward_as_tuple(systemID),
                                       std::forward_as_tuple(systemID)).first;
    }

    it->second.AddRef();
}

// Drop a reference. When the last system disappears, release the shared material and surface cache.
// Retail: 0x06289910
void __cdecl PhySys::Shutdown(unsigned systemID)
{
    std::map<unsigned, CPhysicalSystem>::iterator it = g_PhysicalSystems.find(systemID);
    if (it != g_PhysicalSystems.end())
    {
        CPhysicalSystem& system = it->second;
        system.Release();
        if (system.RefCount == 0)
            g_PhysicalSystems.erase(it);
    }

    // The material goes when the map is empty, whether or not systemID was found; then IVP's
    // cached point-soup surface is freed.
    if (!g_PhysicalSystems.empty())
        return;

    delete g_PhySysMaterial;
    g_PhySysMaterial = nullptr;
    IVP_SurfaceBuilder_Pointsoup::Cleanup();
}

// ============================================================================
// PhySys::Update
// ============================================================================

// Retail: 0x062899c0
void __cdecl PhySys::Update(unsigned systemID, float dt)
{
    // A missing systemID updates the map head node's unconstructed storage (see
    // PhySys_FindSystem).
    PhySys_FindSystem(systemID).Update(dt);
}

// ============================================================================
// Queries: ray / sphere queries against the system's IVP environment
// ============================================================================

// The ray from -> to against every object of this system's environment, nearest
// hit first, at most maxHits; hits without a client object are skipped. Returns the number
// written.
// Retail: 0x0628d1a0
int CPhysicalSystem::FindRayCollisions(Vector const& from, Vector const& to, PhySys::RayHit* hits, int maxHits)
{
    const float dx = (float)((double)to.x - from.x);
    const float dy = (float)((double)to.y - from.y);
    const float dz = (float)((double)to.z - from.z);

    // x87: the length stays on the stack; each direction component is rounded.
    const double length = sqrt(((double)dy * dy + (double)dz * dz) + (double)dx * dx);
    const double invLength = 1.0 / length;
    const float dirX = (float)(dx * invLength);
    const float dirY = (float)(dy * invLength);
    const float dirZ = (float)(dz * invLength);

    // Both fourth floats are 0.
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

            // The object-space hit normal through the client's orientation.
            Vector normalOs;
            normalOs.x = hit->hit_surface_direction_os.x;
            normalOs.y = hit->hit_surface_direction_os.y;
            normalOs.z = hit->hit_surface_direction_os.z;
            Vector normalWs;
            Acquire3DMathEngine()->TransformMatrix(normalWs, client->GetOrientation(), normalOs);
            out->Normal.x = normalWs.x;
            out->Normal.y = normalWs.y;
            out->Normal.z = normalWs.z;

            // The hit ledge's client data (its part id), or 0.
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

// Every object whose client is non-null goes to outObjects, at most maxObjects.
// Returns the count. Nothing else is tested.
// Retail: 0x0628d450
int CPhysicalSystem::FindSphereCollisions(Vector const& center, float radius, CObject** outObjects, int maxObjects)
{
    FIVP_Sphere_Query_Record record;
    record.Center.x = center.x;
    record.Center.y = center.y;
    record.Center.z = center.z;
    record.Unwritten_0x0c = 0.0f;  // never read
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

