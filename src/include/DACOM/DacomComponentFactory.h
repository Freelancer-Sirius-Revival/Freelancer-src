// The component factories a module registers with DACOM when its DLL loads.
//
// CDacomComponentFactory is the part every factory shares. CComponentFactoryOf creates the components of one class
// and covers the usual case; a module writes its own CreateInstance only where the creation differs.
//
// Retail: every DACOM module; each carries its own copy.

#pragma once

#include "DACOM.h"

#include <cstring>
#include <new>
#include <type_traits>

// The reference count, 1 at creation, and the name the factory is registered under.
class CDacomComponentFactory : public IComponentFactory
{
public:
    explicit CDacomComponentFactory(const char* name) : m_RefCount(1), Name(name) {}
    virtual ~CDacomComponentFactory() = default;

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        *out = nullptr;
        if (std::strcmp(iid, IID_IComponentFactory) != 0)
            return GR_INTERFACE_UNSUPPORTED;
        *out = static_cast<IComponentFactory*>(this);
        AddRef();
        return GR_OK;
    }

    unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

    unsigned long DACOM_API Release() override
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

protected:
    // True when the descriptor has the size of DescriptorType and names this factory's component.
    template <class DescriptorType>
    bool Accepts(const ComponentDesc* desc) const
    {
        return desc->Size == sizeof(DescriptorType) && std::strcmp(desc->InterfaceName, Name) == 0;
    }

private:
    unsigned long m_RefCount;

protected:
    const char* Name;
};

// True when the class has a member function InitializeFromDescriptor.
template <class ComponentType, class = void>
struct HasInitializeFromDescriptor : std::false_type {};

template <class ComponentType>
struct HasInitializeFromDescriptor<ComponentType, std::void_t<decltype(&ComponentType::InitializeFromDescriptor)>>
    : std::true_type {};

// The factory of ComponentType. The caller receives the new component as InterfaceType.
//
// DescriptorType is the only descriptor the factory accepts. With an aggregated descriptor the component is attached
// to the outer component first (CAggregatedComponent::AttachOuter). ComponentType can have a function
// Genresult InitializeFromDescriptor(DescriptorType*), which runs next. When it fails, the component is deleted and
// both results of the call, the instance and the inner unknown, are null.
template <class ComponentType, class InterfaceType, class DescriptorType = AggregatedComponentDesc>
class CComponentFactoryOf final : public CDacomComponentFactory
{
public:
    using CDacomComponentFactory::CDacomComponentFactory;

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
    {
        constexpr bool isAggregated = std::is_base_of_v<AggregatedComponentDesc, DescriptorType>;

        *instance = nullptr;
        if (!Accepts<DescriptorType>(desc))
            return GR_INTERFACE_UNSUPPORTED;
        DescriptorType* const componentDesc = static_cast<DescriptorType*>(desc);

        ComponentType* const component = new (std::nothrow) ComponentType();
        if (component == nullptr)
            return GR_OUT_OF_MEMORY;
        if constexpr (isAggregated)
            component->AttachOuter(componentDesc->Outer, componentDesc->InnerOut);

        if constexpr (HasInitializeFromDescriptor<ComponentType>::value)
        {
            const Genresult result = component->InitializeFromDescriptor(componentDesc);
            if (result != GR_OK)
            {
                if constexpr (isAggregated)
                {
                    if (componentDesc->InnerOut != nullptr)
                        *componentDesc->InnerOut = nullptr;
                }
                delete component;
                return result;
            }
        }
        *instance = static_cast<InterfaceType*>(component);
        return GR_OK;
    }
};

// Creates a factory and registers it under the name. The component manager keeps the only reference to it.
template <class FactoryType>
Genresult RegisterComponentFactory(const char* name, unsigned long priority)
{
    FactoryType* const factory = new (std::nothrow) FactoryType(name);
    if (factory == nullptr)
        return GR_OUT_OF_MEMORY;
    const Genresult result = DACOM_Acquire()->RegisterComponent(factory, name, priority);
    factory->Release();
    return result;
}
