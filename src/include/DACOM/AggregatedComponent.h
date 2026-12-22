// The base of a component that another component, the outer component, can take in (COM aggregation).
//
// A caller that holds any interface of the component talks to the controlling unknown: the outer component, or
// without one the component's own inner unknown. The inner unknown answers for the component alone and holds its
// reference count. The outer component receives it when it creates the component, and its last release deletes
// the component.
//
// Exists only in the decomp.

#pragma once

#include "DACOM.h"
#include "DacomInnerUnknown.h"

// ComponentType is the derived class. It has a public function IDAComponent* FindInterface(const char* iid) that
// returns its interface with this id, or null. InterfaceTypes are the interfaces it implements, or a base class
// that implements them.
template <class ComponentType, class... InterfaceTypes>
class CAggregatedComponent : public InterfaceTypes...
{
public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        return m_Controller->QueryInterface(iid, out);
    }
    unsigned long DACOM_API AddRef() override { return m_Controller->AddRef(); }
    unsigned long DACOM_API Release() override { return m_Controller->Release(); }

    // Outer and InnerOut of the creation descriptor. Without an outer component innerOut is not written.
    void AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
    {
        if (outer == nullptr)
            return;
        m_Controller = outer;
        *innerOut = &m_Inner;
    }

    // The inner unknown's QueryInterface. A component that answers for more than its own interfaces has a function
    // of the same name, which is called instead.
    Genresult NonDelegatingQueryInterface(const char* iid, void** out)
    {
        IDAComponent* const found = static_cast<ComponentType*>(this)->FindInterface(iid);
        *out = found;
        if (found == nullptr)
            return GR_INTERFACE_UNSUPPORTED;
        found->AddRef();
        return GR_OK;
    }

    // The last release of the inner unknown.
    void DestroyFromInner() { delete static_cast<ComponentType*>(this); }

protected:
    bool HasOuter() const { return m_Controller != &m_Inner; }

    IDAComponent* GetInnerUnknown() { return &m_Inner; }

    // For a component that is a member of another one: every reference is one to the component that holds it.
    void SetController(IDAComponent* controller) { m_Controller = controller; }

private:
    CDacomInnerUnknown<ComponentType> m_Inner{static_cast<ComponentType*>(this)};
    IDAComponent* m_Controller = &m_Inner;
};
