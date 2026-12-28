// Retail: alchemy.dll.

#include "FXRuntime.h"

#include "Shared.h"

namespace AlchemyImpl
{
    IAlchemy* CFXRuntime::s_Alchemy = nullptr;
    void* CFXRuntime::s_Unknown = nullptr;
    IFxEffectLibrary* CFXRuntime::s_EffectLibrary = nullptr;
    IFxMeshFactory* CFXRuntime::s_MeshFactory = nullptr;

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
        s_Alchemy = alchemy;
        return GR_OK;
    }
    // Retail: 0x0623b680
    Genresult DACOM_API CFXRuntime::BindUnknown(void* value)
    {
        s_Unknown = value;
        return GR_OK;
    }
    // Retail: 0x0623b690
    Genresult DACOM_API CFXRuntime::BindEffectLibrary(IFxEffectLibrary* library)
    {
        s_EffectLibrary = library;
        return GR_OK;
    }
    // Retail: 0x0623b6b0
    Genresult DACOM_API CFXRuntime::GetAlchemy(void** out) const
    {
        if (s_Alchemy == nullptr)
            return GR_GENERIC;
        s_Alchemy->AddRef();
        *out = s_Alchemy;
        return GR_OK;
    }
    // Retail: 0x0623b6e0
    Genresult DACOM_API CFXRuntime::GetUnknown(void** out) const
    {
        if (s_Unknown == nullptr)
            return GR_GENERIC;
        static_cast<IDAComponent*>(s_Unknown)->AddRef();
        *out = s_Unknown;
        return GR_OK;
    }
    // Retail: 0x0623b710
    Genresult DACOM_API CFXRuntime::GetEffectLibrary(void** out) const
    {
        if (s_EffectLibrary == nullptr)
            return GR_GENERIC;
        s_EffectLibrary->AddRef();
        *out = s_EffectLibrary;
        return GR_OK;
    }
    // Retail: 0x0623b6a0
    Genresult DACOM_API CFXRuntime::BindMeshFactory(IFxMeshFactory* factory)
    {
        s_MeshFactory = factory;
        return GR_OK;
    }
    // Retail: 0x0623b740
    Genresult DACOM_API CFXRuntime::GetMeshFactory(void** out) const
    {
        if (s_MeshFactory == nullptr)
            return GR_GENERIC;
        s_MeshFactory->AddRef();
        *out = s_MeshFactory;
        return GR_OK;
    }

} // namespace AlchemyImpl
