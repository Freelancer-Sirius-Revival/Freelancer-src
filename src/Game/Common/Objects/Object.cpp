// CObject: the base of every game object.
//
// Owns the per-class object heaps and the allocation, lookup and enumeration of objects
// (Alloc, Find, FindFirst / FindNext, Count, ShrinkHeaps). Also the engine-instance and physics
// accessors (radius, velocity, mass, impulses, controllers) and the CmnCobject helpers shared
// with the other object files.
//
// Retail: Common.dll, Common\CObject.cpp.

#include "Common/Object.h"
#include "Common/Asteroid.h"
#include "Common/Heap.h"
#include "Common/Hierarchy.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"
#include "ObjectInternal.h"
#include "X86Math/X86Math.h"

#include "Common/IObjDB.h"
#include "Common/PhySys.h"
#include "Common/PhyCollisionStateManager.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Universe.h"
#include "Common/CmnMisc.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"

#include <cstdint>
#include <list>
#include <new>
#include <stdlib.h>

// Types and helpers local to this file.
namespace
{
    // The per-class instance lists, one for each concrete class.
    enum ClassList
    {
        LIST_OBJECT = 0,
        LIST_MINE,
        LIST_COUNTER_MEASURE,
        LIST_BEAM,
        LIST_GUIDED,
        LIST_SOLAR,
        LIST_ASTEROID,
        LIST_SHIP,
        LIST_LOOT,
        LIST_EQUIPMENT,
        LIST_DYNAMIC_ASTEROID,
        LIST_COUNT
    };

    std::list<CObject*> s_ClassLists[LIST_COUNT];
    std::list<CObject*>* s_FindList = nullptr;
    std::list<CObject*>::iterator s_FindNextIt;
    bool s_FindActive = false;

    // The class -> list switch at the head of Count / Find / FindFirst: exactly the
    // eleven concrete classes own a list; any other value (0, CLASS_SIMPLE, CLASS_EQ_OBJ, ...) has
    // none.
    std::list<CObject*>* ListForClass(CObject::Class objectClass)
    {
        switch (objectClass)
        {
        case CObject::CLASS_OBJECT:          return &s_ClassLists[LIST_OBJECT];
        case CObject::CLASS_MINE:            return &s_ClassLists[LIST_MINE];
        case CObject::CLASS_COUNTER_MEASURE:  return &s_ClassLists[LIST_COUNTER_MEASURE];
        case CObject::CLASS_BEAM:            return &s_ClassLists[LIST_BEAM];
        case CObject::CLASS_GUIDED:          return &s_ClassLists[LIST_GUIDED];
        case CObject::CLASS_SOLAR:           return &s_ClassLists[LIST_SOLAR];
        case CObject::CLASS_SHIP:            return &s_ClassLists[LIST_SHIP];
        case CObject::CLASS_LOOT:            return &s_ClassLists[LIST_LOOT];
        case CObject::CLASS_ASTEROID:        return &s_ClassLists[LIST_ASTEROID];
        case CObject::CLASS_EQUIPMENT_OBJ:    return &s_ClassLists[LIST_EQUIPMENT];
        case CObject::CLASS_DYNAMIC_ASTEROID: return &s_ClassLists[LIST_DYNAMIC_ASTEROID];
        default:                            return nullptr;
        }
    }

    bool ClassHasSimpleID(CObject::Class objectClass)
    {
        return objectClass != CObject::CLASS_OBJECT
            && objectClass != CObject::CLASS_EQUIPMENT_OBJ
            && objectClass != CObject::CLASS_DYNAMIC_ASTEROID;
    }

    // Advance the shared search cursor before erasing the object FindNext would return.
    void RemoveFromClassList(CObject* object)
    {
        if (object == nullptr)
            return;
        std::list<CObject*>* list = ListForClass(object->ObjectClass);
        if (list == nullptr)
            return;
        std::list<CObject*>::iterator it = list->begin();
        for (; it != list->end(); ++it)
        {
            if (*it != object)
                continue;

            if (s_FindActive && s_FindList == list && s_FindNextIt == it)
                ++s_FindNextIt;
            list->erase(it);
            return;
        }
    }
} // namespace

