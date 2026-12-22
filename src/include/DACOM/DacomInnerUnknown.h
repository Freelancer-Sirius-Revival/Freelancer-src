// The inner (non-delegating) unknown that a component with an outer component embeds: a reference count
// and the owner pointer, created with a count of 1.
//
// Retail: every such component carries its own copy.

#pragma once

#include "DACOM.h"

// CAggregatedComponent (AggregatedComponent.h) wires it to a component. The owner supplies two members:
//   Genresult NonDelegatingQueryInterface(const char* iid, void** out)   its own interfaces;
//   void DestroyFromInner()                                              frees the owner.
template <typename Owner>
class CDacomInnerUnknown final : public IDAComponent
{
public:
    explicit CDacomInnerUnknown(Owner* owner) : m_RefCount(1), m_Owner(owner) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        return m_Owner->NonDelegatingQueryInterface(iid, out);
    }

    unsigned long DACOM_API AddRef() override
    {
        return ++m_RefCount;
    }

    unsigned long DACOM_API Release() override
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        m_Owner->DestroyFromInner();
        return 0;
    }

private:
    unsigned long m_RefCount;
    Owner* m_Owner;
};
