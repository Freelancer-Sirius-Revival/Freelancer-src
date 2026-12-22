// CObject: the base of every game object.
//
// Also the lists and heaps of all objects, and the helpers of the other object files.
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
    // One list for each concrete class.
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

    // Null for a class without objects of its own.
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

    // Moves the cursor of FindNext on if it points to the object.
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

            if (s_FindList == list && s_FindNextIt == it)
                ++s_FindNextIt;
            list->erase(it);
            return;
        }
    }
} // namespace

// Declared in ObjectInternal.h.
namespace CmnCobject
{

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

// Deletes the object if this was the last reference.
// Retail: 0x062af610
void DACOM_API CObject::DestroyInstance(long inst)
{
    (void)inst;
    m_EngineInstanceID = INVALID_INSTANCE_INDEX;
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

// Out of the list first, so that no search finds it.
// Retail: 0x062af440
CObject::~CObject()
{
    RemoveFromClassList(this);
    // Equipment with a body of its own can be destroyed while the collisions are processed.
    if (BodyPtr != nullptr)
        PhySys_ForgetCollisions(this);
    if (m_EngineInstanceID != INVALID_INSTANCE_INDEX)
        DALib::g_Engine->DestroyInstance(m_EngineInstanceID);
    // DetachPhantom removes the entry.
    while (!Phantoms.empty())
        PhySys::DetachPhantom(Phantoms.front());
    PhySys::DeactivatePhysics(this);
    if (Archetype != nullptr)
    {
        Archetype->Release();
        Archetype = nullptr;
    }
}

// Constants local to this file.
namespace
{
    constexpr int HEAP_UNLIMITED_FREE_BLOCKS = -1;
} // namespace

// Variables local to this file.
namespace
{
    // Each name is the class that gives the block size.
    Heap s_ObjectHeapBase(sizeof(CObject), HEAP_UNLIMITED_FREE_BLOCKS);
    Heap s_ObjectHeapBeam(sizeof(CBeam), HEAP_UNLIMITED_FREE_BLOCKS);
    Heap s_ObjectHeapGuided(sizeof(CGuided), HEAP_UNLIMITED_FREE_BLOCKS);
    Heap s_ObjectHeapProjectile(sizeof(CProjectile), HEAP_UNLIMITED_FREE_BLOCKS);
    Heap s_ObjectHeapSolar(sizeof(CSolar), HEAP_UNLIMITED_FREE_BLOCKS);
    Heap s_ObjectHeapShip(sizeof(CShip), HEAP_UNLIMITED_FREE_BLOCKS);
} // namespace

// Classes of the same size share a heap.
// Retail: 0x062adbc0
void* CObject::operator new(unsigned int size) noexcept
{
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

// Retail: 0x062aee50
CObject* __cdecl CObject::Alloc(Class objectClass)
{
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
    std::list<CObject*>* const list = ListForClass(objectClass);
    if (list == nullptr)
        return -1;
    return (int)list->size();
}

// Retail: 0x062ae960
CObject* __cdecl CObject::Find(long engineInstanceID, Class objectClass)
{
    if (engineInstanceID == INVALID_INSTANCE_INDEX)
        return nullptr;
    std::list<CObject*>* const list = ListForClass(objectClass);
    if (list == nullptr)
        return nullptr;
    for (CObject* obj : *list)
    {
        if (obj->m_EngineInstanceID == engineInstanceID)
        {
            obj->AddRef();
            return obj;
        }
    }
    return nullptr;
}

// Retail: 0x062aeb00
CObject* __cdecl CObject::Find(unsigned const& id, Class objectClass)
{
    // Objects of three classes have no id.
    std::list<CObject*>* list = ListForClass(objectClass);
    if (list == nullptr)
        return nullptr;
    for (CObject* obj : *list)
    {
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

// Retail: 0x062aec90
CObject* __cdecl CObject::FindFirst(Class objectClass)
{
    s_FindList = ListForClass(objectClass);
    if (s_FindList == nullptr)
        return nullptr;
    s_FindNextIt = s_FindList->begin();
    if (s_FindNextIt == s_FindList->end())
        return nullptr;
    CObject* obj = *s_FindNextIt;
    ++s_FindNextIt;
    return obj;
}

// Retail: 0x062aee20
CObject* __cdecl CObject::FindNext()
{
    if (s_FindList == nullptr)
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
    s_ObjectHeapBase.Shrink();
    s_ObjectHeapBeam.Shrink();
    s_ObjectHeapGuided.Shrink();
    s_ObjectHeapSolar.Shrink();
    s_ObjectHeapShip.Shrink();
    s_ObjectHeapProjectile.Shrink();
}

// The destructor releases the archetype.
// Retail: 0x062af400
void CObject::Open(Archetype::CRootArchetype* arch)
{
    arch->Load();
    Archetype = arch;
}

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

// Without a body from the engine. outCenter is in world space.
// Retail: 0x062ad980
float CObject::GetPhysicalRadiusR(Vector& outCenter) const
{
    if (BodyPtr != nullptr)
        return PhySys::GetRadiusR(this, false, outCenter);

    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(m_EngineInstanceID, INSTANCE_EXTENT_SUBTREE, &radius, &outCenter);
    outCenter = TransformPoint(GetTransform(), outCenter);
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
    // A child with the user data parent is a part of the same object, any other child is an
    // attached object.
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

// Retail: 0x062ad7c0
void CObject::GetIntruderSetR(CheapSet<CObject*, std::less<CObject*>>& out)
{
    CheapSet<CObject*, std::less<CObject*>> hierarchy;
    hierarchy.Insert(this);
    CollectHierarchyObjects(this, m_EngineInstanceID, hierarchy);
    for (CObject* obj : hierarchy.Items)
    {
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
    if (BodyPtr != nullptr)
        return PhySys::GetMass(this);
    return Archetype->Mass;
}

// In world space, 0 without a body.
// Retail: 0x0627d150
Vector CObject::GetAngularVelocity() const
{
    if (BodyPtr != nullptr)
    {
        Vector const objSpace = PhySys::GetAngularVelocityOS(this);
        return RotateVector(m_Transform.rotation, objSpace);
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
    if (SurfaceManager == nullptr)
        return m_EngineInstanceID;
    for (PartMapEntry const& part : PartMap)
    {
        if (part.PartID == partID)
            return part.EngineInstanceID;
    }
    return INVALID_INSTANCE_INDEX;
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
    for (PartMapEntry const& part : PartMap)
    {
        if (part.EngineInstanceID == engineInst)
            return part.PartID;
    }
    return 0;
}

// Retail: 0x0627d250
bool CObject::IsShieldPart(unsigned partID) const
{
    for (PartMapEntry const& part : PartMap)
    {
        if (part.PartID == partID)
            return part.ShieldPart != 0;
    }
    return false;
}

// Retail: 0x062ad4c0
bool CObject::FlagPartAsShield(unsigned partID)
{
    for (PartMapEntry& part : PartMap)
    {
        if (part.PartID == partID)
        {
            part.ShieldPart = 1;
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

// off removes all entries of advisor.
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

// For all objects of the instance tree.
// Retail: 0x062ad540
void CObject::EnableCollisionsR(bool enable)
{
    CheapSet<CObject*, std::less<CObject*>> hierarchy;
    hierarchy.Insert(this);
    CollectHierarchyObjects(this, m_EngineInstanceID, hierarchy);
    for (CObject* obj : hierarchy.Items)
    {
        if (obj->BodyPtr != nullptr)
            PhySys::SetCollisionState(obj, enable);
    }
}

// An object without a manager gets one with graph 0.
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

unsigned int const CObject::UPDATE_DEFAULT = 0x00;
unsigned int const CObject::NO_DYNAMICS = 0x01;
unsigned int const CObject::NO_SCANNER = 0x04;
unsigned int const CObject::NO_BEHAVIOR = 0x08;
unsigned int const CObject::NO_ACTIONS = 0x10;
unsigned int const CObject::NO_COUNTERMEASURE_AI = 0x20;
unsigned int const CObject::UPDATE_DUMB =
    NO_DYNAMICS | NO_SCANNER | NO_BEHAVIOR | NO_ACTIONS | NO_COUNTERMEASURE_AI;

// Retail: 0x062ada20
Vector CObject::GetCenterOfMass() const
{
    if (BodyPtr != nullptr)
        return PhySys::GetCenterOfMass(this);
    return m_Transform.translation;
}
