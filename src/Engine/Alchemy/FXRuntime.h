// CFXRuntime (IFxRuntime): gives the effects access to the Alchemy component, the effect library
// and the client's mesh factory.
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
        IDAComponent* FindInterface(const char* iid);

        Genresult DACOM_API Initialize() override { return GR_OK; }

        Genresult DACOM_API BindAlchemy(IAlchemy* alchemy) override;
        Genresult DACOM_API BindUnknown(void* value) override;
        Genresult DACOM_API BindEffectLibrary(IFxEffectLibrary* library) override;
        Genresult DACOM_API GetAlchemy(void** out) const override;
        Genresult DACOM_API GetUnknown(void** out) const override;
        Genresult DACOM_API GetEffectLibrary(void** out) const override;
        Genresult DACOM_API BindMeshFactory(IFxMeshFactory* factory) override;
        // *out receives a reference.
        Genresult DACOM_API GetMeshFactory(void** out) const override;

        // What the client bound; null before that. Without a reference.
        static IAlchemy* GetBoundAlchemy() { return s_Alchemy; }
        static IFxEffectLibrary* GetBoundEffectLibrary() { return s_EffectLibrary; }
        static IFxMeshFactory* GetBoundMeshFactory() { return s_MeshFactory; }

    private:
        static IAlchemy* s_Alchemy;
        static void* s_Unknown;
        static IFxEffectLibrary* s_EffectLibrary;
        static IFxMeshFactory* s_MeshFactory;
    };

} // namespace AlchemyImpl
