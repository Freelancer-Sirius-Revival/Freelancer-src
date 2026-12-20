// The method bodies of CFXEffectArchetype. Declared in FXEffectArchetype.h.
//
// Retail: alchemy.dll.

#include "FXEffectArchetype.h"

#include "Shared.h"

#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Retail: 0x06222840
    Genresult DACOM_API CFXEffectArchetype::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, IID_IFxEffectArchetype) || Iids::EqualNoNullTest(iid, IID_IDAComponent))
        {
            AddRef();
            *out = static_cast<IFxEffectArchetype*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x06222900
    unsigned long DACOM_API CFXEffectArchetype::Release()
    {
        // The decrement saturates at 0, and the count is set back to 1 before teardown and
        // operator delete, so a reentrant AddRef/Release during teardown does not see 0.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // Clear the header and both counts while retaining the allocated record arrays.
    // Retail: 0x0621e670
    Genresult DACOM_API CFXEffectArchetype::ResetRecords()
    {
        m_NextID = 0;
        m_Rec16Count = 0;
        m_Rec8Count = 0;
        std::memset(m_Header16, 0, sizeof(m_Header16));
        return GR_OK;
    }

    // Retail: 0x0621e6f0
    Genresult DACOM_API CFXEffectArchetype::SetName(const char* name)
    {
        m_Name = name;
        return GR_OK;
    }

    // A zero requested ID allocates the next ID. Explicit IDs trigger a full record comparison first.
    // Retail: 0x0621e7d0
    Genresult DACOM_API CFXEffectArchetype::AddRec16(const ALERec16* rec, unsigned long* outID,
                                                      unsigned long requestedID)
    {
        unsigned long assigned = requestedID;
        if (requestedID != 0)
        {
            for (unsigned long index = 0; index < m_Rec16Count; ++index)
            {
                const StoredNode* stored = &m_Rec16[index];
                if (rec->ID == stored->ID && rec->NameHash == stored->NameHash &&
                    rec->ParentID == stored->ParentID && rec->Kind == stored->Kind)
                    return GR_GENERIC;
            }
        }

        StoredNode stored;
        stored.ParentID = rec->ParentID;
        stored.ID = rec->ID;
        stored.Kind = rec->Kind;
        stored.NameHash = rec->NameHash;
        AppendRec16(stored);
        if (requestedID == 0)
        {
            ++m_NextID;
            assigned = m_NextID;
        }
        m_Rec16[m_Rec16Count - 1].ID = assigned;

        if ((long)m_NextID <= (long)assigned)
            m_NextID = assigned;
        if (outID != nullptr)
            *outID = assigned;
        return GR_OK;
    }

    // Remove the first matching node and every association involving its ID.
    // Retail: 0x0621e890
    Genresult DACOM_API CFXEffectArchetype::RemoveRec16(unsigned long id)
    {
        unsigned long found = m_Rec16Count;
        for (unsigned long index = 0; index < m_Rec16Count; ++index)
        {
            if (m_Rec16[index].ID == id)
            {
                found = index;
                break;
            }
        }
        if (found == m_Rec16Count)
            return GR_GENERIC;

        for (unsigned long index = found + 1; index < m_Rec16Count; ++index)
            m_Rec16[index - 1] = m_Rec16[index];
        m_Rec16Count -= 1;

        for (unsigned long index = 0; index < m_Rec8Count;)
        {
            if (m_Rec8[index].SourceID != id && m_Rec8[index].TargetID != id)
            {
                ++index;
            }
            else
            {
                for (unsigned long shiftIndex = index + 1; shiftIndex < m_Rec8Count; ++shiftIndex)
                    m_Rec8[shiftIndex - 1] = m_Rec8[shiftIndex];
                --m_Rec8Count;
            }
        }
        return GR_OK;
    }

    // Retail: 0x0621e950
    Genresult DACOM_API CFXEffectArchetype::SetRec16Parent(unsigned long id, unsigned long value)
    {
        for (unsigned long index = 0; index < m_Rec16Count; ++index)
        {
            if (m_Rec16[index].ID == id)
            {
                m_Rec16[index].ParentID = value;
                return GR_OK;
            }
        }
        return GR_GENERIC;
    }

    // Retail: 0x0621e990
    Genresult DACOM_API CFXEffectArchetype::AddRec8(const ALERec8* rec)
    {
        for (unsigned long index = 0; index < m_Rec8Count; ++index)
        {
            if (m_Rec8[index].SourceID == rec->SourceID && m_Rec8[index].TargetID == rec->TargetID)
                return GR_GENERIC;
        }
        ALERec8 stored;
        stored.SourceID = rec->SourceID;
        stored.TargetID = rec->TargetID;
        AppendRec8(stored);
        return GR_OK;
    }

    // Retail: 0x0621eb70
    Genresult DACOM_API CFXEffectArchetype::RemoveRec8(const ALERec8* rec)
    {
        unsigned long found = m_Rec8Count;
        for (unsigned long index = 0; index < m_Rec8Count; ++index)
        {
            if (m_Rec8[index].SourceID == rec->SourceID && m_Rec8[index].TargetID == rec->TargetID)
            {
                found = index;
                break;
            }
        }
        if (found == m_Rec8Count)
            return GR_GENERIC;
        for (unsigned long index = found + 1; index < m_Rec8Count; ++index)
            m_Rec8[index - 1] = m_Rec8[index];
        m_Rec8Count -= 1;
        return GR_OK;
    }

    // Copy the stored node back into ALE file order.
    // Retail: 0x0621ec80
    Genresult DACOM_API CFXEffectArchetype::GetRec16(unsigned long index, ALERec16* out)
    {
        const StoredNode* stored = &m_Rec16[index];
        out->ID = stored->ID;
        out->NameHash = stored->NameHash;
        out->ParentID = stored->ParentID;
        out->Kind = stored->Kind;
        return GR_OK;
    }

    // Retail: 0x0621ecc0
    Genresult DACOM_API CFXEffectArchetype::GetRec8(unsigned long index, ALERec8* out)
    {
        out->SourceID = m_Rec8[index].SourceID;
        out->TargetID = m_Rec8[index].TargetID;
        return GR_OK;
    }

    // The caller must supply an existing ID. A miss still reads from the end cursor.
    // Retail: 0x0621ebe0
    Genresult DACOM_API CFXEffectArchetype::GetRec16ByID(unsigned long id, ALERec16* out)
    {
        const StoredNode* stored = m_Rec16;
        const StoredNode* const end = m_Rec16Count == 0 ? stored : stored + m_Rec16Count;
        while (stored != end)
        {
            if (stored->ID == id)
                break;
            ++stored;
        }
        // The record loads are unconditional, including an unchecked end cursor.
        out->ID = stored->ID;
        out->NameHash = stored->NameHash;
        out->ParentID = stored->ParentID;
        out->Kind = stored->Kind;
        return GR_OK;
    }

    // Retail: 0x0621ec20
    Genresult DACOM_API CFXEffectArchetype::FindRec8Index(const ALERec8* rec,
                                                           unsigned long* outIndex)
    {
        for (unsigned long index = 0; index < m_Rec8Count; ++index)
        {
            if (m_Rec8[index].SourceID != rec->SourceID || m_Rec8[index].TargetID != rec->TargetID)
                continue;
            if (outIndex != nullptr)
                *outIndex = index;
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // The fourth word of the stored node holds the name hash, the second word in the file.
    // Retail: 0x0621ecf0
    Genresult DACOM_API CFXEffectArchetype::RemapRec16FieldD(unsigned long oldID,
                                                              unsigned long newID)
    {
        for (unsigned long index = 0; index < m_Rec16Count; ++index)
        {
            if (m_Rec16[index].NameHash == oldID)
                m_Rec16[index].NameHash = newID;
        }
        return GR_OK;
    }

    // Retail: 0x0621ed20
    Genresult DACOM_API CFXEffectArchetype::GetHeader16(unsigned char* out16)
    {
        for (unsigned long index = 0; index < sizeof(m_Header16); index += sizeof(unsigned long))
        {
            unsigned long word;
            std::memcpy(&word, m_Header16 + index, sizeof(word));
            std::memcpy(out16 + index, &word, sizeof(word));
        }
        return GR_OK;
    }

    // Retail: 0x0621ed50
    Genresult DACOM_API CFXEffectArchetype::SetHeader16(const unsigned char* header16)
    {
        for (unsigned long index = 0; index < sizeof(m_Header16); index += sizeof(unsigned long))
        {
            unsigned long word;
            std::memcpy(&word, header16 + index, sizeof(word));
            std::memcpy(m_Header16 + index, &word, sizeof(word));
        }
        return GR_OK;
    }

    void CFXEffectArchetype::AppendRec16(const StoredNode& record)
    {
        const unsigned long position = m_Rec16Count;
        if (m_Rec16Capacity - m_Rec16Count < 1)
        {
            const unsigned long growth = m_Rec16Count > 1 ? m_Rec16Count : 1;
            const unsigned long capacity = m_Rec16Count + growth;
            const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
            StoredNode* next = new StoredNode[allocationCount];
            for (unsigned long index = 0; index < position; ++index)
                next[index] = m_Rec16[index];
            next[position] = record;
            for (unsigned long index = position; index < m_Rec16Count; ++index)
                next[index + 1] = m_Rec16[index];
            delete[] m_Rec16;
            m_Rec16Capacity = capacity;
            const unsigned long currentCount = m_Rec16 != nullptr ? m_Rec16Count : 0;
            m_Rec16 = next;
            m_Rec16Count = currentCount + 1;
            return;
        }
        m_Rec16[position] = record;
        ++m_Rec16Count;
    }

    void CFXEffectArchetype::AppendRec8(const ALERec8& record)
    {
        const unsigned long position = m_Rec8Count;
        if (m_Rec8Capacity - m_Rec8Count < 1)
        {
            const unsigned long growth = m_Rec8Count > 1 ? m_Rec8Count : 1;
            const unsigned long capacity = m_Rec8Count + growth;
            const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
            ALERec8* next = new ALERec8[allocationCount];
            for (unsigned long index = 0; index < position; ++index)
                next[index] = m_Rec8[index];
            next[position] = record;
            for (unsigned long index = position; index < m_Rec8Count; ++index)
                next[index + 1] = m_Rec8[index];
            delete[] m_Rec8;
            m_Rec8Capacity = capacity;
            const unsigned long currentCount = m_Rec8 != nullptr ? m_Rec8Count : 0;
            m_Rec8 = next;
            m_Rec8Count = currentCount + 1;
            return;
        }
        m_Rec8[position] = record;
        ++m_Rec8Count;
    }

} // namespace AlchemyImpl
