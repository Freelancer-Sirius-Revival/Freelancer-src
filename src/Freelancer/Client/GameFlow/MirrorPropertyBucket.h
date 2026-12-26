// A list of properties that the server sends for a base or room, and whether the list is complete.
// It owns its elements.
//
// Retail: freelancer.exe, Client\Gf\MirrorDatabase.h.

#pragma once

// Bases have mission offers and news; rooms have characters, script behaviours and ambient scripts.

#include "Common/MetaList.h"
#include "DACOM/DACOM.h"

template <class T>
struct MirrorPropertyBucket
{
    MirrorPropertyBucket()
        : List(false)
        , Complete(false)
    {
    }

    ~MirrorPropertyBucket()
    {
        Clear();
    }

    void Clear()
    {
        MetaNode<T>* node = nullptr;
        while (List.Traverse(node, true))
        {
            delete node->Data;
            node->Data = nullptr;
        }
        List.Free();
        Complete = false;
    }

    // Replaces the element with the same key. The copy goes to the end of the list.
    void Upsert(const T& value)
    {
        const unsigned long key = value.GetKey();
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

    // Logs a warning for an unknown key.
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
                  __FILE__, __LINE__,
                  "Cannot find record to remove\n");
            return;
        }
        delete found->Data;
        List.Remove(found);
    }

    CMetaList<T> List;
    bool Complete;            // the server has sent everything
};
