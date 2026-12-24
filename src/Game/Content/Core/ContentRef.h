// Reference-counted objects of Content.dll and a pointer that holds a reference.
//
// Retail: Content.dll.

#pragma once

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

// Holds one reference. A copy adds a reference.
template <typename T>
class RefHandle
{
public:
    RefHandle() = default;
    // Adds a reference.
    explicit RefHandle(T* object)
        : Pointer(object)
    {
        if (Pointer != nullptr)
            Pointer->AddRef();
    }
    RefHandle(RefHandle const& other)
        : RefHandle(other.Pointer)
    {
    }
    RefHandle& operator=(RefHandle const& other)
    {
        // The other handle can hold the last reference to the object of this one.
        T* const old = Pointer;
        Pointer = other.Pointer;
        if (Pointer != nullptr)
            Pointer->AddRef();
        if (old != nullptr)
            old->Release();
        return *this;
    }
    ~RefHandle() { Reset(); }

    // Takes over the reference that a new object starts with.
    void Adopt(T* object)
    {
        Reset();
        Pointer = object;
    }
    void Reset()
    {
        if (Pointer != nullptr)
            Pointer->Release();
        Pointer = nullptr;
    }
    // For a function that stores a pointer whose reference this handle then owns.
    T** GetAddress()
    {
        Reset();
        return &Pointer;
    }

    T* Get() const { return Pointer; }
    T* operator->() const { return Pointer; }
    operator T*() const { return Pointer; }

    T* Pointer = nullptr;
};

// A new object. The handle takes over its first reference.
template <typename T, typename... Args>
RefHandle<T> MakeRef(Args&&... args)
{
    RefHandle<T> handle;
    handle.Adopt(new T(std::forward<Args>(args)...));
    return handle;
}
