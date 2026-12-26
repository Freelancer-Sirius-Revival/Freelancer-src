// CPhyCollisionStateManager switches the collisions of an object and counts the objects inside it.
//
// Retail: Common.dll, Common\PhyCollisionStateManager.cpp.

#include "PhySysInternal.h"
#include "Common/Hierarchy.h"
#include "Common/PhyCollisionStateManager.h"

using namespace CmnPhySys;

// Constants local to this file.
namespace
{
    // See PhantomParms::ResolveCompoundMindists.
    constexpr uintptr_t RESOLVE_COMPOUND_MINDISTS = 1;
} // namespace

// Retail: 0x062814b0
PhySys::CPhyCollisionStateManager::CPhyCollisionStateManager(CObject* object)
    : m_OwnerObject(object)
    , m_IntruderCount(0)
    , m_IntruderTime(0.0f)
    , m_CollisionType(0)
{
    const Archetype::CRootArchetype* const arch = object->GetArchetype();
    if (arch != nullptr)
        m_CollisionType = (unsigned char)arch->PhantomPhysics;
}

// Retail: 0x062814f0
PhySys::CPhyCollisionStateManager::~CPhyCollisionStateManager()
{
    const IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return;
    IVP_Controller_Phantom* const phantom = body->controller_phantom;
    if (phantom == nullptr)
        return;
    phantom->remove_listener_phantom(this);
}

// With immediate the body is a phantom until nothing is inside it. An archetype with phantom
// physics always stays one.
// Retail: 0x06281510
void PhySys::CPhyCollisionStateManager::EnableCollisions(bool enable, bool immediate)
{
    IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return;

    const bool wasEnabled =
        (body->flags & IVP_Real_Object::COLLISION_DETECTION_MASK) ==
        IVP_Real_Object::COLLISION_DETECTION_TRUE;

    if (!enable)
    {
        if (wasEnabled)
        {
            body->enable_collision_detection(false);
            m_IntruderCount = 0;
            m_IntruderTime = 0.0f;
        }
        return;
    }

    // No phantom: the body is solid at once.
    if (!immediate && m_CollisionType == 0)
    {
        if (body->controller_phantom != nullptr)
        {
            body->convert_phantom_to_object();
            m_IntruderCount = 0;
            m_IntruderTime = 0.0f;
        }
        if (wasEnabled)
            return;
        m_OwnerObject->BodyPtr->enable_collision_detection(true);
        return;
    }

    if (wasEnabled)
        return;

    if (body->controller_phantom == nullptr)
    {
        IVP_Template_Phantom phantomTemplate;
        phantomTemplate.client_data = (void*)RESOLVE_COMPOUND_MINDISTS;
        m_OwnerObject->BodyPtr->convert_to_phantom(&phantomTemplate);
        const IVP_Real_Object* const converted = m_OwnerObject->BodyPtr;
        converted->controller_phantom->add_listener_phantom(this);
    }

    m_OwnerObject->BodyPtr->enable_collision_detection(true);

    // Nothing is inside, so the body is solid at once.
    IVP_Real_Object* const bodyAfter = m_OwnerObject->BodyPtr;
    if (bodyAfter == nullptr || bodyAfter->controller_phantom == nullptr)
        return;
    if (m_CollisionType != 0)
        return;
    if ((bodyAfter->flags & IVP_Real_Object::COLLISION_DETECTION_MASK) !=
        IVP_Real_Object::COLLISION_DETECTION_TRUE)
        return;
    if (m_IntruderCount != 0)
        return;
    bodyAfter->convert_phantom_to_object();
    m_IntruderTime = 0.0f;
}

// Also true while a phantom prevents contact.
// Retail: 0x06281630
bool PhySys::CPhyCollisionStateManager::GetDesiredCollisionState() const
{
    const IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return false;
    return (body->flags & IVP_Real_Object::COLLISION_DETECTION_MASK) ==
        IVP_Real_Object::COLLISION_DETECTION_TRUE;
}

// Retail: 0x06281650
bool PhySys::CPhyCollisionStateManager::GetActualCollisionState() const
{
    const IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return false;
    if ((body->flags & IVP_Real_Object::COLLISION_DETECTION_MASK) !=
        IVP_Real_Object::COLLISION_DETECTION_TRUE)
        return false;
    return body->controller_phantom == nullptr;
}

