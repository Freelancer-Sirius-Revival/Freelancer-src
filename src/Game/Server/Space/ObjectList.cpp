// CObjectList: the objects of one kind in a system.
//
// Retail: Server.dll, class ObjectList.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"

// Retail: 0x06cf5130
unsigned int CObjectList::CountType(unsigned int mask) const
{
    unsigned int count = 0;
    for (MetaNode<CSrvGameObject>* node = m_Head; node != nullptr; node = node->Next)
    {
        if ((mask & node->Data->GetTypeBits()) != 0)
            ++count;
    }
    return count;
}

// The ids of the objects within radius of pos, at most maxCount. A negative radius takes all.
// Retail: 0x06cf5020
unsigned int CObjectList::CollectInSphere(unsigned int* outIDs, unsigned int maxCount,
                                           Vector const* pos, float radius,
                                           unsigned int typeMask) const
{
    float const radiusSq = (float)((double)radius * (double)radius);
    unsigned int count = 0;
    if (maxCount == 0)
        return 0;

    MetaNode<CSrvGameObject>* node = nullptr;
    do
    {
        node = (node == nullptr) ? m_Head : node->Next;
        if (node == nullptr)
            break;

        CSrvGameObject* const wrapper = node->Data;
        if (wrapper == nullptr)
            continue;
        CObject* const raw = wrapper->GetCObject();
        if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SIMPLE))
            continue;
        CSimple* const simple = static_cast<CSimple*>(raw);
        if ((simple->GetType() & typeMask) == 0)
            continue;
        if ((typeMask & OBJ_SHIP_MASK) != 0 && wrapper->IsDestroyed())
            continue;

        if ((double)radius < 0.0)
        {
            outIDs[count] = simple->GetID();
            ++count;
            continue;
        }

        Vector const& position = simple->GetPosition();
        double const dx = (double)pos->x - (double)position.x;
        double const dy = (double)pos->y - (double)position.y;
        double const dz = (double)pos->z - (double)position.z;
        double const distSq = (dx * dx + dz * dz) + dy * dy;
        if (distSq <= (double)radiusSq)
        {
            outIDs[count] = simple->GetID();
            ++count;
        }
    } while (count < maxCount);
    return count;
}

// Retail: 0x06cf4f00
MetaNode<CSrvGameObject>* CObjectList::FindByID(unsigned int id) const
{
    MetaNode<CSrvGameObject>* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Head : node->Next;
        if (node == nullptr)
            break;
        if (node->Data->GetID() == id)
            break;
    }
    return node;
}

// Objects that have ended go to deferred. The system deletes them later.
// Retail: 0x06cf4f40
void CObjectList::Tick(float dt, CObjectList* deferred)
{
    SystemListNode* node = nullptr;
    while (Traverse(node, true))
    {
        if (node->Data->Update(dt))
            continue;
        CSrvGameObject* const data = node->Data;
        Remove(node);
        deferred->Append(data);
    }
}
