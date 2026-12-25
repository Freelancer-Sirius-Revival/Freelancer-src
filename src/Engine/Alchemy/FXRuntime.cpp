// Retail: alchemy.dll.

#include "FXRuntime.h"

#include "Shared.h"

namespace AlchemyImpl
{
    // Retail: 0x062043a0
    IDAComponent* CFXRuntime::FindInterface(const char* iid)
    {
        if (Iids::EqualNoNullTest(iid, IID_IFxRuntime))
            return static_cast<IFxRuntime*>(this);
        if (Iids::EqualNoNullTest(iid, IID_IAggregateComponent))
            return static_cast<IAggregateComponent*>(this);
        return nullptr;
    }

    // Retail: 0x0623b670
    Genresult DACOM_API CFXRuntime::BindAlchemy(IAlchemy* alchemy)
    {
        g_RuntimeAlchemy = alchemy;
        return GR_OK;
    }
    // Retail: 0x0623b680
    Genresult DACOM_API CFXRuntime::BindUnknown(void* value)
    {
        g_RuntimeUnknown = value;
        return GR_OK;
    }
    // Retail: 0x0623b690
    Genresult DACOM_API CFXRuntime::BindEffectLibrary(IFxEffectLibrary* library)
    {
        g_RuntimeEffectLibrary = library;
        return GR_OK;
    }
    // Retail: 0x0623b6b0
    Genresult DACOM_API CFXRuntime::GetAlchemy(void** out) const
    {
        if (g_RuntimeAlchemy == nullptr)
            return GR_GENERIC;
        g_RuntimeAlchemy->AddRef();
        *out = g_RuntimeAlchemy;
        return GR_OK;
    }
    // Retail: 0x0623b6e0
    Genresult DACOM_API CFXRuntime::GetUnknown(void** out) const
    {
        if (g_RuntimeUnknown == nullptr)
            return GR_GENERIC;
        static_cast<IDAComponent*>(g_RuntimeUnknown)->AddRef();
        *out = g_RuntimeUnknown;
        return GR_OK;
    }
    // Retail: 0x0623b710
    Genresult DACOM_API CFXRuntime::GetEffectLibrary(void** out) const
    {
        if (g_RuntimeEffectLibrary == nullptr)
            return GR_GENERIC;
        g_RuntimeEffectLibrary->AddRef();
        *out = g_RuntimeEffectLibrary;
        return GR_OK;
    }
    // Retail: 0x0623b6a0
    Genresult DACOM_API CFXRuntime::BindMeshFactory(IFxMeshFactory* factory)
    {
        g_FXMeshFactory = factory;
        return GR_OK;
    }
    // Retail: 0x0623b740
    Genresult DACOM_API CFXRuntime::GetMeshFactory(void** out) const
    {
        if (g_FXMeshFactory == nullptr)
            return GR_GENERIC;
        g_FXMeshFactory->AddRef();
        *out = g_FXMeshFactory;
        return GR_OK;
    }

} // namespace AlchemyImpl
