// CFXRuntime, the g_FXRuntime component (IFxRuntime): holds the bindings that tie the effects
// module together (the Alchemy instance, the effect library and the mesh factory), and its
// aggregate facet.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"
#include "DACOM/AggregatedComponent.h"
#include "Shared.h"

namespace AlchemyImpl
{
    class CFXRuntime final : public CAggregatedComponent<CFXRuntime, IFxRuntime, IAggregateComponent>
    {
    public:
        // IFxRuntime and IAggregateComponent.
        IDAComponent* FindInterface(const char* iid);

        Genresult DACOM_API Initialize() override { return GR_OK; }

        Genresult DACOM_API BindAlchemy(IAlchemy* alchemy) override;
        Genresult DACOM_API BindUnknown(void* value) override;
        Genresult DACOM_API BindEffectLibrary(IFxEffectLibrary* library) override;
        Genresult DACOM_API GetAlchemy(void** out) override;
        Genresult DACOM_API GetUnknown(void** out) override;
        Genresult DACOM_API GetEffectLibrary(void** out) override;
        Genresult DACOM_API BindMeshFactory(IFxMeshFactory* factory) override;
        Genresult DACOM_API GetMeshFactory(void** out) override;
    };

} // namespace AlchemyImpl
