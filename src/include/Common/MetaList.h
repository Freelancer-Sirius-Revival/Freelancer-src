// CMetaList and COwnerList, doubly linked lists of pointers.
//
// Retail: Common.dll, templates MetaList and OwnerList.

#pragma once

#include "Exports.h"

// Does not own the elements. With m_UseHeap removed nodes are kept in m_FreeList and used again.

template <typename T>
class MetaNode
{
public:
    MetaNode* Next;
    MetaNode* Prev;
    T* Data;
};

template <typename T>
class CMetaList  // retail: MetaList
{
public:
    CMetaList(bool useHeap = false)
        : m_Head(nullptr), m_Tail(nullptr), m_UseHeap(useHeap), m_FreeList(nullptr)
    {
    }

    virtual ~CMetaList()
    {
        Free();
        FreeHeap();
    }

    void Prepend(T* item)
    {
        MetaNode<T>* node = AllocNode();
        node->Next = m_Head;
        node->Prev = nullptr;
        node->Data = item;
        if (m_Head != nullptr)
        {
            m_Head->Prev = node;
            m_Head = node;
            return;
        }
        m_Tail = node;
        m_Head = node;
    }

    // Moves the nodes of other to the end of this list.
    void Append(CMetaList& other)
    {
        MetaNode<T>* otherHead = other.m_Head;
        if (otherHead == nullptr)
            return;
        if (m_Tail != nullptr)
        {
            m_Tail->Next = otherHead;
            other.m_Head->Prev = m_Tail;
        }
        else
        {
            m_Head = otherHead;
        }
        m_Tail = other.m_Tail;
        other.m_Tail = nullptr;
        other.m_Head = nullptr;
    }

    void Append(T* item)
    {
        MetaNode<T>* node = AllocNode();
        node->Prev = m_Tail;
        node->Next = nullptr;
        node->Data = item;
        if (m_Tail != nullptr)
        {
            m_Tail->Next = node;
            m_Tail = node;
            return;
        }
        m_Head = node;
        m_Tail = node;
    }

    // Null inserts at the start.
    void InsertAfter(MetaNode<T>* after, T* item)
    {
        if (after == nullptr)
        {
            Prepend(item);
            return;
        }
        if (m_Tail == after)
        {
            Append(item);
            return;
        }
        MetaNode<T>* node = AllocNode();
        node->Data = item;
        node->Prev = after;
        node->Next = after->Next;
        after->Next = node;
        node->Next->Prev = node;
    }

    // node becomes the node before it.
    void Remove(MetaNode<T>*& node)
    {
        if (node == nullptr)
            return;
        if (m_Head == node)
        {
            m_Head = node->Next;
            if (m_Head == nullptr)
                m_Tail = nullptr;
            else
                m_Head->Prev = nullptr;
        }
        else if (m_Tail == node)
        {
            m_Tail = m_Tail->Prev;
            if (m_Tail == nullptr)
                m_Head = nullptr;
            else
                m_Tail->Next = nullptr;
        }
        else
        {
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
        }
        MetaNode<T>* oldPrev = node->Prev;
        FreeNode(node);
        node = oldPrev;
    }

    // Null starts at the first node, or at the last one going backward.
    bool Traverse(MetaNode<T>*& node, bool forward) const
    {
        if (node == nullptr)
            node = forward ? m_Head : m_Tail;
        else
            node = forward ? node->Next : node->Prev;
        return node != nullptr;
    }

    // The elements stay.
    void Free()
    {
        MetaNode<T>* current = m_Head;
        while (current != nullptr)
        {
            MetaNode<T>* node = current;
            current = current->Next;
            if (m_UseHeap)
            {
                node->Next = m_FreeList;
                m_FreeList = node;
            }
            else
            {
                delete node;
            }
        }
        m_Tail = nullptr;
        m_Head = nullptr;
    }

    void FreeHeap()
    {
        MetaNode<T>* current = m_FreeList;
        while (current != nullptr)
        {
            MetaNode<T>* node = current;
            current = current->Next;
            delete node;
        }
        m_FreeList = nullptr;
    }

    unsigned int Count() const
    {
        unsigned int result = 0;
        for (MetaNode<T>* node = m_Head; node != nullptr; node = node->Next)
            ++result;
        return result;
    }

    MetaNode<T>* GetHead() const { return m_Head; }

    MetaNode<T>* GetTail() const { return m_Tail; }

protected:
    // Copies nothing.
    CMetaList(const CMetaList& other)
    {
        (void)other;
    }

    // Copies nothing.
    void operator=(const CMetaList& other)
    {
        (void)other;
    }

    MetaNode<T>* AllocNode()
    {
        if (m_UseHeap && m_FreeList != nullptr)
        {
            MetaNode<T>* node = m_FreeList;
            m_FreeList = node->Next;
            return node;
        }
        return new MetaNode<T>;
    }

    void FreeNode(MetaNode<T>* node)
    {
        if (m_UseHeap)
        {
            if (node != nullptr)
            {
                node->Next = m_FreeList;
                m_FreeList = node;
            }
            return;
        }
        delete node;
    }

    MetaNode<T>* m_Head;
    MetaNode<T>* m_Tail;
    bool m_UseHeap;
    MetaNode<T>* m_FreeList;
};

// Frees one element of a COwnerList without calling its destructor. T can be incomplete here. A
// class with its own operator delete specialises the function.
template <typename T>
inline void OwnerListDeleteData(T* data)
{
    ::operator delete(data);
}

// Owns its elements.
template <typename T>
class COwnerList : public CMetaList<T>  // retail: OwnerList
{
public:
    COwnerList()
        : CMetaList<T>(false)
    {
    }

    // Copies nothing.
    COwnerList(const COwnerList& other)
        : CMetaList<T>(other)
    {
    }

    virtual ~COwnerList()
    {
        Free();
    }

    // Copies nothing.
    COwnerList& operator=(const COwnerList& other)
    {
        CMetaList<T>::operator=(other);
        return *this;
    }

    // Frees the elements and removes the nodes.
    void Free()
    {
        MetaNode<T>* current = nullptr;
        for (;;)
        {
            if (current == nullptr)
                current = this->m_Head;
            else
                current = current->Next;
            if (current == nullptr)
                break;
            OwnerListDeleteData<T>(current->Data);
            current->Data = nullptr;
        }

        current = this->m_Head;
        while (current != nullptr)
        {
            MetaNode<T>* node = current;
            current = current->Next;
            if (this->m_UseHeap)
            {
                node->Next = this->m_FreeList;
                this->m_FreeList = node;
            }
            else
            {
                delete node;
            }
        }

        this->m_Tail = nullptr;
        this->m_Head = nullptr;
    }
};
