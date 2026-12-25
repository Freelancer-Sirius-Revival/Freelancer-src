// The hash table of gundll.dll, used for attributes and for items. During a walk over the table
// removed nodes are only marked.
//
// Retail: gundll.dll, hash tables.

#pragma once

#include "GunMemory.h"

#include <cstddef>

template <class ValueType, class KeyType>
class GunHashTable
{
public:
    // A bucket is a circular list. Its head is in the array of buckets.
    struct Node
    {
        Node* Next;
        Node* Prev;
        ValueType* Value;
        unsigned long Bucket; // REMOVED_BIT marks the head of a bucket and a removed node
    };

    static constexpr unsigned long REMOVED_BIT = 0x80000000;

    // Only the low 16 bits count.
    typedef unsigned long(__stdcall* HashFn)(KeyType key);
    typedef bool(__stdcall* CompareFn)(ValueType* value, KeyType key);
    // Called for a value that a lookup finds; null in every table.
    typedef void(__stdcall* TouchFn)(ValueType* value);
    // false ends the walk.
    typedef bool(__stdcall* VisitFn)(ValueType* value, Node* node, void* context);
    typedef void(__stdcall* DisposeFn)(ValueType* value, void* context);

    // size is rounded up to a power of two. It must be neither 0 nor above 0x8000.
    GunHashTable(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size);
    // The values are not deleted.
    ~GunHashTable();

    // Values that are removed during the walk are only marked.
    bool ForEach(VisitFn visit, void* context);
    // Calls dispose for every value and frees the nodes, also during a walk.
    void RemoveAll(DisposeFn dispose, void* context);
    void MarkRemoved(Node* node, DisposeFn dispose, void* context);
    // Takes the value out of the table without deleting it; null without one.
    ValueType* Remove(KeyType key);

protected:
    // false without memory for a node.
    bool LinkFront(ValueType* value, unsigned long index);
    static void UnlinkAndFree(Node* node);

public:
    long GetCount() const { return m_Count; }

protected:
    unsigned short m_BucketCount;
    unsigned short m_Mask;
    Node* m_Buckets;               // m_InlineBucket for a single bucket
    CompareFn m_Compare;
    HashFn m_Hash;
    TouchFn m_Touch;
    Node m_InlineBucket;
    long m_Count;
    long m_IterationDepth;          // running ForEach calls
};

// A table with the id of the item that it describes.
template <class ValueType, class KeyType>
class GunTable : public GunHashTable<ValueType, KeyType>
{
public:
    // ID stays uninitialised.
    GunTable(typename GunHashTable<ValueType, KeyType>::HashFn hashIn,
              typename GunHashTable<ValueType, KeyType>::CompareFn compareIn,
              typename GunHashTable<ValueType, KeyType>::TouchFn touchIn, unsigned short size);

    unsigned long ID;                                           // 0 for a list
};

template <class ValueType, class KeyType>
GunHashTable<ValueType, KeyType>::GunHashTable(HashFn hashIn, CompareFn compareIn, TouchFn touchIn,
                                           unsigned short size)
{
    GunHashNodePool::Acquire(GUN_SHARED_POOL_ELEMENTS_PER_BLOCK);
    m_Touch = touchIn;
    m_Hash = hashIn;
    m_Compare = compareIn;
    m_Count = 0;
    m_IterationDepth = 0;
    unsigned char bit = 15;
    for (;;)
    {
        m_Mask = (unsigned short)(1u << (bit % 32));
        if ((m_Mask & size) != 0)
            break;
        --bit;
    }
    if (m_Mask != size)
        m_Mask = (unsigned short)(1u << ((bit + 1) % 32));
    m_BucketCount = m_Mask;
    m_Mask = (unsigned short)(m_BucketCount - 1);
    if (m_BucketCount < 2)
        m_Buckets = &m_InlineBucket;
    else
        m_Buckets = static_cast<Node*>(GunAlloc(m_BucketCount * sizeof(Node)));
    // Out of memory: the table works with one bucket.
    if (m_Buckets == nullptr)
    {
        m_BucketCount = 1;
        m_Mask = 0;
        m_Buckets = &m_InlineBucket;
    }
    for (unsigned short index = 0; index < m_BucketCount; ++index)
    {
        Node* const head = &m_Buckets[index];
        head->Next = head;
        head->Prev = head;
        head->Value = nullptr;
        head->Bucket = index | REMOVED_BIT;
    }
}

