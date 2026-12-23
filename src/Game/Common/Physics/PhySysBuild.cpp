// Builds, attaches, detaches and removes the bodies of objects.
//
// Retail: Common.dll, Common\physys.cpp and Common\PhyObj.cpp.

#include "PhySysInternal.h"
#include "Common/Hierarchy.h"
#include "Common/PhyCollisionStateManager.h"
#include "Decomp/TextOrEmpty.h"

using namespace CmnPhySys;

// The surfaces of a body without the parts that were detached.
//
// The client data of a ledge is its part id.
namespace PhySys
{
    class CPhySurfaceManager : public IVP_SurfaceManager_Polygon  // retail: PhySurfaceManager
    {
    public:
        CPhySurfaceManager(const IVP_Compact_Surface* surface, CObject* owner)
            : IVP_SurfaceManager_Polygon(surface)
            , m_Owner(owner)
        {
        }

        // Retail: 0x06289340
        ~CPhySurfaceManager() override {}

        void get_all_ledges_within_radius(const float* center3, float radius, void* rootLedge,
                                          void* otherObject, void* otherSingleLedge,
                                          IVP_SurfaceManager_OutList* outList) override;
        void get_all_terminal_ledges(IVP_SurfaceManager_OutList* outList) override;
        void insert_all_ledges_hitting_ray(IVP_Ray_Solver* raySolver, IVP_Real_Object* realObject) override;

        CObject* GetOwner() const { return m_Owner; }

    private:
        CObject* m_Owner;
    };

    class CRaySolverMaskedSurface : public IVP_Ray_Solver_Os  // retail: RaySolver_MaskedSurface
    {
    public:
        CRaySolverMaskedSurface(IVP_Ray_Solver* raySolver, IVP_Real_Object* objectValue,
                                CPhySurfaceManager* manager)
            : IVP_Ray_Solver_Os(raySolver, objectValue)
            , m_Manager(manager)
        {
        }

        int check_ray_against_compact_ledge_os(const IVP_Compact_Ledge* ledge) override;

    private:
        CPhySurfaceManager* m_Manager;
    };
}

// Helpers local to this file.
namespace
{
    bool PhySys_LedgeIsAttached(CObject const* owner, IVP_Compact_Ledge const* ledge)
    {
        return owner->PartToInst((unsigned)ledge->ClientData) != INVALID_INSTANCE_INDEX;
    }

    void PhySys_DropDetachedLedges(CObject const* owner, IVP_SurfaceManager_OutList* outList)
    {
        for (int32_t index = outList->Count - 1; index >= 0; --index)
        {
            IVP_Compact_Ledge const* const ledge = outList->Elems[index];
            if (PhySys_LedgeIsAttached(owner, ledge))
                continue;
            for (int32_t move = index; move < outList->Count - 1; ++move)
                outList->Elems[move] = outList->Elems[move + 1];
            --outList->Count;
        }
    }
} // namespace

// Retail: 0x06285f10
void PhySys::CPhySurfaceManager::get_all_ledges_within_radius(const float* center3, float radius, void* rootLedge,
                                                             void* otherObject, void* otherSingleLedge,
                                                             IVP_SurfaceManager_OutList* outList)
{
    IVP_SurfaceManager_Polygon::get_all_ledges_within_radius(center3, radius, rootLedge, otherObject,
                                                             otherSingleLedge, outList);
    PhySys_DropDetachedLedges(m_Owner, outList);
}

// Retail: 0x06285fa0
void PhySys::CPhySurfaceManager::get_all_terminal_ledges(IVP_SurfaceManager_OutList* outList)
{
    IVP_SurfaceManager_Polygon::get_all_terminal_ledges(outList);
    PhySys_DropDetachedLedges(m_Owner, outList);
}

// Retail: 0x06285e80
void PhySys::CPhySurfaceManager::insert_all_ledges_hitting_ray(IVP_Ray_Solver* raySolver, IVP_Real_Object* realObject)
{
    CRaySolverMaskedSurface solver(raySolver, realObject, this);
    solver.check_ray_against_compact_surface(compact_surface);
}

