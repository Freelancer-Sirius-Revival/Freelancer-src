// PhySys, the layer between the game objects and the physics engine.
//
// The engine is IVP (Ipion). See docs/re/common_physys.md.
//
// Retail: Common.dll, namespace PhySys.

#pragma once

#include "Exports.h"

#include "INIReader.h"
#include "Csys.h"
#include "IDTypes.h"

#include <cstddef>

struct CObject;
struct CSimple;
struct CBeam;

struct IObjDB;

namespace PhyArch
{
    struct Part;
}

// For the type of g_CollisionFilter.
enum IVP_BOOL
{
    IVP_FALSE = 0,
    IVP_TRUE = 1
};

class IVP_Real_Object;

class IVP_Core;
template <class T> class IVP_U_Vector;

class IVP_Time;
class IVP_Event_Sim;

// The controller in CObject::GolemController.
class CFLControllerGolem;

#include "IVP/ivp_controller.h"
#include "Math/Math3D.h"

namespace PhySys
{
    // ReadConstants sets these from the INI file.
    // retail: PHYSICAL_SIM_RATE
    COMMON_API extern float g_PhysicalSimRate;
    // retail: MAX_SPAWNED_MINDIST_COUNT
    COMMON_API extern int g_MaxSpawnedMindistCount;
    // retail: ANOM_LIMITS_MAX_VELOCITY
    COMMON_API extern float g_AnomLimitsMaxVelocity;
    // retail: ANOM_LIMITS_MAX_ANGULAR_VELOCITY_PER_PSI
    COMMON_API extern float g_AnomLimitsMaxAngularVelocityPerPsi;
    // retail: MATERIAL_FRICTION
    COMMON_API extern double g_MaterialFriction;
    // retail: MATERIAL_ELASTICITY
    COMMON_API extern double g_MaterialElasticity;
    // retail: MIN_TIME_BETWEEN_COLLISIONS
    COMMON_API extern double g_MinTimeBetweenCollisions;
    // retail: RMGR_LOOK_AHEAD_TIME_WORLD
    COMMON_API extern float g_RmgrLookAheadTimeWorld;
    // retail: RMGR_LOOK_AHEAD_MAX_RADIUS_WORLD
    COMMON_API extern float g_RmgrLookAheadMaxRadiusWorld;
    // retail: RMGR_LOOK_AHEAD_MIN_DISTANCE_WORLD
    COMMON_API extern float g_RmgrLookAheadMinDistanceWorld;
    // retail: RMGR_LOOK_AHEAD_MAX_DISTANCE_WORLD
    COMMON_API extern float g_RmgrLookAheadMaxDistanceWorld;
    // retail: RMGR_LOOK_AHEAD_MIN_SECONDS_WORLD
    COMMON_API extern float g_RmgrLookAheadMinSecondsWorld;
    // retail: RMGR_LOOK_AHEAD_TIME_INTRA
    COMMON_API extern float g_RmgrLookAheadTimeIntra;
    // retail: RMGR_LOOK_AHEAD_MAX_RADIUS_INTRA
    COMMON_API extern float g_RmgrLookAheadMaxRadiusIntra;
    // retail: RMGR_LOOK_AHEAD_MIN_DISTANCE_INTRA
    COMMON_API extern float g_RmgrLookAheadMinDistanceIntra;
    // retail: RMGR_LOOK_AHEAD_MAX_DISTANCE_INTRA
    COMMON_API extern float g_RmgrLookAheadMaxDistanceIntra;
    // retail: RMGR_LOOK_AHEAD_MIN_SECONDS_INTRA
    COMMON_API extern float g_RmgrLookAheadMinSecondsIntra;
    // retail: DEFAULT_LINEAR_DAMPING
    COMMON_API extern float g_DefaultLinearDamping;
    // retail: DEFAULT_ANGULAR_DAMPING
    COMMON_API extern Vector g_DefaultAngularDamping;
    // retail: GOLEM_CHILD_MASS
    COMMON_API extern float g_GolemChildMass;
    // retail: GOLEM_CHILD_LINEAR_DAMP
    COMMON_API extern float g_GolemChildLinearDamp;
    // retail: GOLEM_CHILD_ANGULAR_DAMP
    COMMON_API extern Vector g_GolemChildAngularDamp;
    // retail: GOLEM_MAX_DELTA_POSITION
    COMMON_API extern float g_GolemMaxDeltaPosition;
    // retail: GOLEM_DELTA_ORIENTATION
    COMMON_API extern float g_GolemDeltaOrientation;
    // retail: GOLEM_MAX_TORQUE
    COMMON_API extern float g_GolemMaxTorque;
    // retail: GOLEM_FORCE_FACTOR
    COMMON_API extern float g_GolemForceFactor;
    // retail: GOLEM_DAMP_FACTOR
    COMMON_API extern float g_GolemDampFactor;
    // retail: GOLEM_TORQUE_FACTOR
    COMMON_API extern float g_GolemTorqueFactor;
    // retail: GOLEM_ANGULAR_DAMP_FACTOR
    COMMON_API extern float g_GolemAngularDampFactor;
    // retail: RC_MAX_DELTA_POSITION
    COMMON_API extern float g_RcMaxDeltaPosition;
    // retail: RC_MAX_DELTA_ORIENTATION
    COMMON_API extern float g_RcMaxDeltaOrientation;
    // retail: GOLEM_MAX_TRANSLATION_FORCE
    COMMON_API extern Vector g_GolemMaxTranslationForce;
    // retail: BULLET_LENGTH_FUDGE
    COMMON_API extern float g_BulletLengthFudge;

