// The method bodies of CFXEffectArchetype. Declared in FXEffectArchetype.h.
//
// Retail: alchemy.dll.

#include "FXEffectArchetype.h"

#include "Shared.h"

#include <algorithm>

namespace AlchemyImpl
{
    // Retail: 0x06222840
    IDAComponent* CFXEffectArchetype::FindInterface(const char* iid)
    {
        if (Iids::EqualNoNullTest(iid, IID_IFxEffectArchetype) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
            return this;
        return nullptr;
    }

    // Retail: 0x0621e670
    Genresult DACOM_API CFXEffectArchetype::ResetRecords()
    {
        m_NextID = 0;
        m_Nodes.clear();
        m_Pairs.clear();
        m_Header = {};
        return GR_OK;
    }

    // Retail: 0x0621e6f0
    Genresult DACOM_API CFXEffectArchetype::SetName(const char* name)
    {
        m_Name = name;
        return GR_OK;
    }

    ALERec16* CFXEffectArchetype::FindNode(unsigned long id)
    {
        for (ALERec16& node : m_Nodes)
        {
            if (node.ID == id)
                return &node;
        }
        return nullptr;
    }

    std::vector<ALERec8>::iterator CFXEffectArchetype::FindPair(const ALERec8& pair)
    {
        return std::find_if(m_Pairs.begin(), m_Pairs.end(), [&pair](const ALERec8& stored)
                            { return stored.SourceID == pair.SourceID && stored.TargetID == pair.TargetID; });
    }

    // The node gets requestedID, or the next free ID when that is 0. With a requested ID, a node
    // that equals rec in every member is refused.
    // Retail: 0x0621e7d0
    Genresult DACOM_API CFXEffectArchetype::AddRec16(const ALERec16* rec, unsigned long* outID,
                                                      unsigned long requestedID)
    {
        if (requestedID != 0)
        {
            for (const ALERec16& node : m_Nodes)
            {
                if (rec->ID == node.ID && rec->NameHash == node.NameHash && rec->ParentID == node.ParentID &&
                    rec->Kind == node.Kind)
                    return GR_GENERIC;
            }
        }

        const unsigned long assigned = requestedID != 0 ? requestedID : m_NextID + 1;
        m_Nodes.push_back(*rec);
        m_Nodes.back().ID = assigned;
        if ((long)m_NextID <= (long)assigned)
            m_NextID = assigned;
        if (outID != nullptr)
            *outID = assigned;
        return GR_OK;
    }

    // Removes the first node with the ID and every pair that names it.
    // Retail: 0x0621e890
    Genresult DACOM_API CFXEffectArchetype::RemoveRec16(unsigned long id)
    {
        const ALERec16* const node = FindNode(id);
        if (node == nullptr)
            return GR_GENERIC;
        m_Nodes.erase(m_Nodes.begin() + (node - m_Nodes.data()));

        m_Pairs.erase(std::remove_if(m_Pairs.begin(), m_Pairs.end(), [id](const ALERec8& pair)
                                     { return pair.SourceID == id || pair.TargetID == id; }),
                      m_Pairs.end());
        return GR_OK;
    }

    // Retail: 0x0621e950
    Genresult DACOM_API CFXEffectArchetype::SetRec16Parent(unsigned long id, unsigned long value)
    {
        ALERec16* const node = FindNode(id);
        if (node == nullptr)
            return GR_GENERIC;
        node->ParentID = value;
        return GR_OK;
    }

    // Retail: 0x0621e990
    Genresult DACOM_API CFXEffectArchetype::AddRec8(const ALERec8* rec)
    {
        if (FindPair(*rec) != m_Pairs.end())
            return GR_GENERIC;
        m_Pairs.push_back(*rec);
        return GR_OK;
    }

    // Retail: 0x0621eb70
    Genresult DACOM_API CFXEffectArchetype::RemoveRec8(const ALERec8* rec)
    {
        const auto pair = FindPair(*rec);
        if (pair == m_Pairs.end())
            return GR_GENERIC;
        m_Pairs.erase(pair);
        return GR_OK;
    }

    // index must be below GetRec16Count.
    // Retail: 0x0621ec80
    Genresult DACOM_API CFXEffectArchetype::GetRec16(unsigned long index, ALERec16* out)
    {
        *out = m_Nodes[index];
        return GR_OK;
    }

    // index must be below GetRec8Count.
    // Retail: 0x0621ecc0
    Genresult DACOM_API CFXEffectArchetype::GetRec8(unsigned long index, ALERec8* out)
    {
        *out = m_Pairs[index];
        return GR_OK;
    }

    // Retail: 0x0621ebe0
    Genresult DACOM_API CFXEffectArchetype::GetRec16ByID(unsigned long id, ALERec16* out)
    {
        const ALERec16* const node = FindNode(id);
        if (node == nullptr)
            return GR_GENERIC;
        *out = *node;
        return GR_OK;
    }

    // Retail: 0x0621ec20
    Genresult DACOM_API CFXEffectArchetype::FindRec8Index(const ALERec8* rec,
                                                           unsigned long* outIndex)
    {
        const auto pair = FindPair(*rec);
        if (pair == m_Pairs.end())
            return GR_GENERIC;
        if (outIndex != nullptr)
            *outIndex = (unsigned long)(pair - m_Pairs.begin());
        return GR_OK;
    }

    // Retail: 0x0621ecf0
    Genresult DACOM_API CFXEffectArchetype::RemapRec16FieldD(unsigned long oldID,
                                                              unsigned long newID)
    {
        for (ALERec16& node : m_Nodes)
        {
            if (node.NameHash == oldID)
                node.NameHash = newID;
        }
        return GR_OK;
    }

    // Retail: 0x0621ed20
    Genresult DACOM_API CFXEffectArchetype::GetHeader16(ALEEffectHeader* out)
    {
        *out = m_Header;
        return GR_OK;
    }

    // Retail: 0x0621ed50
    Genresult DACOM_API CFXEffectArchetype::SetHeader16(const ALEEffectHeader* header)
    {
        m_Header = *header;
        return GR_OK;
    }

} // namespace AlchemyImpl