// The temporary phantom ends when nothing is inside.
// Retail: 0x06281680
void PhySys::CPhyCollisionStateManager::Update(float dt)
{
    IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return;
    if (body->controller_phantom == nullptr)
        return;
    if (m_CollisionType != 0)
        return;
    if ((body->flags & IVP_Real_Object::COLLISION_DETECTION_MASK) !=
        IVP_Real_Object::COLLISION_DETECTION_TRUE)
        return;
    if (m_IntruderCount == 0)
    {
        body->convert_phantom_to_object();
        m_IntruderTime = 0.0f;
        return;
    }
    m_IntruderTime += dt;
}

// Helpers local to this file.
namespace
{
    void PhySys_GetMindistObjects(IVP_Mindist_Base* mindistBase, IVP_Real_Object* outPair[2])
    {
        mindistBase->get_objects(outPair);
    }

    IVP_Real_Object* PhySys_SelectOther(IVP_Real_Object* const pair[2], const CObject* owner)
    {
        return (owner == pair[0]->client_data) ? pair[1] : pair[0];
    }

    // Only bodies of objects count. A static phantom does not count static bodies.
    bool PhySys_CountsAsIntruder(const CObject* owner, const IVP_Real_Object* other)
    {
        if (other->client_data == nullptr)
            return false;
        const IVP_Real_Object* const ownerBody = owner->BodyPtr;
        if ((uint8_t)ownerBody->flags != IVP_MT_STATIC_PHANTOM)
            return true;
        const int8_t otherState = (int8_t)other->flags;
        return otherState != IVP_MT_STATIC && otherState != IVP_MT_STATIC_PHANTOM;
    }
} // namespace

// Retail: 0x062816e0
void PhySys::CPhyCollisionStateManager::mindist_entered_volume(IVP_Controller_Phantom* /*PhantomCtrl*/, IVP_Mindist_Base* mindistBase)
{
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    const IVP_Real_Object* const other = PhySys_SelectOther(pair, m_OwnerObject);
    if (PhySys_CountsAsIntruder(m_OwnerObject, other))
        ++m_IntruderCount;
}

// Retail: 0x06281740
void PhySys::CPhyCollisionStateManager::mindist_left_volume(IVP_Controller_Phantom* /*PhantomCtrl*/, IVP_Mindist_Base* mindistBase)
{
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    const IVP_Real_Object* const other = PhySys_SelectOther(pair, m_OwnerObject);
    if (!PhySys_CountsAsIntruder(m_OwnerObject, other))
        return;
    --m_IntruderCount;
    if ((int)m_IntruderCount < 0)
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Negative intruder count!");
}

// Retail: 0x062ed730
void PhySys::CPhyCollisionStateManager::phantom_is_going_to_be_deleted_event(IVP_Controller_Phantom* phantomCtrl)
{
    (void)phantomCtrl;
}

// Retail: 0x06281940
IVP_Real_Object* PhySys::CPhyCollisionStateManager::GetOtherObject(IVP_Mindist_Base* mindistBase)
{
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    return PhySys_SelectOther(pair, m_OwnerObject);
}

// Retail: 0x06281970
CObject* PhySys::CPhyCollisionStateManager::MindistToCobject(IVP_Mindist_Base* mindistBase)
{
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    return static_cast<CObject*>(PhySys_SelectOther(pair, m_OwnerObject)->client_data);
}

// root adds the root of each object instead of the object. Returns the size of out, with the old
// entries.
// Retail: 0x062817c0
int PhySys::CPhyCollisionStateManager::GetIntrudingCobjs(bool root, CheapSet<CObject*, std::less<CObject*>>& out)
{
    const IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body != nullptr)
    {
        const IVP_Controller_Phantom* const phantom = body->controller_phantom;
        if (phantom != nullptr)
        {
            for (int slot = 0; slot < phantom->mindist_set.SizeMm + 1; ++slot)
            {
                IVP_Mindist_Base* const mindist = static_cast<IVP_Mindist_Base*>(phantom->mindist_set.Elems[slot].Elem);
                if (mindist == nullptr)
                    continue;

                IVP_Real_Object* pair[2];
                PhySys_GetMindistObjects(mindist, pair);
                CObject* const client = static_cast<CObject*>(PhySys_SelectOther(pair, m_OwnerObject)->client_data);
                if (client == nullptr)
                    continue;

                if (root)
                    out.Insert(GetRoot(client));
                else
                    out.Insert(client);
            }
        }
    }

    return out.Num();
}