// Helpers shared by several CObject-family TUs; declared in ObjectInternal.h.
namespace CmnCobject
{

    // Rotates a world-space vector into object space: the orientation transposed into a local,
    // then the cached 3DMathEngine's TransformMatrix. Used by the InitPhysics of CGuided,
    // CMine, CCounterMeasure, CLoot and CShip before PhySys::AddToAngularVelocityOS, which
    // takes an object-space delta.
    Vector RotateWorldToObjectSpace(Matrix const& orient, Vector const& world)
    {
        Matrix transposed;
        transposed.e[0][0] = orient.e[0][0];
        transposed.e[0][1] = orient.e[1][0];
        transposed.e[0][2] = orient.e[2][0];
        transposed.e[1][0] = orient.e[0][1];
        transposed.e[1][1] = orient.e[1][1];
        transposed.e[1][2] = orient.e[2][1];
        transposed.e[2][0] = orient.e[0][2];
        transposed.e[2][1] = orient.e[1][2];
        transposed.e[2][2] = orient.e[2][2];
        Vector out;
        Acquire3DMathEngine()->TransformMatrix(out, transposed, world);
        return out;
    }

    // The system id: IObjDB::GetZoneDB, then the system's GetID. Used by the InitPhysics of
    // CGuided, CMine, CCounterMeasure, CLoot, CShip and CSolar; none tests the database or the
    // system for null.
    unsigned GetObjectDBSystemID(IObjDB* db)
    {
        Universe::ISystem const* const system = db->GetZoneDB();
        return system->GetID();
    }

    void CopyMatrix9(Matrix& dst, Matrix const& src)
    {
        unsigned row = 0;
        for (; row < 3; ++row)
        {
            unsigned col = 0;
            for (; col < 3; ++col)
                dst.e[row][col] = src.e[row][col];
        }
    }
} // namespace CmnCobject

// Invalidate the handle before deleting an object whose reference count is exactly one.
// Retail: 0x062af610
void DACOM_API CObject::DestroyInstance(long inst)
{
    (void)inst;
    m_EngineInstanceID = -1;
    if (RefCount == 1)
    {
        RefCount = 0;
        delete this;
    }
}

// Retail: 0x062af2e0
CObject::CObject(Class objectClass)
    : CEngineObject()
{
    this->ObjectClass = objectClass;
    PhysicsSystemID = 0;
    BodyPtr = nullptr;
    PhyPart = nullptr;
    SurfaceManager = nullptr;
    GolemController = nullptr;
    PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
    CollisionStateMgr = nullptr;
    Archetype = nullptr;
    RefCount = 0;
}

// CEqObj's copy constructor calls it; the original's CSimple copy constructor repeats the same
// copies, in this order.
// Retail: 0x0627ce00
CObject::CObject(CObject const& other)
    : CEngineObject(other)
    , ObjectClass(other.ObjectClass)
    , PhysicsSystemID(other.PhysicsSystemID)
    , BodyPtr(other.BodyPtr)
    , PhyPart(other.PhyPart)
    , SurfaceManager(other.SurfaceManager)
    , GolemController(other.GolemController)
    , PartMap(other.PartMap)
    , PhysicsControlMode(other.PhysicsControlMode)
    , Phantoms(other.Phantoms)
    , CollisionStateMgr(other.CollisionStateMgr)
    , Archetype(other.Archetype)
    , Advisors(other.Advisors)
    , RefCount(other.RefCount)
{
    // The containers are deep-copied; the archetype is not AddRef'd and RefCount is the
    // source's live count.
}

