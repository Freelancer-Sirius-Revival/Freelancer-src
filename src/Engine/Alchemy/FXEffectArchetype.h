// CFXEffectArchetype (IFxEffectArchetype): the nodes of an effect and which of them work together.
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
        const char* DACOM_API GetName() const override { return m_Name.c_str(); }

        Genresult DACOM_API AddRec16(const ALERec16* rec, unsigned long* outID,
                                     unsigned long requestedID) override;
        Genresult DACOM_API RemoveRec16(unsigned long id) override;
        Genresult DACOM_API SetRec16Parent(unsigned long id, unsigned long value) override;
        Genresult DACOM_API AddRec8(const ALERec8* rec) override;
        Genresult DACOM_API RemoveRec8(const ALERec8* rec) override;

        unsigned long DACOM_API GetRec16Count() const override { return (unsigned long)m_Nodes.size(); }
        unsigned long DACOM_API GetRec8Count() const override { return (unsigned long)m_Pairs.size(); }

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
        ALERec16* FindNode(unsigned long id);
        // m_Pairs.end() when the pair is not in it.
        std::vector<ALERec8>::iterator FindPair(const ALERec8& pair);

        std::string m_Name;
        ALEEffectHeader m_Header;
        unsigned long m_NextID;
        std::vector<ALERec16> m_Nodes;
        // Emitter and appearance, or appearance and field.
        std::vector<ALERec8> m_Pairs;
    };

} // namespace AlchemyImpl
