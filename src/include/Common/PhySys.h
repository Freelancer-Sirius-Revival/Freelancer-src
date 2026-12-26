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
#include <cstdlib>
#include <vector>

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

// [PhySysConsts] of constants.ini, see Constants.h. A star system takes the simulation rate, the
// limits and the look-ahead times when its physics start.
struct PhySysConsts
{
    float PhysicalSimRate = 16.0f;
    float AnomLimitsMaxVelocity = 1000.0f;
    float AnomLimitsMaxAngularVelocityPerPsi = 0.94247788f;
    float RmgrLookAheadTimeWorld = 1.0f;
    float RmgrLookAheadMaxRadiusWorld = 5.0f;
    float RmgrLookAheadMinDistanceWorld = 100.0f;
    float RmgrLookAheadMaxDistanceWorld = 1000.0f;
    // From the default of PhysicalSimRate, also when the file sets another rate.
    float RmgrLookAheadMinSecondsWorld = (float)((double)2.1f / PhysicalSimRate);
    float RmgrLookAheadTimeIntra = 0.5f;
    float RmgrLookAheadMaxRadiusIntra = 0.89999998f;
    float RmgrLookAheadMinDistanceIntra = 5.0f;
    float RmgrLookAheadMaxDistanceIntra = 50.0f;
    // As RmgrLookAheadMinSecondsWorld.
    float RmgrLookAheadMinSecondsIntra = (float)((double)2.1f / PhysicalSimRate);
    float DefaultLinearDamping = 1.0f;
    float GolemChildMass = 100000.0f;
    float GolemChildLinearDamp = 1.0f;
    float GolemMaxDeltaPosition = 10.0f;
    float GolemDeltaOrientation = HALF_PI_FLOAT;
    float GolemMaxTorque = 1.0E+12f;
    float GolemForceFactor = 0.8f;
    float GolemDampFactor = 1.0f;
    float GolemTorqueFactor = 0.8f;
    float GolemAngularDampFactor = 1.0f;
    float RcMaxDeltaPosition = 50.0f;
    float RcMaxDeltaOrientation = 5.0f;
    Vector DefaultAngularDamping = {2.0f, 2.0f, 2.0f};
    Vector GolemChildAngularDamp = {1.0f, 1.0f, 1.0f};
    Vector GolemMaxTranslationForce = {1.0e12f, 1.0e12f, 1.0e12f};
    double MaterialFriction = 0.1;
    double MaterialElasticity = 0.9;
    double MinTimeBetweenCollisions = 0.5;
    int MaxSpawnedMindistCount = 100;
};
COMMON_API extern PhySysConsts g_PhySysConsts;

namespace PhySys
{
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

    // The name of a collision group is the id of its object in this radix, at most 7 characters.
    constexpr int COLLISION_GROUP_NAME_RADIX = 24;

    template <size_t Size>
    void SetCollisionGroupName(char (&outName)[Size], WorldObjectID id)
    {
        static_assert(Size >= 8, "the name does not fit");
        _itoa((int)id, outName, COLLISION_GROUP_NAME_RADIX);
    }

    // The mass, damping and collisions of a new body.
    struct CreateParms
    {
        float Mass = 1.0f;
        float LinearDamping = g_PhySysConsts.DefaultLinearDamping;
        Vector AngularDamping = g_PhySysConsts.DefaultAngularDamping;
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
        float LinearDamping = g_PhySysConsts.DefaultLinearDamping;
        Vector AngularDamping = g_PhySysConsts.DefaultAngularDamping;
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

    // Defined in Phantom.cpp.
    struct CPhantom;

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
        void Push(const Vector& force, float dt);  // retail: push
        void Rotate(const Vector& torque, float dt);  // retail: rotate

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
    COMMON_API void __cdecl BuildIVPReal(CObject* object, const CreateParms& parms);
    // retail: BuildIVP_Sphere
    COMMON_API void __cdecl BuildIVPSphere(CObject* object, float radius, const CreateParms& parms);

    // Moves the body inside its core, and the core stays. With a reference body, worldQuat and
    // worldPosition are relative to it. Always true.
    bool __cdecl BeamBodyToWorldPose(IVP_Real_Object* referenceBodyOrNull,
                                     IVP_Real_Object* body,
                                     const IVP_U_Quat* worldQuat,
                                     const Vector& worldPosition);

    // Gives a golem its controller, or merges the body into the core of its root, as parms.Type
    // says.
    void __cdecl AttachGolemController(CObject* object, const CreateParms& parms);

    COMMON_API void __cdecl Attach(CObject* parent, CObject* child);
    COMMON_API void __cdecl Detach(CObject* object, const DetachParms& parms);

    COMMON_API void __cdecl SetMass(CObject* object, float mass);
    COMMON_API float __cdecl GetMass(const CObject* object);
    // Changes only the inverse mass that forces and collisions use. GetMass and the inertia keep
    // the values the body was built with. SetMass and SetMomentOfInertia undo it.
    COMMON_API void __cdecl SetEffectiveMass(CObject* object, float mass);
    COMMON_API void __cdecl SetMomentOfInertia(CObject* object, const Vector& inertia);
    COMMON_API Vector __cdecl GetMomentOfInertia(const CObject* object);

