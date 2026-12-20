// PhySys::CPhyCollisionStateManager: tracks one object's collision state, which other objects
// are intruding on it, and turns collisions on or off to match.
//
// It listens to the object's phantom and to the Ipion mindist enter and leave events. The class
// is declared in PhyCollisionStateManager.h.
//
// Retail: Common.dll, Common\PhyCollisionStateManager.cpp.

#include "PhySysInternal.h"
#include "Common/Hierarchy.h"
#include "Common/PhyCollisionStateManager.h"

using namespace CmnPhySys;

// Constants local to this file.
namespace
{
    // The phantom client data that makes the mindist manager resolve a recursive (compound)
    // mindist to its ledge pair instead of tracking it (PhantomParms::ResolveCompoundMindists).
    constexpr uintptr_t RESOLVE_COMPOUND_MINDISTS = 1;
} // namespace

// ============================================================================
// PhySys::CPhyCollisionStateManager
// ============================================================================

// Retail: 0x062814b0
PhySys::CPhyCollisionStateManager::CPhyCollisionStateManager(CObject* object)
    : m_OwnerObject(object)
    , m_IntruderCount(0)
    , m_IntruderTime(0.0f)
    , m_CollisionType(0)
{
    Archetype::CRootArchetype const* const arch = object->GetArchetype();
    if (arch != nullptr)
        m_CollisionType = (unsigned char)arch->PhantomPhysics;
}

// The padding is not copied.
// Retail: 0x06280aa0
PhySys::CPhyCollisionStateManager::CPhyCollisionStateManager(CPhyCollisionStateManager const& other)
    : m_OwnerObject(other.m_OwnerObject)
    , m_IntruderCount(other.m_IntruderCount)
    , m_IntruderTime(other.m_IntruderTime)
    , m_CollisionType(other.m_CollisionType)
{
}

// Retail: 0x062814f0
PhySys::CPhyCollisionStateManager::~CPhyCollisionStateManager()
{
    // A body with a phantom controller has this manager removed from the phantom's listeners.
    IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return;
    IVP_Controller_Phantom* const phantom = body->controller_phantom;
    if (phantom == nullptr)
        return;
    phantom->remove_listener_phantom(this);
}

// No self test, padding not copied.
// Retail: 0x06280ad0
PhySys::CPhyCollisionStateManager& PhySys::CPhyCollisionStateManager::operator=(
    CPhyCollisionStateManager const& other)
{
    m_OwnerObject = other.m_OwnerObject;
    m_IntruderCount = other.m_IntruderCount;
    m_IntruderTime = other.m_IntruderTime;
    m_CollisionType = other.m_CollisionType;
    return *this;
}

// Immediate activation lets an ordinary body detect overlaps as a phantom until clear.
// Archetypes with phantom physics keep the phantom even when empty.
// Retail: 0x06281510
void PhySys::CPhyCollisionStateManager::EnableCollisions(bool enable, bool immediate)
{
    IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return;

    bool const wasEnabled =
        (body->flags & IVP_Real_Object::COLLISION_DETECTION_MASK) ==
        IVP_Real_Object::COLLISION_DETECTION_TRUE;

    if (!enable)
    {
        // Only an enabled body is switched off.
        if (wasEnabled)
        {
            body->enable_collision_detection(false);
            m_IntruderCount = 0;
            m_IntruderTime = 0.0f;
        }
        return;
    }

    // Neither immediate nor a phantom-physics archetype: the deferred path drops the collision
    // phantom and enables detection.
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
        // The body pointer is re-read here and below.
        m_OwnerObject->BodyPtr->enable_collision_detection(true);
        return;
    }

    // Immediate (or phantom-physics) path; nothing to do when already enabled.
    if (wasEnabled)
        return;

    // Without a phantom one is built (client_data RESOLVE_COMPOUND_MINDISTS) and this manager
    // becomes its listener.
    if (body->controller_phantom == nullptr)
    {
        IVP_Template_Phantom phantomTemplate;
        phantomTemplate.client_data = (void*)RESOLVE_COMPOUND_MINDISTS;
        m_OwnerObject->BodyPtr->convert_to_phantom(&phantomTemplate);
        IVP_Real_Object* const converted = m_OwnerObject->BodyPtr;
        converted->controller_phantom->add_listener_phantom(this);
    }

    m_OwnerObject->BodyPtr->enable_collision_detection(true);

    // With a phantom, a non-phantom archetype, detection enabled and nobody inside, the
    // phantom is turned back into an object at once (m_IntruderCount is already 0).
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