// Retail: 0x06285ec0
int PhySys::CRaySolverMaskedSurface::check_ray_against_compact_ledge_os(const IVP_Compact_Ledge* ledge)
{
    if (!PhySys_LedgeIsAttached(m_Manager->GetOwner(), ledge))
        return 0;
    return IVP_Ray_Solver_Os::check_ray_against_compact_ledge_os(ledge);
}

// Helpers local to this file.
namespace
{
    // Replaces the inertia that IVP computes.
    void PhySys_FillTemplateInertia(IVP_RealObjectConstructionTemplate& bodyTemplate,
                                    Vector const& inertia)
    {
        bodyTemplate.AutoCheckRotInertia = 0;
        bodyTemplate.InertiaBoxVector.x = inertia.x;
        bodyTemplate.InertiaBoxVector.y = inertia.y;
        bodyTemplate.InertiaBoxVector.z = inertia.z;
        bodyTemplate.RotInertiaClampFactor = 0.0f;
    }

    void PhySys_FillTemplateDamping(IVP_RealObjectConstructionTemplate& bodyTemplate,
                                    PhySys::CreateParms const& parms)
    {
        bodyTemplate.MassInput = parms.Mass;
        bodyTemplate.SpeedDampInput = parms.LinearDamping;
        bodyTemplate.RotSpeedDampInputX = parms.AngularDamping.x;
        bodyTemplate.RotSpeedDampInputY = parms.AngularDamping.y;
        bodyTemplate.RotSpeedDampInputZ = parms.AngularDamping.z;
    }

    // retail: BuildPartIVP_Real
    // Retail: 0x06289100
    void PhySys_BuildPartIVP_Real(CObject* object, PhyArch::Part const* part, PhySys::CreateParms const& parms)
    {
        if (part->Surface == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                  "BuildPartIVP_Real(): No surface input for part_arch");
            return;
        }

        object->PhyPart = part;
        object->SurfaceManager = new PhySys::CPhySurfaceManager(part->Surface, object);
        object->CollisionStateMgr = new PhySys::CPhyCollisionStateManager(object);

        IVP_RealObjectConstructionTemplate bodyTemplate;
        bodyTemplate.set_short_name(parms.Name);
        PhySys_FillTemplateDamping(bodyTemplate, parms);
        bodyTemplate.FlagsHi = parms.PhysicalUnmoveable;

        // In multiplayer the centre of mass is the origin of the object.
        IVP_U_Matrix comOverride;
        if (!SinglePlayer())
        {
            memset(&comOverride, 0, sizeof(comOverride));
            comOverride.rows[0].k[0] = 1.0f;
            comOverride.rows[1].k[1] = 1.0f;
            comOverride.rows[2].k[2] = 1.0f;
            bodyTemplate.OptionalComOverride = &comOverride;
        }

        if (parms.InertiaSet != 0)
            PhySys_FillTemplateInertia(bodyTemplate, parms.Inertia);