// Remove the object from searches before notifying advisors and dismantling physics.
// Retail: 0x062af440
CObject::~CObject()
{
    RemoveFromClassList(this);
    // The field is not reset.
    if (m_EngineInstanceID != -1)
        DALib::g_Engine->DestroyInstance(m_EngineInstanceID);
    for (std::list<CBase*>::iterator it = Advisors.begin(); it != Advisors.end(); ++it)
        (*it)->NotifyOfDestruction(this);
    // DetachPhantom unlinks the node itself.
    while (!Phantoms.empty())
        PhySys::DetachPhantom(Phantoms.front());
    PhySys::DeactivatePhysics(this);
    if (Archetype != nullptr)
    {
        Archetype->Release();
        Archetype = nullptr;
    }
}

// Variables local to this file.
namespace
{
    // The six per-size pools behind CObject::operator new/delete, each a Heap(size, -1).
    // Each name identifies the class that supplies the pool's block size.
    Heap s_ObjectHeapBase(sizeof(CObject), -1);
    Heap s_ObjectHeapBeam(sizeof(CBeam), -1);
    Heap s_ObjectHeapGuided(sizeof(CGuided), -1);
    Heap s_ObjectHeapProjectile(sizeof(CProjectile), -1);
    Heap s_ObjectHeapSolar(sizeof(CSolar), -1);
    Heap s_ObjectHeapShip(sizeof(CShip), -1);
} // namespace

// Choose the pool by allocation size so equally sized classes share storage.
// Retail: 0x062adbc0
void* CObject::operator new(unsigned int size) noexcept
{
    // Any other size goes to the CRT malloc.
    switch (size)
    {
    case sizeof(CObject):
        return s_ObjectHeapBase.Malloc();
    case sizeof(CProjectile):
        return s_ObjectHeapProjectile.Malloc();
    case sizeof(CGuided):
        return s_ObjectHeapGuided.Malloc();
    case sizeof(CBeam):
        return s_ObjectHeapBeam.Malloc();
    case sizeof(CSolar):
        return s_ObjectHeapSolar.Malloc();
    case sizeof(CShip):
        return s_ObjectHeapShip.Malloc();
    default:
        return malloc(size);
    }
}

// Retail: 0x062adc40
void CObject::operator delete(void* ptr, unsigned int size)
{
    switch (size)
    {
    case sizeof(CObject):
        s_ObjectHeapBase.Free(ptr);
        return;
    case sizeof(CProjectile):
        s_ObjectHeapProjectile.Free(ptr);
        return;
    case sizeof(CGuided):
        s_ObjectHeapGuided.Free(ptr);
        return;
    case sizeof(CBeam):
        s_ObjectHeapBeam.Free(ptr);
        return;
    case sizeof(CSolar):
        s_ObjectHeapSolar.Free(ptr);
        return;
    case sizeof(CShip):
        s_ObjectHeapShip.Free(ptr);
        return;
    default:
        free(ptr);
        return;
    }
}