// Detection can be enabled while a temporary phantom still prevents physical contact.
// Retail: 0x06281630
bool PhySys::CPhyCollisionStateManager::GetDesiredCollisionState() const
{
    IVP_Real_Object const* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return false;
    return (body->flags & IVP_Real_Object::COLLISION_DETECTION_MASK) ==
        IVP_Real_Object::COLLISION_DETECTION_TRUE;
}

// Physical contact requires detection and a solid body.
// Retail: 0x06281650
bool PhySys::CPhyCollisionStateManager::GetActualCollisionState() const
{
    IVP_Real_Object const* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return false;
    if ((body->flags & IVP_Real_Object::COLLISION_DETECTION_MASK) !=
        IVP_Real_Object::COLLISION_DETECTION_TRUE)
        return false;
    return body->controller_phantom == nullptr;
}

// Track how long the temporary phantom overlaps other bodies and restore it when clear.
// Retail: 0x06281680
void PhySys::CPhyCollisionStateManager::Update(float dt)
{
    IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body == nullptr)
        return;
    if (body->controller_phantom == nullptr)         // no phantom controller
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
    // IVP_Mindist_Base::get_objects, as every callback below starts.
    void PhySys_GetMindistObjects(IVP_Mindist_Base* mindistBase, IVP_Real_Object* outPair[2])
    {
        mindistBase->get_objects(outPair);
    }

    // The shared selection: the pair member that is not the owner -- pair[1] when
    // pair[0]->client_data is the owner, else pair[0].
    IVP_Real_Object* PhySys_SelectOther(IVP_Real_Object* const pair[2], CObject const* owner)
    {
        return (owner == pair[0]->client_data) ? pair[1] : pair[0];
    }

    // Only bodies with a client count. A static phantom also ignores static bodies and
    // other static phantoms.
    bool PhySys_CountsAsIntruder(CObject const* owner, IVP_Real_Object const* other)
    {
        if (other->client_data == nullptr)
            return false;
        IVP_Real_Object const* const ownerBody = owner->BodyPtr;
        if ((uint8_t)ownerBody->flags != IVP_MT_STATIC_PHANTOM)
            return true;
        int8_t const otherState = (int8_t)other->flags;
        return otherState != IVP_MT_STATIC && otherState != IVP_MT_STATIC_PHANTOM;
    }
} // namespace

// Retail: 0x062816e0
void PhySys::CPhyCollisionStateManager::mindist_entered_volume(IVP_Controller_Phantom* /*PhantomCtrl*/, IVP_Mindist_Base* mindistBase)
{
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    IVP_Real_Object* const other = PhySys_SelectOther(pair, m_OwnerObject);
    if (PhySys_CountsAsIntruder(m_OwnerObject, other))
        ++m_IntruderCount;
}

// Retail: 0x06281740
void PhySys::CPhyCollisionStateManager::mindist_left_volume(IVP_Controller_Phantom* /*PhantomCtrl*/, IVP_Mindist_Base* mindistBase)
{
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    IVP_Real_Object* const other = PhySys_SelectOther(pair, m_OwnerObject);
    if (!PhySys_CountsAsIntruder(m_OwnerObject, other))
        return;
    // A negative count is reported (and kept).
    --m_IntruderCount;
    if ((int)m_IntruderCount < 0)
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Negative intruder count!");
}

// Retail: 0x062ed730
void PhySys::CPhyCollisionStateManager::phantom_is_going_to_be_deleted_event(IVP_Controller_Phantom* phantomCtrl)
{
    // Empty.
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
    // The non-owner member's client.
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    return static_cast<CObject*>(PhySys_SelectOther(pair, m_OwnerObject)->client_data);
}

// Append intruders or their roots to the set and return its total size, including old entries.
// Retail: 0x062817c0
int PhySys::CPhyCollisionStateManager::GetIntrudingCobjs(bool root, CheapSet<CObject*, std::less<CObject*>>& out)
{
    IVP_Real_Object* const body = m_OwnerObject->BodyPtr;
    if (body != nullptr)
    {
        IVP_Controller_Phantom* const phantom = body->controller_phantom;
        if (phantom != nullptr)
        {
            // SizeMm + 1 slots, the bound re-read on every pass.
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

                // The root or the client itself, added unless present.
                if (root)
                    out.Insert(GetRoot(client));
                else
                    out.Insert(client);
            }
        }
    }

    return out.Num();
}