        std::map<unsigned, CPhysicalSystem>::iterator systemIt = g_PhysicalSystems.find(parms.SystemID);
        if (systemIt == g_PhysicalSystems.end())
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                  "Tried to create physics before Ipion was initialized.");
            return;
        }
        systemIt->second.CreatePolygonBody(object, &bodyTemplate);
    }

    void PhySys_AppendPart(CObject* object, unsigned partID, long instance)
    {
        PartMapEntry entry;
        entry.PartID = partID;
        entry.EngineInstanceID = instance;
        entry.ShieldPart = 0;
        object->PartMap.push_back(entry);
    }

    // A free part ('!fxd') becomes an object of its own, any other belongs to owner. The parts
    // below belong to the same object as this one.
    // Retail: 0x06288b30
    void PhySys_BuildInstanceIVP_Real(CObject* owner, long instance, PhySys::CreateParms const& parms)
    {
        IEngine* const engine = DALib::g_Engine;

        // The part id is the CRC of the name.
        NameKey name;
        engine->GetInstanceName(&name, instance);
        unsigned const partID = name.CRC;

        PhyArch::Part const* const part = owner->GetArchetype()->GetPhyPart(partID);
        CObject* recursionOwner = owner;
        if (part != nullptr && part->NotFixed == 0)
        {
            CObject* const newObject = CObject::Alloc(CObject::CLASS_OBJECT);
            newObject->Open(owner->GetArchetype());
            engine->SetInstanceTransform(instance, newObject);
            PhySys_SetInstanceObject(instance, newObject);
            PhySys_AppendPart(newObject, partID, instance);
            PhySys_BuildPartIVP_Real(newObject, part, parms);
            PhySys::AttachGolemController(newObject, parms);
            recursionOwner = newObject;
        }
        else
        {
            PhySys_SetInstanceObject(instance, owner);
            PhySys_AppendPart(owner, partID, instance);
        }

        for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
             child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
        {
            PhySys_BuildInstanceIVP_Real(recursionOwner, child, parms);
        }
    }
} // namespace

// The parts get mass and damping by the kind of animation.
// Retail: 0x06288970
void __cdecl PhySys::BuildIVPReal(CObject* object, CreateParms const& parms)
{
    long const instance = object->GetIndex();

    PhySys_SetInstanceObject(instance, object);

    NameKey name;
    DALib::g_Engine->GetInstanceName(&name, instance);
    PhySys_AppendPart(object, name.CRC, instance);

    PhyArch::Part const* part = object->GetArchetype()->GetPhyPart(name.CRC);
    if (part == nullptr)
        part = PhyArch::GetDefaultPart();
    PhySys_BuildPartIVP_Real(object, part, parms);

    if (object->BodyPtr == nullptr)
    {
        char const* const partName = TextOrEmpty(name.Name);
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: BuildIVP_Real(): failed to create ivp_real for part (%s) in file (%s).",
              __FILE__, __LINE__, partName, object->GetArchetype()->DAArchetype.Value);
        return;
    }

    // Only the root can be static.
    CreateParms childParms = parms;
    childParms.PhysicalUnmoveable = 0;
    if (parms.Type == PhySys::ANIM_TECHNIQUE_GOLEM)
    {
        childParms.Mass = g_GolemChildMass;
        childParms.LinearDamping = g_GolemChildLinearDamp;
        childParms.AngularDamping.x = g_GolemChildAngularDamp.x;
        childParms.AngularDamping.y = g_GolemChildAngularDamp.y;
        childParms.AngularDamping.z = g_GolemChildAngularDamp.z;
    }
    else if (parms.Type == PhySys::ANIM_TECHNIQUE_MERGED)
    {
        childParms.Mass = 1.0f;
        childParms.LinearDamping = g_DefaultLinearDamping;
        childParms.AngularDamping.x = g_DefaultAngularDamping.x;
        childParms.AngularDamping.y = g_DefaultAngularDamping.y;
        childParms.AngularDamping.z = g_DefaultAngularDamping.z;
    }

    for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
         child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
    {
        PhySys_BuildInstanceIVP_Real(object, child, childParms);
    }

    if (parms.EnableCollisions != 0)
        object->EnableCollisionsR(true);
}

