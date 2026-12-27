// Shared by the physics files, not exported.

#pragma once

#include "Common/PhySys.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Projectile.h"
#include "Common/IObjDB.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/PhyArch.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Common/Csys.h"
#include "Common/Hierarchy.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"
#include "ivp_collision/ivp_collision.h"
#include "ivp_physics/ivp_core.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_environment.h"
#include "ivp_physics/ivp_controller.h"
#include "ivp_physics/ivp_material.h"
#include "ivp_physics/ivp_listener.h"
#include "ivp_physics/ivp_mindist_settings.h"
#include "ivp_collision/ivp_mindist.h"
#include "ivp_collision/ivp_compact_ledge.h"
#include "ivp_compact_builder/ivp_surface_builder_pointsoup.h"
#include "ivp_compact_builder/ivp_surface_builder_ledge_soup.h"
#include "ivp_physics/ivp_surman_polygon.h"
#include "ivp_collision/ivp_ray_solver.h"
#include "ivp_collision/ivp_sphere_query.h"

#include <assert.h>
#include <cstdint>
#include <float.h>
#include <math.h>
#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include <mmsystem.h>  // timeGetTime

// A macro of windows.h.
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

class IVP_Material;

// The physics of one star system.
// retail: PhysicalSystem
struct CPhysicalSystem : public IVP_Listener_Object,
                        public IVP_Listener_Collision,
                        public IVP_Collision_Filter_Coll_Group_Ident
{
    explicit CPhysicalSystem(StarSystemID systemID);
    // The environment stays: Release deletes it.
    virtual ~CPhysicalSystem() {}

    CPhysicalSystem(CPhysicalSystem const&) = delete;
    CPhysicalSystem& operator=(CPhysicalSystem const&) = delete;

    // The first reference creates the environment.
    void AddRef();
    // The last one deletes the environment.
    void Release();
    void Update(float dt);
    void SimulateStep(float dt);
    void GenerateCollisions(CBeam* beam, Vector const& direction, float length);
    int FindRayCollisions(Vector const& from, Vector const& to, PhySys::RayHit* hits, int maxHits);
    int FindSphereCollisions(Vector const& center, float radius, CObject** outObjects, int maxObjects);
    void CreatePolygonBody(CObject* object, IVP_RealObjectConstructionTemplate* bodyTemplate);
    IVP_Ball* CreateBallBody(Vector const& position, Matrix const& orientation, float radius,
                             IVP_RealObjectConstructionTemplate* bodyTemplate);

    // IVP_Listener_Object
    virtual void event_object_deleted(IVP_Environment_Object_Notify_Event* event) override;
    virtual void event_object_created(IVP_Environment_Object_Notify_Event* /*Event*/) override {}
    virtual void event_object_revived(IVP_Environment_Object_Notify_Event* event) override;
    virtual void event_object_frozen(IVP_Environment_Object_Notify_Event* event) override;

    // IVP_Listener_Collision
    virtual void event_pre_collision(IVP_Event_Collision* event) override;

    // IVP_Collision_Filter
    virtual int32_t check_objects_for_collision_detection(IVP_Real_Object* a, IVP_Real_Object* b) override;
    virtual void environment_will_be_deleted(IVP_Environment* env) override;

    StarSystemID SystemID;
    IVP_Environment* Environment;
    std::vector<PhySys::CollisionEvent> Collisions;
    std::set<CObject*> MovingObjects;
    int RefCount;
    unsigned StepCount;
    // In seconds. Multiplayer collects the time of short updates here.
    double CollectedTime = 0.0;
};

struct FLControllerGolemParms : public IVP_Controller_Motion_Parms
{
    float MaxDeltaPosition;        // metres
    float DeltaOrientation;        // radians

    FLControllerGolemParms();
};

namespace CmnPhySys
{

    // IVP measures the distance itself for any negative value.
    constexpr float MERGE_MEASURE_DISTANCE = -1.0f;

    // The material of all bodies.
    extern IVP_Material* g_PhySysMaterial;
    // By system id.
    extern std::map<StarSystemID, CPhysicalSystem> g_PhysicalSystems;

    // The system must exist. Otherwise the result is storage in which no object was constructed.
    inline CPhysicalSystem& PhySys_FindSystem(StarSystemID systemID)
    {
        return g_PhysicalSystems.find(systemID)._Ptr->_Myval.second;
    }

    inline long PhySys_RelatedInstance(long from, unsigned long flags, long cursor)
    {
        return DALib::g_Engine->GetRelatedInstance(from, flags, cursor);
    }

    // Null for an instance without an object.
    inline CObject* PhySys_InstanceObject(long instance)
    {
        return static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(instance));
    }

    inline void PhySys_SetInstanceObject(long instance, CObject* object)
    {
        DALib::g_Engine->SetInstanceUserData(instance, object);
    }

    inline long PhySys_InstanceParent(long instance)
    {
        return DALib::g_Engine->GetInstanceParent(instance);
    }

    void PhySys_UpdateJointedChildren(long instance, CObject const* object);
    void PhySys_OrientationToIvpQuat(Matrix const& orientation, IVP_U_Quat& out);
    // Accepts null.
    void PhySys_DeleteBody(IVP_Real_Object* body);
    // dst = a + b * scale (Phantom.cpp).
    void PhySys_Vec3AddMul(Vector& dst, Vector const& a, Vector const& b, float scale);
    // 1 without a phantom, else 0.
    int PhySys_GetPhantomPosition(void* handle, Vector* outPosition);
    int PhySys_SetPhantomPosition(void* handle, Vector const* newPosition);
}
