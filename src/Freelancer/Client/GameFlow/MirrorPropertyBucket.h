// A LocationController property cache for a base or room holds a CMetaList<T> of heap-owned T
// plus a completion byte, filled by the MirrorDatabase listener.
//
// Retail: freelancer.exe, Client\Gf\MirrorDatabase.h.

#pragma once

// The base runtime caches mission offers and news. Each room state caches characters,
// script behaviours and ambient scripts separately. The MirrorDatabase listener updates
// each list through the LocationController and marks it complete after synchronisation.

#include "Common/MetaList.h"
#include "DACOM/DACOM.h"

template <class T>
struct MirrorPropertyBucket
{
    MirrorPropertyBucket()
        : List(false)
        , Complete(0)
    {
    }

    // Clear, then CMetaList's destructor (Free and FreeHeap).
    ~MirrorPropertyBucket()
    {
        Clear();
    }

    // Deletes every element, empties the list and clears Complete.
    void Clear()
    {
        MetaNode<T>* node = nullptr;
        while (List.Traverse(node, true))
        {
            delete node->Data;
            node->Data = nullptr;
        }
        List.Free();
        Complete = 0;
    }

    // The element with value's key (GetKey) is replaced by a copy appended at the tail.
    void Upsert(T const& value)
    {
        unsigned long const key = value.GetKey();
        MetaNode<T>* found = nullptr;
        MetaNode<T>* node = nullptr;
        while (List.Traverse(node, true))
        {
            if (node->Data->GetKey() == key)
            {
                found = node;
                break;
            }
        }
        if (found != nullptr)
        {
            delete found->Data;
            List.Remove(found);
        }
        T* const copy = new T();
        *copy = value;
        List.Append(copy);
    }

    // Removes the element with key. No such element: a warning to the debug log.
    void Erase(unsigned long key)
    {
        MetaNode<T>* found = nullptr;
        MetaNode<T>* node = nullptr;
        while (List.Traverse(node, true))
        {
            if (node->Data->GetKey() == key)
            {
                found = node;
                break;
            }
        }
        if (found == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                  "E:\\FL\\Scratch\\Source\\Client\\Gf\\MirrorDatabase.h", 0xf6,
                  "Cannot find record to remove\n");
            return;
        }
        delete found->Data;
        List.Remove(found);
    }

    CMetaList<T> List;
    unsigned char Complete;   // set by the LocationController once the list is complete
};
