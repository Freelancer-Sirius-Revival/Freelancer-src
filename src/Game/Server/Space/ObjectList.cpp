// CObjectList: the objects of one kind in a system.
//
// Retail: Server.dll, class ObjectList.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"

// Retail: 0x06cf5130
unsigned int CObjectList::CountType(unsigned int mask) const
{
    unsigned int count = 0;
    for (CSrvGameObject const* const obj : *this)
    {
        if ((mask & obj->GetTypeBits()) != 0)
            ++count;
    }
    return count;
}

// The ids of the objects within radius of pos, at most maxCount. A negative radius takes all.
// Retail: 0x06cf5020
unsigned int CObjectList::CollectInSphere(WorldObjectID* outIDs, unsigned int maxCount,
                                           Vector const* pos, float radius,
                                           unsigned int typeMask) const
{
    float const radiusSq = (float)((double)radius * (double)radius);
    unsigned int count = 0;
    for (CSrvGameObject const* const wrapper : *this)
    {
        if (count >= maxCount)
            break;
        if (wrapper == nullptr)
            continue;
        CObject* const raw = wrapper->GetCObject();
        if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SIMPLE))
            continue;
        CSimple const* const simple = static_cast<CSimple*>(raw);
        if ((simple->GetType() & typeMask) == 0)
            continue;
        if ((typeMask & OBJ_SHIP_MASK) != 0 && wrapper->IsDestroyed())
            continue;

        if ((double)radius >= 0.0)
        {
            Vector const& position = simple->GetPosition();
            double const dx = (double)pos->x - (double)position.x;
            double const dy = (double)pos->y - (double)position.y;
            double const dz = (double)pos->z - (double)position.z;
            double const distSq = (dx * dx + dz * dz) + dy * dy;
            if (distSq > (double)radiusSq)
                continue;
        }
        outIDs[count] = simple->GetID();
        ++count;
    }
    return count;
}

// Retail: 0x06cf4f00
CSrvGameObject* CObjectList::FindByID(WorldObjectID id) const
{
    for (CSrvGameObject* const obj : *this)
    {
        if (obj->GetID() == id)
            return obj;
    }
    return nullptr;
}

bool CObjectList::Remove(CSrvGameObject const* obj)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (Traverse(node, true))
    {
        if (node->Data == obj)
        {
            CMetaList<CSrvGameObject>::Remove(node);
            return true;
        }
    }
    return false;
}

void CObjectList::DeleteAll()
{
    for (CSrvGameObject* const obj : *this)
        delete static_cast<CBase*>(obj);
    Free();
}

// Objects that have ended go to deferred. The system deletes them later.
// Retail: 0x06cf4f40
void CObjectList::Tick(float dt, CObjectList* deferred)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (Traverse(node, true))
    {
        if (node->Data->Update(dt))
            continue;
        CSrvGameObject* const data = node->Data;
        CMetaList<CSrvGameObject>::Remove(node);
        deferred->Append(data);
    }
}