    // Whether a and b can collide. Null for no filter.
    typedef IVP_BOOL(__cdecl* CollisionFilterFn)(IVP_Real_Object* a, IVP_Real_Object* b);
    COMMON_API extern CollisionFilterFn g_CollisionFilter;  // retail: m_pCollisionFilter

    // How the body of a part follows its root: golem with a controller of its own, merged as a part
    // of the root's core.
    enum AnimTechnique
    {
        ANIM_TECHNIQUE_NONE = 0,
        ANIM_TECHNIQUE_GOLEM = 1,
        ANIM_TECHNIQUE_MERGED = 2,
    };

    // The name of a collision group is the id of its object in this radix.
    constexpr int COLLISION_GROUP_NAME_RADIX = 24;

    // The mass, damping and collisions of a new body.
    struct CreateParms
    {
        float Mass = 1.0f;
        float LinearDamping = g_DefaultLinearDamping;
        Vector AngularDamping = g_DefaultAngularDamping;
        // The star system.
        StarSystemID SystemID = NO_SYSTEM_ID;

        int Type = ANIM_TECHNIQUE_MERGED; // AnimTechnique of the child parts

        unsigned char PhysicalUnmoveable = 0;
        unsigned char EnableCollisions = 1; // only for BuildIVPReal
        char Name[8] = {};           // the collision group
        unsigned char InertiaSet = 0;
        Vector Inertia{0.0f, 0.0f, 0.0f};
    };

    // For Detach. The fields are the same as in CreateParms.
    struct DetachParms
    {
        float LinearDamping = g_DefaultLinearDamping;
        Vector AngularDamping = g_DefaultAngularDamping;
        char Name[8] = {};           // the collision group
        float Mass = 1.0f;
        unsigned char InertiaSet = 0;
        Vector Inertia{0.0f, 0.0f, 0.0f};
    };

    // Hears which objects enter and leave a phantom. When the phantom is deleted, it gets no call.
    struct CObjectCB
    {
        virtual void Added(CObject* obj) = 0;
        virtual void Deleted(CObject* obj) = 0;
    };

    // For CreatePhantom. Every field needs a value.
    struct PhantomParms
    {
        StarSystemID SystemID;
        unsigned char PhysicalUnmoveable;

        // 1: IVP reports the single ledges of a compound object instead of the whole object.
        unsigned char ResolveCompoundMindists;
        char Name[10];              // the collision group
        Vector Position;
        Matrix Orientation;
        CObjectCB* Listener;
    };

    // A hit of FindRayCollisions or FindRayIntersect.
    struct RayHit
    {
        CObject* Object;
        Vector Point;
        Vector Normal;
        // 0 for none.
        unsigned PartID;
    };