    COMMON_API void __cdecl GetDamping(const CObject* object, float& outLinear, Vector& outAngular);
    COMMON_API void __cdecl SetDamping(CObject* object, float linear, const Vector& angular);

    COMMON_API Vector __cdecl GetVelocity(const CObject* object);
    COMMON_API void __cdecl AddToVelocity(CObject* object, const Vector& delta);
    COMMON_API Vector __cdecl GetAngularVelocityOS(const CObject* object);
    COMMON_API void __cdecl AddToAngularVelocityOS(CObject* object, const Vector& delta);

    COMMON_API void __cdecl AddImpulseAtPoint(CObject* object, const Vector& impulse, const Vector& point);
    COMMON_API void __cdecl LinearImpulse(CObject* object, const Vector& direction, float magnitude);
    COMMON_API void __cdecl AngularImpulse(CObject* object, const Vector& axis, float magnitude);
    COMMON_API void __cdecl AngularImpulseOS(CObject* object, const Vector& axis, float magnitude);

    COMMON_API void __cdecl Wakeup(CObject* object);
    COMMON_API void __cdecl DeactivatePhysics(CObject* object);
    COMMON_API void __cdecl DeactivatePhysicsR(CObject* object);

    COMMON_API bool __cdecl GetCollisionState(const CObject* object);
    COMMON_API void __cdecl SetCollisionState(CObject* object, bool enable);
    COMMON_API const char* __cdecl GetCollisionGroup(const CObject* object);
    COMMON_API void __cdecl SetCollisionGroup(CObject* object, const char* const group);

    COMMON_API Vector __cdecl GetCenterOfMass(const CObject* object);
    COMMON_API float __cdecl GetRadiusR(const CObject* object, bool includeChildren, Vector& outCenter);

    COMMON_API void __cdecl BeamR(CObject* object, const Vector& pos, const Matrix& orient,
                                  bool optimizeForRepeatedCalls);

    COMMON_API void __cdecl RCBegin(CSimple* object, const Vector& pos, const Vector& vel,
                          const Quaternion& orient, const Vector& angVel);
    COMMON_API void __cdecl RCSet(CSimple* object, const Vector& pos, const Quaternion& orient, double time);
    COMMON_API void __cdecl RCEnd(CSimple* object);

    COMMON_API void __cdecl ReMakePhysicalR(CObject* object, const CreateParms& parms, float radius);
    COMMON_API void __cdecl UnMakePhysicalR(CObject* object);

    COMMON_API int __cdecl CreatePhantom(const PhantomParms& parms, const Vector& halfExtents, CPhantom*& outPhantom);
    COMMON_API int __cdecl CreatePhantom(const PhantomParms& parms, float radius, CPhantom*& outPhantom);
    COMMON_API int __cdecl CreatePhantom(const PhantomParms& parms, const PhyArch::Part& part, CPhantom*& outPhantom);
    COMMON_API void __cdecl DestroyPhantom(CPhantom* phantom);
    COMMON_API int __cdecl AttachPhantom(CObject* object, CPhantom* phantom);
    // The phantom keeps its owner.
    COMMON_API int __cdecl DetachPhantom(CPhantom* phantom);
    COMMON_API bool __cdecl GetCollisionStatePhantom(const CPhantom* phantom);
    COMMON_API void __cdecl SetCollisionStatePhantom(CPhantom* phantom, bool enable);
    COMMON_API bool __cdecl GetClosestPhantomIntruderPos(const CPhantom* phantom, unsigned typeMask,
                                               const std::vector<WorldObjectID>& excludedIDs,
                                               CSimple*& outObject, Vector& outPos);

    COMMON_API int __cdecl FindRayCollisions(StarSystemID systemID, const Vector& from, const Vector& to,
                                   RayHit* hits, int maxHits);
    // Only the body of this object. The normals in hits stay as they are.
    COMMON_API int __cdecl FindRayIntersect(const CObject* object, const Vector& from, const Vector& to,
                                  RayHit* hits, int maxHits);
    COMMON_API int __cdecl FindSphereCollisions(StarSystemID systemID, const Vector& center, float radius,
                                      CObject** outObjects, int maxObjects);
    COMMON_API void __cdecl GenerateCollisions(CBeam* beam);
    // The range is valid until the next Update.
    COMMON_API void __cdecl GetCollisions(StarSystemID systemID, const CollisionEvent*& begin,
                                const CollisionEvent*& end);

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
    COMMON_API float __cdecl CalcCollisionDamage(unsigned typeID, const Vector& normal, const Vector& relVel);
    COMMON_API float __cdecl CalcCollisionDamage(float speed, float mass, float otherMass);
}

// Both take the instance off its parent. If it is the root of an object, DetachInstanceInPlace
// releases the object, and DetachInstance makes it a free body and returns it. If it is only a
// part, DetachInstanceInPlace deletes it, and DetachInstance makes a new object of it.
void __cdecl DetachInstanceInPlace(long instanceID);
CObject* __cdecl DetachInstance(long instanceID, const PhySys::DetachParms& parms);