// Only a ball with collisions gets a collision state manager.
// Retail: 0x06289370
void __cdecl PhySys::BuildIVPSphere(CObject* object, float radius, CreateParms const& parms)
{
    IVP_RealObjectConstructionTemplate bodyTemplate;
    bodyTemplate.set_short_name(parms.Name);

    bodyTemplate.MassInput = parms.Mass;
    bodyTemplate.FlagsHi = parms.PhysicalUnmoveable;
    bodyTemplate.SpeedDampInput = parms.LinearDamping;
    bodyTemplate.RotSpeedDampInputX = parms.AngularDamping.x;
    bodyTemplate.RotSpeedDampInputY = parms.AngularDamping.y;
    bodyTemplate.RotSpeedDampInputZ = parms.AngularDamping.z;

    // The system must exist, see PhySys_FindSystem.
    CPhysicalSystem& system = PhySys_FindSystem(parms.SystemID);

    IVP_Ball* const body =
        system.CreateBallBody(object->GetPosition(), object->GetOrientation(), radius, &bodyTemplate);
    object->SetBody(body, system.SystemID);
    body->client_data = object;

    if (parms.EnableCollisions != 0 && object->BodyPtr != nullptr)
    {
        CPhyCollisionStateManager* const manager = new CPhyCollisionStateManager(object);
        object->CollisionStateMgr = manager;
        manager->EnableCollisions(true, true);
    }

    PhySys_SetInstanceObject(object->GetIndex(), object);
}

// Merged bodies share the core of their root.

// Types and helpers local to this file.
namespace
{
    // The collision states while a tree is taken apart.
    using CollisionSaveList = std::vector<std::pair<CObject*, bool>>;

    // Only if both have a body. The child gets the collision group of the parent.
    // Retail: 0x06284a90
    void PhySys_LinkBodies(CObject* parent, CObject* child)
    {
        IVP_Real_Object* const parentBody = parent->BodyPtr;
        if (parentBody == nullptr)
            return;
        IVP_Real_Object* const childBody = child->BodyPtr;
        if (childBody == nullptr)
            return;

        strncpy(childBody->name, parentBody->name, sizeof(childBody->name));

        IVP_Merge_Object_Into_Core(parentBody, childBody, MERGE_MEASURE_DISTANCE);

        child->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_MERGED;
    }

    // The body gets a core of its own with the values of parms.
    // Retail: 0x062847e0
    void PhySys_DetachBody(CObject* object, PhySys::DetachParms const& parms)
    {
        IVP_Real_Object* const body = object->BodyPtr;
        if (body != nullptr)
        {
            IVP_RealObjectConstructionTemplate bodyTemplate;
            if (parms.Name[0] != 0)
                bodyTemplate.set_short_name(parms.Name);

            bodyTemplate.MassInput = parms.Mass;
            if (parms.InertiaSet != 0)
                PhySys_FillTemplateInertia(bodyTemplate, parms.Inertia);

            bodyTemplate.SpeedDampInput = parms.LinearDamping;
            bodyTemplate.RotSpeedDampInputX = parms.AngularDamping.x;
            bodyTemplate.RotSpeedDampInputY = parms.AngularDamping.y;
            bodyTemplate.RotSpeedDampInputZ = parms.AngularDamping.z;
            bodyTemplate.Material = g_PhySysMaterial;

            if (body->object_type == IVP_BALL)
                bodyTemplate.ExtraRadius = body->extra_radius;

            IVP_Split_Object_From_Core(body, &bodyTemplate);
        }

        object->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
    }