    // A collision of the last step. For object B the signs of SurfaceNormal and RelativeVelocity are
    // opposite. An object that was deleted since is null.
    struct CollisionEvent
    {
        CObject* ObjectA;
        CObject* ObjectB;
        unsigned PartIDA;
        unsigned PartIDB;
        Vector Point;
        Vector SurfaceNormal;
        Vector RelativeVelocity;
    };

    // The base of the game's controllers for forces, for example engines and steering.
#pragma warning(push)
#pragma warning(disable : 4275)
    struct COMMON_API CController : public IVP_Controller_Dependent  // retail: Controller
    {
    public:
        CController();
        virtual ~CController();

        static void __cdecl Register(CController* ctrl, CObject* object);
        static void __cdecl UnRegister(CController* ctrl);

        // Only for the first object. There must be one.
        void Push(Vector const& force, float dt);  // retail: push
        void Rotate(Vector const& torque, float dt);  // retail: rotate

    protected:
        void core_is_going_to_be_deleted_event(IVP_Core* core) override;
        IVP_U_Vector<IVP_Core>* get_associated_controlled_cores() override;
        // IVP calls this in each step.
        void do_simulation_controller(IVP_Event_Sim* eventSim,
                                      IVP_U_Vector<IVP_Core>* coreList) override = 0;
        IVP_CONTROLLER_PRIORITY get_controller_priority() override;
        void Wakeup();  // retail: wakeup

    private:
        IVP_U_Vector<IVP_Core> m_Cores;
    };
#pragma warning(pop)

    COMMON_API void __cdecl Startup(StarSystemID systemID);
    COMMON_API void __cdecl Shutdown(StarSystemID systemID);

    COMMON_API void __cdecl Update(StarSystemID systemID, float dt);

    // retail: BuildIVP_Real
    COMMON_API void __cdecl BuildIVPReal(CObject* object, CreateParms const& parms);
    // retail: BuildIVP_Sphere
    COMMON_API void __cdecl BuildIVPSphere(CObject* object, float radius, CreateParms const& parms);

    // Moves the body inside its core, and the core stays. With a reference body, worldQuat and
    // worldPosition are relative to it. Always true.
    bool __cdecl BeamBodyToWorldPose(IVP_Real_Object* referenceBodyOrNull,
                                     IVP_Real_Object* body,
                                     IVP_U_Quat const* worldQuat,
                                     Vector const& worldPosition);

    // Gives a golem its controller, or merges the body into the core of its root, as parms.Type
    // says.
    void __cdecl AttachGolemController(CObject* object, CreateParms const& parms);

    COMMON_API void __cdecl Attach(CObject* parent, CObject* child);
    COMMON_API void __cdecl Detach(CObject* object, DetachParms const& parms);

    COMMON_API void __cdecl SetMass(CObject* object, float mass);
    COMMON_API float __cdecl GetMass(CObject const* object);
    COMMON_API void __cdecl SetMomentOfInertia(CObject* object, Vector const& inertia);
    COMMON_API Vector __cdecl GetMomentOfInertia(CObject const* object);

    COMMON_API void __cdecl GetDamping(CObject const* object, float& outLinear, Vector& outAngular);
    COMMON_API void __cdecl SetDamping(CObject* object, float linear, Vector const& angular);

    COMMON_API Vector __cdecl GetVelocity(CObject const* object);
    COMMON_API void __cdecl AddToVelocity(CObject* object, Vector const& delta);
    COMMON_API Vector __cdecl GetAngularVelocityOS(CObject const* object);
    COMMON_API void __cdecl AddToAngularVelocityOS(CObject* object, Vector const& delta);

    COMMON_API void __cdecl AddImpulseAtPoint(CObject* object, Vector const& impulse, Vector const& point);
    COMMON_API void __cdecl LinearImpulse(CObject* object, Vector const& direction, float magnitude);
    COMMON_API void __cdecl AngularImpulse(CObject* object, Vector const& axis, float magnitude);
    COMMON_API void __cdecl AngularImpulseOS(CObject* object, Vector const& axis, float magnitude);

    COMMON_API void __cdecl Wakeup(CObject* object);
    COMMON_API void __cdecl DeactivatePhysics(CObject* object);
    COMMON_API void __cdecl DeactivatePhysicsR(CObject* object);