// Give the new object one reference and register it in its concrete class list.
// Retail: 0x062aee50
CObject* __cdecl CObject::Alloc(Class objectClass)
{
    // `new X()` resolves to CObject::operator new(sizeof(X)), the same pool the original uses.
    // AddRef has no null test, so a failed allocation crashes, as in the original. Any other
    // class returns 0.
    CObject* result = nullptr;
    switch (objectClass)
    {
    case CLASS_OBJECT:
        result = new CObject(CLASS_OBJECT);
        result->AddRef();
        s_ClassLists[LIST_OBJECT].push_back(result);
        break;
    case CLASS_BEAM:
        result = new CBeam(CLASS_BEAM);
        result->AddRef();
        s_ClassLists[LIST_BEAM].push_back(result);
        break;
    case CLASS_GUIDED:
        result = new CGuided(CLASS_GUIDED);
        result->AddRef();
        s_ClassLists[LIST_GUIDED].push_back(result);
        break;
    case CLASS_MINE:
        result = new CMine(CLASS_MINE);
        result->AddRef();
        s_ClassLists[LIST_MINE].push_back(result);
        break;
    case CLASS_COUNTER_MEASURE:
        result = new CCounterMeasure(CLASS_COUNTER_MEASURE);
        result->AddRef();
        s_ClassLists[LIST_COUNTER_MEASURE].push_back(result);
        break;
    case CLASS_SOLAR:
        result = new CSolar(CLASS_SOLAR);
        result->AddRef();
        s_ClassLists[LIST_SOLAR].push_back(result);
        break;
    case CLASS_SHIP:
        result = new CShip();
        result->AddRef();
        s_ClassLists[LIST_SHIP].push_back(result);
        break;
    case CLASS_LOOT:
        result = new CLoot(CLASS_LOOT);
        result->AddRef();
        s_ClassLists[LIST_LOOT].push_back(result);
        break;
    case CLASS_ASTEROID:
        result = new CAsteroid();
        result->AddRef();
        s_ClassLists[LIST_ASTEROID].push_back(result);
        break;
    case CLASS_EQUIPMENT_OBJ:
        result = new CEquipmentObj(CLASS_EQUIPMENT_OBJ);
        result->AddRef();
        s_ClassLists[LIST_EQUIPMENT].push_back(result);
        break;
    case CLASS_DYNAMIC_ASTEROID:
        result = new CDynamicAsteroid();
        result->AddRef();
        s_ClassLists[LIST_DYNAMIC_ASTEROID].push_back(result);
        break;
    default:
        break;
    }
    return result;
}

// Retail: 0x062ae7e0
int __cdecl CObject::Count(Class objectClass)
{
    // -1 for a class without a list.
    std::list<CObject*>* const list = ListForClass(objectClass);
    if (list == nullptr)
        return -1;
    return (int)list->size();
}

// The caller owns a reference to the matching engine instance object.
// Retail: 0x062ae960
CObject* __cdecl CObject::Find(long engineInstanceID, Class objectClass)
{
    if (engineInstanceID == -1)
        return nullptr;
    std::list<CObject*>* const list = ListForClass(objectClass);
    if (list == nullptr)
        return nullptr;
    for (std::list<CObject*>::iterator it = list->begin(); it != list->end(); ++it)
    {
        CObject* const obj = *it;
        if (obj->m_EngineInstanceID == engineInstanceID)
        {
            obj->AddRef();
            return obj;
        }
    }
    return nullptr;
}

// Find by game ID and give the caller a reference to the object.
// Retail: 0x062aeb00
CObject* __cdecl CObject::Find(unsigned const& id, Class objectClass)
{
    // Matches CSimple's id. The original reads the id even in the CLASS_OBJECT,
    // CLASS_EQUIPMENT_OBJ and CLASS_DYNAMIC_ASTEROID lists, past the end of those objects;
    // here those entries are skipped.
    std::list<CObject*>* list = ListForClass(objectClass);
    if (list == nullptr)
        return nullptr;
    for (std::list<CObject*>::iterator it = list->begin(); it != list->end(); ++it)
    {
        CObject* const obj = *it;
        if (!ClassHasSimpleID(obj->ObjectClass))
            continue;
        CSimple* const simple = static_cast<CSimple*>(obj);
        if (simple->GetID() == id)
        {
            obj->AddRef();
            return obj;
        }
    }
    return nullptr;
}

// Start a single shared enumeration. FindFirst and FindNext both return borrowed pointers.
// Retail: 0x062aec90
CObject* __cdecl CObject::FindFirst(Class objectClass)
{
    // The list and the cursor are remembered for FindNext. s_FindActive mirrors "list
    // non-null" for RemoveFromClassList.
    s_FindList = ListForClass(objectClass);
    if (s_FindList == nullptr)
    {
        s_FindActive = false;
        return nullptr;
    }
    s_FindNextIt = s_FindList->begin();
    s_FindActive = true;
    if (s_FindNextIt == s_FindList->end())
        return nullptr;
    CObject* obj = *s_FindNextIt;
    ++s_FindNextIt;
    return obj;
}