    // Links the objects below objID to newParent. Instances of prevRef are passed over.
    // Retail: 0x06284ae0
    void PhySys_ReparentSubtree(long objID, CObject* newParent, CObject* prevRef)
    {
        if (objID == INVALID_INSTANCE_INDEX)
            return;

        for (long childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); childID != INVALID_INSTANCE_INDEX;
             childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,childID))
        {
            CObject* const childObject = PhySys_InstanceObject(childID);
            if (childObject != nullptr && childObject != prevRef)
            {
                PhySys_LinkBodies(newParent, childObject);
                PhySys_ReparentSubtree(childID, newParent, childObject);
            }
            else
            {
                PhySys_ReparentSubtree(childID, newParent, prevRef);
            }
        }
    }

    // Links the objects below container to newParent.
    // Retail: 0x06284bc0
    void PhySys_LinkAllDirectChildren(CObject* newParent, CObject* container)
    {
        long const objID = container->GetIndex();
        if (objID == INVALID_INSTANCE_INDEX)
            return;

        for (long childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); childID != INVALID_INSTANCE_INDEX;
             childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,childID))
        {
            CObject* const childObject = PhySys_InstanceObject(childID);
            if (childObject != nullptr && childObject != container)
            {
                PhySys_LinkBodies(newParent, childObject);
                PhySys_ReparentSubtree(childID, newParent, childObject);
            }
            else
            {
                PhySys_ReparentSubtree(childID, newParent, container);
            }
        }
    }

    // Saves the collision state of each object below objID, switches its collisions off and
    // detaches it. Instances of ref are passed over.
    // Retail: 0x06284690
    void PhySys_DisableCollisionsAndDetachSubtree(long objID, CObject* ref, CollisionSaveList& saveList)
    {
        if (objID == INVALID_INSTANCE_INDEX)
            return;

        for (long childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); childID != INVALID_INSTANCE_INDEX;
             childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,childID))
        {
            CObject* const childObject = PhySys_InstanceObject(childID);
            if (childObject != nullptr && childObject != ref)
            {
                bool const desired = (childObject->BodyPtr != nullptr)
                    ? childObject->CollisionStateMgr->GetDesiredCollisionState()
                    : false;
                saveList.push_back(std::make_pair(childObject, desired));

                if (childObject->BodyPtr != nullptr)
                    childObject->CollisionStateMgr->EnableCollisions(false, true);

                PhySys::DetachParms defaults;
                PhySys_DetachBody(childObject, defaults);

                PhySys_DisableCollisionsAndDetachSubtree(childID, childObject, saveList);
            }
            else
            {
                PhySys_DisableCollisionsAndDetachSubtree(childID, ref, saveList);
            }
        }
    }

    void PhySys_RestoreCollisionStates(CollisionSaveList const& saveList)
    {
        for (size_t index = 0; index < saveList.size(); ++index)
        {
            CObject* const saved = saveList[index].first;
            if (saved->BodyPtr != nullptr)
                saved->CollisionStateMgr->EnableCollisions(saveList[index].second, true);
        }
    }
} // namespace

// The objects below child are detached first and linked to parent afterwards.
// Retail: 0x06284ca0
void __cdecl PhySys::Attach(CObject* parent, CObject* child)
{
    CollisionSaveList saveList;
    PhySys_DisableCollisionsAndDetachSubtree(child->GetIndex(), child, saveList);

    PhySys_LinkBodies(parent, child);

    long const childID = child->GetIndex();
    if (childID != INVALID_INSTANCE_INDEX)
    {
        for (long belowID = PhySys_RelatedInstance(childID, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); belowID != INVALID_INSTANCE_INDEX;
             belowID = PhySys_RelatedInstance(childID, RELATED_CHILDREN,belowID))
        {
            CObject* const belowObject = PhySys_InstanceObject(belowID);
            if (belowObject != nullptr && belowObject != child)
            {
                PhySys_LinkBodies(parent, belowObject);
                PhySys_ReparentSubtree(belowID, parent, belowObject);
            }
            else
            {
                PhySys_ReparentSubtree(belowID, parent, child);
            }
        }
    }

    PhySys_RestoreCollisionStates(saveList);
}

