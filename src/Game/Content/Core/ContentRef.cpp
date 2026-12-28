// Reference-counted objects of Content.dll and their reputation.
//
// Retail: Content.dll.

#include "ContentRef.h"

#include "Server/Pub.h"

// Retail: 0x06eacd40
unsigned int CContentRefObject::AddRef()
{
    ++m_ReferenceCount;
    return m_ReferenceCount;
}

// Retail: 0x06eacd50
unsigned int CContentRefObject::Release()
{
    unsigned int count = --m_ReferenceCount;
    if (count == 0)
        delete this;
    return count;
}

// Retail: 0x06eb6be0
CContentReputation::CContentReputation()
    : m_Reputation(-1)
{
}

// Retail: 0x06eb6bb0
ReputationGroupID CContentReputation::GetAffiliation() const
{
    ReputationGroupID affiliation;
    pub::Reputation::GetAffiliation(m_Reputation, affiliation);
    return affiliation;
}

// Retail: 0x06f33f80
int CContentReputation::GetReputation() const
{
    return m_Reputation;
}