    COMMON_API bool __cdecl GetCollisionState(CObject const* object);
    COMMON_API void __cdecl SetCollisionState(CObject* object, bool enable);
    COMMON_API char const* __cdecl GetCollisionGroup(CObject const* object);
    COMMON_API void __cdecl SetCollisionGroup(CObject* object, char const* const group);

    COMMON_API Vector __cdecl GetCenterOfMass(CObject const* object);
    COMMON_API float __cdecl GetRadiusR(CObject const* object, bool includeChildren, Vector& outCenter);

    COMMON_API void __cdecl BeamR(CObject* object, Vector const& pos, Matrix const& orient,
                                  bool optimizeForRepeatedCalls);

    COMMON_API void __cdecl RCBegin(CSimple* object, Vector const& pos, Vector const& vel,
                          Quaternion const& orient, Vector const& angVel);
    COMMON_API void __cdecl RCSet(CSimple* object, Vector const& pos, Quaternion const& orient, double time);
    COMMON_API void __cdecl RCEnd(CSimple* object);

    COMMON_API void __cdecl ReMakePhysicalR(CObject* object, CreateParms const& parms, float radius);
    COMMON_API void __cdecl UnMakePhysicalR(CObject* object);

    COMMON_API int __cdecl CreatePhantom(PhantomParms const& parms, Vector const& pos, void*& outHandle);
    COMMON_API int __cdecl CreatePhantom(PhantomParms const& parms, float radius, void*& outHandle);
    COMMON_API int __cdecl CreatePhantom(PhantomParms const& parms, PhyArch::Part const& part, void*& outHandle);
    COMMON_API void __cdecl DestroyPhantom(void* handle);
    COMMON_API int __cdecl AttachPhantom(CObject* object, void* handle);
    // The phantom keeps its owner.
    COMMON_API int __cdecl DetachPhantom(void* handle);
    COMMON_API bool __cdecl GetCollisionStatePhantom(void* const handle);
    COMMON_API void __cdecl SetCollisionStatePhantom(void* handle, bool enable);
    COMMON_API bool __cdecl GetClosestPhantomIntruderPos(void* handle, unsigned typeMask, WorldObjectID excludedID,
                                               CSimple*& outObject, Vector& outPos);

    COMMON_API int __cdecl FindRayCollisions(StarSystemID systemID, Vector const& from, Vector const& to,
                                   RayHit* hits, int maxHits);
    // Only the body of this object. The normals in hits stay as they are.
    COMMON_API int __cdecl FindRayIntersect(CObject const* object, Vector const& from, Vector const& to,
                                  RayHit* hits, int maxHits);
    COMMON_API int __cdecl FindSphereCollisions(StarSystemID systemID, Vector const& center, float radius,
                                      CObject** outObjects, int maxObjects);
    COMMON_API void __cdecl GenerateCollisions(CBeam* beam);
    // The range is valid until the next Update.
    COMMON_API void __cdecl GetCollisions(StarSystemID systemID, CollisionEvent const*& begin,
                                CollisionEvent const*& end);

    COMMON_API bool __cdecl AnyActive();
    COMMON_API unsigned __cdecl MovingObjectCount(StarSystemID systemID);
    // 0 for an unknown system.
    COMMON_API unsigned __cdecl GetStepCount(StarSystemID systemID);
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif
    COMMON_API IVP_Time __cdecl GetCurrentTime(StarSystemID systemID);
}

namespace Collision
{
    COMMON_API bool __cdecl Load(class INIReader& reader);
    COMMON_API void __cdecl Free();
    COMMON_API float __cdecl GetImpactDamageFromType(unsigned typeID);
    COMMON_API float __cdecl CalcCollisionDamage(unsigned typeID, Vector const& normal, Vector const& relVel);
    COMMON_API float __cdecl CalcCollisionDamage(float speed, float mass, float otherMass);
}

// Both take the instance off its parent. If it is the root of an object, DetachInstanceInPlace
// releases the object, and DetachInstance makes it a free body and returns it. If it is only a
// part, DetachInstanceInPlace deletes it, and DetachInstance makes a new object of it.
void __cdecl DetachInstanceInPlace(long instanceID);
CObject* __cdecl DetachInstance(long instanceID, PhySys::DetachParms const& parms);