// A merged body gets its own core and keeps the objects below it. A golem loses its controller.
// Retail: 0x06284910
void __cdecl PhySys::Detach(CObject* object, DetachParms const& parms)
{
    if (object->PhysicsControlMode == PhySys::ANIM_TECHNIQUE_MERGED)
    {
        CollisionSaveList saveList;
        PhySys_DisableCollisionsAndDetachSubtree(object->GetIndex(), object, saveList);

        PhySys_DetachBody(object, parms);

        long const objID = object->GetIndex();
        if (objID != INVALID_INSTANCE_INDEX)
        {
            for (long belowID = PhySys_RelatedInstance(objID, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); belowID != INVALID_INSTANCE_INDEX;
                 belowID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,belowID))
            {
                CObject* const belowObject = PhySys_InstanceObject(belowID);
                if (belowObject != nullptr && belowObject != object)
                {
                    PhySys_LinkBodies(object, belowObject);
                    PhySys_ReparentSubtree(belowID, object, belowObject);
                }
                else
                {
                    PhySys_ReparentSubtree(belowID, object, object);
                }
            }
        }

        PhySys_RestoreCollisionStates(saveList);
        object->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
        return;
    }

    if (object->PhysicsControlMode == PhySys::ANIM_TECHNIQUE_GOLEM)
    {
        IVP_Controller* const controller = object->GolemController;
        delete controller;
        object->GolemController = nullptr;
    }

    object->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
}

// Retail: 0x06345450
void CmnPhySys::PhySys_DeleteBody(IVP_Real_Object* body)
{
    delete body;
}

// Helpers local to this file.
namespace
{
    void PhySys_ReleaseBody(CObject* object)
    {
        IVP_Real_Object* const body = object->BodyPtr;
        object->ClearBody();
        PhySys_DeleteBody(body);
    }
} // namespace

// Retail: 0x06285350
void __cdecl PhySys::DeactivatePhysics(CObject* object)
{
    IVP_Controller* const controller = object->GolemController;
    delete controller;
    object->GolemController = nullptr;

    CPhyCollisionStateManager* const manager = object->CollisionStateMgr;
    delete manager;
    object->CollisionStateMgr = nullptr;

    IVP_Real_Object* const body = object->BodyPtr;
    if (body != nullptr)
    {
        object->ClearBody();
        PhySys_DeleteBody(body);
    }

    IVP_SurfaceManager* const surfaceManager = object->SurfaceManager;
    delete surfaceManager;
    object->SurfaceManager = nullptr;
}

// Helpers local to this file.
namespace
{
    // For an instance that belongs to object itself.
    // Retail: 0x06285490
    void PhySys_DeactivatePhysicsSelfLoop(CObject* object, long instance)
    {
        for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
             child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
        {
            CObject* const childObject = PhySys_InstanceObject(child);
            if (childObject != object)
            {
                PhySys::DeactivatePhysics(childObject);
                PhySys_DeactivatePhysicsSelfLoop(childObject, childObject->GetIndex());
            }
            else
            {
                PhySys_DeactivatePhysicsSelfLoop(childObject, child);
            }
        }
    }
} // namespace

// Also for all objects below.
// Retail: 0x062853c0
void __cdecl PhySys::DeactivatePhysicsR(CObject* object)
{
    DeactivatePhysics(object);

    long const instance = object->GetIndex();
    for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
         child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
    {
        CObject* const childObject = PhySys_InstanceObject(child);
        if (childObject == object)
            PhySys_DeactivatePhysicsSelfLoop(childObject, child);
        else
            DeactivatePhysicsR(childObject);
    }
}

// Helpers local to this file.
namespace
{
    void PhySys_ReMakeInstance(CObject* owner, long instance, PhySys::CreateParms const& parms);

    // radius is for an object without a surface manager. Also for all objects below.
    // Retail: 0x0628a510
    void PhySys_ReMakeBody(CObject* object, PhySys::CreateParms const& parms, float radius)
    {
        IVP_RealObjectConstructionTemplate bodyTemplate;
        bodyTemplate.set_short_name(parms.Name);
        PhySys_FillTemplateDamping(bodyTemplate, parms);
        if (parms.InertiaSet != 0)
            PhySys_FillTemplateInertia(bodyTemplate, parms.Inertia);

        // The system must exist, see PhySys_FindSystem.
        CPhysicalSystem& system = PhySys_FindSystem(parms.SystemID);

        if (object->SurfaceManager != nullptr)
        {
            system.CreatePolygonBody(object, &bodyTemplate);
        }
        else
        {
            IVP_Ball* const body =
                system.CreateBallBody(object->GetPosition(), object->GetOrientation(), radius, &bodyTemplate);
            object->SetBody(body, system.SystemID);
            body->client_data = object;
        }

        long const instance = object->GetIndex();
        for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
             child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
        {
            PhySys_ReMakeInstance(object, child, parms);
        }
    }