// Retail: 0x062aee20
CObject* __cdecl CObject::FindNext()
{
    if (!s_FindActive || s_FindList == nullptr)
        return nullptr;
    if (s_FindNextIt == s_FindList->end())
        return nullptr;
    CObject* obj = *s_FindNextIt;
    ++s_FindNextIt;
    return obj;
}

// Retail: 0x062af260
void __cdecl CObject::ShrinkHeaps()
{
    // No live object is released: the original frees its cached list nodes (std::list has no
    // counterpart) and shrinks the six size pools, in this order.
    s_ObjectHeapBase.Shrink();
    s_ObjectHeapBeam.Shrink();
    s_ObjectHeapGuided.Shrink();
    s_ObjectHeapSolar.Shrink();
    s_ObjectHeapShip.Shrink();
    s_ObjectHeapProjectile.Shrink();
}

// Load the archetype and retain its reference until object destruction.
// Retail: 0x062af400
void CObject::Open(Archetype::CRootArchetype* arch)
{
    // No null test.
    arch->Load();
    Archetype = arch;
}

// Advance collision state only while the object has a physics body.
// Retail: 0x062af420
int CObject::Update(float dt, unsigned flags)
{
    (void)flags;
    if (BodyPtr != nullptr)
    {
        PhySys::CPhyCollisionStateManager* mgr = CollisionStateMgr;
        if (mgr != nullptr)
            mgr->Update(dt);
    }
    return 0;
}

// Use the engine extent when no body exists and return the centre in world coordinates.
// Retail: 0x062ad980
float CObject::GetPhysicalRadiusR(Vector& outCenter) const
{
    if (BodyPtr != nullptr)
        return PhySys::GetRadiusR(this, false, outCenter);

    // Otherwise the engine extent, its centre transformed to world by the 3DMathEngine. No
    // null tests.
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(m_EngineInstanceID, INSTANCE_EXTENT_SUBTREE, &radius, &outCenter);
    CI3DMathEngine* const math = Acquire3DMathEngine();
    Vector world;
    math->TransformXform(world, GetTransform(), outCenter);
    outCenter = world;
    return radius;
}

// Retail: 0x0627cdd0
float CObject::HierarchyRadius() const
{
    Vector discard;
    return GetPhysicalRadiusR(discard);
}

// Helpers local to this file.
namespace
{
    // A child whose user data is parent is descended with the same parent; any other user
    // data is inserted into set and descended from its own engine instance. No null test on
    // the user data.
    // Retail: 0x062ad6f0
    void CollectHierarchyObjects(CObject* parent, long inst, CheapSet<CObject*, std::less<CObject*>>& set)
    {
        InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
            inst, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
        while (child != INVALID_INSTANCE_INDEX)
        {
            CObject* const obj = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(child));
            if (obj == parent)
            {
                CollectHierarchyObjects(parent, child, set);
            }
            else
            {
                set.Insert(obj);
                CollectHierarchyObjects(obj, obj->GetIndex(), set);
            }
            child = DALib::g_Engine->GetRelatedInstance(inst, RELATED_CHILDREN, child);
        }
    }
} // namespace

// Collect intruder roots across the collision-enabled members of the hierarchy.
// Retail: 0x062ad7c0
void CObject::GetIntruderSetR(CheapSet<CObject*, std::less<CObject*>>& out)
{
    CheapSet<CObject*, std::less<CObject*>> hierarchy;
    hierarchy.Insert(this);
    CollectHierarchyObjects(this, m_EngineInstanceID, hierarchy);
    for (std::vector<CObject*>::iterator it = hierarchy.Items.begin(); it != hierarchy.Items.end(); ++it)
    {
        CObject* const obj = *it;
        if (PhySys::GetCollisionState(obj))
            obj->CollisionStateMgr->GetIntrudingCobjs(true, out);
    }
}

