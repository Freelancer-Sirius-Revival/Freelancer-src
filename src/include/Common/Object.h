// CObject, the base of all simulated objects, with CEngineObject and CEquipmentObj. See
// docs/re/common_physys.md.
//
// Retail: Common.dll, class CObject and its subclasses.

#pragma once

#include "Exports.h"

#include "Archetype.h"
// Only the files that include this header need the next three.
#include "BaseProperties.h"
#include "EqObjArchetype.h"
#include "IObjDB.h"
#include "PhySys.h"
#include "CheapSet.h"
#include "DACOM/DACOM.h"
#include "EngBase/IEngineInstance.h"

struct IObjRW;
struct CSolar;
class IBehaviorManager;
class IVP_SurfaceManager;
class IVP_Real_Object;
class IVP_Controller;
namespace PhySys
{
    class CPhyCollisionStateManager;
}

#include <cmath>
#include <cstddef>
#include <list>
#include <map>
#include <set>
#include <vector>

// A part of an object: the CRC of its hardpoint name, its engine instance and whether it is a
// shield.
struct PartMapEntry
{
    unsigned PartID;
    long EngineInstanceID;
    unsigned char ShieldPart;
};

// The engine instance of an object with its transform and radius. The engine calls the private
// functions through IEngineInstance.
struct COMMON_API CEngineObject : public IEngineInstance  // retail: EngineObject
{
public:
    CEngineObject();
    virtual ~CEngineObject();

private:
    virtual void DACOM_API InitializeInstance(long inst);  // retail: initialize_instance
    virtual void DACOM_API CreateInstance(long inst);  // retail: create_instance
    virtual void DACOM_API DestroyInstance(long inst);  // retail: destroy_instance
    virtual void DACOM_API SetPosition(long inst, Vector const& pos);  // retail: set_position
    virtual Vector const& DACOM_API GetPosition(long inst) const;  // retail: get_position
    // retail: set_orientation
    virtual void DACOM_API SetOrientation(long inst, Matrix const& orient);
    virtual Matrix const& DACOM_API GetOrientation(long inst) const;  // retail: get_orientation
    // retail: set_transform
    virtual void DACOM_API SetTransform(long inst, Transform const& xform);
    virtual Transform const& DACOM_API GetTransform(long inst) const;  // retail: get_transform
    // retail: get_centered_radius
    virtual void DACOM_API GetCenteredRadius(long inst, float* outRadius,
                                               Vector* outCenter) const;
    // retail: set_centered_radius
    virtual void DACOM_API SetCenteredRadius(long inst, float newRadius,
                                               Vector const& center);
    // retail: set_instance_flags
    virtual void DACOM_API SetInstanceFlags(long inst, unsigned long flags);
    // retail: get_instance_flags
    virtual unsigned long DACOM_API GetInstanceFlags(long inst) const;
    virtual bool DACOM_API JointChanged(long inst);  // retail: joint_changed
    // The velocities of the base are always 0.
    virtual Vector const& DACOM_API GetVelocity(long inst) const;  // retail: get_velocity
    virtual void DACOM_API SetVelocity(long inst, Vector const& vel);  // retail: set_velocity
    // retail: get_angular_velocity
    virtual Vector const& DACOM_API GetAngularVelocity(long inst) const;
    // retail: set_angular_velocity
    virtual void DACOM_API SetAngularVelocity(long inst, Vector const& angVel);

public:
    void SetPosition(Vector const& pos);  // retail: set_position
    void SetOrientation(Matrix const& orient);  // retail: set_orientation
    void SetTransform(Transform const& xform);  // retail: set_transform
    Transform const& GetTransform() const;  // retail: get_transform
    Matrix const& GetOrientation() const;  // retail: get_orientation
    Vector const& GetPosition() const;  // retail: get_position
    long GetIndex() const;  // retail: get_index
    float const GetRadius() const;  // retail: get_radius
    void UpdateTree() const;  // retail: update_tree

protected:
    int m_EngineInstanceID;
    Transform m_Transform;

private:
    float m_Radius;
    Vector m_RadiusCenter;
    unsigned long m_InstanceFlags;

private:
    void SetCenteredRadius(float newRadius, Vector const& center);  // retail: set_centered_radius
};

