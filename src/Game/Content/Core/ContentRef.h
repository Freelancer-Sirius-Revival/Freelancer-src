// Reference-counted objects of Content.dll, a pointer that holds a reference, and the reputation
// that ships, solars and players share.
//
// Retail: Content.dll.

#pragma once

#include "Common/IDTypes.h"

#include <utility>

// A new object has one reference.
class CContentRefObject
{
public:
    CContentRefObject() = default;
    // The copy is a new object and has one reference, whatever the source has.
    CContentRefObject(CContentRefObject const&) {}
    CContentRefObject& operator=(CContentRefObject const&) = delete;
    virtual unsigned int AddRef();
    virtual unsigned int Release();
    virtual ~CContentRefObject() = default;

protected:
    unsigned int m_ReferenceCount = 1;
};

// The reputation of a player, ship or solar. m_Reputation is -1 until it is set.
struct CContentReputation : public CContentRefObject
{
protected:
    int m_Reputation;

public:
    CContentReputation();

    ReputationGroupID GetAffiliation() const;
    int GetReputation() const;
};

// Holds one reference. A copy adds a reference.
template <typename T>
class RefHandle
{
public:
    RefHandle() = default;
    // Adds a reference.
    explicit RefHandle(T* object)
        : m_Object(object)
    {
        if (m_Object != nullptr)
            m_Object->AddRef();
    }
    RefHandle(RefHandle const& other)
        : RefHandle(other.m_Object)
    {
    }
    RefHandle& operator=(RefHandle const& other)
    {
        // The other handle can hold the last reference to the object of this one.
        T* const old = m_Object;
        m_Object = other.m_Object;
        if (m_Object != nullptr)
            m_Object->AddRef();
        if (old != nullptr)
            old->Release();
        return *this;
    }
    ~RefHandle() { Reset(); }

    // Takes over the reference that a new object starts with.
    void Adopt(T* object)
    {
        Reset();
        m_Object = object;
    }
    void Reset()
    {
        if (m_Object != nullptr)
            m_Object->Release();
        m_Object = nullptr;
    }
    // For a function that stores a pointer whose reference this handle then owns.
    T** GetAddress()
    {
        Reset();
        return &m_Object;
    }

    T* Get() const { return m_Object; }
    T* operator->() const { return m_Object; }
    operator T*() const { return m_Object; }

private:
    T* m_Object = nullptr;
};

// A new object. The handle takes over its first reference.
template <typename T, typename... Args>
RefHandle<T> MakeRef(Args&&... args)
{
    RefHandle<T> handle;
    handle.Adopt(new T(std::forward<Args>(args)...));
    return handle;
}