    // Another object gets a new body and is attached to the root of owner.
    // Retail: 0x0628a700
    void PhySys_ReMakeInstance(CObject* owner, long instance, PhySys::CreateParms const& parms)
    {
        CObject* const child = PhySys_InstanceObject(instance);
        if (child != nullptr && child != owner)
        {
            PhySys_ReMakeBody(child, parms, 0.0f);
            CObject* const root = PhySys_InstanceObject(GetRoot(owner->GetIndex()));
            PhySys::Attach(root, child);
            if (parms.EnableCollisions != 0)
                child->CollisionStateMgr->EnableCollisions(true, true);
            return;
        }

        for (long below = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); below != INVALID_INSTANCE_INDEX;
             below = PhySys_RelatedInstance(instance, RELATED_CHILDREN,below))
        {
            PhySys_ReMakeInstance(owner, below, parms);
        }
    }
} // namespace

// Uses the surface managers that UnMakePhysicalR has kept.
// Retail: 0x0628a4e0
void __cdecl PhySys::ReMakePhysicalR(CObject* object, CreateParms const& parms, float radius)
{
    PhySys_ReMakeBody(object, parms, radius);
    if (parms.EnableCollisions != 0)
        object->EnableCollisionsR(true);
}

// Helpers local to this file.
namespace
{
    // Removes the bodies of all other objects at and below instance.
    // Retail: 0x0628a8b0
    void PhySys_UnMakePhysicalWalk(CObject* owner, long instance)
    {
        CObject* const owning = PhySys_InstanceObject(instance);
        if (owning == nullptr || owning == owner)
        {
            for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
                 child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
            {
                PhySys_UnMakePhysicalWalk(owner, child);
            }
            return;
        }

        PhySys_ReleaseBody(owning);

        if (owning->GetIndex() == INVALID_INSTANCE_INDEX)
            return;
        for (long child = PhySys_RelatedInstance(owning->GetIndex(), RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
             child = PhySys_RelatedInstance(owning->GetIndex(), RELATED_CHILDREN,child))
        {
            PhySys_UnMakePhysicalWalk(owning, child);
        }
    }
} // namespace

// The surface managers stay for ReMakePhysicalR.
// Retail: 0x0628a7d0
void __cdecl PhySys::UnMakePhysicalR(CObject* object)
{
    PhySys_ReleaseBody(object);

    if (object->GetIndex() == INVALID_INSTANCE_INDEX)
        return;
    for (long child = PhySys_RelatedInstance(object->GetIndex(), RELATED_CHILDREN, INVALID_INSTANCE_INDEX); child != INVALID_INSTANCE_INDEX;
         child = PhySys_RelatedInstance(object->GetIndex(), RELATED_CHILDREN,child))
    {
        CObject* const owning = PhySys_InstanceObject(child);
        if (owning != nullptr && owning != object)
        {
            PhySys::UnMakePhysicalR(owning);
            continue;
        }

        for (long grandchild = PhySys_RelatedInstance(child, RELATED_CHILDREN, INVALID_INSTANCE_INDEX); grandchild != INVALID_INSTANCE_INDEX;
             grandchild = PhySys_RelatedInstance(child, RELATED_CHILDREN,grandchild))
        {
            PhySys_UnMakePhysicalWalk(object, grandchild);
        }
    }
}

// Helpers local to this file.
namespace
{
    // Makes an object from the part at instance with everything below it. The object has the
    // velocity of owner.
    // Retail: 0x0628a0c0
    CObject* PhySys_SplitInstance(CObject* owner, long instance, PhySys::DetachParms const& parms)
    {
        IEngine* const engine = DALib::g_Engine;

        CObject* const newObject = CObject::Alloc(CObject::CLASS_OBJECT);
        engine->SetInstanceTransform(instance, newObject);
        newObject->Open(owner->GetArchetype());

        NameKey name;
        engine->GetInstanceName(&name, instance);
        PhyArch::Part const* part = owner->GetArchetype()->GetPhyPart(name.CRC);
        if (part == nullptr)
            part = PhyArch::GetDefaultPart();

        newObject->PhyPart = part;
        newObject->SurfaceManager = new PhySys::CPhySurfaceManager(part->Surface, newObject);
        newObject->CollisionStateMgr = new PhySys::CPhyCollisionStateManager(newObject);

        IVP_RealObjectConstructionTemplate bodyTemplate;
        bodyTemplate.MassInput = parms.Mass;
        bodyTemplate.SpeedDampInput = parms.LinearDamping;
        bodyTemplate.RotSpeedDampInputX = parms.AngularDamping.x;
        bodyTemplate.RotSpeedDampInputY = parms.AngularDamping.y;
        bodyTemplate.RotSpeedDampInputZ = parms.AngularDamping.z;
        bodyTemplate.set_short_name(parms.Name);
        if (parms.InertiaSet != 0)
            PhySys_FillTemplateInertia(bodyTemplate, parms.Inertia);

        // The system must exist, see PhySys_FindSystem.
        PhySys_FindSystem(owner->PhysicsSystemID).CreatePolygonBody(newObject, &bodyTemplate);

        PhySys_SetInstanceObject(instance, newObject);

        for (long below = PhySys_RelatedInstance(instance, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX); below != INVALID_INSTANCE_INDEX;
             below = PhySys_RelatedInstance(instance, RELATED_DESCENDANTS,below))
        {
            if (PhySys_InstanceObject(below) == owner)
                PhySys_SetInstanceObject(below, newObject);
        }

        std::vector<PartMapEntry>::iterator entry = owner->PartMap.begin();
        while (entry != owner->PartMap.end())
        {
            if (IsDescendant(instance, entry->EngineInstanceID))
            {
                newObject->PartMap.push_back(*entry);
                entry = owner->PartMap.erase(entry);
            }
            else
            {
                ++entry;
            }
        }

        PhySys_LinkAllDirectChildren(newObject, newObject);

        if (PhySys::GetCollisionState(owner) && newObject->BodyPtr != nullptr)
            newObject->CollisionStateMgr->EnableCollisions(true, true);

        PhySys::AddToVelocity(newObject, PhySys::GetVelocity(owner));
        return newObject;
    }
} // namespace

// Releases the object of the instance, or deletes the instance if it is only a part.
// Retail: 0x0628a410
void __cdecl DetachInstanceInPlace(long instanceID)
{
    long const parentID = PhySys_InstanceParent(instanceID);
    DALib::g_Engine->DestroyJoint(parentID, instanceID);
    CObject* const owner = PhySys_InstanceObject(instanceID);

    if (owner->GetIndex() == instanceID)
    {
        owner->Release();
        return;
    }

    std::vector<PartMapEntry>::iterator entry = owner->PartMap.begin();
    while (entry != owner->PartMap.end())
    {
        if (IsDescendant(instanceID, entry->EngineInstanceID))
            entry = owner->PartMap.erase(entry);
        else
            ++entry;
    }
    DALib::g_Engine->DestroyInstance(instanceID);
}

// A part becomes a new object.
// Retail: 0x0628a050
CObject* __cdecl DetachInstance(long instanceID, PhySys::DetachParms const& parms)
{
    long const parentID = PhySys_InstanceParent(instanceID);
    DALib::g_Engine->DestroyJoint(parentID, instanceID);
    CObject* const owner = PhySys_InstanceObject(instanceID);
    if (owner->GetIndex() == instanceID)
    {
        PhySys::Detach(owner, parms);
        return owner;
    }
    return PhySys_SplitInstance(owner, instanceID, parms);
}