struct COMMON_API CObject : public CEngineObject
{
    // The classes. A class has all bits of its bases; see IsObjectClass.
    enum Class
    {
        CLASS_OBJECT = 1,
        CLASS_SIMPLE = 0x03,
        CLASS_EQ_OBJ = 0x103,
        // The base of mines, counter-measures, beams and missiles.
        CLASS_PROJECTILE = 0x07,
        // The base of beams and missiles.
        CLASS_MUNITION = 0x27,
        CLASS_MINE = 0x0f,
        CLASS_COUNTER_MEASURE = 0x17,
        CLASS_BEAM = 0x67,
        CLASS_GUIDED = 0xa7,
        CLASS_SOLAR = 0x303,
        CLASS_SHIP = 0x503,
        CLASS_LOOT = 0x803,
        CLASS_ASTEROID = 0x1003,
        CLASS_EQUIPMENT_OBJ = 0x2001,
        CLASS_DYNAMIC_ASTEROID = 0x4001
    };

    // The flags of Update. UPDATE_DUMB has all NO_ bits.
    static unsigned int const UPDATE_DEFAULT;
    static unsigned int const NO_DYNAMICS;
    static unsigned int const NO_SCANNER;
    static unsigned int const NO_BEHAVIOR;
    static unsigned int const NO_ACTIONS;
    static unsigned int const NO_COUNTERMEASURE_AI;
    static unsigned int const UPDATE_DUMB;

protected:
    explicit CObject(Class objectClass = CLASS_OBJECT);

public:
protected:
    // Objects are deleted by Release.
    virtual ~CObject();

public:
    // Deletes the object if it holds the last reference.
    virtual void DACOM_API DestroyInstance(long inst);  // retail: destroy_instance

    // The caller owns the reference.
    static CObject* __cdecl Alloc(Class objectClass);
    static int __cdecl Count(Class objectClass);
    static CObject* __cdecl Find(long engineInstanceID, Class objectClass);
    static CObject* __cdecl Find(WorldObjectID const& id, Class objectClass);
    // No new references. Both use one cursor for all classes.
    static CObject* __cdecl FindFirst(Class objectClass);
    static CObject* __cdecl FindNext();
    static void __cdecl ShrinkHeaps();  // retail: ReleaseAll

    virtual void Open(Archetype::CRootArchetype* arch);  // retail: open
    // For all objects of the instance tree.
    void EnableCollisionsR(bool enable);  // retail: enable_collisions_r
    virtual int Update(float dt, unsigned flags);  // retail: update
    // 0 without a body.
    virtual Vector GetVelocity() const;  // retail: get_velocity
    // In world space. 0 without a body.
    virtual Vector GetAngularVelocity() const;  // retail: get_angular_velocity
    // UnmakePhysical and RemakePhysical call these.
    virtual void DisableControllers();  // retail: disable_controllers
    virtual void EnableControllers();  // retail: enable_controllers
    virtual float GetPhysicalRadiusR(Vector& outCenter) const;  // retail: get_physical_radius_r
    float HierarchyRadius() const;  // retail: hierarchy_radius
    float HierarchyRadius(Vector& outCenter) const;  // retail: hierarchy_radius
    // The objects of the instance tree, and the objects inside their active phantoms.
    // retail: get_intruder_set_r
    void GetIntruderSetR(CheapSet<CObject*, std::less<CObject*>>& out);
    virtual Vector GetCenterOfMass() const;  // retail: get_center_of_mass
    // The archetype's mass without a body.
    virtual float GetMass() const;  // retail: get_mass
    // False without a physics part.
    // retail: get_surface_extents
    virtual bool GetSurfaceExtents(Vector& outMin, Vector& outMax) const;
    virtual void UnmakePhysical();  // retail: unmake_physical
    // retail: remake_physical
    virtual void RemakePhysical(PhySys::CreateParms const& parms, float radius);
    // Moves the attached objects, too. attach is optimizeForRepeatedCalls of PhySys::BeamR.
    // retail: beam_object
    virtual void BeamObject(Vector const& pos, Matrix const& orient, bool attach);
    // -1 if the part does not exist.
    long PartToInst(unsigned partID) const;  // retail: part_to_inst
    // 0 without a body.
    Vector GetMomentOfInertia() const;  // retail: get_moment_of_inertia
    // Does nothing without a body.
    void AddImpulse(Vector const& impulse);  // retail: add_impulse
    // Does nothing without a body.
    void AddImpulse(Vector const& impulse, Vector const& point);  // retail: add_impulse
    // 0 if no part has this instance.
    unsigned InstToPart(long engineInst) const;  // retail: inst_to_part
    bool IsShieldPart(unsigned partID) const;  // retail: is_shield_part
    // False if the part does not exist.
    bool FlagPartAsShield(unsigned partID);  // retail: flag_part_as_shield