// Retail: 0x0627cdf0
float CObject::HierarchyRadius(Vector& outCenter) const
{
    return GetPhysicalRadiusR(outCenter);
}

// Retail: 0x0627d120
Vector CObject::GetVelocity() const
{
    if (BodyPtr != nullptr)
    {
        return PhySys::GetVelocity(this);
    }
    Vector out = {0.0f, 0.0f, 0.0f};
    return out;
}

// Retail: 0x062ada60
float CObject::GetMass() const
{
    // No null test on the archetype.
    if (BodyPtr != nullptr)
        return PhySys::GetMass(this);
    return Archetype->Mass;
}

// Return angular velocity in world space, or zero without a body.
// Retail: 0x0627d150
Vector CObject::GetAngularVelocity() const
{
    if (BodyPtr != nullptr)
    {
        Vector const objSpace = PhySys::GetAngularVelocityOS(this);
        Vector world;
        Acquire3DMathEngine()->TransformMatrix(world, m_Orientation, objSpace);
        return world;
    }
    return Vector{0.0f, 0.0f, 0.0f};
}

// Retail: 0x062ada80
void CObject::BeamObject(Vector const& pos, Matrix const& orient, bool attach)
{
    PhySys::BeamR(this, pos, orient, attach);
}

// Retail: 0x062a8920
void CObject::DisableControllers()
{
}

// Retail: 0x062a8920
void CObject::EnableControllers()
{
}

// Retail: 0x062ad520
void CObject::UnmakePhysical()
{
    DisableControllers();
    PhySys::UnMakePhysicalR(this);
}

// Retail: 0x062ad4f0
void CObject::RemakePhysical(PhySys::CreateParms const& parms, float radius)
{
    PhySys::ReMakePhysicalR(this, parms, radius);
    EnableControllers();
}

// Retail: 0x0627d1e0
long CObject::PartToInst(unsigned partID) const
{
    // Without a SurfaceManager, the object's own instance.
    if (SurfaceManager == nullptr)
        return m_EngineInstanceID;
    for (std::vector<PartMapEntry>::const_iterator it = PartMap.begin(); it != PartMap.end(); ++it)
    {
        if (it->PartID == partID)
            return it->EngineInstanceID;
    }
    return -1;
}

// Retail: 0x0627d0b0
Vector CObject::GetMomentOfInertia() const
{
    if (BodyPtr != nullptr)
    {
        return PhySys::GetMomentOfInertia(this);
    }
    Vector out = {0.0f, 0.0f, 0.0f};
    return out;
}

// Retail: 0x0627d0e0
void CObject::AddImpulse(Vector const& impulse)
{
    if (BodyPtr != nullptr)
    {
        PhySys::LinearImpulse(this, impulse, 1.0f);
    }
}

// Retail: 0x0627d100
void CObject::AddImpulse(Vector const& impulse, Vector const& point)
{
    if (BodyPtr != nullptr)
    {
        PhySys::AddImpulseAtPoint(this, impulse, point);
    }
}

// Retail: 0x0627d220
unsigned CObject::InstToPart(long engineInst) const
{
    // No SurfaceManager test, unlike PartToInst.
    for (std::vector<PartMapEntry>::const_iterator it = PartMap.begin(); it != PartMap.end(); ++it)
    {
        if (it->EngineInstanceID == engineInst)
            return it->PartID;
    }
    return 0;
}

// Retail: 0x0627d250
bool CObject::IsShieldPart(unsigned partID) const
{
    for (std::vector<PartMapEntry>::const_iterator it = PartMap.begin(); it != PartMap.end(); ++it)
    {
        if (it->PartID == partID)
            return it->ShieldPart != 0;
    }
    return false;
}

