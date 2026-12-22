// CFXEffectArchetype, the effect archetype component (IFxEffectArchetype): the stored node
// records and association pairs from which an effect is instantiated.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"
#include "DACOM/CountedComponent.h"

#include <string>
#include <vector>

namespace AlchemyImpl
{
    class CFXEffectArchetype final : public CCountedComponent<CFXEffectArchetype, IFxEffectArchetype>
    {
    public:
        CFXEffectArchetype()
            : m_Header(), m_NextID(0)
        {
        }
        CFXEffectArchetype(const CFXEffectArchetype&) = delete;
        CFXEffectArchetype& operator=(const CFXEffectArchetype&) = delete;

        IDAComponent* FindInterface(const char* iid);

        Genresult DACOM_API ResetRecords() override;
        Genresult DACOM_API SetName(const char* name) override;
        const char* DACOM_API GetName() override { return m_Name.c_str(); }

        Genresult DACOM_API AddRec16(const ALERec16* rec, unsigned long* outID,
                                     unsigned long requestedID) override;
        Genresult DACOM_API RemoveRec16(unsigned long id) override;
        Genresult DACOM_API SetRec16Parent(unsigned long id, unsigned long value) override;
        Genresult DACOM_API AddRec8(const ALERec8* rec) override;
        Genresult DACOM_API RemoveRec8(const ALERec8* rec) override;

        unsigned long DACOM_API GetRec16Count() override { return (unsigned long)m_Nodes.size(); }
        unsigned long DACOM_API GetRec8Count() override { return (unsigned long)m_Pairs.size(); }

        Genresult DACOM_API GetRec16(unsigned long index, ALERec16* out) override;
        Genresult DACOM_API GetRec8(unsigned long index, ALERec8* out) override;
        Genresult DACOM_API GetRec16ByID(unsigned long id, ALERec16* out) override;
        Genresult DACOM_API FindRec8Index(const ALERec8* rec, unsigned long* outIndex) override;
        Genresult DACOM_API RemapRec16FieldD(unsigned long oldID, unsigned long newID) override;
        Genresult DACOM_API GetHeader16(ALEEffectHeader* out) override;
        Genresult DACOM_API SetHeader16(const ALEEffectHeader* header) override;

        Genresult DACOM_API Initialize(ComponentDesc* /*Desc*/) override
        {
            ResetRecords();
            return GR_OK;
        }

    private:
        // Null when no node has the ID.
        ALERec16* FindNode(unsigned long id);
        // The end of m_Pairs when the pair is not in it.
        std::vector<ALERec8>::iterator FindPair(const ALERec8& pair);

        std::string m_Name;
        ALEEffectHeader m_Header;
        unsigned long m_NextID;
        std::vector<ALERec16> m_Nodes;
        // Which appearance an emitter feeds and which fields act on an appearance.
        std::vector<ALERec8> m_Pairs;
    };

} // namespace AlchemyImpl
