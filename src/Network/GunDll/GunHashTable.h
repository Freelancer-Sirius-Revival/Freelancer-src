// The hash table of gundll.dll, used for attributes and for items. During a walk over the table
// removed nodes are only marked.
//
// Retail: gundll.dll, hash tables.

#pragma once

#include "GunMemory.h"

#include <cstddef>

// A power of two.
constexpr unsigned short GUN_TABLE_BUCKETS = 8;

// The table owns its values.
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
        bool Removed;
    };

    typedef unsigned long(__stdcall* HashFn)(KeyType key);
    typedef bool(__stdcall* CompareFn)(ValueType* value, KeyType key);

    GunHashTable(HashFn hash, CompareFn compare);
    GunHashTable(const GunHashTable&) = delete;
    GunHashTable& operator=(const GunHashTable&) = delete;
    ~GunHashTable();

    // Calls visit(value) for every value, in each bucket the newest first. false ends the walk and
    // is the result. Values that are removed during the walk are only marked.
    template <class Visit>
    bool ForEach(Visit visit) { return Walk(visit, &Node::Next); }
    // The same with the oldest value of each bucket first.
    template <class Visit>
    bool ForEachOldestFirst(Visit visit) { return Walk(visit, &Node::Prev); }
    // null without one.
    ValueType* Find(KeyType key) const;
    // Takes the value out of the table without deleting it; null without one.
    ValueType* Remove(KeyType key);
    // Deletes every value.
    void RemoveAll();
    long GetCount() const { return m_Count; }

protected:
    // Takes value over. false without memory for a node; the caller then keeps value.
    bool LinkFront(ValueType* value, KeyType key);

private:
    Node* Bucket(KeyType key) { return &m_Buckets[m_Hash(key) % GUN_TABLE_BUCKETS]; }
    const Node* Bucket(KeyType key) const { return &m_Buckets[m_Hash(key) % GUN_TABLE_BUCKETS]; }
    // Follows step from the head of each bucket.
    template <class Visit>
    bool Walk(Visit& visit, Node* Node::*step);
    // Takes the node out, or only marks it during a walk. Its value is not deleted.
    void Drop(Node* node);
    static void UnlinkAndFree(Node* node);

    Node m_Buckets[GUN_TABLE_BUCKETS];
    CompareFn m_Compare;
    HashFn m_Hash;
    long m_Count = 0;
    long m_IterationDepth = 0;          // running walks
};

template <class ValueType, class KeyType>
GunHashTable<ValueType, KeyType>::GunHashTable(HashFn hash, CompareFn compare) : m_Compare(compare), m_Hash(hash)
{
    GunHashNodePool::Acquire(GUN_SHARED_POOL_ELEMENTS_PER_BLOCK);
    for (Node& head : m_Buckets)
        head = {&head, &head, nullptr, false};
}

template <class ValueType, class KeyType>
GunHashTable<ValueType, KeyType>::~GunHashTable()
{
    RemoveAll();
    GunHashNodePool::Release();
}

template <class ValueType, class KeyType>
template <class Visit>
bool GunHashTable<ValueType, KeyType>::Walk(Visit& visit, Node* Node::*step)
{
    bool complete = true;
    ++m_IterationDepth;
    for (Node const& head : m_Buckets)
    {
        for (Node const* node = head.*step; node != &head && complete; node = node->*step)
        {
            if (!node->Removed)
                complete = visit(node->Value);
        }
    }
    --m_IterationDepth;
    return complete;
}

template <class ValueType, class KeyType>
ValueType* GunHashTable<ValueType, KeyType>::Find(KeyType key) const
{
    Node const* const head = Bucket(key);
    for (Node const* node = head->Next; node != head; node = node->Next)
    {
        if (!node->Removed && m_Compare(node->Value, key))
            return node->Value;
    }
    return nullptr;
}

template <class ValueType, class KeyType>
ValueType* GunHashTable<ValueType, KeyType>::Remove(KeyType key)
{
    Node const* const head = Bucket(key);
    Node* node = head->Next;
    while (node != head)
    {
        Node* const next = node->Next;
        if (node->Removed)
        {
            UnlinkAndFree(node);
        }
        else if (m_Compare(node->Value, key))
        {
            ValueType* const value = node->Value;
            Drop(node);
            --m_Count;
            return value;
        }
        node = next;
    }
    return nullptr;
}

template <class ValueType, class KeyType>
void GunHashTable<ValueType, KeyType>::RemoveAll()
{
    for (Node const& head : m_Buckets)
    {
        for (Node* node = head.Next; node != &head;)
        {
            Node* const next = node->Next;
            delete node->Value;
            Drop(node);
            node = next;
        }
    }
    m_Count = 0;
}

template <class ValueType, class KeyType>
void GunHashTable<ValueType, KeyType>::Drop(Node* node)
{
    if (m_IterationDepth == 0)
    {
        UnlinkAndFree(node);
        return;
    }
    node->Removed = true;
    node->Value = nullptr;
}

template <class ValueType, class KeyType>
bool GunHashTable<ValueType, KeyType>::LinkFront(ValueType* value, KeyType key)
{
    Node* const head = Bucket(key);
    Node* const node = static_cast<Node*>(GunHashNodePool::s_Pool->Alloc());
    if (node == nullptr)
        return false;
    *node = {head->Next, head, value, false};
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
