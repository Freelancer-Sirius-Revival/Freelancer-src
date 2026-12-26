// CFXEffectLibrary (IFxEffectLibrary): the effect archetypes by the hash of their name, their file
// and the creation of effects from them.
//
// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#pragma once

#include "AlchemyInternal.h"
#include "DACOM/CountedComponent.h"

#include <map>
#include <vector>

namespace AlchemyImpl
{
    class CFXEffectLibrary final : public CCountedComponent<CFXEffectLibrary, IFxEffectLibrary>
    {
    public:
        CFXEffectLibrary()
        {
        }
        CFXEffectLibrary(const CFXEffectLibrary&) = delete;
        CFXEffectLibrary& operator=(const CFXEffectLibrary&) = delete;

        IDAComponent* FindInterface(const char* iid);

        Genresult DACOM_API BindAlchemy(IAlchemy* alchemy, IFxNodeLibrary* nodeLibrary) override;
        Genresult DACOM_API InsertArchetype(IFxEffectArchetype* archetype,
                                            unsigned long* outHash) override;
        Genresult DACOM_API RemoveByHash(unsigned long hash) override;
        Genresult DACOM_API CreateEffect(IDAComponent* rootParent, const void* key, IFxEffect** out) override;
        Genresult DACOM_API SaveALE(IFileSystem* filesys) override;
        Genresult DACOM_API LoadALE(IFileSystem* filesys) override;
        Genresult DACOM_API ClearEffects() override;
        Genresult DACOM_API EnumerateArchetypes(EffectLibraryEnumCallback callback, void* context) override;
        Genresult DACOM_API FindByHash(unsigned long hash, IFxEffectArchetype** out) override;
        Genresult DACOM_API MakeUniqueName(const char* name, const char** out) override;
        Genresult DACOM_API RemapAllRec16FieldD(unsigned long oldID, unsigned long newID) override;
        Genresult DACOM_API Initialize(ComponentDesc* /*Desc*/) override
        {
            ClearEffects();
            return GR_OK;
        }

        // What BindAlchemy got, for the effects of all libraries. Without a reference.
        static IAlchemy* GetBoundAlchemy() { return s_Alchemy; }
        static IFxNodeLibrary* GetBoundNodeLibrary() { return s_NodeLibrary; }

    private:
        IFxEffectArchetype* Find(unsigned long hash) const;

        static IAlchemy* s_Alchemy;
        static IFxNodeLibrary* s_NodeLibrary;

        // By the hash of the name.
        std::map<unsigned long, ComReference<IFxEffectArchetype>> m_Archetypes;
        // The order of enumeration and of the saved file.
        std::vector<IFxEffectArchetype*> m_InsertionOrder;
    };

} // namespace AlchemyImpl