// Retail: 0x062ad4c0
bool CObject::FlagPartAsShield(unsigned partID)
{
    for (std::vector<PartMapEntry>::iterator it = PartMap.begin(); it != PartMap.end(); ++it)
    {
        if (it->PartID == partID)
        {
            it->ShieldPart = 1;
            return true;
        }
    }
    return false;
}

// Retail: 0x062ad470
bool CObject::GetSurfaceExtents(Vector& outMin, Vector& outMax) const
{
    if (PhyPart == nullptr)
        return false;
    outMin = PhyPart->ExtentsMin;
    outMax = PhyPart->ExtentsMax;
    return true;
}

Archetype::CRootArchetype* CObject::GetArchetype() const
{
    return Archetype;
}

// Retail: 0x062af600
unsigned CObject::AddRef()
{
    RefCount += 1;
    return RefCount;
}

// Retail: 0x062af640
unsigned CObject::Release()
{
    unsigned next = RefCount - 1;
    RefCount = next;
    if (next == 0)
        delete this;
    return next;
}

// Register for destruction notifications. Removing an advisor removes all its entries.
// Retail: 0x062af660
void CObject::Advise(CBase* advisor, bool on)
{
    if (on)
    {
        Advisors.push_back(advisor);
        return;
    }
    Advisors.remove(advisor);
}

// Switch collisions for every body in the instance hierarchy.
// Retail: 0x062ad540
void CObject::EnableCollisionsR(bool enable)
{
    // No null tests.
    CheapSet<CObject*, std::less<CObject*>> hierarchy;
    hierarchy.Insert(this);
    CollectHierarchyObjects(this, m_EngineInstanceID, hierarchy);
    for (std::vector<CObject*>::iterator it = hierarchy.Items.begin(); it != hierarchy.Items.end(); ++it)
    {
        CObject* const obj = *it;
        if (obj->BodyPtr != nullptr)
            PhySys::SetCollisionState(obj, enable);
    }
}

// Create a behavior manager with graph zero if the equipped object has none.
// Retail: 0x062d4ba0
COMMON_API IBehaviorManager* __cdecl GetBehaviorManager(IObjRW* obj)
{
    if (obj == nullptr)
        return nullptr;
    CEqObj* const eqObj = static_cast<CEqObj*>(const_cast<CObject*>(obj->Cobject()));
    if (eqObj == nullptr || !IsObjectClass(eqObj, CObject::CLASS_EQ_OBJ))
        return nullptr;
    IBehaviorManager* const manager = eqObj->GetBehaviorInterface();
    if (manager != nullptr)
        return manager;
    return eqObj->CreateBehaviorInterface(obj, 0);
}

// CObject update-flag constants, exported by the original. UPDATE_DUMB is
// NO_DYNAMICS|NO_SCANNER|NO_BEHAVIOR|NO_ACTIONS|NO_COUNTERMEASURE_AI.
unsigned int const CObject::UPDATE_DEFAULT = 0x00;
unsigned int const CObject::NO_DYNAMICS = 0x01;
unsigned int const CObject::NO_SCANNER = 0x04;
unsigned int const CObject::NO_BEHAVIOR = 0x08;
unsigned int const CObject::NO_ACTIONS = 0x10;
unsigned int const CObject::NO_COUNTERMEASURE_AI = 0x20;
unsigned int const CObject::UPDATE_DUMB = 0x3D;

// Retail: 0x062ada20
Vector CObject::GetCenterOfMass() const
{
    // Without a body, m_WorldPosition as is (no transform, unlike GetPhysicalRadiusR's
    // fallback).
    if (BodyPtr != nullptr)
        return PhySys::GetCenterOfMass(this);
    return m_WorldPosition;
}

// Does nothing, as in the original.
// Retail: 0x062a8920
void __cdecl ToggleIceCap(bool on)
{
    (void)on;
}
