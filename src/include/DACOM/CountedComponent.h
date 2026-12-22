// The base of a component with a plain reference count: 1 at creation, the last release deletes the component.
//
// A component that an outer component can take in uses AggregatedComponent.h instead.
//
// Exists only in the decomp.

#pragma once

#include "DACOM.h"

// ComponentType is the derived class. It has a public function IDAComponent* FindInterface(const char* iid) that
// returns its interface with this id, or null. InterfaceTypes are the interfaces it implements.
template <class ComponentType, class... InterfaceTypes>
class CCountedComponent : public InterfaceTypes...
{
public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        IDAComponent* const found = static_cast<ComponentType*>(this)->FindInterface(iid);
        *out = found;
        if (found == nullptr)
            return GR_INTERFACE_UNSUPPORTED;
        AddRef();
        return GR_OK;
    }

    unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

    unsigned long DACOM_API Release() override
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete static_cast<ComponentType*>(this);
        return 0;
    }

private:
    unsigned long m_RefCount = 1;
};