    Archetype::CRootArchetype* GetArchetype() const;  // retail: get_archetype
    unsigned AddRef();
    unsigned Release();
    // on adds advisor, otherwise it is removed.
    void Advise(CBase* advisor, bool on);  // retail: advise

    // noexcept: new returns null when the memory is used up.
    static void* operator new(unsigned int size) noexcept;
    static void operator delete(void* ptr, unsigned int size);

    CObject& operator=(CObject const&) = delete;

    void SetBody(IVP_Real_Object* body, StarSystemID physicsSystemID)
    {
        BodyPtr = body;
        PhysicsSystemID = physicsSystemID;
    }
    void ClearBody()
    {
        BodyPtr = nullptr;
        PhysicsSystemID = NO_SYSTEM_ID;
    }

    Class ObjectClass;
    // The id of the star system in which the body is simulated.
    StarSystemID PhysicsSystemID;
    IVP_Real_Object* BodyPtr;           // null without physics
    // The archetype owns it. Null without physics.
    PhyArch::Part const* PhyPart;
    // Only for a body with several parts.
    IVP_SurfaceManager* SurfaceManager;
    // The controller that moves the body to a target: IVP_Controller_Golem for
    // ANIM_TECHNIQUE_GOLEM, or a CRemotePhysicsController.
    IVP_Controller* GolemController;
    std::vector<PartMapEntry> PartMap;
    // A PhySys::AnimTechnique (retail: anim_technique): how an animation moves the body.
    int PhysicsControlMode;
    // The phantoms attached to this object.
    std::list<void*> Phantoms;
    // Owned.
    PhySys::CPhyCollisionStateManager* CollisionStateMgr;
    Archetype::CRootArchetype* Archetype;
    std::list<CBase*> Advisors;
    unsigned RefCount;
private:

};

// True if object has all bits of objectClass. It must not be null.
inline bool IsObjectClass(CObject const* object, CObject::Class objectClass)
{
    return ((unsigned)object->ObjectClass & (unsigned)objectClass)
        == (unsigned)objectClass;
}

// Null for null or another class.
template <class T>
inline T* ObjectCast(CObject* object, CObject::Class objectClass)
{
    return (object != nullptr && IsObjectClass(object, objectClass)) ? static_cast<T*>(object) : nullptr;
}

template <class T>
inline T const* ObjectCast(CObject const* object, CObject::Class objectClass)
{
    return (object != nullptr && IsObjectClass(object, objectClass)) ? static_cast<T const*>(object) : nullptr;
}

// The body of attached equipment.
class COMMON_API CEquipmentObj : public CObject
{
public:
    explicit CEquipmentObj(Class objectClass = CLASS_EQUIPMENT_OBJ);
    virtual ~CEquipmentObj();

    CEquipmentObj& operator=(CEquipmentObj const&) = delete;
};
