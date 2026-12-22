// Reference-counted objects of Content.dll and a pointer that holds a reference.
//
// Retail: Content.dll.

#pragma once

// A new object has one reference.
class CContentRefObject
{
public:
    CContentRefObject() = default;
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
    RefHandle(RefHandle const& other)
        : Pointer(other.Pointer)
    {
        if (Pointer != nullptr)
            Pointer->AddRef();
    }
    RefHandle& operator=(RefHandle const&) = delete;
    ~RefHandle()
    {
        if (Pointer != nullptr)
            Pointer->Release();
    }

    // Takes over the reference of raw. The reference to the old object is not released.
    RefHandle& operator=(T* raw)
    {
        Pointer = raw;
        return *this;
    }
    T* operator->() const
    {
        return Pointer;
    }
    operator T*() const
    {
        return Pointer;
    }

    T* Pointer = nullptr;
};