template <class ValueType, class KeyType>
GunHashTable<ValueType, KeyType>::~GunHashTable()
{
    for (unsigned short index = 0; index < m_BucketCount; ++index)
    {
        Node const* const head = &m_Buckets[index];
        Node* node = head->Next;
        while (node != head)
        {
            Node* const next = node->Next;
            GunHashNodePool::s_Pool->Free(node);
            node = next;
        }
    }
    if (m_BucketCount > 1)
        GunFree(m_Buckets);
    GunHashNodePool::Release();
}

template <class ValueType, class KeyType>
bool GunHashTable<ValueType, KeyType>::ForEach(VisitFn visit, void* context)
{
    ++m_IterationDepth;
    for (unsigned short index = 0; index < m_BucketCount; ++index)
    {
        Node const* const head = &m_Buckets[index];
        for (Node* node = head->Next; node != head; node = node->Next)
        {
            if ((node->Bucket & REMOVED_BIT) != 0)
                continue;
            if (!visit(node->Value, node, context))
            {
                --m_IterationDepth;
                return false;
            }
        }
    }
    --m_IterationDepth;
    return true;
}

template <class ValueType, class KeyType>
void GunHashTable<ValueType, KeyType>::RemoveAll(DisposeFn dispose, void* context)
{
    for (unsigned short index = 0; index < m_BucketCount; ++index)
    {
        Node const* const head = &m_Buckets[index];
        Node* node = head->Next;
        while (node != head)
        {
            if (dispose != nullptr && node->Value != nullptr)
                dispose(node->Value, context);
            Node* const next = node->Next;
            UnlinkAndFree(node);
            node = next;
        }
    }
    m_Count = 0;
}

template <class ValueType, class KeyType>
void GunHashTable<ValueType, KeyType>::MarkRemoved(Node* node, DisposeFn dispose, void* context)
{
    if ((node->Bucket & REMOVED_BIT) != 0)
        return;
    node->Bucket |= REMOVED_BIT;
    if (dispose != nullptr && node->Value != nullptr)
        dispose(node->Value, context);
    node->Value = nullptr;
    --m_Count;
}

template <class ValueType, class KeyType>
ValueType* GunHashTable<ValueType, KeyType>::Remove(KeyType key)
{
    Node const* const head = &m_Buckets[m_Hash(key) & m_Mask];
    Node* node = head->Next;
    if (node == head)
        return nullptr;
    do
    {
        Node* const next = node->Next;
        if ((node->Bucket & REMOVED_BIT) != 0)
        {
            UnlinkAndFree(node);
        }
        else
        {
            ValueType* const value = node->Value;
            if (m_Compare(value, key))
            {
                if (m_IterationDepth == 0)
                {
                    UnlinkAndFree(node);
                    --m_Count;
                    return value;
                }
                if ((node->Bucket & REMOVED_BIT) == 0)
                {
                    node->Bucket |= REMOVED_BIT;
                    node->Value = nullptr;
                    --m_Count;
                }
                return value;
            }
        }
        node = next;
    } while (node != head);
    return nullptr;
}

template <class ValueType, class KeyType>
bool GunHashTable<ValueType, KeyType>::LinkFront(ValueType* value, unsigned long index)
{
    Node* const head = &m_Buckets[index];
    Node* const node = static_cast<Node*>(GunHashNodePool::s_Pool->Alloc());
    if (node == nullptr)
        return false;
    node->Value = value;
    node->Bucket = index;
    node->Prev = head;
    node->Next = head->Next;
    head->Next = node;
    node->Next->Prev = node;
    ++m_Count;
    return true;
}

template <class ValueType, class KeyType>
void GunHashTable<ValueType, KeyType>::UnlinkAndFree(Node* node)
{
    node->Prev->Next = node->Next;
    node->Next->Prev = node->Prev;
    GunHashNodePool::s_Pool->Free(node);
}

template <class ValueType, class KeyType>
GunTable<ValueType, KeyType>::GunTable(typename GunHashTable<ValueType, KeyType>::HashFn hashIn,
                                   typename GunHashTable<ValueType, KeyType>::CompareFn compareIn,
                                   typename GunHashTable<ValueType, KeyType>::TouchFn touchIn,
                                   unsigned short size)
    : GunHashTable<ValueType, KeyType>(hashIn, compareIn, touchIn, size)
{
}
